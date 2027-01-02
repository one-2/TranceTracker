// Smoke test of the built site in headless Chromium, over the DevTools protocol. No packages:
// Node 22 (fetch, WebSocket), python3 for the server, the runner's own browser.
//   node shell/web/smoke.mjs <site dir> <screenshot dir>
// NO_WEBGL=1: the same test in a browser without WebGL.

import { spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { networkInterfaces, tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

const [site, shots] = process.argv.slice(2).map((p) => resolve(p));
mkdirSync(shots, { recursive: true });

// Not 127.0.0.1: that is a "secure context", and the real page is plain HTTP on a private network.
const ip = Object.values(networkInterfaces()).flat()
  .find((i) => i.family === 'IPv4' && !i.internal)?.address ?? '127.0.0.1';
const url = `http://${ip}:8000/`;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const noWebGl = process.env.NO_WEBGL === '1';

const children = [
  spawn('python3', ['-m', 'http.server', '8000', '--bind', ip, '--directory', site], { stdio: 'ignore' }),
  spawn(process.env.CHROMIUM_BIN || 'chromium', [
    '--headless=new', '--no-sandbox', '--remote-debugging-port=9222', '--window-size=1400,1400',
    ...(noWebGl ? ['--disable-3d-apis'] : ['--use-angle=swiftshader', '--enable-unsafe-swiftshader']), '--no-first-run',
    `--user-data-dir=${mkdtempSync(join(tmpdir(), 'pt-chrome-'))}`, 'about:blank',
  ], { stdio: 'inherit' }),
];

const errors = [];
let ws, nextId = 1;
const pending = new Map();

function send(method, params = {}) {
  const id = nextId++;
  ws.send(JSON.stringify({ id, method, params }));
  return new Promise((res, rej) => {
    const timer = setTimeout(() => rej(new Error(`${method}: no answer in 30 s`)), 30000);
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

const KEYS = {
  d: ['KeyD', 'd', 68], i: ['KeyI', 'i', 73], j: ['KeyJ', 'j', 74], a: ['KeyA', 'a', 65],
  k: ['KeyK', 'k', 75], s: ['KeyS', 's', 83], u: ['KeyU', 'u', 85], space: ['Space', ' ', 32],
};
async function key(name, down) {
  const [code, k, vk] = KEYS[name];
  await send('Input.dispatchKeyEvent',
    { type: down ? 'rawKeyDown' : 'keyUp', code, key: k, windowsVirtualKeyCode: vk });
  await sleep(150);   // the app polls every 16 ms at most
}
const tap = async (name) => { await key(name, true); await key(name, false); };

async function capture(clip) {
  const r = await send('Page.captureScreenshot', { format: 'png', ...(clip ? { clip: { ...clip, scale: 1 } } : {}) });
  return r.data;
}
const canvasRect = () => evaluate(`(() => { const r = document.getElementById('canvas').getBoundingClientRect();
  return { x: r.x, y: r.y, width: r.width, height: r.height }; })()`);
const shootCanvas = async () => capture(await canvasRect());

// Where the screen is on the page and how large, with the canvas's own pixel size. All must hold still.
const screenBox = () => evaluate(`(() => { const c = document.getElementById('canvas'),
  r = c.getBoundingClientRect();
  return [r.x + scrollX, r.y + scrollY, r.width, r.height, c.width, c.height].join(); })()`);
let firstBox = null;
async function checkScreenHeld(when) {
  const box = await screenBox();
  if (firstBox === null) firstBox = box;
  check(box === firstBox, `the screen keeps its place and size ${when} (${box}, first ${firstBox})`);
}

// The part of the screen above, or below, the top panel's edge (y = 76 of 480).
async function shootPart(top) {
  const r = await canvasRect();
  const edge = r.height * 80 / 480;
  return capture(top ? { ...r, height: edge } : { ...r, y: r.y + edge, height: r.height - edge });
}

// The canvas once two shots a second apart agree: a status line has timed out.
async function stillCanvas() {
  let last = await shootCanvas();
  for (let n = 0; n < 15; n++) {
    await sleep(1000);
    const next = await shootCanvas();
    if (next === last) return next;
    last = next;
  }
  throw new Error('the screen does not come to rest');
}

// Clicks and taps all over the screen: none may do anything (the only touch input is the simulated
// buttons, and this page has none).
async function pokeScreen() {
  const r = await canvasRect();
  for (const fx of [0.02, 0.25, 0.5, 0.75, 0.98]) {
    for (const fy of [0.02, 0.25, 0.5, 0.75, 0.98]) {
      const x = r.x + r.width * fx, y = r.y + r.height * fy;
      for (const button of ['left', 'right', 'middle']) {
        await send('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button, clickCount: 2 });
        await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: x + 20, y: y + 20, button });
        await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: x + 20, y: y + 20, button, clickCount: 2 });
      }
      await send('Input.dispatchMouseEvent', { type: 'mouseWheel', x, y, deltaX: 0, deltaY: 1 });
      await send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x, y }] });
      await send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: x + 20, y: y + 20 }] });
      await send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    }
  }
  await evaluate('window.scrollTo(0, 0)');
}

