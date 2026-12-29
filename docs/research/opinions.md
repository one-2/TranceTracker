# Do people say that open-source synth engines sound close to the hardware?

Research date: 2026-12-29. No code changed. No software installed or run.

## Answer

Two instruments have a user report that supports use: Juno-106 is CLOSE (one hardware owner) and TB-303 is DISPUTED.
I found no closeness report for an open-source SH-101 or Alpha Juno engine.

| Instrument | Verdict | Best ROM-free engine | Reports that compare with real hardware |
|---|---|---|---|
| Juno-106 | **CLOSE** | Ultramaster KR-106 (GPL-3.0) | 1 owner, detailed, positive |
| TB-303 | **DISPUTED** | Open303 (MIT), as in JC-303 | 1 positive (weak source); 1 negative report states no hardware |
| SH-101 | **NO REPORTS** | none chosen | 0 |
| Alpha Juno 1/2, MKS-50 | **NO REPORTS** | none chosen | 0 |
| Korg M1 | **NO REPORTS** | no ROM-free M1 sound engine found | 0 |
| JD-800 | **NO REPORTS** | no ROM-free engine found | 0 |
| E-mu Proteus | **NO REPORTS** | no ROM-free engine found | 0 |

For the owner's condition ("Modelled from the service manual" is fine if people say it is close): the SH-101 and Alpha Juno engines do not meet it today.

## How to read this

- **Page opened**: I read the text itself. This was possible only for GitHub.
- **Search summary only**: the web search tool returned the words. That tool writes summaries, so the wording can be a paraphrase. It gave no date or author for most items. Page fetch was not permitted in this session.
- The author of an engine does not count as a report. A report from a person who helped to tune an engine is marked.
- "Not found" means not found in 37 web searches and GitHub searches. It does not mean that no report exists.

## Juno-106: CLOSE (KR-106)

### Engines

