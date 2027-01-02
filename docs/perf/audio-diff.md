# What the four speed changes do to the sound (#152)

## Answer

- Demo song, fixtures, standard load: no change reaches the hearing criterion of section 5. No person listened.
- #95 and #107: only clang with `-ffast-math` (the phone flags) gives other bytes. Its SLP vectorizer is the cause.
- #97 changes the order of additions. #101 changes the tangent function. Both give other bytes in every build.
- The large engine numbers come from later stages that enlarge a very small difference. The MONO bass EQ enlarges it about 100 times. The float EQ has a rounding error of this size before the change.
- Two exceptions can reach the criterion: extreme strip settings (CRUSH 0F, three +12 dB bells at 20 Hz), and #101 on a MONO patch with very high resonance. A one-float-step change of the old code moves such patches as much.

Labels: M = measured, I = inferred, A = assumed. Levels are dBFS. Differences are "after minus before". Float export samples, before 16-bit.
Renders repeat byte for byte (M, demo, n=2), so each number is one render with spread 0.
Builds: gcc 13.3 and clang 18.1 on x86-64. **Phone flags** = clang, `-ffast-math` on the engine target, multiply-add on (`-march=haswell`). This is not ARM.
**ARM is not tested**: no cross toolchain, no emulator. Android `libm` is not tested.

## 1. The source change

| change | what the source does |
|---|---|
| #95 | The chorus computed noise, clicks and mains ripple, then multiplied them by 0. The patch skips these blocks when the multiplier is 0. The engine sets all multipliers to 0 and never changes them. |
| #97 | The MONO decimator added its filter taps one after the other into one float. The patch adds them into 16 floats, then adds the 16. |
| #101 | The MONO filter called `tan` once per oversampled sample. The patch uses a ratio of two polynomials. Largest relative error 8.0e-7 (`tanf`: 7.3e-8), n=2,000,000 points from 0 to 0.35 pi. |
| #107 | The SoundFont voice loop tested loop end, sample end and fade on each sample. The patch counts the samples that are far from all three, and renders them in a loop without tests. |

## 2. The compiler

Largest difference of the changed part alone. "0" = same bytes. "mul-add" = `-march=haswell`. "off" = `-ffp-contract=off`.

| change, input, n samples | compiler | plain, plain off | mul-add, off | fast, fast off | mul-add fast, off |
|---|---|---|---|---|---|
| #95 chorus, 3 modes x 3 inputs, 8.6e6 | gcc | 0, 0 | 0, 0 | 0, 0 | 0, 0 |
| | clang | 0, 0 | 0, 0 | 2.4e-7, 2.4e-7 | **2.5e-5**, 2.4e-7 |
| #97 voice, 5 presets, 2.4e6 | both | 8.9e-7 | 8.9e-7 | 8.9e-7 | 8.9e-7 |
| #97 voice, 400 random settings, 3.8e7 | both | 2.3e-6 | 2.0e-6, 2.3e-6 | 2.3e-6 | 2.0e-6, 2.3e-6 |
| #101 voice, 5 presets | both | 5.5e-6 | 4.2e-6, 5.5e-6 | 5.5e-6 | 4.2e-6, 5.5e-6 |
| #101 voice, 400 random settings | both | 1.38 | 1.53, 1.38 | 1.38 | 1.53, 1.38 |
| #107 all presets x 6 keys, 2.7e6 | gcc | 0, 0 | 0, 0 | 9e-16, 9e-16 (2 samples) | 0, 9e-16 |
| | clang | 0, 0 | 0, 0 | 3.0e-8, 3.0e-8 | 3.0e-8, 3.0e-8 |

| change | cause | evidence (M) |
|---|---|---|
| #95 | clang SLP vectorizer under `-ffast-math`. Multiply-add makes the result 100 times larger. | `-fno-slp-vectorize` gives 0. `-fno-reciprocal-math` gives 0. `-fno-vectorize` (loops) still differs. |
| #107 | clang SLP vectorizer under `-ffast-math`. | `-fno-slp-vectorize` gives 0. `-fno-associative-math` gives 0. `-fno-vectorize` still differs. |
| #97 | Order of the additions (the source). | All flags differ. x86: old loop adds scalars, new loop adds 4 at once. aarch64 assembly (clang): old loop multiplies, then adds in order; new loop uses fused multiply-add. |
| #101 | Another function (the source). | gcc and clang give the same numbers. |

I did not find which statement the SLP vectorizer rearranges in #95 and #107.

## 3. The causal chain

