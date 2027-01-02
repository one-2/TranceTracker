# MONO: a Roland SH-101

The sound engine in `mz101/` is from Mz101 by Simon Moscrop. `engine.cpp` is ours. Not affiliated with Roland.
Roland and SH-101 are trademarks of their owner.

## Source

| | |
|---|---|
| Repository | https://github.com/simozzer/Mz101 |
| Commit | `b0449e7c54090b9a89dc787fd3b3c5334a34ba7c` |
| Licence | AGPL-3.0 (`mz101/LICENSE`). The README and the file headers say "v3" and no "or later". |
| Copied from | `Source/SH101/`, by way of https://github.com/one-2/trance-mono (branch `feat/measure`, `src/mz101/`) |
| Malware scan | ClamAV 1.5.5, database of 2026-12-29, 0 infected. The orchestrator ran it on the host, on this commit. |

Not copied: the plugin, the editor, the presets, the installers, the build files, the tests, `Sync.h`.

| File | Changed | SHA-256 of the original |
|---|---|---|
| `mz101/LICENSE` (the repo's root `LICENSE`) | no | `0d96a4ff68ad6d4b6f1f30f713b18d5184912ba8dd389f86aa7710db079abcb0` |
| `mz101/Dsp.h` | yes | `e48e812ca9722775cf51bebcb553535267b38ccb082e98389210533dffa75cb6` |
| `mz101/Decimator.h` | yes | `2758b782b580ef67b3abe63a4615f9350323f0d4f84169748d07ddfdb26e5ed0` |
| `mz101/Envelope.h` | no | `c63d81b139e589ecc8585704a5e6a7ff189d4b3c64d2678f25c14fc3ca0cdbaa` |
| `mz101/Lfo.h` | no | `2660982b46a3f935676dd9e2ffb88d9091cc908057d05d43eb397ebca8153c07` |
| `mz101/Settings.h` | no | `44da42ce098cdf28ff41f2795869471a12a36be4d7d7ca976b16341ac85657dd` |
| `mz101/Vco.h` | no | `3342cf738d6235de8cd356d0445074159d4d050812af7ba33bffa908caffc4d6` |
| `mz101/Vcf.h` | no | `27265492892ca1db1f3ecb2c3f3f851442712d722f4c06804417e9f5bc889b9e` |
| `mz101/Engine.h` | yes | `173ed6930f68c40898ad31f00772bf3ef2183aeb1dcfa6f5e96698916bd32f42` |
| `mz101/Engine.cpp` | yes | `1b0840746fc3a8850a1659903f32282a85a30b3feeac384b640c066197f76af7` |

## Changes to the copied files

- `Decimator.h`: `clear()` added, so that a reset does not allocate.
- `Decimator.h` (2027-01-02, #97): `output()` adds the taps into 16 sums, then adds the sums. The compiler
  can then use vector instructions. The order of additions differs: `docs/perf/audio-diff.md`.
- `Engine.h`, `Engine.cpp`: the CPU board is removed (key queue, 1.5 to 3.5 ms loop, arpeggiator, sequencer,
  host clock, MODULATOR sync). The gate and the pitch are driven directly. The pitch takes fractions, for slides
  and vibrato. `reset()`, `idle()`, `envelope()`, `state()`, `setState()` added. The arithmetic in `tick()` and
  `render()` is upstream's, except for `tanPrewarp` below.
- `Dsp.h`, `Engine.cpp` (2027-01-02, #101): the filter's prewarp uses `tanPrewarp()`, a ratio of two
  polynomials, instead of `std::tan`. Largest relative error 8.0e-7. Audio effect: `docs/perf/audio-diff.md`.
- RANDOM: a new step on each rise of the MODULATOR, without the CPU's delay.
- A legato note does not restart the envelope. Upstream restarts it in GATE+TRIG and LFO modes.
- The CPU loop also used the random generator, so noise and drift sequences differ from the plugin's.

## Why this model

The former model was lemus (`machines/sh101/core/`, commit `7620196b1ae21ed0f179adc2a16ab9a6f7aebb52`,
AGPL-3.0). It is a part-by-part circuit model and costs more: Mz101 was 2.20 times faster (GitHub arm64 VM,
n = 28125 blocks, 5 runs).

## Mapping

`engine.cpp` sets Mz101's sliders so that a byte means about what it meant with lemus. It does not change
Mz101's arithmetic. The laws are computed from the component values in the lemus source. They are not
recordings.

| Byte | Mapping |
|---|---|
| CUTOFF | the former pot's law, about 1.1 octaves under Mz101's own at the middle |
| KYBD | zero at note 36, as before |
| OSC, SUB, NOISE | the former mixer's currents: pulse 0.71, sub 0.54 (pulse sub 0.58), noise 0.61 rms of a full saw |
| level | a full saw peaks near -5 dBFS |
| ENV | up to 7.4 octaves |
| MOD above `80` | up to 5.6 octaves before, 3 now |
| LFO | 0.08 to 36 Hz before, 0.1 to 30 Hz now |
| ATTACK, DECAY, RELSE, PORTA | the former RC times. DECAY and RELSE stop at 10 s |

The values of the former model that `tools/tests/va_tests.cpp` checks come from the same computation.

## Differences from the former model

- The sound differs: the oscillator, the filter and the VCA are simpler models.
- MOD to the pitch is not matched. It is Mz101's: up to one octave.
- MOD to the cutoff stops at 3 octaves, from about `E4`.
- CUTOFF below about `1C` stays at 10 Hz when KYBD is `00`. At the top of CUTOFF with KYBD high, the value
  stops at 20 kHz.
- Level at high RESO is not matched.
- A long release rings longer. The former VCA closed at about 5 % of the envelope; Mz101's does not. At RELSE
  `FF` the voice reports finished after about 33 s (computed), against about 13 s.
- LFO trigger mode (SW `x2`, `x5`): each LFO cycle restarts the attack. The former model also released the
  envelope in the low half of the cycle.
- GATE+TRIG with AUTO glide: a second key without legato, while the first is down, does not glide.
- The LFO, the RANDOM wave and the noise source carry on from the track's last note. They do not run while no
  note sounds on the track.
- A note that follows one of the same instrument, still sounding on the track, plays on the same engine:
  the oscillator and the filter go on, and the envelope starts again from its level (not where the
  instrument has a VOL modulator). The first note, and a note after silence or KIL, starts a fresh engine.
  The former model reset its circuit at each note that was not legato.
- The voice reports finished when the gate is off, the ENV is down and the output stays under -90 dBFS for
  0.1 s.
- Oversampling is 4x up to 50 kHz and 2x up to 100 kHz (upstream's). The former model ran 2x.
- VOLUME is fixed, TRANSPOSE is M, RANGE 8', TUNE centred, the bender at rest.

## What AGPL-3.0 obliges

GPL-3.0 section 13 and AGPL-3.0 section 13 permit the two in one program. This is an engineering reading,
not legal advice.

- The files in `mz101/` stay AGPL-3.0. The rest of the tracker stays GPL-3.0-or-later.
- Every binary needs the AGPL text and these notices, and its complete corresponding source.
- Changed files say that they are changed, with a date (section 5a).
- AGPL section 13: a changed version that users use over a network must offer them its source. A build that
  runs wholly on the user's device, including a web build in the browser, is distributed, not used over a
  network (our reading). A service that renders audio on a server has this duty.
- The combination rests on GPL version 3. While this code is in it, the program cannot move to a later GPL
  alone.

## Parameters

| Name | 00 .. FF |
|---|---|
| OSC | first hex digit: saw level; second: pulse level |
| PW | 00..7F pulse width by hand; 80..BF by the LFO; C0..FF by the envelope |
| SUB | 00..54 one octave down, square; 55..A9 two down, square; AA..FF two down, pulse. Level rises in each band |
| NOISE | noise level |
| CUTOFF, RESO | cutoff, resonance |
| ENV, KYBD | envelope and keyboard amounts on the cutoff |
| MOD | 80 none; above: LFO to cutoff; below: LFO to pitch |
| LFO | LFO rate |
| ATTACK, DECAY, SUSTN, RELSE | the envelope |
| PORTA | 00 off; else the glide time, between overlapping notes (AUTO) |
| SW | first hex digit, LFO wave: 0 triangle, 1 square, 2 random, 3 noise. Second digit: 0 GATE+TRIG, 1 GATE, 2 LFO trigger; 3, 4, 5 the same with the VCA on GATE |
