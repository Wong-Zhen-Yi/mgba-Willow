import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import {
  assistantText, formatToolResult, modelSupportsVision, noteTools, ollamaHost,
  parseArguments, preferredOllamaModels, resolveOllamaModel, runLocalTurn,
  toOllamaTools, trimLocalMessages,
} from '../local-agent.mjs';
import { profiles } from '../autoplay.mjs';

test('local profile is the default Auto Play harness and prefers Qwen3-VL', () => {
  assert.equal(profiles.local.harness, 'local');
  assert.equal(profiles.local.model, 'qwen3-vl:8b-instruct');
  assert.equal(preferredOllamaModels[0], 'qwen3-vl:8b-instruct');
  assert.equal(modelSupportsVision('qwen3-vl:8b-instruct'), true);
  assert.equal(modelSupportsVision('qwen3:4b-instruct'), false);
  assert.equal(ollamaHost({ OLLAMA_HOST: '192.168.1.2:11434' }), 'http://192.168.1.2:11434');
});

test('resolveOllamaModel picks an installed preferred model', async () => {
  const fetchImpl = async () => ({
    ok: true,
    json: async () => ({ models: [{ name: 'qwen3:4b-instruct' }, { name: 'other:1b' }] }),
  });
  assert.equal(await resolveOllamaModel({ fetchImpl, env: {} }), 'qwen3:4b-instruct');
  assert.equal(
    await resolveOllamaModel({ fetchImpl, requested: 'qwen3-vl:8b-instruct', env: {} }),
    'qwen3:4b-instruct',
  );
  assert.equal(
    await resolveOllamaModel({ fetchImpl, env: { WILLOW_OLLAMA_MODEL: 'other:1b' } }),
    'other:1b',
  );
  await assert.rejects(
    () => resolveOllamaModel({ fetchImpl, env: { WILLOW_OLLAMA_MODEL: 'missing' } }),
    /not installed/,
  );
});

test('tool schemas, note files and screenshot formatting stay bounded', async t => {
  const root = await mkdtemp(path.join(os.tmpdir(), 'willow-local-notes-'));
  t.after(() => rm(root, { recursive: true, force: true }));
  const tools = noteTools(root);
  assert.deepEqual(toOllamaTools(tools).map(tool => tool.function.name), ['read_notes', 'write_notes']);
  await tools[1].execute({ path: 'CURRENT_HANDOFF.md', content: 'hello' });
  assert.equal(await readFile(path.join(root, 'CURRENT_HANDOFF.md'), 'utf8'), 'hello');
  assert.equal((await tools[0].execute({ path: 'CURRENT_HANDOFF.md' })).content[0].text, 'hello');
  await assert.rejects(() => tools[1].execute({ path: 'secret.txt', content: 'x' }), /may only/);

  const withImage = formatToolResult({
    content: [{ type: 'text', text: '{"ok":true}' }, { type: 'image', mimeType: 'image/png', data: 'AAAA' }],
  }, { vision: true });
  assert.equal(withImage[0].role, 'tool');
  assert.equal(withImage[1].role, 'user');
  assert.match(withImage[1].content[1].image_url.url, /^data:image\/png;base64,AAAA$/);
  assert.match(formatToolResult({
    content: [{ type: 'text', text: '{}' }, { type: 'image', data: 'AA' }],
  }, { vision: false })[0].content, /Screenshot omitted/);

  const trimmed = trimLocalMessages([
    { role: 'tool', content: 'x'.repeat(5000) },
    { role: 'user', content: [{ type: 'text', text: 'shot' }, { type: 'image_url', image_url: { url: 'data:x' } }] },
    { role: 'tool', content: 'fresh' },
  ], { keepImages: 0, keepText: 1, limit: 20 });
  assert.match(trimmed[0].content, /trimmed/);
  assert.deepEqual(trimmed[1].content, [{ type: 'text', text: '[Older screenshot omitted]' }]);
  assert.equal(trimmed[2].content, 'fresh');
  assert.equal(assistantText({ content: [{ type: 'text', text: 'A' }, { type: 'text', text: 'B' }] }), 'A\nB');
  assert.deepEqual(parseArguments('{"x":1}'), { x: 1 });
  assert.deepEqual(parseArguments('{'), {});
});

