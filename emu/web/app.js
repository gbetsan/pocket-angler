/**
 * emu/web/app.js — browser front-end for the Pocket Angler host simulator.
 *
 * The page is a stateless renderer: the C simulator runs on the host, streams
 * raw 1024-byte 1-bit frames over SSE (GET /events), and this script paints
 * them onto a 128x64 canvas (CSS-scaled 6x with nearest-neighbour sampling).
 * Keyboard presses (and the on-screen pad) are POSTed back to /key.
 *
 * Frame layout (same as the device / u8g2 ST756x buffer):
 *   fb[(y >> 3) * 128 + x], bit (y & 7); 1 = ink.
 */
(() => {
  'use strict';

  const W = 128;
  const H = 64;
  const FRAME_BYTES = (W * H) / 8; // 1024
  const FRAME_B64_LEN = Math.ceil(FRAME_BYTES / 3) * 4; // 1368
  const INK = 16; // near-black pixels on the simulated LCD
  const PAPER = 232; // light LCD background

  const canvas = document.getElementById('lcd');
  const ctx = canvas.getContext('2d', { alpha: false });
  const statusEl = document.getElementById('status');
  const connDot = document.getElementById('conn-dot');
  const overlay = document.getElementById('overlay');
  const overlayText = document.getElementById('overlay-text');
  const logEl = document.getElementById('log');
  const btnReset = document.getElementById('btn-reset');
  const btnQuit = document.getElementById('btn-quit');
  const btnLaunch = document.getElementById('btn-launch');

  /* --------------------------------------------------------------------- */
  /* Frame painting                                                        */

  const image = ctx.createImageData(W, H);
  for (let i = 3; i < image.data.length; i += 4) image.data[i] = 255; // alpha

  function paint(frame) {
    const d = image.data;
    let i = 0;
    for (let y = 0; y < H; y++) {
      const page = (y >> 3) * W;
      const bit = 1 << (y & 7);
      for (let x = 0; x < W; x++, i += 4) {
        const v = (frame[page + x] & bit) !== 0 ? INK : PAPER;
        d[i] = v;
        d[i + 1] = v;
        d[i + 2] = v;
      }
    }
    ctx.putImageData(image, 0, 0);
  }

  function decodeFrame(b64) {
    if (typeof b64 !== 'string' || b64.length !== FRAME_B64_LEN) return null;
    let bin;
    try {
      bin = atob(b64);
    } catch {
      return null;
    }
    if (bin.length !== FRAME_BYTES) return null;
    const out = new Uint8Array(FRAME_BYTES);
    for (let i = 0; i < FRAME_BYTES; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  /* --------------------------------------------------------------------- */
  /* Connection state + status line                                        */

  const app = {
    connected: false,
    status: {
      sim: false,
      paused: false,
      buildOk: false,
      building: false,
      lastBuildMs: 0,
      game: 'game.c',
    },
    fps: 0,
  };
  let framesInWindow = 0;

  function updateStatus() {
    const s = app.status;
    connDot.classList.toggle('on', app.connected && s.sim && s.buildOk);
    connDot.classList.toggle('err', app.connected && !s.buildOk);

    if (!app.connected) {
      statusEl.textContent = 'disconnected · retrying…';
      return;
    }
    if (!s.buildOk) {
      statusEl.textContent = s.building ? 'building…' : `build failed · ${s.game}`;
      return;
    }
    const parts = [s.sim ? 'live' : 'sim stopped'];
    if (s.sim) parts.push(`${app.fps} fps`);
    if (s.lastBuildMs) parts.push(`build ${s.lastBuildMs} ms`);
    statusEl.textContent = parts.join(' · ');
  }

  setInterval(() => {
    app.fps = framesInWindow;
    framesInWindow = 0;
    updateStatus();
  }, 1000);

  /* --------------------------------------------------------------------- */
  /* Overlay + log                                                         */

  function showOverlay(message) {
    overlayText.textContent = message || 'build failed';
    overlay.hidden = false;
  }

  function hideOverlay() {
    overlay.hidden = true;
  }

  function appendLog(text) {
    if (!text) return;
    logEl.hidden = false;
    logEl.textContent += text;
    logEl.scrollTop = logEl.scrollHeight;
  }

  /* --------------------------------------------------------------------- */
  /* HTTP helpers                                                          */

  async function post(path, body) {
    try {
      const res = await fetch(path, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body || {}),
      });
      let data = null;
      try {
        data = await res.json();
      } catch {
        /* empty body */
      }
      return { ok: res.ok, status: res.status, data };
    } catch (err) {
      return { ok: false, status: 0, data: { error: String(err) } };
    }
  }

  /* --------------------------------------------------------------------- */
  /* SSE stream (EventSource reconnects automatically)                     */

  let es = null;

  function connect() {
    if (es) {
      try {
        es.close();
      } catch {
        /* ignore */
      }
    }
    es = new EventSource('/events');
    es.onopen = () => {
      app.connected = true;
      updateStatus();
    };
    es.onerror = () => {
      // EventSource keeps retrying on its own; just reflect the state.
      app.connected = false;
      updateStatus();
    };

    es.addEventListener('frame', (ev) => {
      const frame = decodeFrame(ev.data);
      if (!frame) return;
      paint(frame);
      framesInWindow += 1;
    });

    es.addEventListener('status', (ev) => {
      try {
        Object.assign(app.status, JSON.parse(ev.data));
      } catch {
        return;
      }
      updateStatus();
    });

    es.addEventListener('build-ok', (ev) => {
      try {
        const d = JSON.parse(ev.data);
        app.status.buildOk = true;
        app.status.lastBuildMs = Number(d.ms) || 0;
      } catch {
        /* ignore */
      }
      hideOverlay();
      updateStatus();
    });

    es.addEventListener('build-error', (ev) => {
      let message = 'build failed';
      try {
        message = JSON.parse(ev.data).message || message;
      } catch {
        /* ignore */
      }
      app.status.buildOk = false;
      showOverlay(message);
      updateStatus();
    });

    es.addEventListener('reload', () => {
      // Web assets changed on disk: pick them up.
      location.reload();
    });

    es.addEventListener('launch-output', (ev) => {
      try {
        appendLog(JSON.parse(ev.data).text || '');
      } catch {
        /* ignore */
      }
    });

    es.addEventListener('launch-done', () => {
      btnLaunch.disabled = false;
      btnLaunch.textContent = 'Run on Flipper';
    });
  }

  /* --------------------------------------------------------------------- */
  /* Keyboard mapping                                                      */

  // KeyboardEvent.code -> Flipper key (layout-independent on purpose).
  const KEYMAP = {
    ArrowUp: 'up',
    KeyW: 'up',
    ArrowDown: 'down',
    KeyS: 'down',
    ArrowLeft: 'left',
    KeyA: 'left',
    ArrowRight: 'right',
    KeyD: 'right',
    Enter: 'ok',
    NumpadEnter: 'ok',
    Space: 'ok',
    KeyZ: 'ok',
    Escape: 'back',
    Backspace: 'back',
    KeyX: 'back',
  };

  const heldByCode = new Map(); // code -> key name

  function sendKey(name, action) {
    // fire-and-forget; post() never rejects
    post('/key', { name, action });
  }

  function sendReleaseIfUnused(name) {
    for (const held of heldByCode.values()) {
      if (held === name) return;
    }
    sendKey(name, 'up');
  }

  function onKeyDown(e) {
    if (e.metaKey || e.ctrlKey || e.altKey) return;
    const name = KEYMAP[e.code];
    if (!name) return;
    e.preventDefault();
    if (e.repeat) return;
    if (heldByCode.has(e.code)) return;
    heldByCode.set(e.code, name);
    sendKey(name, 'down');
  }

  function onKeyUp(e) {
    const name = KEYMAP[e.code];
    if (!name) return;
    e.preventDefault();
    if (!heldByCode.has(e.code)) return;
    heldByCode.delete(e.code);
    sendReleaseIfUnused(name);
  }

  function releaseAll() {
    const names = new Set(heldByCode.values());
    heldByCode.clear();
    for (const name of names) sendKey(name, 'up');
  }

  window.addEventListener('keydown', onKeyDown);
  window.addEventListener('keyup', onKeyUp);
  window.addEventListener('blur', releaseAll);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) releaseAll();
  });

  /* --------------------------------------------------------------------- */
  /* On-screen pad (mouse / touch)                                         */

  document.querySelectorAll('[data-key]').forEach((btn) => {
    const name = btn.dataset.key;
    let activePointer = null;

    const press = (e) => {
      if (activePointer !== null) return;
      e.preventDefault();
      activePointer = e.pointerId;
      btn.classList.add('pressed');
      try {
        btn.setPointerCapture(e.pointerId);
      } catch {
        /* not fatal */
      }
      sendKey(name, 'down');
    };

    const release = (e) => {
      if (activePointer === null) return;
      if (e && e.pointerId !== undefined && e.pointerId !== activePointer) return;
      activePointer = null;
      btn.classList.remove('pressed');
      sendKey(name, 'up');
    };

    btn.addEventListener('pointerdown', press);
    btn.addEventListener('pointerup', release);
    btn.addEventListener('pointercancel', release);
    btn.addEventListener('lostpointercapture', release);
    btn.addEventListener('contextmenu', (e) => e.preventDefault());
    // Global key handler owns Space/Enter; stop the button from also "clicking".
    btn.addEventListener('keydown', (e) => {
      if (e.code === 'Space' || e.code === 'Enter' || e.code === 'NumpadEnter') e.preventDefault();
    });
  });

  /* --------------------------------------------------------------------- */
  /* Action buttons                                                        */

  btnReset.addEventListener('click', async () => {
    const r = await post('/reset', {});
    if (!r.ok) appendLog(`\n[reset failed] ${r.data && r.data.error ? r.data.error : 'unknown error'}\n`);
    hideOverlay();
  });

  btnQuit.addEventListener('click', async () => {
    await post('/quit', {});
  });

  btnLaunch.addEventListener('click', async () => {
    logEl.hidden = false;
    logEl.textContent = '';
    btnLaunch.disabled = true;
    btnLaunch.textContent = 'Launching…';
    const r = await post('/launch', {});
    if (!r.ok) {
      appendLog(`\n[error] ${r.data && r.data.error ? r.data.error : 'launch failed'}\n`);
      btnLaunch.disabled = false;
      btnLaunch.textContent = 'Run on Flipper';
    }
    // On success, 'launch-done' re-enables the button.
  });

  /* --------------------------------------------------------------------- */
  /* Go                                                                    */

  updateStatus();
  connect();
})();