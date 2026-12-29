# POLY: Roland Juno-106 voice

`engine.cpp` implements `synth::va::Voice` and `poly_engine()`. The sound source is Ultramaster KR-106.

## Source

| Item | Value |
|---|---|
| Project | Ultramaster KR-106 |
| URL | https://github.com/kayrockscreenprinting/ultramaster_kr106 |
| Commit | `bc15caee5843ab238a25d0969e68d57db2b1615f` |
| Licence | GPL-3.0 (the `LICENSE` file of the project) |
| Copyright | Karl LaRocca and the authors in the `AUTHORS` file of the project |
| Resampler coefficients | the same as Laurent de Soras' HIIR library (WTFPL), as `KR106Resampler.h` states |

## Scan

The task orchestrator scanned this commit on the host: ClamAV 1.5.5, database of 2026-12-29,
3628216 signatures, 3700 files of five repositories, 0 infected. The porting sandbox has no ClamAV
database. It did not scan the files again. It ran no code from the source.

## Copied files

The files in `kr106/` have no changes. SHA-256 of the originals (in `Source/DSP/`):

| File | SHA-256 |
|---|---|
| `J106DACHzTable.h` | `bb26d629d7b3ef78112e4fe8a56b4e205de068343c3db708851dd331dddd6731` |
| `KR106ADSR.h` | `fddfa7ace773a8a3d035b5e28f73665cdebd7ee44d28ae970aeff4442980c02a` |
| `KR106LFO.h` | `797aa1fba6bc2e8b85b26833353044ea505882ea8e7dfdb1e0aee6c14b6e6058` |
| `KR106Noise.h` | `9c9df173ed66ec5434e4bdbef55523bf5fc3a248da5cad76a851fd7891f95936` |
| `KR106Oscillators.h` | `33dd773812cb790165ceff002e64a405a183d63db8d972c066d705ec3aa5be95` |
| `KR106Resampler.h` | `14a71c458bf236d937dc03333558eddc64d67a0fba5ab44bf4cf4a29c8d5d25f` |
| `KR106VCA.h` | `fd257b95762a1e214321dadceeca19fce7db461d9f57592b286070c144e3e575` |
| `KR106VCF_OPTIMIZED.h` | `7aa3edf5b1820428d57e8122be114d733c75af4e5dd8e2b4ca3be8c8acf31760` |
| `KR106VcfFreqJ106.h` | `2ba8bc21cff5221a68ab4b019701a704570c0264d1e25971219c296b4ff84195` |
| `KR106_HPF.h` | `a4f3b56c92ae6f143d1b86b791142c4877cd3877d02cd5959bd0292080f18182` |

`engine.cpp` also holds code from two files that are not copied:

| Original | SHA-256 | Parts in `engine.cpp` |
|---|---|---|
| `KR106Voice.h` | `995a6e1ebb16d013da112fb365f916925a10d18f35d7078863d2aa49101cc03b` | DCO LFO, sub and noise level curves; component tolerances of voice 0; DC blockers; J106 signal path |
| `KR106_DSP.h` | `fcc6120279061166ba47d363da0b4b7196b3bc2cd08dc7a3a7b3893674a5f7bf` | HPF switch (J106 positions); LFO clock; mix low-pass; decimator; post-VCA low-pass |

## Data from the CPU ROM

The owner accepted these tables. No factory patch bank is copied.

| Data | File | Origin, as the source states it |
|---|---|---|
| `kLfoSpeedTbl`, 128 x 16 bit | `kr106/KR106LFO.h` | **Copied from the CPU ROM**, byte-exact (table `0C60_lfoSpeedTbl`) |
| `kDecRelTable`, 128 x 16 bit (envelope) | `kr106/KR106ADSR.h` | **Derived from the CPU ROM**: generated code that reproduces table `0D60_envDecRelTbl` |
| Attack increments (envelope, LFO delay) | `kr106/KR106ADSR.h` | Curve fit to ROM table `0B60_envAtkTbl`; 5 of 128 entries differ by 1 |
| `kLfoRampTable`, 8 x 16 bit | `kr106/KR106LFO.h` | ROM table `0B30_LfoDelayRampTbl`; the source calls it clean-room |
| DCO LFO depth curve | `engine.cpp` | Curve fit to ROM table `0A80`; no table data |

`kV4Hz` (`J106DACHzTable.h`) and `kVCATableHW` (`KR106VCA.h`) are measurements of hardware.
The upstream headers also hold Juno-6 and Juno-60 code and tables. POLY does not use them.

## Parameters

| Name | Function |
|---|---|
| SWITCH | High digit: HPF 0 bass boost, 1 flat, 2 236 Hz, 3 754 Hz. Low digit: waveform 0..7; add 8 for VCA gate mode |
| | Waveforms: 0 saw, 1 pulse, 2 saw+pulse, 3 pulse/LFO PWM, 4 saw+pulse/LFO PWM, 5 pulse/ENV PWM, 6 saw+pulse/ENV PWM, 7 none |
| PWM, SUB, NOISE | DCO. SUB 00 switches the sub oscillator off |
| CUTOFF, RESO, ENV, LFOVCF, KYBD | VCF. ENV: 80 is zero, above opens, below closes |
| ATK, DEC, SUS, REL | ADSR |
| RATE, DELAY, LFODCO | LFO |
| DEC, REL, RATE | 00..7F, the steps of the instrument's own sliders |

## Differences from KR-106

| Item | KR-106 | POLY |
|---|---|---|
| Voices | 6 to 10, one shared LFO, noise source and HPF | one a note, up to 4 for a chord (CHD), each with its own LFO, noise source and HPF. Notes that start together have LFOs and noise in step; strummed notes do not |
| Settings | polyBLEP oscillators, 2x oversampling (defaults); 1x and 4x, wavetable also | the defaults only |
| Models | Juno-6, 60, 106 | 106 |
| Output gain | master volume | fixed 0.5 |
| VCA level slider (patch volume, -10 to +10 dB) | yes | fixed at 0 dB; the tracker has volume |
| Velocity | ignored by default; square-root curve when on | square-root curve |
| LFO delay | restarts when all keys were up | restarts on each note that is not legato |
| Idle filter | runs between notes (self-oscillation continues) | stops when the voice is finished; its state stays |
| End of a note | the voice runs on | finished when the VCA is closed and the output is below -80 dB, 2 s at most |
| Hum and floor noise | about -68 dB | none |
| Chorus, arpeggiator, portamento, bender, unison drift | yes | none; the tracker has its own effects and slides |
