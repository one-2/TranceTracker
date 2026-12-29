// The stream page (docs/STREAM.md). The program renders the audio and draws the screen; this file
// copies both out. It listens to three controls only: nothing from the visitor reaches the program.
// ScriptProcessor on the main thread, not AudioWorklet or a worker: the screen reads the same engine
// that plays, and it also works over plain HTTP.
'use strict';
(() => {
  const $ = (id) => document.getElementById(id);
  const WIDTH = 640, HEIGHT = 480;
  const DRAW_MS = 33;   // drawing shares the thread with the audio

  window.streamPeak = 0;      // for the test: the loudest sample rendered
  window.streamRenders = 0;   // and the number of buffers
  window.streamError = null;
  const fail = (what) => { window.streamError = String(what); $('style').textContent = 'Stopped: ' + what; };

  let frames = 0, context = null, gain = null, muted = false;
  const level = () => (muted ? 0 : (Number($('volume').value) / 100) ** 2);
  const apply = () => { if (gain) gain.gain.value = level(); };
  $('volume').oninput = apply;
  $('mute').onclick = () => {
    muted = !muted;
    $('mute').setAttribute('aria-pressed', String(muted));
    $('mute').textContent = muted ? 'Unmute' : 'Mute';
    apply();
  };

  $('play').onclick = () => {
    $('play').blur();
    if (context) { context.resume(); return; }
    context = new AudioContext({ sampleRate: 48000 });
    gain = context.createGain();
    apply();
    const node = context.createScriptProcessor(frames, 0, 2);
    node.onaudioprocess = (e) => {
      const left = e.outputBuffer.getChannelData(0), right = e.outputBuffer.getChannelData(1);
      if (window.streamError) { left.fill(0); right.fill(0); return; }
      const at = Module._stream_render() >> 2;
      const audio = Module.HEAPF32;   // read after the call: the memory may have grown
      for (let i = 0; i < frames; i++) {
        left[i] = audio[at + i * 2];
        right[i] = audio[at + i * 2 + 1];
        const a = Math.abs(left[i]);
        if (a > window.streamPeak) window.streamPeak = a;
      }
      window.streamRenders++;
    };
    node.connect(gain).connect(context.destination);
    window.streamNode = node;       // keeps it from being collected
    window.streamContext = context;
    // The button comes back when the browser stops the audio (a phone call, for example).
    context.onstatechange = () => { $('play').hidden = context.state === 'running'; };
    context.resume();
  };

  const screen = $('canvas').getContext('2d');
  let drawn = -DRAW_MS, named = -1000;
  function draw(now) {
    if (window.streamError) return;
    requestAnimationFrame(draw);
    if (now - drawn < DRAW_MS) return;
    drawn = now;
    const at = Module._stream_draw(now);
    screen.putImageData(new ImageData(new Uint8ClampedArray(Module.HEAPU8.buffer, at, WIDTH * HEIGHT * 4), WIDTH, HEIGHT), 0, 0);
    if (now - named < 1000) return;
    named = now;
    const s = JSON.parse(Module.UTF8ToString(Module._stream_state()));
    $('style').textContent = `Style: ${s.profile} · ${s.bpm} BPM · ${s.key}`;
  }

  window.Module = {
    onRuntimeInitialized() {
      const asked = Number(new URLSearchParams(location.search).get('seed'));
      const seed = Number.isInteger(asked) && asked > 0 && asked < 2 ** 32 ? asked : (Date.now() % (2 ** 32 - 1)) + 1;
      frames = Module._stream_start(seed >>> 0);
      if (!frames) return fail('a built-in profile is wrong');
      $('play').disabled = false;
      requestAnimationFrame(draw);
    },
    onAbort: fail,
  };

  // build.json, written by CI, points the source links at the commits of this build. It may be absent.
  (async () => {
    let build = null;
    try {
      const r = await fetch('build.json', { cache: 'no-store' });
      if (r.ok) build = await r.json();
    } catch { /* no build.json */ }
    const commit = (c) => (/^[0-9a-f]{40}$/.test(c) ? c : null);
    if (build && commit(build.commit)) $('src-tracker').href += '/tree/' + build.commit;
    if (build && commit(build.radio)) $('src-radio').href += '/tree/' + build.radio;
    // The commit in the URL, so a reload never takes the last build's files from the cache.
    const v = build && commit(build.commit) ? '?v=' + build.commit : '';
    window.Module.locateFile = (path, dir) => dir + path + v;
    const script = document.createElement('script');
    script.src = 'stream.js' + v;
    script.onerror = () => fail('stream.js did not load');
    document.body.appendChild(script);
  })();
})();
