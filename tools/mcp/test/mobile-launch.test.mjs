import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { mkdtemp, readFile, rm, stat, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import test from 'node:test';

const launcher = fileURLToPath(new URL('../mobile-launch.mjs', import.meta.url));
const fixtureOptions = { skip: process.platform === 'win32' && 'Requires a POSIX executable fixture' };
const host = 'willow.example.ts.net';

function assertTailnetOnly(ready) {
  assert.match(ready.origin, /^https?:\/\/(100\.\d+\.\d+\.\d+|[\w.-]+\.ts\.net)(:\d+)?$/);
  assert.match(ready.link, /^https?:\/\/(100\.\d+\.\d+\.\d+|[\w.-]+\.ts\.net)(:\d+)?\/#pair=[\w-]{32}$/);
  assert.doesNotMatch(ready.origin, /0\.0\.0\.0|127\.0\.0\.1|192\.168\.|10\.\d+\.|172\.(1[6-9]|2\d|3[01])\./);
  assert.doesNotMatch(ready.link, /0\.0\.0\.0|127\.0\.0\.1|192\.168\.|10\.\d+\.|172\.(1[6-9]|2\d|3[01])\./);
}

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

// Runs the launcher against a fake Tailscale CLI. `openRoute` makes the fake accept the Serve forward;
// `serve` is the `tailscale serve status --json` document; `dataDirectory` holds pairing.json.
async function runLauncher(t, options = {}) {
  const {
    state = 'Running', connect = false, openRoute = false, certificate = !openRoute,
    env: overrides = {}, serve = {}, dataDirectory,
  } = options;
  const directory = await mkdtemp(path.join(os.tmpdir(), 'willow-tailscale-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  const data = dataDirectory ?? await mkdtemp(path.join(os.tmpdir(), 'willow-mobile-data-'));
  if (!dataDirectory) t.after(() => rm(data, { recursive: true, force: true }));
  const tailscale = path.join(directory, 'tailscale');
  const calls = path.join(directory, 'calls');
  await writeFile(tailscale, `#!${process.execPath}
const fs = require('node:fs');
const argv = process.argv.slice(2);
const calls = ${JSON.stringify(calls)};
const forward = calls + '.forward';
const openRoute = ${openRoute};
const serve = ${JSON.stringify(serve)};
const host = ${JSON.stringify(host)};
fs.appendFileSync(calls, argv.join(' ') + '\\n');
if (argv[0] === 'status') {
  const started = fs.readFileSync(calls, 'utf8').includes('up\\n');
  console.log(JSON.stringify({
    BackendState: started ? 'Running' : ${JSON.stringify(state)},
    Self: { DNSName: host + '.', TailscaleIPs: ['100.64.0.1'], CapMap: {} },
    CertDomains: ${JSON.stringify(certificate ? [host] : [])}
  }));
} else if (argv[0] === 'serve' && argv[1] === 'status') {
  let forwarded = {};
  if (openRoute && fs.existsSync(forward)) {
    const [address, mode] = fs.readFileSync(forward, 'utf8').trim().split('\\n');
    forwarded = mode === '--https=9444' ?
      { Foreground: { fixture: { Web: { [host + ':9444']: { Handlers: { '/': { Proxy: 'http://' + address } } } } } } } :
      { Foreground: { fixture: { TCP: { 9444: { TCPForward: address } } } } };
  }
  console.log(JSON.stringify({ ...serve, ...forwarded }));
} else if (openRoute && argv[0] === 'serve' && (argv[1] === '--tcp=9444' || argv[1] === '--https=9444')) {
  fs.writeFileSync(forward, argv[2].replace(/^(tcp|http):\\/\\//, '') + '\\n' + argv[1]);
  setInterval(() => {}, 1000);
}
`, { mode: 0o700 });
  const env = { ...process.env };
  delete env.WILLOW_MOBILE_ACCESS;
  delete env.WILLOW_MOBILE_PORT;
  // The fake CLI cannot terminate HTTPS, so skip certificate warming on the Serve HTTPS path.
  Object.assign(env, {
    WILLOW_MOBILE_DATA: data,
    ...(openRoute && certificate ? { WILLOW_MOBILE_SKIP_CERT_WARM: '1' } : {}),
  }, overrides);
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
  return { updates, calls: (await readFile(calls, 'utf8')).trim().split('\n'), dataDirectory: data };
}

test('explicit QR pairing connects a stopped Tailscale client before opening a private route', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, { state: 'Stopped', connect: true, serve: { TCP: { 9444: {} } } });
  assert.deepEqual(calls, ['status --json', 'up', 'status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Tailscale port 9444 is already in use/);
});

test('background QR setup leaves a stopped Tailscale client alone', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, { state: 'Stopped' });
  assert.deepEqual(calls, ['status --json']);
  assert.match(updates.at(-1).message, /Connect Tailscale on this PC/);
});

test('an already connected Tailscale client does not reconnect', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, { serve: { TCP: { 9444: {} } } });
  assert.deepEqual(calls, ['status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Tailscale port 9444 is already in use/);
});

test('an HTTPS Serve port already in use blocks pairing', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, {
    certificate: true,
    serve: { Web: { [`${host}:9444`]: { Handlers: { '/': { Proxy: 'http://127.0.0.1:1' } } } } },
  });
  assert.deepEqual(calls, ['status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Tailscale port 9444 is already in use/);
});

test('the QR code appears after the private Tailscale forward is active', { ...fixtureOptions, timeout: 8000 }, async t => {
  const { updates, calls } = await runLauncher(t, { state: 'Stopped', connect: true, openRoute: true });
  assert.deepEqual(calls.slice(0, 4), ['status --json', 'up', 'status --json', 'serve status --json']);
  assert.ok(calls.some(call => /^serve --tcp=9444 tcp:\/\/127\.0\.0\.1:\d+$/.test(call)));
  assert.ok(!calls.some(call => call.includes('funnel') || call.includes('--https=')));
  const ready = updates.at(-1);
  assert.equal(ready.access, 'http');
  assert.equal(ready.origin, 'http://100.64.0.1:9444');
  assertTailnetOnly(ready);
  assert.deepEqual(Buffer.from(ready.qr, 'base64').subarray(0, 8), Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]));
});

