# PLUGOUTS: design (issue #132)

A design only. No code changes. Labels: **read** (in this tree), **inferred**, **assumed**,
**not verified** (an outside fact from memory; no network was available). Nothing here is measured.

## Proposal

A plugout is an open synth whose engine is compiled into the tracker. You edit its sounds on a
computer, in the synth's own VST3. The tracker loads the same patch file and plays it on every platform.
The tracker does not host plugins.

## How the engine takes a synth today (read)

- `songcore/model.h`: `InstrumentType` is a fixed enum. The file stores the name.
- `synths/va/va-voice.h`: `Engine` and `Voice` cover ACID, POLY, MONO, SUCKER. A `Voice` is mono, has at
  most 16 byte parameters, and has one instance per note.
- `engine-mix.cpp`: `startVaVoice` and `renderVaSource` feed the sampler voice's filter, envelopes and sends.
- `soundfont-voice.h`: the other model. One shared synth, one channel per track, its own polyphony.
- `prepareVaEngine` allocates on the control thread. The audio thread does not allocate.

`Voice` does not fit a large synth. A large synth is stereo and polyphonic, has hundreds of
parameters, and has its own effects. One copy per note costs too much (inferred).

## Plugin interface

| Way | Android | Linux, Windows | Handhelds | Note |
|---|---|---|---|---|
| Host VST3 | no official support | yes | desktop binaries do not run on ARM | not verified |
| Host CLAP or LV2 | needs an Android build of each synth | yes | needs an ARM build of each synth | not verified |
| Compile the engine in | yes | yes | yes, if the CPU is enough | inferred |

- Loading downloaded code on Android conflicts with store rules (not verified).
- The owner asked for the VST3 standard. In this design VST3 is the **editing** side. The player side
  is our own narrow interface. **Owner choice:** desktop VST3 hosting can come later. Songs that use
  it do not play on Android or handhelds.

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
    virtual void setMacro(int index, uint8_t value) = 0;            // 0..7
    virtual void render(float* left, float* right, int frames) = 0;
    virtual void allOff() = 0;
};
struct Info { const char* id; const char* name; int maxNotes; std::unique_ptr<Synth> (*make)(); };
}
```

Work around the interface (inferred):

- A synth's output enters the mix once per instrument. Tracks that share an instrument share the
  strip, sends and volume. `SoundfontVoice` separates tracks; a plugout does not. This is the main
  limit of the design. One instance per track removes it and costs 8 times the memory.
- `loadState` runs on a spare instance. A swap then publishes it to the audio thread.
- Slides and vibrato go through `bend`. Per-note bend inside a chord is lost.
- Render to WAV and stems use the same calls.

## Open synths with a mod matrix

All rows are not verified. Our license is GPL-3.0-or-later. DCO-2 (GPL-3.0-only) is in the binary, so
the shipped binary is GPL-3.0 (read).

| Synth | License | GPL-3.0 fit | VST3 editor | Character | Concern |
|---|---|---|---|---|---|
| Surge XT | GPL-3.0-or-later | yes | yes | deep matrix, many filters | large; CPU |
| Odin 2 | GPL-3.0 | yes | yes | matrix, vintage filters | engine tied to JUCE |
| Helm | GPL-3.0 | yes | no (VST2, LV2) | simple matrix, light | no longer maintained |
| Vital | GPL-3.0 source | yes, with name and preset limits | yes | wavetable, deep matrix | CPU; not 90s |
| gearmulator (dsp56300) | GPL-3.0 | yes | yes | Virus, JP-8000 emulation | very high CPU; needs the hardware's ROM |
| ZynAddSubFX | GPL-2.0-or-later | yes | through a wrapper | additive, pads | weak matrix |
| Dexed, OB-Xf | GPL-3.0 | yes | yes | DX7, Oberheim | no large matrix |

- Caustic: closed source, as far as I know (not verified). It cannot be compiled in.
- gearmulator is the closest answer to "Virus, JP". We cannot ship ROMs. Handhelds cannot run it
  (assumed). Treat it as a desktop study, not as the first step.
- Each synth is a new library dependency. The owner must approve it.

## How a song stores the state

```json
{ "instrumentType": "PLUG",
  "plug": { "id": "surge-xt", "stateVersion": 1, "patch": "NAME", "state": "<base64>",
            "macros": [128, 0, 0, 0, 0, 0, 0, 0] } }