// Distinct colours in a screenshot: 1 is a blank canvas.
const colours = (png) => evaluate(`new Promise((res) => { const img = new Image(); img.onload = () => {
  const c = document.createElement('canvas'); c.width = img.width; c.height = img.height;
  const g = c.getContext('2d'); g.drawImage(img, 0, 0);
  const d = new Uint32Array(g.getImageData(0, 0, c.width, c.height).data.buffer);
  res(new Set(d).size); }; img.src = 'data:image/png;base64,${png}'; })`);

async function waitForApp() {
  await until('the app to start', `window.ptLog && window.ptLog.some((l) => l.startsWith('PocketTracker '))`);
  const end = Date.now() + 60000;
  while (await colours(await shootCanvas()) < 4) {
    if (Date.now() > end || errors.length) throw new Error('the canvas is blank');
    await sleep(500);
  }
}

// The bundled demo is the open project: the app said so, and the user's copy is the repository's file.
const demo = readFileSync(new URL('./demo.ptp', import.meta.url), 'utf8');
const DEMO_PATH = '/pt/PocketTracker/Projects/DEMO.ptp';
// `name`: DEMO, or DEMO-2 where the user's own DEMO stands in the way.
async function checkDemoLoaded(name = 'DEMO') {
  await until(`the demo project to load from ${name}`,
    `window.ptLog.some((l) => l.startsWith('project: ') && l.includes('/${name}.ptp'))`, 30000);
  check(!await evaluate(`window.ptLog.some((l) => l.includes('did not parse'))`), 'the demo project parses');
  check(await evaluate(`Module.FS.readFile('/pt/PocketTracker/Projects/${name}.ptp', { encoding: 'utf8' })`) ===
    demo.replace('"name":"DEMO"', `"name":"${name}"`), 'the open demo is the bundled one');
  check(await evaluate(`window.ptLog.some((l) => l.startsWith('media:') && l.includes(' 0 failed'))`),
    'every sound of the demo loads');
  check(await evaluate(`Module.FS.analyzePath('/pt/PocketTracker/Soundfonts/Factory.sf2').exists`),
    'the factory sounds are in the user folders');
}

// R held, one D-pad tap: one screen over.
async function move(name) {
  await key('i', true); await tap(name); await key('i', false);
  await sleep(700);
}
const shootScreen = async (file) =>
  writeFileSync(join(shots, file), Buffer.from(await shootCanvas(), 'base64'));

function check(ok, what) {
  if (!ok) throw new Error(what);
  console.log(`ok: ${what}`);
}

