// Test of the stream page in headless Chromium, over the DevTools protocol. No packages.
//   node shell/web/stream/smoke.mjs <site dir> <screenshot dir>
// Phases: load and embed; real time (sound, views, a background tab); keys; fast forward (memory).

import { spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { networkInterfaces, tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

const [site, shots] = process.argv.slice(2).map((p) => resolve(p));
mkdirSync(shots, { recursive: true });

const REAL_MS = 5 * 60 * 1000;   // the run in real time
const ROTATION = 7 * 8;          // units: 7 profiles, 8 units each (stream.cpp)
const HEAP_SLACK = 2 * 1024 * 1024;

// Not 127.0.0.1, which is a "secure context": the page must also work over plain HTTP.
const ip = Object.values(networkInterfaces()).flat()
  .find((i) => i.family === 'IPv4' && !i.internal)?.address ?? '127.0.0.1';
const origin = `http://${ip}:8001/`;
const url = `${origin}stream/?seed=1`;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const children = [
  spawn('python3', ['-m', 'http.server', '8001', '--bind', ip, '--directory', site], { stdio: 'ignore' }),
  spawn(process.env.CHROMIUM_BIN || 'chromium', [
    '--headless=new', '--no-sandbox', '--remote-debugging-port=9223', '--window-size=900,760',
    '--no-first-run', `--user-data-dir=${mkdtempSync(join(tmpdir(), 'pt-stream-'))}`, 'about:blank',
  ], { stdio: 'inherit' }),
];

const errors = [], requests = [];
let ws, nextId = 1;
const pending = new Map();

function send(method, params = {}) {
  const id = nextId++;
  ws.send(JSON.stringify({ id, method, params }));
  return new Promise((res, rej) => {
    const timer = setTimeout(() => rej(new Error(`${method}: no answer in 120 s`)), 120000);
    pending.set(id, { res, rej, timer });
  });
}

async function evaluate(expression) {
  const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
  if (r.exceptionDetails) throw new Error(`evaluate ${expression}: ${r.exceptionDetails.text}`);
  return r.result.value;
}

async function until(what, expression, ms = 60000) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    if (errors.length) throw new Error(`page error while waiting for ${what}`);
    try {
      if (await evaluate(expression)) return;
    } catch { /* the page is between documents */ }
    await sleep(250);
  }
  throw new Error(`timed out: ${what}`);
}

function check(ok, what) {
  if (!ok) throw new Error(what);
  console.log(`ok: ${what}`);
}

const shoot = async (file) =>
  writeFileSync(join(shots, file), Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).data, 'base64'));