```

- The song holds the full patch bytes. It plays on a device that has no patch folder.
- Store only macros that differ from the patch.
- An unknown `id` or a newer `stateVersion`: keep the object, write it back, play silence, show the name.
- Wavetables or samples that a patch needs: the first step rejects such a patch with a message.
- Older builds (read): an unknown `instrumentType` name leaves SAMPLER, and a save drops the type and
  `plug`. Raise `PROJECT_FORMAT_VERSION` and check what an older build does with a newer file.
- Patch size and its effect on save time: not measured.

## The editor, in our style

The tracker never opens the synth's window. Android cannot show a desktop plugin window.

- INSTRUMENT page, same rows on every platform: TYPE, PATCH (load a file), 8 macros with the names
  from the patch, then the usual volume, filter and sends.
- Deep editing: on a computer, in the synth's VST3. Save the patch. Copy it to the device. Load it.
- The synth's window keeps its own look. "Consistent styling" applies to the tracker page only.
  **Owner choice:** reskin the upstream editor. That is a fork to maintain.
- No mod matrix editor in the tracker at first. A read-only route list can follow.
- No touch on the screen area. Fixed screen size. TABLETOP gets no plugout box in this design.

## Smallest first step: Surge XT

Why: VST3 editor exists, deep matrix, GPL-3.0-or-later, and the tree already uses sst-filters (read).
Assumed: its engine builds without JUCE. Item 1 tests this. If it fails, stop and look at Helm.

1. Spike, outside the app: build the engine alone for x86-64 and arm64. Pin the commit.
2. Measure CPU per block, memory and binary size. Use 10 patches, n=5 runs each, 1 and 8 notes.
   Test one Android phone and one aarch64 handheld. The owner sets the limit before the test.
3. Decide platforms. Miyoo (Cortex-A7, armv7) is likely too slow (assumed). It then shows the
   instrument and plays silence.
4. `plug-synth.h`, the Surge adapter, and one mix path. Build option, off by default.
5. Song load and save, with tests: round trip, unknown id, bad state.
6. PATCH row and 8 macro rows. Help lines and their `keys_test` checks.
7. License notices and CREDITS.
8. Tests: no audio-thread allocation (`alloc_test`), same render twice, WAV render.

Not in the first step: tracker FX on macros, tables on macros, per-track instances, TABLETOP,
patch transfer tools, wavetables. Demos and radio get no chiptune patches.

## Check with a network

| Check | Where |
|---|---|
| Surge XT: license, VST3 build, engine without JUCE, ARM support, macro count, patch format | surge-synthesizer/surge |
| Licenses and plugin formats of the other table rows | each official repository |
| Third-party licenses inside each synth and its factory patches | each repository |
| VST3 SDK license today and the VST trademark rules | Steinberg developer pages |
| Downloaded native code on Android | Google Play policy, Android developer pages |
| Caustic source and license | official Caustic page |
| gearmulator CPU needs and ROM terms | dsp56300 repository |

## Checked on the web, 2027-01-01 (search results only, sources not read in full)

| Fact | Source |
|---|---|
| The VST 3 SDK is under the MIT license from version 3.8 (2025-10). The VST name and logo keep Steinberg's trademark rules. | https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/VST3+License |
| Arch Linux ARM ships an aarch64 package of Surge XT 1.3.4. | https://archlinuxarm.org/packages/aarch64/surge-xt |
| Not found: a build of the Surge XT engine without JUCE. Work item 1 tests it. | https://github.com/surge-synthesizer/surge |
