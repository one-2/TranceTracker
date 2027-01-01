# Drum machines

TranceTracker has one drum machine: **BOOM**, a TR-808 played from recordings of one real TR-808. It has no
circuit model. The controls are in the [manual](manual-en.md#boom-the-drum-machine).

TR-808 is a trademark of Roland Corporation. Roland does not make or approve this instrument.

## What BOOM is

| Item | Value |
|---|---|
| Sound | 116 WAV files, mono, 16 bit, 44.1 kHz, 12.6 MB (`sounds/Samples/Factory/BOOM`) |
| Drums | 11 channels of the machine [808 PDF p3]. 5 have a switch to a second sound (16 sounds) [808 PDF p13]. [808](https://archive.org/details/synthmanual-roland-tr-808-owners-manual) |
| Knobs | the machine's. A knob that changes the recording has 5 positions: 0, 2.5, 5, 7.5, 10 |
| Level, accent depth | 00–FF. The recordings are at full LEVEL |
| Source | Michael Fischer, TR-808 sample set 1.0.0 (1994), unit serial 103852 (not verified) |
| Copy used | [tidalcycles/sounds-tr808-fischer](https://github.com/tidalcycles/sounds-tr808-fischer) at `85fbecf`, files unchanged |
| Code | `native/synths/drums/drum-kit.h` (GPL-3.0, this project) |

The serial number is from the research notes of the [Lemus TR-808 model](https://github.com/lemus-dev/lemus),
which fits its circuit to these recordings. The serial number is not verified: no manual or official page.

## Licence of the recordings

| Statement | Who says it |
|---|---|
| "these samples are ABSOLUTELY FREE!" | Fischer, in the set's own text. It names no licence |
| CC0 1.0 (`LICENSE`, `"license": "cc0"`) | the TidalCycles repository that packages the set |

No CC0 statement from Fischer was found. If this is not enough, delete `sounds/Samples/Factory/BOOM` and its rows
in `sounds/SOURCES.tsv`. BOOM is then silent. `AGENTS.md` says to ship only files whose licence clearly allows
redistribution, so the owner decides this before the merge.

## What BOOM does not do

- A knob does not move between its 5 positions.
- A drum that hits again starts from the same recording. We assume that the real circuit changes a little from hit to hit (not verified).
- Pitch commands, tuning by note and scales do nothing.
- The machine cannot play some pairs at once (CP and MA share a channel, [TR-808 manual](https://archive.org/details/synthmanual-roland-tr-808-owners-manual), PDF page 5). BOOM keeps that limit.

## Cost

Measured with the real engine at 48 kHz, 256 frames a block (5.33 ms). n = 5 runs of 3750 blocks. The value is
the median run. The range is the lowest and highest run. PC: AMD Ryzen Threadripper PRO 9975WX, one thread,
Release build, load average about 16 on 64 threads.

| Load | Mean, % of a block | p99, % of a block |
|---|---|---|
| empty phrase | 0.08 (0.08 to 0.08) | 0.09 (0.09 to 0.16) |
| 1 track, a simple beat | 0.16 (0.16 to 0.16) | 0.24 (0.24 to 0.24) |
| 1 track, 11 drums ring | 0.29 (0.29 to 0.29) | 0.50 (0.49 to 0.50) |
| 8 tracks, 11 drums ring | 1.56 (1.55 to 1.57) | 1.86 (1.83 to 1.87) |

The Pixel 8 Pro is **not measured**. Assumption: its core is up to 5 times slower than this PC core. Then the
worst row is about 8 % mean. The budget for the whole app is 25 % mean. `pt-bench` on the phone settles this.

The recordings use 12.6 MB of memory. The app reads them when a project first has a BOOM instrument.

## Research

Read on 2026-12-29. Fidelity and CPU statements are the authors' own. None of these was built or heard for this
document. No independent test by an 808 owner was found for the circuit models.

| Source | Licence | Fidelity, as stated | CPU, as stated | Decision |
|---|---|---|---|---|
| [Lemus TR-808](https://github.com/lemus-dev/lemus) ([page](https://lemusdev.org/ro-drums-808)) | AGPL-3.0 | each part of the circuit, fitted to unit 103852, compared with other real units | Apple M5 Max, 48 kHz: a kit 14 % of a core, every voice 31 % | not used: CPU |
| [CoolSynth808](https://github.com/tomcoolpxl/CoolSynth808) and [its engine](https://github.com/tomcoolpxl/coolsynth-engine) | MIT | circuit models, compared with circuit simulations and 2 real units | developer's PC, % of a block, a kit voice: drums 16.1, metal 48.6, snare and clap 32.1 | not used: CPU, needs JUCE |
| [DrumGroover](https://github.com/ReinerBforartists/Drumgroover) ([netlist](https://github.com/ReinerBforartists/yocto_tr808_ngspice)) | MIT | models a Yocto V2.0 clone (not verified), not a TR-808; alpha | hats, ride and cymbals too slow for real time | not used |
| [ChowKick](https://github.com/Chowdhury-DSP/ChowKick) | BSD-3-Clause | bass drum only, after the circuit | not stated | not used: one drum |
| [Mutable Instruments](https://github.com/pichenettes/eurorack) Plaits and Peaks | MIT | 808-style, no comparison with a TR-808 found. A [review](https://www.musicradar.com/reviews/mutable-instruments-plaits) finds the Plaits snare weak | small microcontroller | not used: fidelity |
| [SC-808](https://www.gearnews.com/sc-808-a-free-tr-808-drum-machine-built-on-code-and-running-on-supercollider) | no licence text found | SuperCollider recreation | not stated | not used: licence |
| [Fischer recordings](https://github.com/tidalcycles/sounds-tr808-fischer) | CC0 label, see above | recordings of a real unit | see Cost | **used** |

The CPU decision for the circuit models is an inference. Nobody measured them on a phone. A phone core is
slower than an M5 Max core. With an assumed factor of 2 or more, a Lemus kit at 14 % there is above 25 % on a
Pixel 8 Pro. A build of its
`tr808bench` for the phone settles this. AGPL-3.0 code can join this GPL-3.0 project; `native/synths/va/mono`
already does.

## Other machines

| Machine | Found | Decision |
|---|---|---|
| TR-909 | a [Lemus model](https://github.com/lemus-dev/lemus), AGPL-3.0, "about 43 % of one core of an Apple M5 Max" | not included: CPU. No statement by 909 owners that it is close was found |
| TR-606 | a Lemus model, AGPL-3.0 (its plugin needs the CPU's ROM for all functions); no first-party CC0 recordings found | not evaluated |
| CR-78 | [recordings marked public domain](https://github.com/oramics/sampled/tree/master/DM/CR-78); who recorded them is not clear | not included |
| LinnDrum | its sounds are the data of its ROMs (not verified) | not included |
