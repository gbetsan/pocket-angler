#!/usr/bin/env node
/**
 * emu/dev.mjs — zero-dependency dev server for the Pocket Angler host simulator.
 *
 *   node dev.mjs [env: PORT, GAME_DIR, GAME_SRC, GAME_INC]
 *
 * Does three things:
 *   1. Watches the game sources (GAME_INC and its subfolders), the shim and the web page;
 *      on change it rebuilds `build/sim` with the system clang via `make -s sim`
 *      (never ufbt), then respawns the simulator (~30 ms).
 *   2. Serves `web/` on http://127.0.0.1:5173 (falls back to the next free port)
 *      and streams the simulator's raw 1024-byte frames to the page over SSE
 *      (GET /events; base64 payload).
 *   3. Accepts input from the page: POST /key {name, action}, POST /reset,
 *      POST /quit, and the optional POST /launch (runs `ufbt launch`).
 *
 * The simulator is paused while no browser is connected. On a compile error a
 * `build-error` SSE event carries clang's output and the last good sim keeps
 * running.
 *
 * Only Node built-ins are used (http, fs, path, child_process).
 */

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawn } from 'node:child_process';

const EMU_DIR = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(EMU_DIR, '..');
const WEB_DIR = path.join(EMU_DIR, 'web');
const SIM_BIN = path.join(EMU_DIR, 'build', 'sim');

const GAME_DIR = process.env.GAME_DIR
  ? path.resolve(EMU_DIR, process.env.GAME_DIR)
  : path.join(ROOT, 'src');
const GAME_SRC = process.env.GAME_SRC ? path.resolve(EMU_DIR, process.env.GAME_SRC) : null;
const GAME_INC = process.env.GAME_INC ? path.resolve(EMU_DIR, process.env.GAME_INC) : GAME_DIR;
const BASE_PORT = Number(process.env.PORT) || 5173;

const FRAME_BYTES = (128 * 64) / 8;
const DEBOUNCE_MS = 150;
const MAX_BODY = 16 * 1024;
const KEY_NAMES = new Set(['up', 'down', 'left', 'right', 'ok', 'back']);
const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

const state = {
  port: BASE_PORT,
  server: null,
  clients: new Set(),
  latestFrame: null,
  sim: null,
  simAlive: false,
  simPaused: true,
  frameAcc: Buffer.alloc(0),
  buildOk: false,
  building: false,
  buildQueued: false,
  lastBuildError: '',
  lastBuildMs: 0,
  launching: false,
  stopping: false,
};

const log = (...args) => console.log('[dev]', ...args);

/* ------------------------------------------------------------------------- */
/* SSE helpers                                                               */

function sseSend(res, event, data) {
  if (!res || res.writableEnded || res.destroyed) return false;
  try {
    res.write(`event: ${event}\ndata: ${data}\n\n`);
    return true;
  } catch {
    return false;
  }
}

function sseJson(res, event, obj) {
  return sseSend(res, event, JSON.stringify(obj));
}

function broadcast(event, data) {
  for (const res of state.clients) sseSend(res, event, data);
}

function statusPayload() {
  return {
    sim: state.simAlive,
    paused: state.simPaused,
    clients: state.clients.size,
    buildOk: state.buildOk,
    building: state.building,
    lastBuildMs: state.lastBuildMs,
    game: path.relative(ROOT, GAME_INC) || GAME_INC,
  };
}

function broadcastStatus() {
  broadcast('status', JSON.stringify(statusPayload()));
}

/* ------------------------------------------------------------------------- */
/* Simulator process                                                         */

let childCounter = 0;

function sendSim(line) {
  const child = state.sim;
  if (!child || !state.simAlive || !child.stdin.writable) return false;
  try {
    child.stdin.write(line + '\n');
    return true;
  } catch {
    return false;
  }
}

function pauseSim() {
  if (state.simAlive && !state.simPaused) {
    sendSim('pause');
    state.simPaused = true;
  }
}

function resumeSim() {
  if (state.simAlive && state.simPaused) {
    sendSim('resume');
    state.simPaused = false;
  }
}