test('local Auto Play trims once when Ollama rejects an overlong prompt', async t => {
  const root = await mkdtemp(path.join(os.tmpdir(), 'willow-local-ctx-'));
  t.after(() => rm(root, { recursive: true, force: true }));
  let calls = 0;
  const fetchImpl = async () => {
    calls += 1;
    if (calls === 1) {
      return {
        ok: false, status: 400, statusText: 'Bad Request',
        json: async () => ({ error: { message: 'the prompt is longer than the context length currently available' } }),
      };
    }
    return {
      ok: true,
      json: async () => ({
        usage: { total_tokens: 10 },
        choices: [{ message: { role: 'assistant', content: 'AUTOPLAY: blocked trimmed' } }],
      }),
    };
  };
  const reports = [];
  const turn = await runLocalTurn({
    model: 'qwen3:4b-instruct',
    sessionId: '0f3c3a52-8a6e-4d8e-9a43-0f1b2c3d4e5f',
    directory: root, cwd: root,
    report: (type, fields) => reports.push({ type, ...fields }),
    signal: new AbortController().signal,
    prompt: 'x'.repeat(5000),
    continuePrompt: 'Continue.',
    history: Array.from({ length: 20 }, (_, index) => ({ role: 'tool', content: `old-${index}:${'y'.repeat(3000)}` })),
    fetchImpl,
    connectClient: async client => {
      client.getInstructions = () => '';
      client.listTools = async () => ({ tools: [] });
      client.close = async () => {};
    },
  });
  assert.equal(calls, 2);
  assert.match(turn.message, /AUTOPLAY: blocked trimmed/);
  assert.ok(reports.some(report => /Shortening the conversation/.test(report.message)));
});

test('local Auto Play runs an Ollama tool loop without Codex or Pi', async t => {
  const root = await mkdtemp(path.join(os.tmpdir(), 'willow-local-autoplay-'));
  t.after(() => rm(root, { recursive: true, force: true }));
  await writeFile(path.join(root, 'CURRENT_HANDOFF.md'), 'start');

  let calls = 0;
  const fetchImpl = async (url, options = {}) => {
    if (String(url).endsWith('/api/tags')) {
      return { ok: true, json: async () => ({ models: [{ name: 'qwen3-vl:8b' }] }) };
    }
    assert.match(String(url), /\/v1\/chat\/completions$/);
    const body = JSON.parse(options.body);
    calls += 1;
    if (calls === 1) {
      return {
        ok: true,
        json: async () => ({
          usage: { total_tokens: 1200 },
          choices: [{
            message: {
              role: 'assistant',
              content: null,
              tool_calls: [{
                id: '1',
                type: 'function',
                function: { name: 'press', arguments: '{"button":"A"}' },
              }],
            },
          }],
        }),
      };
    }
    assert.ok(body.messages.some(message => message.role === 'tool'));
    return {
      ok: true,
      json: async () => ({
        usage: { total_tokens: 800 },
        choices: [{ message: { role: 'assistant', content: 'Done.\nAUTOPLAY: blocked nickname' } }],
      }),
    };
  };

  const reports = [];
  const fakeConnect = async client => {
    client.getInstructions = () => 'Play the game.';
    client.listTools = async () => ({ tools: [{
      name: 'press',
      description: 'Tap a button',
      inputSchema: { type: 'object', properties: { button: { type: 'string' } } },
    }] });
    client.callTool = async () => ({
      content: [{ type: 'text', text: '{"ok":true}' }],
      structuredContent: { ok: true },
    });
    client.close = async () => {};
  };

  const turn = await runLocalTurn({
    model: 'qwen3-vl:8b',
    sessionId: '0f3c3a52-8a6e-4d8e-9a43-0f1b2c3d4e5f',
    directory: root,
    cwd: root,
    report: (type, fields) => reports.push({ type, ...fields }),
    signal: new AbortController().signal,
    prompt: 'Play. End with AUTOPLAY.',
    continuePrompt: 'Continue.',
    fetchImpl,
    connectClient: fakeConnect,
  });
  assert.equal(turn.tools, 1);
  assert.equal(turn.tokens, 2000);
  assert.match(turn.message, /AUTOPLAY: blocked nickname/);
  assert.ok(reports.some(report => report.message === 'Using press'));
});