async function click(selector) {
  const at = await evaluate(`(() => { const r = document.querySelector('${selector}').getBoundingClientRect();
    return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
  for (const type of ['mousePressed', 'mouseReleased']) {
    await send('Input.dispatchMouseEvent', { type, ...at, button: 'left', clickCount: 1 });
  }
}

async function key(code, k, vk, down) {
  await send('Input.dispatchKeyEvent', { type: down ? 'rawKeyDown' : 'keyUp', code, key: k, windowsVirtualKeyCode: vk });
  await sleep(60);
}

const canvasHash = () => evaluate(`(() => {
  const d = new Uint32Array(document.getElementById('canvas').getContext('2d').getImageData(0, 0, 640, 480).data.buffer);
  let h = 0; const colours = new Set();
  for (const v of d) { h = (Math.imul(h, 31) + v) | 0; colours.add(v); }
  return { h, colours: colours.size }; })()`);
const state = () => evaluate(`JSON.parse(Module.UTF8ToString(Module._stream_state()))`);
const heap = () => evaluate(`({ used: Module._stream_heap_used(), total: Module.HEAPU8.length })`);
const READY = `!!document.getElementById('play') && !document.getElementById('play').disabled`;
const mb = (n) => (n / 1048576).toFixed(2);
const screenBox = () => evaluate(`(() => { const r = document.getElementById('canvas').getBoundingClientRect();
  return [r.x, r.y, r.width, r.height].join(); })()`);

async function run() {
  let target;
  for (let n = 0; n < 300 && !target; n++) {   // 60 s: a busy runner has taken over 20
    await sleep(200);
    try {
      target = (await (await fetch('http://127.0.0.1:9223/json/list')).json()).find((t) => t.type === 'page');
    } catch { /* not listening yet */ }
  }
  if (!target) throw new Error('Chromium did not start');
  ws = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  ws.onmessage = (m) => {
    const msg = JSON.parse(m.data);
    if (msg.id) {
      const p = pending.get(msg.id);
      if (!p) return;
      pending.delete(msg.id);
      clearTimeout(p.timer);
      if (msg.error) p.rej(new Error(msg.error.message));
      else p.res(msg.result);
    } else if (msg.method === 'Network.requestWillBeSent') {
      requests.push(msg.params.request.url);
    } else if (msg.method === 'Runtime.exceptionThrown') {
      const d = msg.params.exceptionDetails;
      errors.push(d.exception?.description ?? d.text);
    } else if (msg.method === 'Inspector.targetCrashed') {
      errors.push('the page crashed');
    } else if (msg.method === 'Runtime.consoleAPICalled') {
      console.log('page:', msg.params.args.map((a) => a.value ?? a.description).join(' '));
    }
  };
  await send('Runtime.enable');
  await send('Page.enable');
  await send('Network.enable');

  // ── In a frame of another page, at a small size ──
  const host = join(site, 'embed-test.html');
  writeFileSync(host, '<!doctype html><link rel="icon" href="data:,"><iframe src="stream/?seed=1" width="360" height="330" allow="autoplay"></iframe>');
  try {
    await send('Page.navigate', { url: `${origin}embed-test.html` });
    const inner = `document.querySelector('iframe').contentDocument`;
    await until('the page in a frame', `(() => { const p = ${inner}.getElementById('play'); return !!p && !p.disabled; })()`);
    check(await evaluate(`(() => { const d = ${inner}; const e = d.documentElement;
      return e.scrollWidth <= 360 && e.scrollHeight <= 330 && d.getElementById('canvas').getBoundingClientRect().height > 100; })()`),
      'the page fits a 360x330 frame');
    await shoot('stream-embedded.png');
  } finally {
    rmSync(host);
  }

  await send('Page.navigate', { url });
  await until('the page to load', READY);
  check(await evaluate('window.streamRenders') === 0, 'no audio before the click');
  check(await evaluate(`document.querySelectorAll('button, input, select, textarea').length`) === 3,
    'the only controls are play, mute and volume');
  await sleep(500);
  check((await canvasHash()).colours >= 4, 'the canvas is not blank');

  // The screen keeps its size when the Play button goes and the style's name changes.
  const box = await screenBox();

  // ── Real time ──
  await click('#play');
  await until('the audio context to run', `window.streamContext && streamContext.state === 'running'`, 10000);
  await until('sound', 'window.streamPeak > 0.01', 30000);
  check(true, 'the click starts sound');
  await click('#mute');
  check(await evaluate(`document.getElementById('mute').getAttribute('aria-pressed')`) === 'true', 'mute is set');
  await click('#mute');

  const views = new Set(), hashes = new Set(), bars = new Set(), styles = new Set();
  const start = Date.now();
  const shot = new Set();
  while (Date.now() - start < REAL_MS) {
    await sleep(3000);
    const view = await evaluate('Module._stream_view()');
    const s = await state();
    views.add(view); bars.add(s.bar); styles.add(s.profile);
    hashes.add((await canvasHash()).h);
    if (!shot.has(view)) {
      await shoot(`stream-view-${view}.png`);
      shot.add(view);
    }
  }
  await shoot('stream.png');
  check(views.size === 4, `the screen shows 4 views on its own (saw ${views.size})`);
  check(hashes.size > 20 && bars.size > 4, `the picture and the bar move (${hashes.size} pictures, ${bars.size} bars)`);
  check(styles.size >= 2, `the style rotates (${[...styles].join(', ')})`);
  check(await screenBox() === box, `the screen keeps its size (${await screenBox()}, first ${box})`);
  const renders = await evaluate('window.streamRenders');
  const expected = (Date.now() - start) / 1000 * 48000 / 2048;
  console.log(`measured: ${renders} buffers; real time needs about ${Math.round(expected)}`);
  check(renders > expected * 0.8, 'the audio keeps up with real time');

  // ── A background tab ──
  const other = await (await fetch('http://127.0.0.1:9223/json/new?about:blank', { method: 'PUT' })).json();
  await fetch(`http://127.0.0.1:9223/json/activate/${other.id}`);
  await sleep(2000);
  const hidden = await evaluate('document.visibilityState');
  const before = await evaluate('window.streamRenders');
  await sleep(20000);
  const gained = await evaluate('window.streamRenders') - before;
  console.log(`measured: behind another tab (visibilityState ${hidden}), ${gained} buffers in 20 s`);
  check(gained > 0, 'audio goes on behind another tab');
  await fetch(`http://127.0.0.1:9223/json/activate/${target.id}`);
  await fetch(`http://127.0.0.1:9223/json/close/${other.id}`);

  // ── Keys and clicks change nothing. The audio stops, so the generator does not write either. ──
  await evaluate('streamContext.suspend()');
  await sleep(1000);
  const hash = await evaluate('Module._stream_project_hash()');
  const view = await evaluate('Module._stream_view()');
  const keys = [['KeyW', 'w', 87], ['KeyA', 'a', 65], ['KeyS', 's', 83], ['KeyD', 'd', 68], ['KeyK', 'k', 75],
    ['KeyJ', 'j', 74], ['KeyU', 'u', 85], ['KeyI', 'i', 73], ['Space', ' ', 32], ['Enter', 'Enter', 13],
    ['Escape', 'Escape', 27], ['ShiftLeft', 'Shift', 16], ['ArrowUp', 'ArrowUp', 38], ['ArrowDown', 'ArrowDown', 40],
    ['ArrowLeft', 'ArrowLeft', 37], ['ArrowRight', 'ArrowRight', 39]];
  await click('#canvas');
  for (const k of keys) { await key(...k, true); await key(...k, false); }
  // Chords that edit (A + D-pad, A + B) and that leave the screen (R + D-pad).
  for (const [held, tapped] of [[keys[4], keys[12]], [keys[4], keys[5]], [keys[7], keys[3]]]) {
    await key(...held, true); await key(...tapped, true); await key(...tapped, false); await key(...held, false);
  }
  await sleep(500);
  check(await evaluate('Module._stream_project_hash()') === hash, 'keys and clicks do not change the project');
  check(await evaluate('Module._stream_view()') === view, 'keys and clicks do not change the screen');

  // ── Fast forward: the same render and draw calls without the sound card's pace. ──
  // The first rotation warms up; the second, at the same place in the rotation, must not have grown.
  const forward = async (units) => {
    let s = await state();
    while (s.units_started < units) {
      await evaluate(`(() => { for (let i = 0; i < 400; i++) {
        Module._stream_render(); if (i % 100 === 0) Module._stream_draw(performance.now()); } })()`);
      s = await state();
    }
    const h = await heap();
    console.log(`measured: unit ${s.units_started}, ${s.profile}, ${s.seconds} s of music: heap used ${mb(h.used)} MB, size ${mb(h.total)} MB`);
    return h;
  };
  const first = (await state()).units_started + ROTATION;
  const base = await forward(first);
  for (let u = first + 8; u < first + ROTATION; u += 8) await forward(u);
  const end = await forward(first + ROTATION);
  check(end.total === base.total, 'the memory size did not grow over a rotation of the styles');
  check(end.used - base.used < HEAP_SLACK, `the heap in use is flat (${mb(end.used - base.used)} MB change)`);

  check(await evaluate(`document.cookie === '' && localStorage.length === 0 && sessionStorage.length === 0`), 'no cookie, no storage');
  const external = requests.filter((u) => !u.startsWith(origin) && !u.startsWith('data:'));
  check(requests.length > 0 && external.length === 0, `no external request (${requests.length} requests) ${external.join(' ')}`);
  check(await evaluate('window.streamError') === null, 'the program did not abort');
  check(errors.length === 0, 'no page error');
}

try {
  await run();
} catch (e) {
  console.error(`FAIL: ${e.message}`);
  for (const err of errors) console.error(`page error: ${err}`);
  try { await shoot('stream-failure.png'); } catch { /* no page */ }
  process.exitCode = 1;
} finally {
  ws?.close();
  for (const c of children) c.kill();
}
