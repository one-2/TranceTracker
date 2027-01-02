// A playing song as the browser's media, as Headgun's player does it (trance-radio, web/player.js): the
// sound goes through an <audio> element, and the Media Session API gives the control in the system. Both
// are there from START to STOP. Unlike Headgun's stream, the element plays a live MediaStream, so a
// button is not seconds late.
//
// host: context() and node() are SDL's AudioContext and the node that renders; request(play) asks the
// tracker to do what START does.
'use strict';
function ptMedia(host) {
  let on = false, element = null, anchor = null, node = null, stream = null, suspended = false;

  // Ten seconds of silence in a loop. A browser shows its control for a file of 5 s or more; whether it
  // does for a live stream alone is not known.
  const silence = () => {
    const rate = 8000, n = rate * 10, bytes = new Uint8Array(44 + n), v = new DataView(bytes.buffer);
    const text = (at, s) => { for (let i = 0; i < s.length; i++) bytes[at + i] = s.charCodeAt(i); };
    text(0, 'RIFF'); v.setUint32(4, 36 + n, true); text(8, 'WAVE');
    text(12, 'fmt '); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
    v.setUint32(24, rate, true); v.setUint32(28, rate, true); v.setUint16(32, 1, true); v.setUint16(34, 8, true);
    text(36, 'data'); v.setUint32(40, n, true);
    bytes.fill(128, 44);
    return URL.createObjectURL(new Blob([bytes], { type: 'audio/wav' }));
  };
  let url = null;

  // The sound goes to the element or to the context, never to both.
  const route = (to) => {
    try { node.disconnect(); node.connect(to); } catch (e) { console.warn('media: ' + e); }
  };
  const session = () => navigator.mediaSession;
  const handlers = (play, stop) => {
    if (!session()) return;
    // The tracker has no pause: pause is STOP.
    for (const [action, fn] of [['play', play], ['pause', stop], ['stop', stop]]) {
      try { session().setActionHandler(action, fn); } catch (e) { /* not in this browser */ }
    }
  };

  function start() {
    const context = host.context();
    node = host.node();
    if (context && node) {
      stream = context.createMediaStreamDestination();
      element = new Audio();
      element.srcObject = stream.stream;
      const mine = element, to = stream;
      element.play().then(() => { if (on && mine === element) route(to); },
        () => {});   // refused: the context goes on sounding
      // The system holds the element (another player, a headset pulled out): STOP.
      element.onpause = () => { if (on && mine === element) host.request(false); };
    }
    url = url || silence();
    anchor = new Audio(url);
    anchor.loop = true;
    anchor.play().catch(() => {});
    if (session()) {
      session().metadata = new MediaMetadata({ title: 'TranceTracker' });
      session().playbackState = 'playing';
      handlers(() => host.request(true), () => host.request(false));
    }
    window.ptMediaElement = element;
  }

  function stop() {
    if (node) route(host.context().destination);
    for (const e of [element, anchor]) {
      if (!e) continue;
      e.onpause = null;
      e.pause();
      e.srcObject = null;
      e.removeAttribute('src');
      e.load();                // lets go, so that the control goes too
    }
    if (stream) stream.stream.getTracks().forEach((t) => t.stop());
    element = anchor = node = stream = null;
    window.ptMediaElement = null;
    if (session()) {
      handlers(null, null);
      session().metadata = null;
      session().playbackState = 'none';
    }
  }

  // Hidden with nothing playing: the context stops, so that nothing holds the device awake.
  const rest = (hidden) => {
    const context = host.context();
    if (!context) return;
    if (hidden && !on && context.state === 'running') {
      suspended = true;
      context.suspend();
    } else if ((!hidden || on) && suspended) {
      suspended = false;
      context.resume();
    }
  };
  let away = false, later = null;

  return {
    playing(now) {
      if (now === on) return;
      on = now;
      clearTimeout(later);
      if (on) { rest(away); start(); return; }
      stop();
      // Stopped from the control: a moment for the sound to end, then the context rests.
      if (away) later = setTimeout(() => rest(away), 500);
    },
    hidden(h) {
      away = h;
      clearTimeout(later);
      rest(h);
    },
  };
}
if (typeof module !== 'undefined') module.exports = ptMedia;   // tools/tests/web_media_test.js
