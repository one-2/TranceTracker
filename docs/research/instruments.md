# Built-in synth instruments: research

## Owner decision, 2026-12-29 (overrides the picks below)

"If the 909 or any other instrument is expected to be unfaithful we should not include it and remove it and return to soundfonts or samples for those instead is fine"

| Instrument | Decision |
|---|---|
| 303 (Open303), Juno-106 (KR-106) | Build |
| SH-101, 909, M1, JD-800, Proteus | SoundFont or samples |
| Alpha Juno, Oberheim | Removed |

## Answer

| Instrument | Take | License | ROM or samples |
|---|---|---|---|
| TB-303 | Open303 (original repository) | MIT | none |
| SH-101 | Mz101 `Source/SH101` | AGPL-3.0 | none |
| Juno-106 | Ultramaster KR-106 voice | GPL-3.0 | no ROM file. The 106 mode holds data taken from the CPU ROM |
| Replacement 1: TR-909 | Plaits drum models | MIT | none. Hats are not a true 909 |
| Replacement 2: Oberheim | OB-Xd / OB-Xf voice | GPL-3.0(-or-later) | none |
| Replacement 3: Alpha Juno | new voice on the KR-106 parts | GPL-3.0 | none. **Frankfurt evidence: none found** |

Order of work: 909 drums, TB-303, SH-101, Juno-106, Alpha Juno, Oberheim.

## How to read this

- **Measured**: I read it in the repository at the commit given. Line counts are `wc -l`, with comments.
- **Reported**: a web search summary says it. I did not open the page (page fetch was not permitted here).
- **Inferred** / **Assumed**: my judgement.
- Nothing was compiled, run or listened to. CPU load is not measured for any candidate.

## Fit in this tracker

- The tracker has 8 tracks (`POOL_TRACKS`, measured). One synth voice per track is at most 8 voices (inferred).
- FM notes already make one mono signal that goes through the sampler voice chain (`native/synths/fm.h`, measured). A new synth can do the same (inferred).
- A stereo chorus (Juno, Alpha Juno) does not fit a mono voice. Put it on a send or an insert effect (inferred).
- MACRO already has `KICK` (808 bass drum), `SNAR` (808 snare) and `CYMB` (cymbal noise) from Braids (`native/ui/macro_model_text.h`, measured). So an 808 is not proposed.

## 1. TB-303, SH-101, Juno-106

No candidate core needs JUCE, except as noted. All are C++.