async function run() {
  let target;
  for (let n = 0; n < 300 && !target; n++) {   // 60 s: a busy runner has taken over 20
    await sleep(200);
    try {
      target = (await (await fetch('http://127.0.0.1:9222/json/list')).json()).find((t) => t.type === 'page');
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
  await send('Page.navigate', { url });
  await until('the page', `!!document.getElementById('canvas')`);
  await checkScreenHeld('as the page loads');
  await waitForApp();
  await checkScreenHeld('once the app runs');
  check(true, 'the page loads and the canvas is not blank');
  if (noWebGl) {
    check(await evaluate(`!document.createElement('canvas').getContext('webgl') &&
      !document.createElement('canvas').getContext('webgl2')`), 'the browser has no WebGL');
    check(await evaluate(`window.ptLog.includes('video:   software')`), 'the app draws in software');
  }
  await checkDemoLoaded();

  // A click: the gesture the browser wants before sound.
  const r = await canvasRect();
  const at = { x: r.x + r.width / 2, y: r.y + r.height / 2, button: 'left', clickCount: 1 };
  await send('Input.dispatchMouseEvent', { type: 'mousePressed', ...at });
  await send('Input.dispatchMouseEvent', { type: 'mouseReleased', ...at });
  await tap('j');   // B: answers "no" to a first-run question, if one is up
  await sleep(1000);

  await key('k', true);
  check(await evaluate(`document.querySelector('kbd[data-code="KeyK"]').classList.contains('on')`), 'a held key is lit');
  await key('k', false);
  check(!await evaluate(`document.querySelector('kbd[data-code="KeyK"]').classList.contains('on')`), 'a released key is not lit');
  await tap('j');

  // R+RIGHT leaves the screen, R+LEFT returns.
  const before = await shootCanvas();
  await key('i', true); await tap('d'); await key('i', false);
  await sleep(500);
  check(await shootCanvas() !== before, 'R+RIGHT changes the screen');
  await key('i', true); await tap('a'); await key('i', false);
  await sleep(500);

  const rest = await stillCanvas();
  await pokeScreen();
  await sleep(1000);
  check(await shootCanvas() === rest, 'clicks and taps on the screen do nothing');

  // A held button names what it does at the top, and nothing below moves.
  const top = await shootPart(true), below = await shootPart(false);
  await key('u', true);
  await sleep(500);
  check(await shootPart(true) !== top, 'holding L shows its names at the top');
  check(await shootPart(false) === below, 'holding L changes nothing below the top panel');
  await checkScreenHeld('while a button is held');
  writeFileSync(join(shots, 'held-l.png'), Buffer.from(await shootCanvas(), 'base64'));
  await key('u', false);
  await sleep(500);
  check(await shootPart(true) === top, 'releasing L takes the names away');

  await until('the audio context to run', `Module.SDL2.audioContext.state === 'running'`, 10000);
  await evaluate(`(() => { window.ptPeak = 0; const node = Module.SDL2.audio.scriptProcessorNode;
    const feed = node.onaudioprocess; node.onaudioprocess = (e) => { feed(e);
      for (const v of e.outputBuffer.getChannelData(0)) window.ptPeak = Math.max(window.ptPeak, Math.abs(v)); }; })()`);
  await tap('space');   // START
  await until('sound from the demo song', `window.ptPeak > 0.001`, 15000);
  check(true, 'the demo song makes sound');
  await until('the media element', `window.ptMediaElement && !window.ptMediaElement.paused &&
    navigator.mediaSession.playbackState === 'playing'`, 10000);
  check(true, 'START makes the song the browser\'s media');

  // A hidden tab: the song goes on. (Headless Chromium does not slow the timers as a real one does.)
  const visibility = (state) => evaluate(`(() => { Object.defineProperty(document, 'visibilityState',
    { configurable: true, get: () => '${state}' }); document.dispatchEvent(new Event('visibilitychange')); })()`);
  await visibility('hidden');
  await sleep(5000);
  await evaluate('window.ptPeak = 0');
  await sleep(3000);
  check(await evaluate('window.ptPeak > 0.001'), 'the song goes on while the page is hidden');
  await visibility('visible');
  await sleep(500);
  writeFileSync(join(shots, 'playing.png'), Buffer.from(await capture(), 'base64'));

  // For a person to check the layout, while the song plays. From SONG: three screens right is
  // INSTRUMENT (instrument 00, ACID), below it MIXER, below that EFFECTS.
  await move('d'); await move('d'); await move('d');
  await shootScreen('instrument-acid.png');
  await move('s');
  await shootScreen('mixer.png');
  await move('s');
  await shootScreen('effects.png');
  await checkScreenHeld('on other screens');
  await tap('space');
  await until('the media control to go', `window.ptMediaElement === null && navigator.mediaSession.playbackState === 'none'`,
    10000);
  check(true, 'STOP leaves no media control');

  // A file that the user chooses lands in the app's folder.
  const wav = join(shots, 'picked.wav');
  writeFileSync(wav, 'RIFF');
  const { root } = await send('DOM.getDocument');
  const { nodeId } = await send('DOM.querySelector', { nodeId: root.nodeId, selector: '#files' });
  await send('DOM.setFileInputFiles', { nodeId, files: [wav] });
  await until('the chosen file', `Module.FS.analyzePath('/pt/PocketTracker/Samples/picked.wav').exists`, 10000);
  check(true, 'a chosen file lands in Samples');

  // Files survive a reload.
  await evaluate(`Module.FS.writeFile('/pt/smoke.txt', 'kept')`);
  // A returning visitor: an older demo, unsaved work, and no record of this demo.
  const old = '{"version":3,"name":"OLD"}';
  await evaluate(`(() => { const root = '/pt/PocketTracker';
    Module.FS.writeFile('${DEMO_PATH}', '${old}');
    Module.FS.writeFile(root + '/autosave.ptp', '${old}');
    Module.FS.unlink(root + '/demo.seed'); })()`);
  await sleep(2000);
  await send('Page.reload', { ignoreCache: true });
  await sleep(1000);
  await waitForApp();
  check(await evaluate(`Module.FS.readFile('/pt/smoke.txt', { encoding: 'utf8' })`) === 'kept', 'a saved file survives a reload');
  await checkDemoLoaded('DEMO-2');
  check(!await evaluate(`Module.FS.analyzePath('/pt/PocketTracker/autosave.ptp').exists`),
    'the old autosave does not stand before the new demo');
  for (const name of ['DEMO', 'RECOVERED']) {
    check(await evaluate(`Module.FS.readFile('/pt/PocketTracker/Projects/${name}.ptp', { encoding: 'utf8' })`) === old,
      `old work is kept as ${name}`);
  }

  // A new build.json brings up the button.
  const path = join(site, 'build.json');
  const original = readFileSync(path, 'utf8');
  writeFileSync(path, JSON.stringify({ ...JSON.parse(original), commit: 'smoke-new-commit' }));
  try {
    await until('the reload button', `!document.getElementById('reload').hidden`, 30000);
    check(true, 'a new commit shows the reload button');
    await evaluate('window.scrollTo(0, 0)');
    await checkScreenHeld('when the reload button shows');
  } finally {
    writeFileSync(path, original);
  }

  check(await evaluate('window.ptError') === null, 'the app did not abort');
  check(errors.length === 0, 'no page error');
}

try {
  await run();
} catch (e) {
  console.error(`FAIL: ${e.message}`);
  for (const err of errors) console.error(`page error: ${err}`);
  try {
    console.error((await evaluate('(window.ptLog || []).join("\\n")')));
    writeFileSync(join(shots, 'failure.png'), Buffer.from(await capture(), 'base64'));
  } catch { /* no page to ask */ }
  process.exitCode = 1;
} finally {
  ws?.close();
  for (const c of children) c.kill();
}
