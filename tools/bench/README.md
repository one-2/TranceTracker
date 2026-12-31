# pt-bench

pt-bench drives the real engine through `processLiveBlock`: 48 kHz, 256 frames, deadline 5.333 ms.
It times each block. Note scheduling is outside the timed region.

## Loads

| load | content | use |
|---|---|---|
| standard | 8 tracks sound all the time: 6 looped samplers (3 of them with low-pass, drive, LFO on cutoff), ACID, POLY. Reverb algo 0, synced delay, delay-to-reverb send, COMP bus on 3 samplers, CHORUS bus on POLY, 3-band master EQ, OTT, limiter pre-gain. One note per track every 4 steps at 128 BPM. | the gate |
| heavy | 3 samplers, 3 FM (6 operators), 2 MACRO (CSAW, SWRM), 4-note chords on sampler and MACRO tracks, an EQ per instrument, Dragonfly reverb (algo 2), delay, master chain | report only |

Not in either load: SoundFont voices (the repository has no `.sf2` file), tables, metronome, UI
drawing, the audio driver.

A load is invalid if the output is silent or non-finite, if fewer than 7.5 voices sound on average, or
if a send bus is silent.

`--load` takes `standard`, `heavy`, `parts`, `report` (heavy and parts) or `all` (the default). CI runs
`standard` for the gate, then `report` in a step that cannot fail the run.

## Parts

Each part is measured like a load: the same blocks, runs and statistics, with 4 s of warm-up. A part's
cost is its block mean minus the block mean of its baseline.

| baseline | content | parts measured against it |
|---|---|---|
| base-idle | no note | ACID, POLY, MONO, HOOVER, each with 1 voice and 8 voices, default parameters (HOOVER with L2 and L3 at FF, so the voice does not fall silent); POLY and HOOVER also with a four-note chord on each voice (`chord` rows) |
| base-source | one looped sampler voice, no effect | one send bus that the voice feeds: REVERB (each of 5 algorithms), DELAY (ping-pong, wobble), FILTER (LP, HP), COMP, CHORUS (I+II), FLANGER, PREAMP, BBD (default and TIME 00), MVERB (each unit) |

For MVERB, pt-bench first times every program of a unit for one second of noise, 3 times. The program
with the largest minimum is the one it measures. The row name holds its number and name.

The CPU guard's costs come from these rows: see `bus_cost` in `native/songcore/bus_fx.h`.

## Compare two builds

`compare.py` alternates two pt-bench programs and prints the median and the range of each. With
`--render` it compares the audio bytes of two `render_ptp` programs.

```sh
python3 tools/bench/compare.py --bench BASE/pt-bench HEAD/pt-bench
python3 tools/bench/compare.py --render BASE/render_ptp HEAD/render_ptp tools/tests/fixtures/*.ptp
```

The workflow `perf.yml` does this against `preview`, on branches `perf/**` and on demand. It never fails.
On demand, GitHub offers it only after the file is on the default branch.

## Run on a Pixel 8 Pro

1. Download the artifact `bench-android` from a CI run. Unzip it. It holds `pt-bench-arm64`.
2. Put the file in the phone's `Download` folder.
3. In Termux:

```sh
termux-setup-storage
cp ~/storage/downloads/pt-bench-arm64 ~/
chmod +x ~/pt-bench-arm64
termux-wake-lock
~/pt-bench-arm64 --load standard --paced --json ~/storage/downloads/phone.json
```

Keep Termux on screen. Do not charge the phone. The run takes about 3 minutes (5 runs x 32 s).

`--paced` sleeps between blocks, as the app does. Without it the CPU runs without pauses, as on the
CI VM. `--cpu N` pins the run to one core. Read the core classes with:

```sh
for c in /sys/devices/system/cpu/cpu[0-9]*; do echo "$c $(cat $c/cpufreq/cpuinfo_max_freq)"; done
```

Android chooses the core of the app's audio thread. Run once per core class to see the range.

## Update devices.json

1. Download the artifact `bench-vm` from the same CI run. It holds `vm.json`.
2. In the repository:

```sh
python3 tools/bench/evaluate.py calibrate vm.json phone.json
python3 tools/bench/evaluate.py check vm.json
```

`calibrate` sets `time_factor` = phone mean / VM mean, `basis` = `measured`, and writes the source.
Use `--paced` for the phone run. Commit `devices.json`.

## Budget

The gate is in `devices.json`: standard load on Pixel 8 Pro, mean <= 25 % and p99 <= 50 % of the
deadline. These two numbers are a choice, not a measurement. The worst block is reported and does not
fail the check, because a shared VM adds pauses of its own.
