# The stream page

`stream/` is a page that plays new music for ever and shows the tracker screen. A visitor cannot
edit. The generator is [one-2/trance-radio](https://github.com/one-2/trance-radio), at the commit in
`shell/web/stream/radio.pin`. This tree does not hold its source.

## Get the files

The `preview` workflow makes the artifact `web-preview`. Its folder `stream/` is the whole page.
Copy that folder to your site. Serve it over HTTP or HTTPS. `file://` does not work. The server must
send `.wasm` as `application/wasm`.

## Embed it

```html
<iframe src="stream/" title="TranceTracker stream" allow="autoplay"
        style="width: 100%; max-width: 960px; aspect-ratio: 640 / 540; border: 0"></iframe>
```

- The page fills the frame. The screen keeps its 4:3 shape. The bar below it needs about 40 to 80 px.
- The source and licence links open a new tab. With a `sandbox` attribute, add
  `allow-scripts allow-same-origin allow-popups`.
- All paths are relative. The page makes no external request. It sets no cookie and uses no storage.
- `?seed=N` (1 to 4294967295) sets the music. Without it, the clock sets the seed.
- If your site has a Content Security Policy, it must allow WebAssembly (`'wasm-unsafe-eval'`).
  The page has an inline `<style>` element.

## What it does

| part | behaviour |
|---|---|
| controls | Play, Mute, volume. The program takes no key, pointer or file input |
| music | the style changes after 8 units (64 bars, about 2 minutes). 7 profiles, in a fixed order |
| screen | SONG, PHRASE, MIXER, INSTRUMENT, 12 s each. PHRASE and INSTRUMENT follow one track. The top panel shows a scope for each of the 8 tracks |
| audio | 48 kHz, 2048-frame buffers, `ScriptProcessorNode` on the main thread |

## In a background tab

The browser stops drawing. The audio callback is not a timer, so it can continue.

| case | basis |
|---|---|
| headless Chromium, behind another tab | CI step `stream-smoke` checks it and prints the buffer count |
| desktop Chrome, Firefox, Safari | assumption: audio continues. Not tested |
| phones (locked screen, other app) | assumption: the browser can stop the audio, iOS Safari most often. Not tested |

If the browser stops the audio and tells the page, the Play button comes back.

## Licence

The program links GPL-3.0-or-later code and the MONO engine, which is AGPL-3.0. The page must link to
the source of this repository and of the generator. CI writes `stream/build.json`, and the links then
point at the exact commits. Both repositories must be public. Keep the links and the licence files.

## Update the generator

Put the new commit hash in `shell/web/stream/radio.pin`. `stream.cpp` reads two private members of
`radio::Radio` (`host_`, `engine_`). A rename there stops the build.
