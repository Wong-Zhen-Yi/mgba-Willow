import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import test from 'node:test';

const launcher = fileURLToPath(new URL('../mobile-launch.mjs', import.meta.url));
const fixtureOptions = { skip: process.platform === 'win32' && 'Requires a POSIX executable fixture' };

async function runLauncher(t, initialState, connect) {
  const directory = await mkdtemp(path.join(os.tmpdir(), 'willow-tailscale-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  const tailscale = path.join(directory, 'tailscale');
  const calls = path.join(directory, 'calls');
  await writeFile(tailscale, `#!${process.execPath}
const fs = require('node:fs');
const argv = process.argv.slice(2);
const calls = ${JSON.stringify(calls)};
fs.appendFileSync(calls, argv.join(' ') + '\\n');
if (argv[0] === 'status') {
  const started = fs.readFileSync(calls, 'utf8').includes('up ');
  const host = 'willow.example.ts.net';
  console.log(JSON.stringify({
    BackendState: started ? 'Running' : ${JSON.stringify(initialState)},
    Self: { DNSName: host + '.', TailscaleIPs: ['100.64.0.1'], CapMap: { funnel: [] } },
    CertDomains: [host]
  }));
} else if (argv[0] === 'serve' && argv[1] === 'status') {
  console.log(JSON.stringify({ TCP: { 9444: {}, 443: {}, 8443: {}, 10000: {} } }));
}
`, { mode: 0o700 });
  const env = { ...process.env };
  delete env.WILLOW_MOBILE_ACCESS;
  delete env.WILLOW_MOBILE_PORT;
  const args = [launcher, String(process.pid), tailscale];
  if (connect) args.push('--connect-tailscale');
  const child = spawn(process.execPath, args, { env, stdio: ['pipe', 'pipe', 'inherit'] });
  t.after(() => { if (child.exitCode === null) child.kill(); });
  let output = '';
  child.stdout.setEncoding('utf8').on('data', chunk => { output += chunk; });
  const [code] = await once(child, 'close');
  assert.equal(code, 1);
  const updates = output.trim().split('\n').map(line => JSON.parse(line));
  assert.ok(!updates.some(update => update.type === 'ready'));
  return { updates, calls: (await readFile(calls, 'utf8')).trim().split('\n') };
}

test('explicit QR pairing connects a stopped Tailscale client before opening a private route', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, 'Stopped', true);
  assert.deepEqual(calls, ['status --json', 'up --timeout=10s', 'status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Tailscale port 9444 is already in use/);
});

test('background QR setup leaves a stopped Tailscale client alone', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, 'Stopped', false);
  assert.deepEqual(calls, ['status --json']);
  assert.match(updates.at(-1).message, /Connect Tailscale on this PC/);
});

test('an already connected Tailscale client does not reconnect', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, 'Running', true);
  assert.deepEqual(calls, ['status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Tailscale port 9444 is already in use/);
});