function killSim() {
  const child = state.sim;
  if (!child) return;
  state.sim = null;
  state.simAlive = false;
  state.simPaused = true;
  try {
    child.stdin.write('quit\n');
  } catch {}
  try {
    child.kill('SIGTERM');
  } catch {}
  setTimeout(() => {
    try {
      if (child.exitCode === null && child.signalCode === null) child.kill('SIGKILL');
    } catch {}
  }, 500).unref();
}

function onSimFrame(frame) {
  const copy = Buffer.from(frame); // detach from the stream chunk
  state.latestFrame = copy;
  const b64 = copy.toString('base64');
  for (const res of state.clients) {
    // Drop frames for slow clients instead of buffering without bound.
    if (res.writableLength > 128 * 1024) continue;
    sseSend(res, 'frame', b64);
  }
}

function startSim() {
  if (!state.buildOk) return false;
  killSim();
  childCounter += 1;

  const seed =
    process.env.SIM_SEED ?? String((Date.now() ^ Math.floor(Math.random() * 0xffffffff)) >>> 0);
  const child = spawn(SIM_BIN, ['--seed', seed], {
    cwd: ROOT,
    stdio: ['pipe', 'pipe', 'pipe'],
  });
  const id = childCounter;
  state.sim = child;
  state.simAlive = true;
  state.simPaused = false;
  state.frameAcc = Buffer.alloc(0);
  state.latestFrame = null;

  child.stdout.on('data', (chunk) => {
    if (state.sim !== child) return; // frames of a replaced process
    state.frameAcc = state.frameAcc.length ? Buffer.concat([state.frameAcc, chunk]) : chunk;
    while (state.frameAcc.length >= FRAME_BYTES) {
      const frame = state.frameAcc.subarray(0, FRAME_BYTES);
      state.frameAcc = state.frameAcc.subarray(FRAME_BYTES);
      onSimFrame(frame);
    }
  });

  let errTail = '';
  child.stderr.setEncoding('utf8');
  child.stderr.on('data', (text) => {
    errTail = (errTail + text).slice(-4000);
    for (const line of text.split('\n')) {
      if (line.trim()) log(`[sim] ${line}`);
    }
  });

  child.stdin.on('error', () => {}); // EPIPE if the sim dies mid-write

  child.on('error', (err) => {
    if (state.sim === child) {
      state.simAlive = false;
      log(`sim spawn error: ${err.message}`);
      broadcastStatus();
    }
  });

  child.on('close', (code, signal) => {
    if (state.sim !== child) return; // replaced by a newer build
    state.simAlive = false;
    state.sim = null;
    state.simPaused = true;
    if (!state.stopping) {
      log(`sim #${id} exited (code ${code}, signal ${signal})`);
      if (code && errTail.trim()) log(errTail.trim());
      broadcastStatus();
    }
  });

  log(`sim #${id} started (pid ${child.pid}, seed ${seed})`);
  if (state.clients.size === 0) pauseSim(); // run only while a browser is watching
  broadcastStatus();
  return true;
}

function ensureSim() {
  if (state.simAlive) return true;
  return startSim();
}

/* ------------------------------------------------------------------------- */
/* Build                                                                     */

function finishBuild(ok, output, ms) {
  state.building = false;
  if (ok) {
    state.buildOk = true;
    state.lastBuildError = '';
    state.lastBuildMs = ms;
    log(`build ok in ${ms} ms`);
    broadcast('build-ok', JSON.stringify({ ms }));
    // Fresh process for every successful build; it starts paused if nobody is watching.
    startSim();
    broadcastStatus();
  } else {
    state.buildOk = false;
    state.lastBuildError = output || 'build failed (no compiler output)';
    log('BUILD FAILED:\n' + state.lastBuildError);
    sseJsonAll('build-error', { message: state.lastBuildError });
    broadcastStatus();
  }
  if (state.buildQueued) {
    state.buildQueued = false;
    runBuild();
  }
}

function sseJsonAll(event, obj) {
  broadcast(event, JSON.stringify(obj));
}