test('the QR code uses private Tailscale Serve HTTPS when certificates are available', { ...fixtureOptions, timeout: 8000 }, async t => {
  const { updates, calls } = await runLauncher(t, { openRoute: true, certificate: true });
  assert.ok(calls.some(call => /^serve --https=9444 http:\/\/127\.0\.0\.1:\d+$/.test(call)));
  assert.ok(!calls.some(call => call.includes('funnel') || call.includes('--tcp=')));
  const ready = updates.at(-1);
  assert.equal(ready.access, 'tailnet');
  assert.equal(ready.origin, `https://${host}:9444`);
  assertTailnetOnly(ready);
  assert.deepEqual(Buffer.from(ready.qr, 'base64').subarray(0, 8), Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]));
});

test('Funnel is refused and no public route is opened', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, {
    certificate: true, env: { WILLOW_MOBILE_ACCESS: 'funnel' },
  });
  assert.deepEqual(calls, ['status --json']);
  assert.match(updates.at(-1).message, /limited to your Tailscale tailnet/);
});

test('a port that Funnel has made public blocks pairing instead of being reused', fixtureOptions, async t => {
  const { updates, calls } = await runLauncher(t, {
    certificate: true, serve: { AllowFunnel: { [`${host}:9444`]: true } },
  });
  assert.deepEqual(calls, ['status --json', 'serve status --json']);
  assert.match(updates.at(-1).message, /Funnel is public on port 9444/);
});

test('the pairing link is permanent until pairing.json is deleted', { ...fixtureOptions, timeout: 30000 }, async t => {
  const dataDirectory = await mkdtemp(path.join(os.tmpdir(), 'willow-mobile-state-'));
  t.after(() => rm(dataDirectory, { recursive: true, force: true }));
  const first = await runLauncher(t, { openRoute: true, dataDirectory });
  const second = await runLauncher(t, { openRoute: true, dataDirectory });
  const link = first.updates.at(-1).link;
  assert.equal(second.updates.at(-1).link, link, 'a restarted PC keeps the same pairing');
  assertTailnetOnly(first.updates.at(-1));
  const file = path.join(dataDirectory, 'pairing.json');
  const { token } = JSON.parse(await readFile(file, 'utf8'));
  assert.equal(link, `http://100.64.0.1:9444/#pair=${token}`);
  if (process.platform !== 'win32') assert.equal((await stat(file)).mode & 0o777, 0o600);

  await rm(file);
  const third = await runLauncher(t, { openRoute: true, dataDirectory });
  assert.notEqual(third.updates.at(-1).link, link, 'deleting pairing.json revokes the old phone pairing');
});