| Candidate | Commit | License, GPL-3.0 compatible | Data needed | DSP size (measured) | Mono voice on the handheld (inferred) |
|---|---|---|---|---|---|
| [Open303](https://github.com/RobinSchmidt/Open303) `Source/DSPCode` | `313bf0d9ade7c1dcb6b3a74f5ea1780a29d70074` | MIT, yes | none | 3982 lines (the classes a voice needs, with FFT and filters) | Probably. Uses `double` and 4x oversampling |
| [JC-303](https://github.com/midilab/jc303) | `93bf58fe7da7eec9571d6fe47cdf5d6cc995de98` | GPL-3.0 project; `rosic_*` MIT; some `dfl_*` AGPL-3.0-or-later | none for the 303 core | more than Open303 | Same core. JUCE plugin |
| [Mz101](https://github.com/simozzer/Mz101) `Source/SH101` | `b0449e7c54090b9a89dc787fd3b3c5334a34ba7c` | AGPL-3.0, yes with a condition | none | 1669 lines; VCO, VCF, envelope, LFO are 448 | Probably. 4x oversampling at 44.1/48 kHz |
| [Donald SH1010](https://github.com/Michi71/Donald_SH1010) `engine/` | `7f7fc9c1b312f114e5bb154a49828df0ca4ec54f` | AGPL-3.0, yes with a condition | none seen | 3752 lines | I do not know. Much more than an SH-101 |
| [KR-106](https://github.com/kayrockscreenprinting/ultramaster_kr106) `Source/DSP` | `bc15caee5843ab238a25d0969e68d57db2b1615f` | GPL-3.0 (I saw no "or later"), yes | tables in the source | 8668 lines in the folder; about 3300 for the voice | Probably, at 1x or 2x oversampling. Default is 4x |
| [schollz/juno-60](https://github.com/schollz/juno-60) | `98d8add0a456c8ca4f77af415e74696a1f1d8693` | GPL-3.0-or-later (reported), yes | not checked | not checked | Not checked. SuperCollider plugin, Juno-60 |

Notes for the port:

- **Open303.** Take the original, not the JC-303 copy. This avoids the AGPL files. `rosic_Open303` keeps held notes in a `std::list`, which allocates. Do not use its note handling on the audio thread. Its wavetables are members: 2 x 12 x 2052 `double`, about 394 KB per instance (computed). Make instances at load time.
- **SH-101.** AGPL-3.0 can be linked with GPL-3.0-or-later (section 13 of both). The AGPL part keeps its network clause. The owner must accept this. The GPL-only way is to build the SH-101 from the KR-106 filter and oscillators, because both machines use the IR3109 filter. That is new voicing work. Take `Vco.h`, `Vcf.h`, `Envelope.h`, `Lfo.h` and `Decimator.h`; leave the sequencer and CPU model in `Engine.cpp`.
- **Juno-106.** `KR106ADSR.h` says its digital envelope follows the Juno-106 CPU ROM and cites [j106roms](https://github.com/ErroneousBosh/j106roms) as the data source. No ROM file is needed. If "avoid ROMs" also means "no data from a ROM", use only the analog (Juno-60) envelope and filter curves. `J106DACHzTable.h` is measured hardware data, not ROM. `KR106Chorus.h` and `KR106_DSP.h` use `std::vector`: size buffers at load time.
- Other SH-101 hit: [tal-bassline-101](https://github.com/mayabui/tal-bassline-101) is reported as Rust with an unclear license. I did not open it. Do not use it without a check.

## 2. Replacements for M1, JD-800, Proteus

### Evidence (all reported, none opened)

| Instrument | Evidence | Strength |
|---|---|---|
| TR-909 | Jam El Mar of Jam & Spoon (Frankfurt) says the 909 was important for their sound ([Bonedo interview](https://www.bonedo.de/artikel/gear-chat-jam-el-mar-im-interview/)). Hardfloor, on the Frankfurt label Harthouse, name it for drums ([Fazemag](https://www.fazemag.de/im-studio-mit-hardfloor/)) | Strong for Jam & Spoon. The statements are made years later |
| Oberheim | Jam El Mar says an Oberheim Xpander made the sounds of "Stella" (1992) and the "Age Of Love" remix ([15questions](https://www.15questions.net/interview/fifteen-questions-interview-jam-el-mar/)) | Strong for two records. It is an Xpander, not the OB-X that OB-Xd models |
| Juno-106 (already on the list) | Oliver Lieb names it as a favorite ([Chaos Control](https://chaoscontrol.com/spice-lab/)) | Medium. One producer |
| Alpha Juno | The "hoover" sound comes from its "What the" patch ([Wikipedia](https://en.wikipedia.org/wiki/Hoover_sound)). The early records named are not from Frankfurt | **None for Frankfurt.** Typical of early 1990s rave |

Jam El Mar also names the Roland System 700 for kick drums. I did not look for an open-source System 700.

Alpha Juno is the third choice because it has a ROM-free base and reuses Juno code, not because of Frankfurt evidence. The owner can drop it. I did not find a third instrument with both good Frankfurt evidence and a ROM-free engine that the tracker does not have.

### Engines

| Candidate | Commit | License, compatible | Data needed | DSP size (measured) | Notes |
|---|---|---|---|---|---|
| [Plaits drums](https://github.com/pichenettes/eurorack/tree/master/plaits/dsp/drums) | `f4cfa7697095a28d292bff758beb51deb49b5a86` | MIT, yes | none | 1107 lines | `synthetic_bass_drum` calls itself "909-ish". `synthetic_snare_drum` uses values from 909 schematics. `hi_hat` is an 808 model. Needs stmlib, which is in `native/vendor/braids` |
| [DaisySP drums](https://github.com/daisyaudio/DaisySP/tree/master/Source/Drums) | `2c72eaf9eac5fc0dca1919d65d606da907832618` | MIT (`hihat.h` header), yes | none | not counted | A port of the Plaits models. The tracker's DaisySP copy does not have this folder |
| [OB-Xd original](https://github.com/2DaT/Obxd) `Source/Engine` | `5f8fb31c95d33c5ff1b2672f02efeaf9805c3ea4` | GPL-3.0, yes | BLEP table in source | not counted | Engine headers include the plugin processor (JUCE). Last push 2014 |
| [OB-Xf](https://github.com/surge-synthesizer/OB-Xf) `src/engine` | `d82d542ba13e277281c0ce166281767e3e14ebcc` | GPL-3.0-or-later, yes | BLEP table in source | 9694 lines | Maintained. SIMD four-voice code and some JUCE use. Harder to cut to one voice (inferred) |
| [reales/OB-Xd](https://github.com/reales/OB-Xd) | `3755925469c3a5917935797c65ddb7ec411baabe` | freeware, **no source now** | - | - | Do not use |
| [alphaOsc](https://github.com/ErroneousBosh/alphaOsc) | `c0452d4de05472f42872a3cc4ac5c421275f2703` | ISC, yes | none | 333 lines | Oscillator only. Its README says it aliases |
| [OpenAM-AlphaJuno2](https://github.com/alanmarcero/OpenAM-AlphaJuno2) | `134c919ce36357bcecd0ec8eb10e8a71c84f55f2` | AGPL-3.0 project; engine files MPL-2.0 | optional ROM; has a no-ROM mode | 1302 lines (standalone engine and analog part) | The no-ROM engine includes `Aj2Board.h`. Comments say values are fitted to the ROM. Use as a reference |
| [June-21](https://github.com/mikerodd/june-21) | `b46c09a0548cdbe1d23089c9406f3c67d4a83fb0` | GPL-3.0, yes | none seen | not counted | Csound. Reference only |

For the Oberheim, start from the 2014 original: it is scalar code (inferred from the file list; I did not read it all). Take later fixes from OB-Xf by hand.

### 909 hats and cymbals

The real 909 plays 6-bit samples for hi-hats, crash and ride ([Wikipedia](https://en.wikipedia.org/wiki/Roland_TR-909), reported). The other sounds are analog.

The way without samples: synthesize them from metallic noise (six square waves, filter, envelope), as in Plaits `hi_hat`, and tune by ear. It sounds like an 808 relative, not like a 909. A user who wants the real hats can load their own samples in a SAMPLER instrument.

These projects ship sample files, so they do not meet "no samples" as they are: [andremichelle/tr-909](https://github.com/andremichelle/tr-909) (`.raw`), [ReplicantTr8s](https://github.com/DanimanX/ReplicantTr8s) (`.wav`), [nuovo](https://github.com/L-A-Marchetti/nuovo) (`.WAV`). I found no dedicated open-source C++ 909 engine without samples. My search was short.

## 3. Integration order

Smallest effort first (inferred from size and from how much must be cut away).

1. **909 kick, snare, hats** (Plaits). Small, stmlib is present. It proves the new instrument type, its parameters and the project file fields.
2. **TB-303** (Open303). Self-contained. Needs slide and accent mapped to tracker commands. Append effect codes.
3. **SH-101** (Mz101 blocks), if the owner accepts AGPL. If not, do step 4 first and build the SH-101 on its parts.
4. **Juno-106** (KR-106 voice), then the chorus as an effect.
5. **Alpha Juno** (KR-106 parts, alphaOsc waveforms), if wanted.
6. **Oberheim** (OB-Xd). Most parameters, most UI work.

Before step 2, add a CI benchmark that renders 8 voices and reports time per second of audio. A CI x86 result does not show handheld load. Only a run on the 1.2 GHz device settles that.

## Not checked

- Sound quality of any candidate.
- CPU and memory use on any device.
- Every web page. I used search summaries only.
- Third-party code inside each repository, file by file.
- Trademark use of the machine names in the UI. Names such as "ACID" or "101" avoid the question.
- Interviews in print magazines from 1991 to 1995.
