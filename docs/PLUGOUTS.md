# PLUGOUTS: design (issue #132)

A design only. No code changes. Labels: **read** (in this tree), **inferred**, **assumed**,
**not verified** (an outside fact from memory). Nothing here is measured.

Owner rule, 2027-01-01: nothing that cannot run on an Android phone. This includes editing.

## Decision

A plugout is an open synth whose engine is compiled into the app. You play it and edit it on the
phone, on a panel in our style. The app hosts no plugins. No step needs a computer.

| Option | Runs on Android | Result |
|---|---|---|
| VST3 | no official support | dropped |
| CLAP or LV2 host | each synth needs its own Android build | dropped |
| AAP (Audio Plugins For Android), a community format | yes, each synth is a second app | dropped: the sound of a song depends on other apps (inferred) |
| Compile the engine in | yes | **chosen** |

Sources (search results only, pages not read in full):
[Steinberg forum: VST3 on Android](https://forums.steinberg.net/t/vst3-on-android/202005),
[AAP project](https://www.kvraudio.com/product/audio-plugins-for-android-by-the-aap-project).

## How the engine takes a synth today (read)

- `songcore/model.h`: `InstrumentType` is a fixed enum. The file stores the name.
- `synths/va/va-voice.h`: `Engine` and `Voice` cover ACID, POLY, MONO, SUCKER. A `Voice` is mono, has at
  most 16 byte parameters, and has one instance per note.
- `engine-mix.cpp`: `startVaVoice` and `renderVaSource` feed the sampler voice's filter, envelopes and sends.
- `soundfont-voice.h`: the other model. One shared synth, one channel per track, its own polyphony.
- `prepareVaEngine` allocates on the control thread. The audio thread does not allocate.

`Voice` does not fit a large synth. A large synth is stereo and polyphonic, has hundreds of
parameters, and has its own effects. One copy per note costs too much (inferred).

## What the engine needs

One instance per instrument that the song uses. Stereo. Fixed block. State is opaque bytes.

```cpp
// native/synths/plug/plug-synth.h (sketch)
namespace synth::plug {
class Synth {
public:
    virtual ~Synth() = default;
    // Control thread. May allocate.
    virtual void prepare(float sampleRate) = 0;
    virtual bool loadState(const uint8_t* data, size_t size) = 0;   // false: old state stays
    // Audio thread. No allocation, lock or I/O.
    virtual void noteOn(int track, int note, int velocity) = 0;
    virtual void noteOff(int track, int note) = 0;
    virtual void bend(int track, float semitones) = 0;
    virtual void setParam(int index, uint8_t value) = 0;
    virtual void setRoute(int slot, int source, int target, int8_t depth) = 0;
    virtual void render(float* left, float* right, int frames) = 0;
    virtual void allOff() = 0;
};
struct Info { const char* id; const char* name; int maxNotes; std::unique_ptr<Synth> (*make)(); };
}
```

Work around the interface (inferred):

- A synth's output enters the mix once per instrument. Tracks that share an instrument share the
  strip, sends and volume. One instance per track removes this limit and costs 8 times the memory.
- `loadState` runs on a spare instance. A swap then publishes it to the audio thread.
- Slides and vibrato go through `bend`. Per-note bend inside a chord is lost.
- Render to WAV and stems use the same calls.

## Editing on the phone

Same controls as every other TABLETOP device. No touch on the screen. Fixed screen size.

| Page | Content |
|---|---|
| Panel | the main knobs: oscillators, filter, two envelopes, two LFOs, level |
| Matrix | one row per route: source, target, depth. A adds, A+B removes |
| Patch | load and save a patch file on the phone |

A large synth has more parameters than the panel shows. The rest stays at the patch's value.

## Open synths with a mod matrix

All rows are not verified. Our license is GPL-3.0-or-later. DCO-2 (GPL-3.0-only) is in the binary, so
the shipped binary is GPL-3.0 (read).

| Synth | License | GPL-3.0 fit | Character | Concern |
|---|---|---|---|---|
| Surge XT | GPL-3.0-or-later | yes | deep matrix, many filters | large; CPU |
| Odin 2 | GPL-3.0 | yes | matrix, vintage filters | engine tied to JUCE |
| Helm | GPL-3.0 | yes | simple matrix, light | no longer maintained |
| Vital | GPL-3.0 source | yes, with name and preset limits | wavetable, deep matrix | CPU; not 90s |
| gearmulator (dsp56300) | GPL-3.0 | yes | Virus, JP-8000 emulation | very high CPU; needs the hardware's ROM, which we cannot ship |
| ZynAddSubFX | GPL-2.0-or-later | yes | additive, pads | weak matrix |

## How a song stores the state

```json
{ "instrumentType": "PLUG",
  "plug": { "id": "surge-xt", "stateVersion": 1, "patch": "NAME", "state": "<base64>" } }
```

- The song holds the full patch bytes. It plays on a phone that has no patch folder.
- An unknown `id` or a newer `stateVersion`: keep the object, write it back, play silence, show the name.
- Wavetables or samples that a patch needs: the first step rejects such a patch with a message.
- Older builds (read): an unknown `instrumentType` name leaves SAMPLER, and a save drops the type and
  `plug`. Raise `PROJECT_FORMAT_VERSION` and check what an older build does with a newer file.

## Smallest first step: Surge XT

Why: deep matrix, GPL-3.0-or-later, and the tree already uses sst-filters (read).
Assumed: its engine builds without JUCE. Item 1 tests this. If it fails, look at Helm.

1. Spike, outside the app: build the engine alone for arm64. Pin the commit.
2. Measure CPU per block, memory and binary size on a Pixel 8 Pro. Use 10 patches, n=5 runs each,
   1 and 8 notes. The owner sets the limit before the test.
3. `plug-synth.h`, the Surge adapter, and one mix path. Build option, off by default.
4. Song load and save, with tests: round trip, unknown id, bad state.
5. Panel, matrix and patch pages. Help lines and their `keys_test` checks.
6. License notices and CREDITS.
7. Tests: no audio-thread allocation (`alloc_test`), same render twice, WAV render.

Not in the first step: tracker FX on parameters, per-track instances, wavetables. Demos and radio get
no chiptune patches.

Surge XT is a new dependency. The owner must approve it.
