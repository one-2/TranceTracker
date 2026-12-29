# Platform status

This file says which platforms can run the program, and which CI step checks what. The result of each
run is the
artifact `platform-status` (`status.json`) of the newest `CI` run, and the summary of that run. CI
cannot write to the repository.

No platform is run on real hardware. `device` in `status.json` stays `not run` until a person does it.

## Which platforms can run it (2026-12-29)

| platform | can it run? | basis |
|---|---|---|
| Android | yes, as far as tested | the APK starts in an x86_64 emulator; the engine runs on an arm64 VM. Not run on a phone |
| PortMaster aarch64 | unknown on a device | the package builds; the engine runs under qemu in a 128 MB cap. Speed not measured |
| TrimUI Brick / Smart Pro (NextUI) | unknown on a device | same binary as PortMaster |
| Miyoo Mini / Mini+ | **no** | the package does not build (see "Miyoo Mini package"). The engine runs under qemu |
| Linux desktop | yes, as far as tested | builds; the engine runs. The paced maximum load had late blocks on a shared VM |
| Windows | yes, as far as tested | builds; the engine runs. The app is not started |
| Web (preview) | yes | the preview page |

## CPU cost of the synth engines

**MONO costs the most of the four engines.** 8 MONO voices take about half of a block on the Galaxy A16 estimate.

Share of one block deadline (256 frames at 48 kHz). ⚠️ Estimates: measured on a GitHub VM (CI run
52501720476, n = 28125 blocks, 5 runs; the range over the runs is 0.1 point or less), then scaled by
an assumed factor. No phone was measured. The MONO row is from a CI run of one-2/trance-mono (branch
`feat/measure`, n = 28125 blocks, 5 runs): the same Mz101 engine, before this tree's byte mapping.

| engine | Pixel 8 Pro, 1 voice | Pixel 8 Pro, 8 voices | Galaxy A16, 1 voice | Galaxy A16, 8 voices |
|---|---|---|---|---|
| ACID | 0.6 % | 4.8 % | 1.3 % | 11 % |
| POLY | 1.0 % | 8.0 % | 2.3 % | 19 % |
| MONO | 2.6 % | 20 % | 6.0 % | 48 % |
| HOOVER | 0.3 % | 3.1 % | 0.8 % | 7.2 % |

Miyoo Mini, PortMaster and NextUI have slower processors than the Galaxy A16. No factor exists for
them.

A four-note chord (CHD) on POLY or HOOVER costs 3.8 to 4.0 times one voice. Measured with pt-bench's
`chord` rows on an AMD Threadripper PRO 9975WX (n = 28125 blocks, 5 runs), not on the CI VM or a phone.
8 tracks of POLY chords are 32 synth voices: 23.5 % of a block on that processor, 6.0 % without chords.

## What CI does for each platform

Jobs and steps are in `.github/workflows/ci.yml`, unless a row names another file. "Runs" means that
code of this tree executes. "Measured" means that the step records a time or a memory number.

| platform | builds (job: step) | runs (job: step) | measured (job: step, number) | not covered |
|---|---|---|---|---|
| Android arm64-v8a | android-arm64: Build debug APK | pixel: Run the bench (engine only, on an arm64 VM) | pixel: Check the budget (block time, scaled by an assumed factor) | the APK is not started on arm64 |
| Android x86_64 | android-x86_64: Build debug APK | android-x86_64: Engine smoke run. android-emulator: Install, start, play (the APK) | android-emulator: Install, start, play (frames, late blocks, load of the last second, dumpsys) | phone timing, host audio (`-no-audio`), touch |
| Linux handheld PortMaster aarch64 | portmaster: Build and package | portmaster: Engine smoke run, Maximum load (qemu) | portmaster: Maximum load (peak memory under a 128 MB cap) | device timing, the packaged app with its SDL2, screen and pad |
| TrimUI Brick / Smart Pro (NextUI) | portmaster: Package the NextUI pak | the PortMaster rows (same binary) | the PortMaster rows | the pak is not started |
| Miyoo Mini / Mini+ (armhf) | **the package does not build** (miyoo: Build and package). Engine only: miyoo: Engine smoke run | miyoo: Engine smoke run, Maximum load (qemu) | miyoo: Maximum load (peak memory under a 128 MB cap) | the app, SDL2, device timing |
| Linux desktop x86-64 | linux-x64: Build and package | linux-x64: Engine smoke run, Maximum load | linux-x64: Maximum load (blocks over their deadline, xruns in a paced run) | the packaged app is not started |
| Windows x86-64 | windows-x64: Build, Package | windows-x64: Engine smoke run | none | the app is not started, no deadline check |
| Web (branch `preview` only) | preview.yml: build (preview page and stream page) | preview.yml: smoke, stream-smoke (headless Chromium) | preview.yml: stream-smoke (audio buffers, heap) | other browsers |

## The maximum load

`tools/ci/maxload` writes a `.ptp` and plays it through the sequencer and the live audio path. It has 4
variants (sampler, FM, MACRO, mixed). Each has 8 tracks with four-note chords, 8 buses (6 reverbs and
2 delays), master EQ, OTT, DUST and the limiter. It has no SoundFont voice, no MIDI, and only a
one-second sample. A project with large samples uses more memory than the check reports.

A block is 256 frames at 48 kHz. Its deadline is 5.333 ms.

## Limits of the numbers

| number | limit |
|---|---|
| time under qemu | qemu translates each instruction. It does not model the CPU, cache or memory of the device. Do not use the time. A pass shows that the code runs and stays in the memory cap |
| peak memory under the cap | the cgroup `memory.peak`. It includes qemu itself. The baseline (program start only) is in the same record. The device shares its 128 MB with the system; the cap does not model that |
| desktop deadline | a shared CI VM. A late block can come from the VM |
| Android emulator | x86_64 on KVM. It shows that the APK starts and that audio callbacks run |

## Failing and non-failing checks

Only the check `Pixel 8 Pro` can fail a run: the Android arm64 APK build, and the standard-load bench
within budget (`tools/bench/devices.json`). Each other job passes even when its build or check fails. It
shows a warning, and `status.json` holds the true result (`platforms` and `checks`).

## Miyoo Mini package

`shell/build-miyoo.sh` downloads SDL2 from `github.com/XK9274/sdl2_miyoo`. The account returns 404
(checked 2026-12-29 with the GitHub API). No official successor was found.

The upstream driver source is [steward-fu/sdl2](https://github.com/steward-fu/sdl2) (read at commit
`0631abc8e8916db6f9bc7e2afd0c22913d092a29`). The build cannot use it as it is:

| item | PocketTracker needs | steward-fu/sdl2 |
|---|---|---|
| video driver name | `mmiyoo` (`shell/miyoo/launch.sh`) | `Mini` |
| buttons | a gamepad (`miyoo-config.json`) | keyboard events in `SDL_event_mini.c` |
| pinned release with a checksum | yes | no releases, no tags |

Other copies of the XK9274 fork exist. None has an owner that is known to hold the original, so none is
used. The job stays failing.

## How this file is kept true

1. The `status` job of `ci.yml` writes `status.json` from the step results and `tools/ci/check.py` records.
2. The same job warns if a platform in `status.json` has no row here.
3. A person who changes a CI step, a platform or a `device` result edits this file and
   `tools/ci/status.py` in one commit.