function runBuild() {
  if (state.building) {
    state.buildQueued = true;
    return;
  }
  state.building = true;
  const t0 = Date.now();
  const env = { ...process.env, GAME_INC };
  if (GAME_SRC) env.GAME_SRC = GAME_SRC;
  else delete env.GAME_SRC;
  let output = '';
  let done = false;

  const child = spawn('make', ['-s', 'sim'], { cwd: EMU_DIR, env });
  child.stdout.setEncoding('utf8');
  child.stderr.setEncoding('utf8');
  child.stdout.on('data', (d) => (output += d));
  child.stderr.on('data', (d) => (output += d));
  child.on('error', (err) => {
    if (done) return;
    done = true;
    finishBuild(false, `make failed to start: ${err.message}`, Date.now() - t0);
  });
  child.on('close', (code) => {
    if (done) return;
    done = true;
    finishBuild(code === 0, output.trim(), Date.now() - t0);
  });
}

/* ------------------------------------------------------------------------- */
/* Watching                                                                  */

let buildTimer = null;
let reloadTimer = null;

function scheduleBuild(reason) {
  if (state.stopping) return;
  if (buildTimer) clearTimeout(buildTimer);
  buildTimer = setTimeout(() => {
    buildTimer = null;
    log(`change detected (${reason}) — rebuilding`);
    runBuild();
  }, DEBOUNCE_MS);
}

function scheduleReload(reason) {
  if (state.stopping) return;
  if (reloadTimer) clearTimeout(reloadTimer);
  reloadTimer = setTimeout(() => {
    reloadTimer = null;
    log(`web change (${reason}) — reloading page`);
    broadcast('reload', '{}');
  }, 120);
}

function isSourceName(name) {
  return typeof name === 'string' && /\.(c|h)$/i.test(name) && !name.startsWith('.');
}

function isWebName(name) {
  return typeof name === 'string' && /\.(html|js|css|svg|png)$/i.test(name) && !name.startsWith('.');
}

function watchDir(dir, { recursive = false, filter, onEvent, label }) {
  if (!fs.existsSync(dir)) {
    log(`watch: ${label} (${dir}) does not exist yet — skipping`);
    return;
  }
  try {
    const watcher = fs.watch(dir, { recursive }, (eventType, filename) => {
      if (filename == null) {
        // Some platforms omit the name; be conservative.
        onEvent(eventType, 'unknown');
        return;
      }
      const name = filename.toString();
      if (filter(name)) onEvent(eventType, name);
    });
    watcher.on('error', (err) => log(`watch error on ${dir}: ${err.message}`));
    log(`watching ${label}: ${path.relative(ROOT, dir) || '.'}`);
  } catch (err) {
    log(`watch failed for ${dir}: ${err.message}`);
  }
}

function startWatching() {
  // Game sources + headers live in GAME_INC (repo src/, or a mock directory).
  watchDir(GAME_INC, {
    recursive: true,
    filter: isSourceName,
    onEvent: (_ev, name) => scheduleBuild(name),
    label: 'game sources',
  });
  if (path.resolve(GAME_INC) !== path.resolve(GAME_DIR)) {
    // The real game may also be edited in the repo while testing a mock.
    watchDir(GAME_DIR, {
      recursive: true,
      filter: isSourceName,
      onEvent: (_ev, name) => scheduleBuild(name),
      label: 'game sources (repo)',
    });
  }
  watchDir(path.join(EMU_DIR, 'shim'), {
    recursive: true,
    filter: isSourceName,
    onEvent: (_ev, name) => scheduleBuild(`shim/${name}`),
    label: 'shim',
  });
  watchDir(path.join(EMU_DIR, 'include'), {
    recursive: true,
    filter: isSourceName,
    onEvent: (_ev, name) => scheduleBuild(`include/${name}`),
    label: 'shim headers',
  });
  watchDir(WEB_DIR, {
    recursive: true,
    filter: isWebName,
    onEvent: (_ev, name) => scheduleReload(name),
    label: 'web page',
  });
}

// sim_main.c lives in emu/, not in a watched directory; watch it explicitly by
// watching emu/ non-recursively for sim_main.c only.
function watchSimMain() {
  try {
    const watcher = fs.watch(EMU_DIR, (eventType, filename) => {
      if (filename && filename.toString() === 'sim_main.c') {
        scheduleBuild('sim_main.c');
      }
    });
    watcher.on('error', () => {});
  } catch {}
}

/* ------------------------------------------------------------------------- */
/* HTTP                                                                      */

