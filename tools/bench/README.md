# pt-bench

pt-bench drives the real engine through `processLiveBlock`: 48 kHz, 256 frames, deadline 5.333 ms.
It times each block. Note scheduling is outside the timed region.

## Loads

| load | content | use |
|---|---|---|
| standard | 8 tracks sound all the time: 3 looped samplers (low-pass, drive, LFO on cutoff), 3 FM (6 operators), 2 MACRO (CSAW, SWRM). Reverb algo 0, synced delay, delay-to-reverb send, 3-band master EQ, OTT, limiter pre-gain. One note per track every 4 steps at 128 BPM. | the gate |
| heavy | standard, plus 4-note chords on sampler and MACRO tracks, an EQ per instrument, Dragonfly reverb (algo 2) | report only |

Not in either load: SoundFont voices (the repository has no `.sf2` file), tables, metronome, UI
drawing, the audio driver.

A run is invalid if the output is silent or non-finite, or if fewer than 7.5 voices sound on average.

## Run on a Pixel 8 Pro

1. Download the artifact `bench-android` from a CI run. Unzip it. It holds `pt-bench-arm64`.
2. Put the file in the phone's `Download` folder.
3. In Termux:

```sh
termux-setup-storage
cp ~/storage/downloads/pt-bench-arm64 ~/
chmod +x ~/pt-bench-arm64
termux-wake-lock
~/pt-bench-arm64 --paced --json ~/storage/downloads/phone.json
```

Keep Termux on screen. Do not charge the phone. The run takes about 6 minutes (2 loads x 5 runs x
32 s).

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
