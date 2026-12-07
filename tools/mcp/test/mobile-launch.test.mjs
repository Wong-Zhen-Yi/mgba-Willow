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

test('pairing explains how to recover when the Tailscale executable is missing', async t => {
  const directory = await mkdtemp(path.join(os.tmpdir(), 'willow-no-tailscale-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  const child = spawn(process.execPath, [launcher, String(process.pid), path.join(directory, 'tailscale')],
    { stdio: ['pipe', 'pipe', 'inherit'] });
  let output = '';
  child.stdout.setEncoding('utf8').on('data', chunk => { output += chunk; });
  const [code] = await once(child, 'close');
  assert.equal(code, 1);
  const updates = output.trim().split('\n').map(line => JSON.parse(line));
  assert.equal(updates.at(-1).type, 'error');
  assert.match(updates.at(-1).message, /could not find the Tailscale executable/);
});

test('pairing without a running emulator gives platform-neutral recovery steps', async () => {
  const child = spawn(process.execPath, [launcher, '0', 'tailscale'], { stdio: ['pipe', 'pipe', 'inherit'] });
  let output = '';
  child.stdout.setEncoding('utf8').on('data', chunk => { output += chunk; });
  const [code] = await once(child, 'close');
  assert.equal(code, 1);
  assert.deepEqual(JSON.parse(output), {
    type: 'error',
    message: 'Reopen mGBA Willow using the launcher for your system, then choose Pair iPhone.',
  });
});

async function runLauncher(t, initialState, connect, openRoute = false) {
  const directory = await mkdtemp(path.join(os.tmpdir(), 'willow-tailscale-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  const tailscale = path.join(directory, 'tailscale');
  const calls = path.join(directory, 'calls');
  await writeFile(tailscale, `#!${process.execPath}
const fs = require('node:fs');
const argv = process.argv.slice(2);
const calls = ${JSON.stringify(calls)};
const forward = calls + '.forward';
const openRoute = ${openRoute};
fs.appendFileSync(calls, argv.join(' ') + '\\n');
if (argv[0] === 'status') {
  const started = fs.readFileSync(calls, 'utf8').includes('up\\n');
  const host = 'willow.example.ts.net';
  console.log(JSON.stringify({
    BackendState: started ? 'Running' : ${JSON.stringify(initialState)},
    Self: { DNSName: host + '.', TailscaleIPs: ['100.64.0.1'], CapMap: { funnel: [] } },
    CertDomains: openRoute ? [] : [host]
  }));
} else if (argv[0] === 'serve' && argv[1] === 'status') {
  const config = openRoute ?
    (fs.existsSync(forward) ? { Foreground: { fixture: { TCP: { 9444: { TCPForward: fs.readFileSync(forward, 'utf8') } } } } } : {}) :
    { TCP: { 9444: {}, 443: {}, 8443: {}, 10000: {} } };
  console.log(JSON.stringify(config));
} else if (openRoute && argv[0] === 'serve' && argv[1] === '--tcp=9444') {
  fs.writeFileSync(forward, argv[2].replace('tcp://', ''));
  setInterval(() => {}, 1000);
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
  child.stdout.setEncoding('utf8').on('data', chunk => {
    output += chunk;
    if (openRoute && output.includes('"type":"ready"')) child.stdin.end();
  });
  const [code] = await once(child, 'close');
  assert.equal(code, openRoute ? 0 : 1);
  const updates = output.trim().split('\n').map(line => JSON.parse(line));
  assert.equal(updates.some(update => update.type === 'ready'), openRoute);
  return { updates, calls: (await readFile(calls, 'utf8')).trim().split('\n') };
}

test('explicit QR pairing connects a stopped Tailscale client before opening a private route', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, 'Stopped', true);
  assert.deepEqual(calls, ['status --json', 'up', 'status --json', 'serve status --json']);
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

test('the QR code appears after the private Tailscale forward is active', { ...fixtureOptions, timeout: 8000 }, async t => {
  const { updates, calls } = await runLauncher(t, 'Stopped', true, true);
  assert.deepEqual(calls.slice(0, 4), ['status --json', 'up', 'status --json', 'serve status --json']);
  assert.ok(calls.some(call => /^serve --tcp=9444 tcp:\/\/127\.0\.0\.1:\d+$/.test(call)));
  const ready = updates.at(-1);
  assert.equal(ready.origin, 'http://100.64.0.1:9444');
  assert.match(ready.link, /^http:\/\/100\.64\.0\.1:9444\/#pair=[\w-]{32}$/);
  assert.deepEqual(Buffer.from(ready.qr, 'base64').subarray(0, 8), Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]));
});
