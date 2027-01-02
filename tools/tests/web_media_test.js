// The web preview's media control (shell/web/media.js) against a fake browser. No packages:
//   node tools/tests/web_media_test.js
'use strict';
const assert = require('node:assert');
const ptMedia = require('../../shell/web/media.js');

const elements = [];
let refuse = false;
class Audio {
  constructor(src) { this.src = src || ''; this.srcObject = null; this.paused = true; elements.push(this); }
  play() { if (refuse) return Promise.reject(new Error('NotAllowedError')); this.paused = false; return Promise.resolve(); }
  pause() { const was = this.paused; this.paused = true; if (!was && this.onpause) this.onpause(); }
  removeAttribute() { this.src = ''; }
  load() {}
}
const handlers = {};
const mediaSession = { metadata: null, playbackState: 'none', setActionHandler: (a, f) => { handlers[a] = f; } };
Object.assign(globalThis, { window: globalThis, Audio, MediaMetadata: class { constructor(m) { Object.assign(this, m); } } });
Object.defineProperty(globalThis, 'navigator', { value: { mediaSession }, configurable: true });
URL.createObjectURL = () => 'blob:silence';

const context = {
  state: 'running', destination: 'speaker',
  createMediaStreamDestination: () => ({ stream: { getTracks: () => [{ stop() {} }] } }),
  suspend() { this.state = 'suspended'; }, resume() { this.state = 'running'; },
};
const node = { to: context.destination, disconnect() { this.to = null; }, connect(to) { this.to = to; } };
const asked = [];
const media = ptMedia({ context: () => context, node: () => node, request: (play) => asked.push(play) });
const tick = () => new Promise((r) => setTimeout(r, 0));
const sounding = () => elements.filter((e) => !e.paused).length;

(async () => {
  assert.strictEqual(elements.length, 0, 'nothing before START');

  media.playing(true);
  await tick();
  assert.strictEqual(sounding(), 2, 'the stream element and the silent one play');
  assert.notStrictEqual(node.to, context.destination, 'the sound goes through the element');
  assert.strictEqual(mediaSession.playbackState, 'playing');
  assert.strictEqual(mediaSession.metadata.title, 'TranceTracker');
  handlers.pause(); handlers.stop(); handlers.play();
  assert.deepStrictEqual(asked.splice(0), [false, false, true], 'the control asks the tracker');

  media.hidden(true);
  assert.strictEqual(context.state, 'running', 'a playing song goes on while hidden');
  elements[0].pause();
  assert.deepStrictEqual(asked.splice(0), [false], 'the system holds the element: STOP');

  media.playing(false);
  assert.strictEqual(sounding(), 0, 'no element is left playing');
  assert.strictEqual(node.to, context.destination, 'the sound is back on the context');
  assert.strictEqual(mediaSession.playbackState, 'none');
  assert.strictEqual(mediaSession.metadata, null);
  assert.deepStrictEqual([handlers.play, handlers.pause, handlers.stop], [null, null, null], 'no control left');
  assert.deepStrictEqual(asked, [], 'our own pause asks nothing');
  await new Promise((r) => setTimeout(r, 600));
  assert.strictEqual(context.state, 'suspended', 'hidden and stopped: nothing held awake');
  media.hidden(false);
  assert.strictEqual(context.state, 'running');

  refuse = true;
  media.playing(true);
  await tick();
  assert.strictEqual(node.to, context.destination, 'a refused element: the context goes on sounding');
  media.playing(false);
  console.log('web media: PASS');
})().catch((e) => { console.error(e); process.exit(1); });