| Engine | Licence | ROM or samples | Note |
|---|---|---|---|
| [kayrockscreenprinting/ultramaster_kr106](https://github.com/kayrockscreenprinting/ultramaster_kr106) `bc15cae` | GPL-3.0 | none | also Juno-6/60; ports: sd88me/mpc-vst-jn106 |
| [simozzer/Mz106](https://github.com/simozzer/Mz106) | AGPL-3.0 | none | its README says parts are not checked against hardware; no reports found |
| [jpcima/Hera](https://github.com/jpcima/Hera) | GPL-3.0 | none | Juno-60; opinions not searched |
| [PicoVintageSynthCollection](https://github.com/Michi71/PicoVintageSynthCollection) PicoFaceJ6 | GPL-3.0 | none (inferred) | Juno-6; opinions not searched |
| [ThorstenWeberGER/halden6](https://github.com/ThorstenWeberGER/halden6) | AGPL-3.0 | none (inferred) | Juno-60; opinions not searched |
| gPTPPs/UB_Poly16, sbadon122/ATLAS-06-Synthesizer | AGPL-3.0, GPL-3.0 | not checked | "inspired" designs; opinions not searched |
| stevengoldberg/juno106, wang-edward/teensy-juno, parkredding/poor-house-juno | no clear licence | not checked | not usable without a licence |

### Reports

Positive, hardware compared, **page opened**. User `lfrancis`, [issue #44](https://github.com/kayrockscreenprinting/ultramaster_kr106/issues/44), with A/B audio:

- 2026-04-08: "They're mostly pretty darn close, much more so than the earlier builds."
- 2026-04-11: "it's sounding really really good. Main issues are release-related and slightly brighter sounding on my Juno"
- 2026-04-15 (v2.5.5): "45 or so of the 128 are nearly indistinguishable from my Juno-106, most are very close."
- 2026-04-18 (v2.5.8): "There are more \"can't tell the difference\" patches and the remaining differences are more and more minor."
- 2026-04-26 (v2.5.12): "Some progress and some regression, but I think overall is getting closer."

Limits of this report:

- The developer tuned the engine to recordings from this one unit during the thread. The report is not independent of the tuning.
- The unit has clone voice chips: "Voice Chips replaced and recalibrated in 2022 with Borish Electronics clones" ([issue #16](https://github.com/kayrockscreenprinting/ultramaster_kr106/issues/16), page opened).
- `lfrancis` also reports a chorus noise difference and a hum ([issue #55](https://github.com/kayrockscreenprinting/ultramaster_kr106/issues/55), 2026-04-26, page opened). The hum was the MAINS NOISE setting.

Other reports, all **search summary only**:

| Report | Source | Hardware compared |
|---|---|---|
| Positive: "on a patch from scratch I can hardly tell the difference". A second search did not find this text again. | [MatrixSynth comment](https://www.matrixsynth.com/2026/03/free-synth-ultramaster-kr-106-roland.html), 2026-03, author unknown | yes (owns a Juno) |
| Negative: "the chorus, filters, and oscillators don't really sound like a real Juno to my ears" and "I'm not convinced that it comes very close to the original hardware" | [Bedroom Producers Blog](https://bedroomproducersblog.com/2026/03/19/ultramaster-kr-106/), 2026-03-19, v2.1.9 | not stated |
| Negative: it "doesn't sound like a Juno 106" | [YouTube comment](https://www.youtube.com/watch?v=zMb5XoBLMAo), date and author unknown | not stated |
| Mixed: one user says Roland's plugin "slays both the free and the Cherry Audio one"; another prefers KR-106 and calls Roland "rather bland and typical digital VA" | [KVR thread](https://www.kvraudio.com/forum/viewtopic.php?t=628710), 2026-03 | not stated (plugin against plugin) |

Inferred: the negative reports are older than the April 2026 fixes, so they describe an earlier engine.

## TB-303: DISPUTED (Open303)

### Engines

| Engine | Licence | ROM or samples | Note |
|---|---|---|---|
| [RobinSchmidt/Open303](https://github.com/RobinSchmidt/Open303) `313bf0d` | MIT (as stated by JC-303) | none | the common core |
| [midilab/jc303](https://github.com/midilab/jc303) `93bf58f` | GPL-3.0; some files AGPL-3.0 | none | Open303 plus changes |
| Open303 ports: toneburst/Open303_SuperCollider, evgenykochetkov/pd-open303, abluenautilus/AcidusVersio, copych/ESP32_Open303, olilarkin/BassMatrix, charlesvestal/schwung-303 | various | none | same core |
| [lemus-dev/lemus](https://github.com/lemus-dev/lemus) ro-mono-303 `7620196` | AGPL-3.0 | CPU ROM optional (sequencer only) | separate circuit model |
| mo0kid/DW-303, Hornfisk/squelchbox, thedjinn/js303 | GPL-3.0 | none (inferred) | no closeness reports found |
| DanimanX/Replicant303, hkopp/hk-303 | MIT | none (inferred) | no closeness reports found |
| connortreacy/digix0x, Themitchell/TB-303 | none detected | digix0x uses sampled values | not usable without a licence |

### Reports, Open303 and JC-303 (all **search summary only**)

| Report | Source | Hardware compared |
|---|---|---|
| Positive (paraphrase): a SoundForge comparison of Open303 and the poster's own TB-303 "looked essentially identical". The unit had a MIDI retrofit. A second search did not find this post. | [KVR Open303 thread](https://www.kvraudio.com/forum/viewtopic.php?t=262829&start=1125), author and date unknown | yes, by waveform view |
| Negative: "open303 is really, really far away from sounding anything like a 303 imo" | [Renoise forum](https://forum.renoise.com/t/good-303-vst/36187), author and date unknown | not stated |
| Positive: JC-303 does a "pretty damn good job" | [Bedroom Producers Blog](https://bedroomproducersblog.com/2024/01/11/midilab-jc-303/), 2024-01-11 | not stated |
| Positive (not about closeness): "really something special" | [KVR product review](https://www.kvraudio.com/product/jc-303-by-midilab/reviews), 2024-01 | not stated |
| Mixed: can make very good acid tones but takes longer to set up than other emulators | [Psynews thread](https://www.psynews.org/forums/topic/79215-jc-303-free-tb-303-synth-plugin-by-midilab/) | not stated |

### Reports, ro-mono-303 (all **search summary only**)

- Kai Tracid ran a blind test against their own TB-303. The engine was modelled on that unit, so this is not independent. I did not see the result in Tracid's own words ([Gearnews](https://www.gearnews.com/kai-tracids-tb-303-synth/)).
- Negative: user sergiofrias, "decay doesn't work. Square sounds completely wrong" and the resonance sounds artificial, but it is better than most free 303s ([KVR](https://www.kvraudio.com/forum/viewtopic.php?t=634746)). I inferred from the summary that the thread is about ro-mono-303.
- Positive: a KVR commenter calls it "phenomenal" and says that the CPU load is too high ([KVR product page](https://www.kvraudio.com/product/ro-mono-303-by-lemus)).

## SH-101: NO REPORTS

### Engines

| Engine | Licence | ROM or samples | Note |
|---|---|---|---|
| [simozzer/Mz101](https://github.com/simozzer/Mz101) `b0449e7` | AGPL-3.0 | none | from the 1982 service manual; 3 stars; 0 issues |
| lemus ro-mono-101 (port: sd88me/mpc-vst-mono101) | AGPL-3.0 | CPU ROM optional; its README says it sounds the same without it | from the service-notes schematic; author states measurements on real units |
| [Michi71/Donald_SH1010](https://github.com/Michi71/Donald_SH1010) | AGPL-3.0 | none (inferred) | "in the spirit of"; its one issue is about installation |
| [AndrewGG88/S1Vave](https://github.com/AndrewGG88/S1Vave) SH101 filter; bk40-home/sh101-vcf | GPL-3.0 | none | filter only, in a Roland S-1 style synth for M-VAVE FM-1 |
| charCulbert/picoh-101, LFO-lab/SH-010 (Max for Live), thepedal/pedal-sh101 | MIT, BSD-3-Clause, GPL-3.0 | none (inferred) | no reports found |
| YKasra (Pure Data), phc101, yedidkt-web/sh101-clone, fugaziaeroplane/SH1012 | none detected | not checked | not usable without a licence |
| DF101 VCV Rack patch ([patchstorage](https://patchstorage.com/df101-roland-sh101-replica/)) | not checked | none (inferred) | patch, not an engine |

Warning: `mayabui/tal-bassline-101` uses the name of the closed TAL-BassLine-101 product. It was created 2026-12-14, has 671 stars, and its top level shows no source directory. Inferred: it can be a malware lure. I did not download it.

### Reports

- Mz101, ro-mono-101, Donald SH1010: no user report on closeness found.
- S1Vave SH101 filter, **page opened**: `robman84`, 2026-11-21, "Very good compared to the S1!" ([issue #18](https://github.com/AndrewGG88/S1Vave/issues/18)). The S1 is the Roland S-1, a 2023 digital synth. It is not an SH-101. This report does not count.
- The reports that I found about close SH-101 plugins concern TAL-BassLine and Roland's own plugin. Both are closed source.

The test that settles it: an SH-101 owner compares renders of Mz101 or ro-mono-101 with the unit. An A/B listening test by the project owner also works if reference recordings are available.

## Alpha Juno 1/2, MKS-50: NO REPORTS

### Engines

| Engine | Licence | ROM or samples | Note |
|---|---|---|---|
| [mikerodd/june-21](https://github.com/mikerodd/june-21) `b46c09a` (also mikerodd/csoundj2, no licence) | GPL-3.0 | none | Csound; last push 2025-05 |
| [alanmarcero/OpenAM-AlphaJuno2](https://github.com/alanmarcero/OpenAM-AlphaJuno2) | AGPL-3.0 | built-in zero-ROM mode; ROM optional | 1 star; 0 issues |
| [fredconte-code/dco-2](https://github.com/fredconte-code/dco-2) | GPL-3.0 | own tables; ROM optional | M-VAVE FM-1 firmware |
| Frogspasm/AlphaBox | MIT | none | "inspired by"; 0 issues |
| RaveGeneration/OMEGA-50 | none detected | not checked | not usable without a licence |
| ErroneousBosh/alphaOsc | ISC | none | oscillator only, proof of concept |

### Reports

- june-21, **page opened**: `severak`, 2019-12-14, lists hiss and glitches on many presets and says "I have no physical Juno to compare to" ([issue #8](https://github.com/mikerodd/june-21/issues/8)). Some of these were fixed.
- june-21, search summary only: a 2020 KVR user found it usable but not very exciting ([KVR](https://www.kvraudio.com/forum/viewtopic.php?t=538326)). No hardware comparison stated.
- june-21 author (does not count, but is negative): not all presets work as on the hardware.
- dco-2: its README says that a user tried it with a ROM loaded and found a tuning fault of one semitone. This says nothing about tone.
- OpenAM, AlphaBox, OMEGA-50: no reports found.
- A KVR user says that closed TAL-Pha "sounds way more similar to my HW aJ2 than the other emulation". The user's text in the summary does not name the other emulation.

## Korg M1: NO REPORTS

Rejected because they need ROM data: [tfraudet/za0](https://github.com/tfraudet/za0) (MIT), rgrvmusic/r1-logue and r1-android, PicoVintageSynthCollection PicoFaceM1, luginf/Me-1-synth, mwedmark/fm1-m1, Lymeeee/zephyr_m1, lemus ko-digital-1.

ROM-free: [thepedal/pedal-M1](https://github.com/thepedal/pedal-M1) copies the voice structure only. It has no M1 sounds, and the user loads other samples. No licence detected. No reports found.

The M1 reports that say "sounds exactly like the hardware" are about Korg's commercial plugin. They do not apply.

## JD-800: NO REPORTS

Rejected because they need ROM data: MrDorianG/gb-800 (GPL-3.0, JD-800 firmware), dsp56300/gearmulator and JADE (GPL-3.0, JD-990 firmware and wave ROMs). sagamusix/JDTools converts patches and is not a synth. I found no ROM-free engine.

## E-mu Proteus: NO REPORTS

Rejected because they need ROM data: lemus em-digital-p1 (11 ROM files), gmcnaught/emu-proteus-xr-MiSTer (GPL-3.0), the MAME Proteus driver. SoundFont copies of Proteus sounds are sample data, and their rights are unclear. I found no ROM-free engine. One filter-only research repo exists (noneofyourbisness/EMU-Emulator-X3-ZPlaneFilter-Research, no licence detected).

## Licences

MIT, BSD, ISC and GPL-3.0 code can go into a GPL-3.0-or-later project. AGPL-3.0 code can be combined with GPL-3.0 code (GPL-3.0 section 13). The AGPL network condition then applies to that part. Licences above come from GitHub's detection or the README. I did not audit files. I did not check "only" against "or later" (exception: dco-2 states GPL-3.0-only).

## Not checked

- Forum, Reddit, YouTube and blog pages themselves. A person can open the linked pages and confirm the "search summary only" quotes.
- Reddit: the searches returned no Reddit threads.
- Lemus forum (lemus.discourse.group) and video audio. I listened to nothing.
- Axoloti, Daisy, VCV Rack and SuperCollider got only short searches. MiSTer was checked for Proteus only.
- Engine code, CPU cost and audio-thread safety.
- The Lemus repo and several others are new (late 2026). More reports can appear.