function isLocalHost(req) {
  const host = (req.headers.host || '').toLowerCase();
  return /^(127\.0\.0\.1|localhost|\[::1\])(:\d+)?$/.test(host);
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (c) => {
      size += c.length;
      if (size > MAX_BODY) {
        reject(new Error('request body too large'));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

function sendJson(res, code, obj) {
  const body = JSON.stringify(obj);
  res.writeHead(code, {
    'Content-Type': 'application/json; charset=utf-8',
    'Cache-Control': 'no-store',
    'Content-Length': Buffer.byteLength(body),
  });
  res.end(body);
}

function serveStatic(req, res, pathname) {
  let rel = pathname === '/' ? 'index.html' : pathname.replace(/^\/+/, '');
  if (rel === 'favicon.ico') {
    res.writeHead(204);
    res.end();
    return;
  }
  let filePath;
  try {
    filePath = path.normalize(path.join(WEB_DIR, rel));
  } catch {
    res.writeHead(400);
    res.end('bad request');
    return;
  }
  if (filePath !== WEB_DIR && !filePath.startsWith(WEB_DIR + path.sep)) {
    res.writeHead(403);
    res.end('forbidden');
    return;
  }
  fs.readFile(filePath, (err, data) => {
    if (err) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('not found');
      return;
    }
    const type = MIME[path.extname(filePath).toLowerCase()] || 'application/octet-stream';
    res.writeHead(200, {
      'Content-Type': type,
      'Cache-Control': 'no-store',
      // Never cache the page during development.
      Pragma: 'no-cache',
    });
    res.end(data);
  });
}

function handleEvents(req, res) {
  req.socket.setNoDelay(true);
  res.writeHead(200, {
    'Content-Type': 'text/event-stream; charset=utf-8',
    'Cache-Control': 'no-cache, no-transform',
    Connection: 'keep-alive',
    'X-Accel-Buffering': 'no',
  });
  res.write('retry: 500\n\n');
  state.clients.add(res);

  // A browser is now watching: (re)start the sim if needed and resume it.
  if (!state.simAlive && state.buildOk) ensureSim();
  resumeSim();

  // Catch the new client up immediately.
  sseJson(res, 'status', statusPayload());
  if (state.lastBuildError) sseJson(res, 'build-error', { message: state.lastBuildError });
  if (state.latestFrame) sseSend(res, 'frame', state.latestFrame.toString('base64'));

  const heartbeat = setInterval(() => {
    if (res.writableLength < 4096) {
      try {
        res.write(': ping\n\n');
      } catch {}
    }
  }, 15000);

  req.on('close', () => {
    clearInterval(heartbeat);
    state.clients.delete(res);
    if (state.clients.size === 0) pauseSim();
  });
}

async function handlePost(req, res, pathname) {
  if (!isLocalHost(req)) {
    sendJson(res, 403, { ok: false, error: 'forbidden host' });
    return;
  }
  let body = {};
  try {
    const raw = await readBody(req);
    body = raw.trim() ? JSON.parse(raw) : {};
  } catch (err) {
    sendJson(res, 400, { ok: false, error: err.message });
    return;
  }

  if (pathname === '/key') {
    const name = typeof body.name === 'string' ? body.name.toLowerCase() : '';
    let action = typeof body.action === 'string' ? body.action.toLowerCase() : '';
    if (!action && typeof body.down === 'boolean') action = body.down ? 'down' : 'up';
    if (!KEY_NAMES.has(name) || (action !== 'down' && action !== 'up')) {
      sendJson(res, 400, { ok: false, error: 'expected {name: up|down|left|right|ok|back, action: down|up}' });
      return;
    }
    if (!ensureSim()) {
      sendJson(res, 503, { ok: false, error: 'simulator is not built yet (see build error)' });
      return;
    }
    resumeSim();
    sendSim(`key ${name} ${action}`);
    sendJson(res, 200, { ok: true });
    return;
  }

  if (pathname === '/reset') {
    if (!ensureSim()) {
      sendJson(res, 503, { ok: false, error: 'simulator is not built yet (see build error)' });
      return;
    }
    resumeSim();
    sendSim('reset');
    sendJson(res, 200, { ok: true });
    return;
  }

  if (pathname === '/quit') {
    if (state.simAlive) sendSim('quit');
    sendJson(res, 200, { ok: true });
    return;
  }

  if (pathname === '/launch') {
    if (state.launching) {
      sendJson(res, 409, { ok: false, error: 'ufbt launch already running' });
      return;
    }
    const venvUfbt = path.join(ROOT, '.venv', 'bin', 'ufbt');
    const cmd = fs.existsSync(venvUfbt) ? venvUfbt : 'ufbt';
    state.launching = true;
    log(`launching on Flipper: ${cmd} launch (cwd ${ROOT})`);
    broadcast('launch-output', JSON.stringify({ text: `$ ${cmd} launch\n` }));
    let child;
    try {
      child = spawn(cmd, ['launch'], { cwd: ROOT, env: process.env });
    } catch (err) {
      state.launching = false;
      sendJson(res, 500, { ok: false, error: err.message });
      return;
    }
    const forward = (chunk) => broadcast('launch-output', JSON.stringify({ text: chunk.toString() }));
    child.stdout.on('data', forward);
    child.stderr.on('data', forward);
    child.on('error', (err) => {
      state.launching = false;
      broadcast('launch-output', JSON.stringify({ text: `\n[error] ${err.message}\n` }));
      broadcast('launch-done', JSON.stringify({ code: -1 }));
    });
    child.on('close', (code) => {
      state.launching = false;
      broadcast('launch-output', JSON.stringify({ text: `\n[ufbt launch exited with code ${code}]\n` }));
      broadcast('launch-done', JSON.stringify({ code }));
      log(`ufbt launch exited with code ${code}`);
    });
    sendJson(res, 202, { ok: true, started: true });
    return;
  }

  sendJson(res, 404, { ok: false, error: 'not found' });
}

function handleRequest(req, res) {
  let url;
  let pathname;
  try {
    url = new URL(req.url, `http://127.0.0.1:${state.port}`);
    pathname = decodeURIComponent(url.pathname);
  } catch {
    res.writeHead(400);
    res.end('bad request');
    return;
  }

  if (req.method === 'GET' && pathname === '/events') {
    handleEvents(req, res);
    return;
  }
  if (req.method === 'POST') {
    handlePost(req, res, pathname).catch((err) => {
      if (!res.headersSent) sendJson(res, 500, { ok: false, error: String(err && err.message) });
      else res.end();
    });
    return;
  }
  if (req.method === 'GET' || req.method === 'HEAD') {
    serveStatic(req, res, pathname);
    return;
  }
  res.writeHead(405, { Allow: 'GET, POST' });
  res.end('method not allowed');
}

/* ------------------------------------------------------------------------- */
/* Startup / shutdown                                                        */

function startServer(port, attempt = 0) {
  const server = http.createServer(handleRequest);
  state.server = server;

  server.on('error', (err) => {
    if (err.code === 'EADDRINUSE' && attempt < 25) {
      log(`port ${port} is busy, trying ${port + 1}`);
      startServer(port + 1, attempt + 1);
      return;
    }
    console.error(`[dev] server error: ${err.message}`);
    process.exit(1);
  });

  server.listen(port, '127.0.0.1', () => {
    state.port = port;
    const relGame = path.relative(ROOT, GAME_INC) || GAME_INC;
    console.log('');
    console.log(`  Pocket Angler simulator → http://127.0.0.1:${port}/`);
    console.log(`  watching game: ${relGame}  (GAME_INC=${path.relative(ROOT, GAME_INC) || '.'})`);
    console.log('  Ctrl+C to stop');
    console.log('');
    const entrySource = GAME_SRC || path.join(GAME_INC, 'game', 'game.c');
    if (!fs.existsSync(entrySource)) {
      log(`note: ${entrySource} does not exist yet — waiting for it to appear (build-error is shown in the page)`);
    }
  });
}

function shutdown(code = 0) {
  if (state.stopping) return;
  state.stopping = true;
  if (buildTimer) clearTimeout(buildTimer);
  if (reloadTimer) clearTimeout(reloadTimer);
  for (const res of state.clients) {
    try {
      res.end();
    } catch {}
  }
  state.clients.clear();
  killSim();
  try {
    state.server?.close();
  } catch {}
  setTimeout(() => process.exit(code), 250).unref();
}

process.on('SIGINT', () => shutdown(0));
process.on('SIGTERM', () => shutdown(0));
process.on('uncaughtException', (err) => {
  console.error('[dev] uncaught exception:', err);
  shutdown(1);
});

startServer(BASE_PORT);
startWatching();
watchSimMain();
runBuild();