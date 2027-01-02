# Speed of the four held changes (#95 #97 #101 #107)

Applied on 2027-01-02. The owner accepts the audio differences in `audio-diff.md` (#152).
#107 is for our copy of `tsf.h` only. Nothing goes upstream.

## Method

- `python3 docs/perf/speed-held/run.py 5461e09d HEAD`. Base: before the four changes. Head: with them.
- pt-bench, 48 kHz, 256 frames. One block lasts 5333 µs. Each run is 20 s of audio after 2 s of warm-up.
- Runs alternate base and head (AB BA). One core, n=12 runs a side. Value: median (min to max) of the runs.
- "ranges apart": no run of one side reaches a run of the other side.
- x86-64, 64 CPUs, gcc 13.3 and clang 18.1. Other work ran on the machine; load average 5 to 11.
- Phone flags: clang, the engine's `-ffast-math`, `-march=haswell`. This is not ARM. **No phone and no ARM is measured.**

| load | content |
|---|---|
| standard | pt-bench's gate load (`tools/bench/README.md`) |
| MONO x8 | 8 MONO voices |
| SoundFont song | `Factory.sf2` on 8 tracks, four-note chords, reverb, delay, master chain |
| CHORUS song | 8 sampler tracks that feed one CHORUS bus, reverb, delay, master chain |

## Measured
### gcc, desktop flags

| load | n | value | base µs | head µs | change of median | ranges |
|---|---|---|---|---|---|---|
| standard | 12 | mean | 147.8 (147.3 to 148.1) | 141.3 (141.1 to 141.9) | -4.4 % | apart |
| standard | 12 | p99 | 155.0 (154.0 to 155.7) | 147.3 (146.4 to 149.2) | -5.0 % | apart |
| MONO x8 | 12 | mean | 690.1 (689.3 to 696.5) | 512.8 (511.2 to 514.2) | -25.7 % | apart |
| MONO x8 | 12 | p99 | 699.6 (695.5 to 853.8) | 520.5 (517.3 to 523.9) | -25.6 % | apart |
| SoundFont song | 12 | mean | 67.8 (67.6 to 68.0) | 65.0 (64.9 to 65.6) | -4.0 % | apart |
| SoundFont song | 12 | p99 | 72.8 (72.3 to 73.6) | 70.0 (69.6 to 71.1) | -3.8 % | apart |
| CHORUS song | 12 | mean | 74.9 (74.7 to 75.5) | 68.4 (68.3 to 69.0) | -8.6 % | apart |
| CHORUS song | 12 | p99 | 80.4 (79.9 to 81.7) | 72.5 (72.1 to 73.1) | -9.9 % | apart |

### clang, phone flags (x86-64, not ARM)

| load | n | value | base µs | head µs | change of median | ranges |
|---|---|---|---|---|---|---|
| standard | 12 | mean | 133.3 (132.8 to 135.4) | 125.6 (125.2 to 129.0) | -5.8 % | apart |
| standard | 12 | p99 | 140.3 (139.3 to 191.2) | 132.1 (130.9 to 201.3) | -5.8 % | overlap |
| MONO x8 | 12 | mean | 845.3 (840.2 to 852.9) | 472.4 (468.4 to 478.2) | -44.1 % | apart |
| MONO x8 | 12 | p99 | 859.5 (852.3 to 1090.6) | 486.3 (475.6 to 691.1) | -43.4 % | apart |
| SoundFont song | 12 | mean | 57.9 (57.3 to 60.1) | 50.1 (49.6 to 51.2) | -13.5 % | apart |
| SoundFont song | 12 | p99 | 62.6 (61.1 to 115.6) | 54.9 (53.6 to 103.9) | -12.4 % | overlap |
| CHORUS song | 12 | mean | 63.3 (62.9 to 65.5) | 56.2 (55.7 to 61.2) | -11.3 % | apart |
| CHORUS song | 12 | p99 | 67.6 (66.7 to 137.7) | 60.2 (59.2 to 117.7) | -10.8 % | overlap |

## Bytes, measured

CI's flags (gcc): every comparison of `engine-tests.yml` gives the same bytes. No reference changes.

Extra checks that CI does not make (16-bit renders, n=1 each):

| comparison | gcc | phone flags |
|---|---|---|
| fixtures against upstream `7eb13e43`, 10 renders | same (CI) | same |
| `no_chord.ptp` against `3f372df4`, 3 renders | same (CI) | same |
| `chd_song.ptp` against `8719a7d9`, 3 renders | same (CI) | 1 same; 2 differ by 1 step in 27 and 28 samples |
| demo, before against after, 5 stem modes | 3 same | 2 same |
| 8-track SoundFont song of `audio-diff/loads.py`, full mix | same | differs |

Before the change, `chd_song.ptp` under phone flags has the bytes of `8719a7d9`.
