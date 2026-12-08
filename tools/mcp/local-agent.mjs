// Local Auto Play harness: Ollama + the mgba-willow MCP server. No Codex or Pi.
import { readFileSync, writeFileSync, existsSync, mkdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { Client } from '@modelcontextprotocol/sdk/client/index.js';
import { StdioClientTransport } from '@modelcontextprotocol/sdk/client/stdio.js';
import { gameActions, noteFiles, wrapUp } from './autoplay-common.mjs';

const serverScript = fileURLToPath(new URL('./server.mjs', import.meta.url));
export { gameActions, noteFiles, wrapUp };

// Prefer a vision+tools instruct model that fits an RTX 3060 12GB, then fallbacks.
export const preferredOllamaModels = [
  'qwen3-vl:8b-instruct',
  'qwen3-vl:8b',
  'qwen3-vl:4b',
  'qwen3:8b',
  'qwen3:4b-instruct',
];

export function ollamaHost(env = process.env) {
  const raw = env.WILLOW_OLLAMA_HOST || env.OLLAMA_HOST || 'http://127.0.0.1:11434';
  if (/^https?:\/\//i.test(raw)) return raw.replace(/\/$/, '');
  return `http://${raw.replace(/\/$/, '')}`;
}

export async function listOllamaModels(host, fetchImpl = fetch) {
  let response;
  try {
    response = await fetchImpl(`${host}/api/tags`);
  } catch (error) {
    throw new Error(`Ollama is not reachable at ${host} (${error.message}).`);
  }
  if (!response.ok) throw new Error(`Ollama is not reachable at ${host} (${response.status}).`);
  const body = await response.json();
  return (body.models ?? []).map(model => model.name).filter(Boolean);
}

export async function resolveOllamaModel({
  preferred = preferredOllamaModels,
  requested,
  host = ollamaHost(),
  fetchImpl = fetch,
  env = process.env,
} = {}) {
  const forced = env.WILLOW_OLLAMA_MODEL;
  const installed = await listOllamaModels(host, fetchImpl);
  const match = name => installed.find(item => item === name || item.startsWith(`${name}:`) ||
    item === name.split(':')[0] || item.startsWith(`${String(name).split(':')[0]}:`));
  if (forced) {
    const found = match(forced) || installed.find(item => item === forced);
    if (found) return found;
    throw new Error(`Ollama model "${forced}" is not installed. Run: ollama pull ${forced}`);
  }
  for (const name of [requested, ...preferred].filter(Boolean)) {
    const found = match(name);
    if (found) return found;
  }
  throw new Error(
    `No suitable Ollama model found. Install one with: ollama pull ${preferred[0]}`
  );
}

export function modelSupportsVision(name) {
  return /-vl\b/i.test(String(name ?? ''));
}

export function toOllamaTools(tools) {
  return tools.map(tool => ({
    type: 'function',
    function: {
      name: tool.name,
      description: tool.description ?? tool.name,
      parameters: {
        type: 'object',
        properties: {},
        additionalProperties: true,
        ...tool.inputSchema,
      },
    },
  }));
}

export function noteTools(cwd) {
  const root = path.resolve(cwd);
  const resolveNote = file => {
    const name = path.basename(String(file ?? ''));
    if (!noteFiles.some(item => item.toLowerCase() === name.toLowerCase())) {
      throw new Error(`Local Auto Play may only read or write ${noteFiles.join(', ')}.`);
    }
    return path.join(root, name);
  };
  return [
    {
      name: 'read_notes',
      description: `Read one progress note (${noteFiles.join(', ')}).`,
      inputSchema: {
        type: 'object',
        properties: { path: { type: 'string' } },
        required: ['path'],
      },
      async execute({ path: file }) {
        const target = resolveNote(file);
        if (!existsSync(target)) return { content: [{ type: 'text', text: '' }] };
        return { content: [{ type: 'text', text: readFileSync(target, 'utf8') }] };
      },
    },
    {
      name: 'write_notes',
      description: `Replace one progress note (${noteFiles.join(', ')}).`,
      inputSchema: {
        type: 'object',
        properties: { path: { type: 'string' }, content: { type: 'string' } },
        required: ['path', 'content'],
      },
      async execute({ path: file, content }) {
        const target = resolveNote(file);
        writeFileSync(target, String(content ?? ''), 'utf8');
        return { content: [{ type: 'text', text: `Wrote ${path.basename(target)}.` }] };
      },
    },
  ];
}

export function formatToolResult(result, { vision = false } = {}) {
  const texts = [];
  const images = [];
  for (const item of result?.content ?? []) {
    if (item.type === 'text' && item.text) texts.push(item.text);
    else if (item.type === 'image' && item.data) images.push(item);
  }
  if (!texts.length && result?.structuredContent)
    texts.push(JSON.stringify(result.structuredContent));
  if (result?.isError && !texts.length) texts.push('Tool failed.');
  const content = texts.join('\n') || '{}';
  const messages = [{ role: 'tool', content }];
  if (vision && images.length) {
    messages.push({
      role: 'user',
      content: [
        { type: 'text', text: 'Screenshot from the tool result above:' },
        ...images.map(image => ({
          type: 'image_url',
          image_url: { url: `data:${image.mimeType || 'image/png'};base64,${image.data}` },
        })),
      ],
    });
  } else if (!vision && images.length) {
    messages[0].content += '\n[Screenshot omitted; use decoded game state.]';
  }
  return messages;
}

// Keep recent screenshots and shrink older tool text so long turns stay on the GPU.
export function trimLocalMessages(messages, { keepImages = 2, keepText = 12, limit = 1600 } = {}) {
  let images = 0;
  let tools = 0;
  const next = messages.map(message => ({ ...message, content: message.content }));
  for (let index = next.length - 1; index >= 0; --index) {
    const message = next[index];
    if (message.role === 'user' && Array.isArray(message.content) &&
        message.content.some(part => part.type === 'image_url')) {
      if (++images > keepImages) {
        next[index] = {
          role: 'user',
          content: [{ type: 'text', text: '[Older screenshot omitted]' }],
        };
      }
      continue;
    }
    if (message.role !== 'tool' || typeof message.content !== 'string') continue;
    if (++tools <= keepText) continue;
    if (message.content.length > limit) {
      next[index] = {
        ...message,
        content: `${message.content.slice(0, limit)}… [older output trimmed]`,
      };
    }
  }
  return next;
}

export function assistantText(message) {
  const content = message?.content;
  if (typeof content === 'string') return content;
  if (!Array.isArray(content)) return '';
  return content.filter(part => part.type === 'text').map(part => part.text).join('\n');
}

export function parseArguments(raw) {
  if (raw == null || raw === '') return {};
  if (typeof raw === 'object') return raw;
  try {
    return JSON.parse(raw);
  } catch {
    return {};
  }
}

export async function chatOllama({
  host, model, messages, tools, signal, fetchImpl = fetch, temperature = 0.2,
}) {
  const response = await fetchImpl(`${host}/v1/chat/completions`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    signal,
    body: JSON.stringify({
      model,
      messages,
      tools,
      tool_choice: 'auto',
      temperature,
      stream: false,
      // Auto Play needs tool calls, not long chain-of-thought.
      think: false,
      reasoning_effort: 'none',
    }),
  });
  const body = await response.json().catch(() => ({}));
  if (!response.ok) {
    const detail = body?.error?.message || body?.error || response.statusText;
    throw new Error(`Ollama chat failed (${response.status}): ${detail}`);
  }
  return body;
}

export async function runLocalTurn({
  model,
  sessionId,
  directory,
  cwd,
  report,
  signal,
  prompt,
  continuePrompt,
  history = [],
  host = ollamaHost(),
  budget = Math.max(1, Number(process.env.WILLOW_LOCAL_TURN_ACTIONS) || 60),
  fetchImpl = fetch,
  connectClient,
}) {
  const vision = modelSupportsVision(model);
  const client = new Client({ name: 'willow-local', version: '1.0.0' });
  const env = {
    ...Object.fromEntries(Object.entries(process.env).filter(([, value]) => value !== undefined)),
    MGBA_WILLOW_SESSION_DIR: directory,
    WILLOW_AUTOPLAY_SESSION_ID: sessionId,
  };
  const transport = connectClient
    ? undefined
    : new StdioClientTransport({ command: process.execPath, args: [serverScript], env, stderr: 'ignore' });
  if (transport) await client.connect(transport);
  else await connectClient(client);

  const instructions = client.getInstructions?.() ?? '';
  const listed = await client.listTools();
  const mcpTools = listed.tools ?? listed;
  const notes = noteTools(cwd);
  const toolsByName = new Map([
    ...mcpTools.map(tool => [tool.name, {
      async execute(args, abort) {
        return client.callTool({ name: tool.name, arguments: args ?? {} }, undefined, {
          signal: abort, timeout: 300000, resetTimeoutOnProgress: true,
        });
      },
      schema: tool,
    }]),
    ...notes.map(tool => [tool.name, {
      async execute(args) { return tool.execute(args); },
      schema: tool,
    }]),
  ]);
  const ollamaTools = toOllamaTools([...mcpTools, ...notes]);

  const system = [
    'You are Willow Auto Play running on a local Ollama model.',
    'Use only the provided tools. Prefer decoded game state; screenshots are optional context.',
    'Never ask questions. End the turn with exactly one AUTOPLAY status line.',
    instructions ? `# mgba-willow tools\n\n${instructions}` : '',
  ].filter(Boolean).join('\n\n');

  const messages = history.length
    ? trimLocalMessages([{ role: 'system', content: system }, ...history, {
      role: 'user', content: continuePrompt,
    }], { keepImages: vision ? 2 : 0 })
    : [
      { role: 'system', content: system },
      { role: 'user', content: prompt },
    ];

  let actions = 0;
  let tokens = 0;
  let steered = false;
  const result = { message: '', tools: 0, tokens: 0, error: '', history: [] };

  let trim = { keepImages: vision ? 2 : 0, keepText: 12, limit: 1600 };
  try {
    while (!signal?.aborted) {
      let prompt = trimLocalMessages(messages, trim);
      let completion;
      try {
        completion = await chatOllama({
          host, model, messages: prompt, tools: ollamaTools, signal, fetchImpl,
        });
      } catch (error) {
        if (signal?.aborted) break;
        // One hard trim + retry when the GPU context window is full.
        if (/context length|too long|num_ctx/i.test(error.message) && trim.keepText > 4) {
          trim = { keepImages: 0, keepText: 4, limit: 800 };
          const compacted = trimLocalMessages(messages, trim);
          messages.splice(0, messages.length, ...compacted);
          report?.('activity', { message: 'Shortening the conversation for the local model…' });
          continue;
        }
        result.error = error.message;
        break;
      }
      tokens += completion.usage?.total_tokens ?? 0;
      const choice = completion.choices?.[0]?.message;
      if (!choice) {
        result.error = 'Ollama returned an empty response.';
        break;
      }

      const toolCalls = choice.tool_calls ?? [];
      const text = assistantText(choice);
      messages.push({
        role: 'assistant',
        content: choice.content ?? text ?? null,
        ...(toolCalls.length ? { tool_calls: toolCalls } : {}),
      });

      if (!toolCalls.length) {
        result.message = text;
        break;
      }

      for (const call of toolCalls) {
        if (signal?.aborted) break;
        const name = call.function?.name || call.name;
        const id = call.id || `call_${name}`;
        const args = parseArguments(call.function?.arguments ?? call.arguments);
        report?.('activity', { message: `Using ${name}` });
        const tool = toolsByName.get(name);
        let toolResult;
        if (!tool) {
          toolResult = { content: [{ type: 'text', text: `Unknown tool: ${name}` }], isError: true };
        } else if (gameActions.has(name) && actions >= budget * 2) {
          toolResult = { content: [{ type: 'text', text: wrapUp(actions) }], isError: true };
        } else {
          try {
            toolResult = await tool.execute(args, signal);
          } catch (error) {
            toolResult = { content: [{ type: 'text', text: error.message }], isError: true };
          }
        }
        if (gameActions.has(name) && !toolResult.isError) {
          actions += 1;
          if (actions === budget && !steered) {
            steered = true;
            messages.push({ role: 'user', content: wrapUp(actions) });
          }
        }
        const formatted = formatToolResult(toolResult, { vision });
        formatted[0].tool_call_id = id;
        messages.push(...formatted);
      }
    }
  } finally {
    try { await client.close(); } catch { /* ignore */ }
  }

  result.tools = actions;
  result.tokens = tokens;
  // Persist text-only history between turns; drop screenshots to keep the file small.
  result.history = trimLocalMessages(
    messages.filter(message => message.role !== 'system').map(message => {
      if (!Array.isArray(message.content)) return message;
      return {
        ...message,
        content: message.content
          .filter(part => part.type === 'text')
          .map(part => part.text)
          .join('\n') || '[omitted]',
      };
    }),
    { keepImages: 0, keepText: 20, limit: 2000 },
  );
  if (signal?.aborted && !result.message && !result.error) result.error = 'Auto Play stopped.';
  return result;
}

export function loadHistory(file) {
  if (!file || !existsSync(file)) return [];
  try {
    const data = JSON.parse(readFileSync(file, 'utf8'));
    return Array.isArray(data) ? data : [];
  } catch {
    return [];
  }
}

export function saveHistory(file, history) {
  if (!file) return;
  mkdirSync(path.dirname(file), { recursive: true });
  writeFileSync(file, JSON.stringify(history), 'utf8');
}