First differing sample (index in that tap), its size, then the largest difference at each stage.

| change, material | stages |
|---|---|
| #95 standard load, phone | chorus in 0 → chorus out, sample 19893, 1.5e-11, max 8.0e-6 → dry and sends 0 → premaster 7.4e-6 → **master EQ 1.4e-4** → OTT 9.2e-5 → limiter out 4.8e-5 |
| #97 demo MONO alone, gcc | filter 0 → decimator, sample 4, 4e-22, max 5.1e-7 → DC blocker 6.9e-7 → voice 6.0e-7 → **instrument EQ 7.0e-5** → master 7.0e-5 → out 5.8e-5 |
| #101 demo MONO alone, gcc | `g`, sample 0, 5.8e-11, max 4.7e-10 → filter 8.3e-7 → decimator 7.5e-7 → DC blocker 1.0e-6 → voice 8.1e-7 → **instrument EQ 6.5e-5** → out 5.4e-5 |
| #107 demo strings alone, phone | TSF out, sample 3, 1.2e-10, max 6.0e-8 → instrument chain 8.9e-8 → chorus 1.2e-7 → reverb 1.2e-7 → out 1.5e-7 |

| stage type | what the difference does (M unless marked) |
|---|---|
| Float EQ at low frequency (feedback) | Grows. Each input gives another rounding sequence. |
| Reverb, chorus, OTT, limiter | Stays within a factor of 3. |
| MONO filter with very high resonance | Can grow to the size of the signal (#101 only, table below). |
| MONO voice sleep decision | Same in 64445 of 64445 blocks (#97, #101). |
| Random state | #97: filter input and output are the same, so the noise calls are the same. #95: muted noise generators stand still (I: no effect while muted). |
| Time | RMS per quarter of the demo stays level: #97 3.1e-6 to 4.8e-6. The last 2 s are 0 (#95, #97, #101). It does not accumulate. |

### #97: why 1e-6 in the voice gives 3.7e-3 in the engine

Demo MONO part alone, gcc. Only the strip setting changes. The voice difference is 6.0e-7 in each row.

| instrument strip | out, max | factor |
|---|---|---|
| no EQ / low cut only / resonant low-pass | 3.4e-7 to 7.2e-7 | 1 |
| DRIVE FF, no EQ | 2.9e-6 | 5 |
| as in the demo (low cut + bell) | 5.8e-5 | 97 |
| bell at 20 Hz, +12 dB, high Q | 6.9e-4 | 1150 |
| three such bells | 5.1e-3 | 8600 |
| CRUSH 0F, no EQ | 0.29 (6 samples of 3.3e7) | — |

Proof for the EQ (demo bell, 220,500 samples of the voice): in float64 the EQ gives 5.1e-7 difference. In float32, as in the engine, 6.4e-5.
The float32 EQ of the **old** code is already 8.7e-5 from the float64 result.
CRUSH rounds to steps. A very small difference can move one sample across a step.
Ruled out: sleep decision, noise state, master chain (factor 1), sends (MONO has none in the demo).
I do not have the project that gave 3.7e-3. The test that settles it: run `taps.py` on that project.

### #101: the 1.38 case

400 random MONO settings, 2 s each. Each row compares with the old code, gcc, no multiply-add.

| compared | differ > 1e-3 | > 0.1 | largest | level change, max | patches with a third-octave band > 1 dB |
|---|---|---|---|---|---|
| #101 patch | 26 | 9 | 1.38 | 0.16 dB | 2 (max 9.3 dB) |
| old code with multiply-add (as a phone builds it) | 29 | 11 | 1.53 | 0.27 dB | 3 (max 9.3 dB) |
| old code, `g` moved one float step | 27 | 10 | 1.38 | 0.21 dB | 1 (max 9.3 dB) |
| #97 patch | 0 | 0 | 2.3e-6 | 0.00 dB | 0 |

The large cases have high RESO (median byte 247, others 121). I: the self-oscillation changes phase. These patches have no stable waveform at this precision.

## 4. The output

"Step" = largest jump between two samples (click test): difference / music. "Band" = third-octave band where difference over music is highest, over the whole render. Loudness change is 0.006 LU or less in all rows.

| change, material | n frames | peak | RMS | music RMS | band: dB under music | seconds that differ | step | RMS L / R |
|---|---|---|---|---|---|---|---|---|
| #95 demo, phone | 1.7e7 | -112 | -163 | -14 | 20 kHz: 127 | 254/382 | -117/-6 | -163/-163 |
| #95 standard load, phone | 5.8e5 | -86 | -102 | -13 | 25 Hz: 66 | 12/12 | -94/-8 | -101/-103 |
| #95 chorus alone, phone | 4.3e6 | -92 | -137 | -13 | 160 Hz: 103 | 88/90 | -95/+2 | -137/-136 |
| #97 demo, gcc | 1.7e7 | -85 | -108 | -14 | 25 Hz: 69 | 288/382 | -101/-6 | -108/-108 |
| #97 demo, phone | 1.7e7 | -88 | -110 | -14 | 25 Hz: 71 | 288/382 | -103/-6 | -110/-110 |
| #97 MONO alone | 1.7e7 | -85 | -107 | -22 | 630 Hz: 62 | 350/380 | -120/-33 | -107/-107 |
| #97 MONO + 3 bells | 1.7e7 | -46 | -59 | -24 | 25 Hz: 32 | 350/380 | -97/-33 | -59/-59 |
| #101 demo, gcc | 1.7e7 | -86 | -108 | -14 | 25 Hz: 69 | 288/382 | -100/-6 | -108/-108 |
| #101 demo, phone | 1.7e7 | -89 | -110 | -14 | 25 Hz: 71 | 288/382 | -103/-6 | -110/-110 |
| #101 MONO alone | 1.7e7 | -85 | -107 | -22 | 630 Hz: 62 | 350/380 | -121/-33 | -107/-107 |
| #101 400 random settings (mono) | 3.8e7 | +3 | -34 | -17 | 6.3 kHz: 6 | 800/800 | +5/+6 | — |
| #107 demo, phone | 1.7e7 | -135 | -165 | -14 | 20 kHz: 122 | 186/382 | -134/-6 | -165/-165 |
| #107 8 SoundFont tracks, phone | 1.7e6 | -131 | -152 | -14 | 13 kHz: 84 | 38/38 | -129/-23 | -153/-152 |
| #107 same + demo bell EQ | 1.7e6 | -83 | -101 | -14 | 25 Hz: 52 | 38/38 | -107/-23 | -101/-101 |
| #107 same + 3 bells | 1.7e6 | -41 | -55 | -14 | 25 Hz: 15 | 38/38 | -60/-23 | -53/-59 |

The two fixtures use only FM and MACRO: same bytes in all builds. gcc and clang without phone flags: #95 and #107 give the same bytes on every render.
Ticket numbers: standard load #95, ticket 6.6e-5, here 4.8e-5. SoundFont song #107, ticket 8.2e-4: I do not have that song; here 3e-7 without EQ, 7e-5 to 9e-3 with EQ.

## 5. Can a person hear it

A: a full-scale sine plays at 100 dB SPL (loud). A: threshold in quiet from Terhardt's formula, not checked against its source.
A: a difference 20 dB or more under the music of the same band is masked. "Flag" = a band in a 0.19 s frame that is above the threshold **and** above that mask.

| case | RMS against 16-bit noise (-101) | nearest to threshold | flags | verdict (I) |
|---|---|---|---|---|
| #95 standard load, phone | 0.6 dB under | 17 dB under | 0 | not audible |
| #97 demo | 7 dB under | 23 dB under | 0 | not audible |
| #101 demo | 7 dB under | 19 dB under | 0 | not audible |
| #107 demo, phone | 64 dB under | 59 dB under | 0 | not audible |
| #97, #101 MONO + 3 bells | 42 dB over | 6 dB under | 0 | not audible at this level; louder playback can change this |
| #97, #101 CRUSH 0F | — (6 samples) | 46 dB over | 21, 28 | I do not know. One crusher edge moves by one sample. Test: ABX listening. |
| #107 same + 3 bells | 46 dB over | 28 dB over | 5 | possibly audible |
| #101 high-resonance patches | 67 dB over | over | 995 | the waveform differs; two builds of the old code differ as much (section 3) |

A 16-bit export of the demo changes by 1 step in: #95 592, #97 2.3e6, #101 2.3e6, #107 1483 of 3.4e7 samples.

## Files

- Run all: `sh docs/perf/audio-diff/run.sh` from the repo root. Scripts and the four patches are in `audio-diff/`. The report changed no product code. The four patches are applied since 2027-01-02 (`speed-held.md`): to run the scripts again, use a tree before that.
- Clips and plots (not committed): `agent-out/audio-diff/`. Per change: before, after, difference (gain in the file name) and a PNG. The #97 and #101 clips are the desktop demo, #95 the standard load, #107 the phone demo.
- Also there: the worst #101 setting, and the one-float-step control (2 s each).
