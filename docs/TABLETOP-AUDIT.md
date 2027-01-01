# TABLETOP audit: our devices and the real units (ticket #84)

The manuals prove the differences in the list [Proven differences](#proven-differences). Units without a
manual are not in that list.

Date: 2026-12-31. Code: branch `docs/tabletop-audit` with `origin/preview` merged. This document changes no code.

## Manuals

A citation such as `[808 p6]` is PDF page 6 of document 808. `[SH "VCF"]` is the section "VCF" of a text
with no page marks. I read text copies. I did not see the figures. A "scan" is OCR text of a printed manual.

| Id | Document | Kind | URL |
|---|---|---|---|
| 808 | Roland TR-808 owner's manual | scan | https://archive.org/details/synthmanual-roland-tr-808-owners-manual |
| 303 | Roland TB-303 owner's manual | scan | https://archive.org/details/synthmanual-roland-tb-303-owners-manual |
| SH | Roland SH-101 owner's manual | scan | https://archive.org/details/synthmanual-roland-sh-101-owners-manual |
| SHS | Roland SH-101 service manual | scan | https://archive.org/details/roland_Roland_SH101_Service_Manual |
| J106 | Roland Juno-106 owner's manual | scan | https://archive.org/details/synthmanual-roland-juno-106-owners-manual |
| MV | Alesis MidiVerb owner's manual | scan | https://archive.org/details/synthmanual-alesis-midiverb-owners-manual |
| KS | Arturia KeyStep manual 1.1.2 | official | https://downloads.arturia.net/products/keystep/manual/KeyStep_Manual_1_1_2_EN.pdf |
| KS37 | Arturia KeyStep 37 manual 1.1 | official | https://dl.arturia.net/products/keystep-37/manual/keystep-37_Manual_1_1_EN.pdf |
| KSP | Arturia KeyStep Pro manual 2.0 | official | https://downloads.arturia.net/products/keystep-pro/manual/keystep-pro_Manual_2_0_EN.pdf |
| DT | Elektron Digitakt manual, OS 1.54 | official | https://www.elektron.se/media/2026/10/Digitakt-User-Manual_ENG_OS1.54_260930.pdf |
| MK | Mackie 1402VLZ4 owner's manual | official | https://mackie.com/img/file_resources/1402VLZ4_OM.pdf |
| SQ | Korg SQ-1 owner's manual | official | https://cdn.korg.com/us/support/download/files/bbfeff342894daac1ecf1c3e087b5b67.pdf |

## Not verified: no manual

We have no manual for these units. I make no statement about them.

| Our device | Unit | Difference to the unit |
|---|---|---|
| LIVE 4 | Pioneer DJ DJM-750MK2 | not verified |
| SUCKER | Roland Alpha Juno-2 / MKS-50 | not verified |
| FM | Korg volca fm | not verified |
| MACRO | Mutable Instruments Braids | not verified |
| ORBIT | Torso T-1 | not verified |
| Macro knobs | Novation Circuit Tracks | not verified |
| DEL, COMP, FLANGER, CHORUS, FILTER boxes | RE-201, dbx 166, BF-3, Juno-60, MS-20 | not verified |

SOUNDFONT, MIDI OUT, REV, PREAMP, front knobs and cables have no named unit. SAMPLER compares with the Digitakt.

## Tables

Paths: `tt/` is `native/tabletop/`, `ui/` is `native/ui/dispatch/layers/`. `tabletop.cpp` is in `ui/`.

### Transport and memory

| Unit fact | Ours | Same? |
|---|---|---|
| TR-808: Tempo knob with 40 steps and FINE [808 p6], 40–300 BPM [808 p24]. KeyStep: Rate knob 30–240 BPM, TAP [KS p12]. Digitakt: TEMPO menu, tap tempo [DT p22] | The table shows the BPM (`tt/draw.h:23`). No TABLETOP button changes it (`tabletop.cpp:1180`) | no |
| Swing: KeyStep off or 53–75 % [KS p24]. KeyStep 37 off or 52–75 % [KS37 p37]. KeyStep Pro 50–75 % [KSP p139]. Digitakt 51–80 %, 50 is off [DT p40] | Only the MINIKEY arpeggio has swing, 20–80 (`tabletop.cpp`, `tabletop_mini_knob`) | no |
| Metronome: KeyStep Pro Shift + Metronome [KSP p87]. Digitakt FUNC + PTN [DT p36] | `CLK` on ACID, QUADKEY, CRATE and SAMPLER: on, off, level (`tt/state.h`, `has_click`). No time signature or count-in | on/off same |
| Clear a pattern: TR-808 PATTERN CLEAR [808 p15]. KeyStep Pro Erase + Pattern [KSP p129]. Digitakt [DT p32] | none. A+B acts on one step | no |
| Copy a pattern: KeyStep Pro [KSP p128]. Digitakt [DT p32] | none on TABLETOP | no |
| Undo: KeyStep Pro for Paste, Erase and the last recording [KSP p130]. Digitakt: repeat the keys [DT p40] | L+B undoes recorded takes only (`ui/tabletop_record.cpp:108`) | no |
| Digitakt: temporary save and reload of a pattern [DT p40] | No reload | no |
| Digitakt: a new pattern starts after the last step [DT p32]. KeyStep Pro: instant, or at the end of a bar or pattern [KSP p135] | At the end of the pattern; a second press: next bar (`tabletop.cpp:1134`) | not the same choices |

### DESK 8 and Mackie 1402VLZ4

| Unit fact | Ours | Same? |
|---|---|---|
| GAIN on channels 1–6, first in the strip [MK p9, p15] | TRIM is the instrument volume. It acts after the filter, the EQ and the send tap (`native/engine-mix.cpp:1654`–`1697`) | no |
| LOW CUT 75 Hz, 18 dB/oct, channels 1–6 [MK p9] | none | no |
| Insert on channels 1–6, after gain and low cut, before EQ and fader [MK p11] | none | no |
| EQ: 80 Hz shelf, 2.5 kHz peak, 12 kHz shelf, ±15 dB [MK p14, p15] | 150 Hz shelf, 1 kHz bell, 6 kHz shelf, ±12 dB (`tt/strip.h:47`–`51`) | no |
| AUX 1 and AUX 2 knobs. A master switch sets AUX 1 pre or post. AUX 2 is post [MK p15, p18] | REV, DEL and box sends. One PRE/POST switch per track for all its sends (`tt/state.h`) | no |
| Pre send: after EQ and low cut, before mute, pan and fader [MK p15, p18] | PRE is after mute. A muted track stops its sends (`native/engine-mix.cpp:1653`) | no |
| Pan and fader have no effect on a pre send [MK p15] | A PRE send is panned (`native/engine-mix.cpp:1678`) | no |
| MUTE/ALT 3-4 moves the channel to the ALT bus [MK p13] | MUTE makes the track silent | no |
| SOLO button per channel [MK p13] | No SOLO control on the desk. R+A solos (`tabletop.cpp:1186`) | no |
| Main mix: faders only [MK p16]. I found no main EQ and no main insert in [MK p16–19] | MIX has a fader only (`tt/state.h:293`) | same |

Owner rule 7 says that the mix bus is one more channel strip. This unit does not have that.

### BOOM and TR-808

The knob and switch list is in [TR-808 controls](#tr-808-controls-ticket-88).

| Unit fact | Ours | Same? |
|---|---|---|
| LEVEL, TONE, DECAY, SNAPPY, TUNING knobs and 5 sound switches [808 p6, p13] | BOOM has no knob row (`tt/state.h:29`). The engine has the sounds and switches (`native/synths/drums/drum-kit.h:24`) | no |
| ACCENT track and ACCENT LEVEL knob [808 p6] | No accent row on BOOM (`tt/state.h:33`) | no |
| Choose the instrument, then press step buttons [808 p15] | Pad row and steps (`tabletop.cpp:390`) | same |
| TAP writes hits while the pattern plays [808 p15] | REC with pads or MIDI keys (`ui/tabletop_record.cpp:274`) | same function |
| A pre-scale switch sets the step size. CLEAR + step button sets the step count [808 p17] | LEN sets 1–64 steps. No step size | no |
| Two parts of 16 steps [808 p19, p20]. Variation A, AB, B [808 p6, p14] | 8 patterns (`tt/pattern_view.h:15`). No A/B switch | no |
| INTRO/FILL IN patterns and AUTO FILL IN [808 p13, p14] | none | no |

### CRATE, SAMPLER and Digitakt

| Unit fact | Ours | Same? |
|---|---|---|
| 8 audio tracks [DT p16] | 8 pads on 2 tracks; a second hit takes a further track (`docs/TABLETOP.md`, "Two sounds on one step") | no |
| Velocity 0–127 per trig [DT p44] | Two values, 60 and 7F hex (`tt/crate.h:15`) | no |
| Each trig has note, velocity, length and probability [DT p44–47]. Parameter locks [DT p38] | Velocity has two values. No other value per step | no |
| Sample page: TUNE, play mode (reverse and loop), bit reduction, sample, start, length, loop point, level [DT p83, p84] | TUNE, START, END, REV, DEL, SAMPLE (`tt/crate.h:29`–`31`) | no |
| Filter page, amp envelope, overdrive, pan [DT p44–47] | none on the CRATE panel | no |
| Mute per track [DT p25] | R+B mutes a track of 4 pads, not one pad (`tabletop.cpp:92`) | no |

SAMPLER has no SAMPLE knob (`tt/synth.h`, `SAMPLER_KNOBS`). The Digitakt has a sample control [DT p84].

### ACID and TB-303

| Unit fact | Ours | Same? |
|---|---|---|
| CUTOFF, RESONANCE, ENV MOD, DECAY, ACCENT knobs [303 p34]. TUNING knob [303 p33] | CUTOFF, RESO, ENVMOD, DECAY, ACCENT, TUNE (`native/synths/va/acid/engine.cpp:134`–`136`) | same |
| Waveform is a switch with 2 positions [303 p34, p74] | WAVE is a knob 00–FF, a blend | no |
| The control list has no slide time and no distortion [303 p89] | SLIDE and DIST knobs | no |
| You write a slide on the first of two notes [303 p44] | SLIDE marks the second note (`tt/synth.h:3`, `ui/help_text.h:3182`) | no |
| A tie makes a note one step longer [303 p51] | No tie button. A+B takes the OFF after a note away: the note holds on | partly |
| A rest is one silent step [303 p51, p79] | A new note and a step taken off write an OFF (`tt/step_edit.h`) | same |
| Pitch and time are written in two separate modes [303 p5, p11–16] | One step holds note and time | no |
| Transpose down and up while you write pitch [303 p20] | A+up/down moves the step one octave (`tabletop.cpp`, `turn`) | same function |

### MONO and SH-101

| Unit fact | Ours | Same? |
|---|---|---|
| RANGE 16', 8', 4', 2' [SH "VCO"] | none (`native/synths/va/mono/engine.cpp:21`–`26`) | no |
| Separate level controls for pulse, saw, sub and noise. A sub waveform switch [SH "SOURCE MIXER"] | OSC holds saw and pulse in one byte. SUB holds level and type in one byte | no |
| PWM mode switch MAN, LFO, ENV [SH "VCO"]. Modulator waveform switch [SH "MODULATOR"]. Envelope trigger switch [SH "ENV"] | Byte ranges of PW and SW | no |
| VCA switch ENV or GATE [SH "VCA"]. VOLUME [SH "Controllers"] | In SW. No volume knob | no |
| Portamento time and a switch OFF, ON, AUTO [SH "Controllers"] | PORTA time only | no |
| Arpeggio UP, U&D, DOWN. HOLD [SH "Arpeggio"]. Sequencer to 100 steps [SH "Sequencer"] | Not on the MONO panel. MINIKEY and QUADKEY play it | no |

### POLY and Juno-106

| Unit fact | Ours | Same? |
|---|---|---|
| RANGE 16', 8', 4'. Pulse and saw buttons. PWM switch and knob. SUB and NOISE levels [J106 "DCO"] | SWITCH holds waveform, PWM source, HPF and VCA mode in one byte. No range (`native/synths/va/poly/engine.cpp:54`–`58`) | no |
| HPF knob 0–3 [J106 "HPF"] | High digit of SWITCH | same function, other control |
| VCF FREQ, RES, ENV, polarity switch, LFO, KYBD [J106 "VCF"] | CUTOFF, RESO, ENV (below 80 inverts), LFOVCF, KYBD | same |
| VCA switch ENV or GATE, and VCA LEVEL [J106 "VCA"] | Gate in SWITCH. No level | no |
| Chorus OFF, I, II [J106 "IV. Chorus Effect"] | POLY has no chorus. A CHORUS box exists on a send | no |
| 6 voices [J106 introduction] | A chord of up to 4 notes per step (`tt/step_edit.h:187`) | no |
| Portamento time and ON/OFF [J106 "Controller"] | none | no |
| Assign mode Poly 1, Poly 2, unison [J106 "Assign Mode"] | none | no |
| 128 patches and WRITE [J106 introduction, "I. Memory Functions"] | No patch control on TABLETOP | no |

### MINIKEY and KeyStep

| Unit fact | Ours | Same? |
|---|---|---|
| The arpeggio plays from held keys. Hold keeps it [KS p17, p21] | A key joins a list. WRITE puts steps in the song (`tabletop.cpp:1772`, `:1845`). No HOLD | no |
| KeyStep modes: Up, Down, Inclusive, Exclusive, Random, Order, Up x2, Down x2 [KS p20]. KeyStep 37: Up, Down, Inclusive, Exclusive, Random, Walk, Pattern, Order [KS37 p53–55] | 6 modes: UP, DOWN, INC, EXC, RAND, ORDER (`tt/state.h:115`–`119`) | no |
| Time Div, Rate, gate and swing act on the playing arpeggio [KS p12, p24] | DIVIDE, GATE, SWING act on the next WRITE. No tempo | no |
| Gate 10–90 % [KS p24] | GATE 1–127 (`tabletop.cpp:1763`) | no |
| Step record: Tap writes a rest or a tie [KS p29–31] | A on a key writes a note and moves on. No rest or tie button | no |
| Append and Clear Last [KS p35, p36] | none | no |
| Sequence length 1–64 [KS p34] | LEN of the cabled device, 1–64 | same |

### QUADKEY and KeyStep Pro

| Unit fact | Ours | Same? |
|---|---|---|
| 4 tracks. Track 1 is Seq or Drum. Tracks 2–4 are Seq or Arp [KSP p69] | 4 parts (`tabletop.cpp:1983`). No arpeggiator, no drum mode | no |
| 16 patterns per sequencer [KSP p80]. 16 scenes [KSP p133] | 8 patterns (`tt/pattern_view.h:15`). L+START queues a row (`tabletop.cpp:1152`) | no |
| 5 encoders: Pitch, Gate, Velocity, Time Shift, Randomness [KSP p89] | PITCH, GATE, VEL, SHIFT, CHANCE (`tt/state.h:105`–`107`) | same |
| Time Shift moves a step earlier or later [KSP p89] | Later only (`tt/step_edit.h:139`) | no |
| Randomness sets the probability that a step plays [KSP p89] | CHANCE: the note plays or does not | same |
| Shift + encoder changes all steps [KSP p86] | none | no |
| Drum mode: 24 tracks. In Poly mode each has its own length [KSP p98] | none. A sequencer cable does not go to a drum machine (`tt/rig.h:509`) | no |
| Up to 16 notes per step [KSP p80] | A chord of up to 4 notes | no |
| Record quantize switch: Shift + Record/Quantize [KSP p88] | Always the nearest step (`ui/tabletop_record.cpp:152`) | no |
| Erase notes and steps, copy steps [KSP p94–96] | A+B erases one step. No copy | no |

### KNOB ROW and SQ-1

| Unit fact | Ours | Same? |
|---|---|---|
| Step knobs for channels A and B [SQ p1] | One row of 16 knobs in 2 rows of 8 (`tabletop.cpp:1972`) | no channel B |
| MODE selects GATE ON/OFF, ACTIVE STEP or SLIDE for the step buttons. STEP JUMP [SQ p1] | A turns the gate on or off (`tabletop.cpp:1631`). No active step, slide or jump | no |
| SPEED knob [SQ p1] | none | no |
| DUTY knob sets the gate length [SQ p1] | none. A note continues to the next note or OFF | no |
| Sequence modes, among them parallel and random. CV range and scale [SQ p1] | Forward only. Semitone or octave | no |
| A step with gate off sends no signal [SQ p1] | A step turned off ends the note before it with an OFF | see [ticket #87](#rests-off-steps-and-note-end-ticket-87) |

### MVERB and MidiVerb

| Unit fact | Ours | Same? |
|---|---|---|
| Front-panel buttons step through 63 programs [MV "OPERATION"] | PROG (`native/songcore/bus_fx.h:84`–`86`) | same function |
| DEFEAT turns the reverb output off and on [MV "OPERATION"] | DEFEAT button on UNIT I: no reverb, PROG 1–63 stays. FEX PROG 64 still has the name DEFEAT (Midifex manual not read) | yes (I) |
| Mix control (dry and reverb) on the rear [MV "INSTALLATION"] | No mix control. The box is on a send | no |
| The text names no input level control [MV "INSTALLATION", "LEVELS"] | IN knob. Also UNIT: I, II, FEX | no |

## Proven differences

The most noticeable is first. The order is my judgement. No user test was made.

1. No tempo control and no tap tempo on TABLETOP.
2. BOOM has no knobs and no sound switches.
3. BOOM has no accent track and no ACCENT LEVEL.
4. Fixed (ticket #87): a TB-303 rest is silent, and ACID now writes an OFF where a rest starts. A song saved before keeps its empty steps, and they still hold the note.
5. ACID marks a slide on the second note. The TB-303 marks it on the first note.
6. MINIKEY's arpeggio does not play live and has no HOLD.
7. No swing on any steps. Only the MINIKEY arpeggio has it.
8. No clear and no copy of a pattern.
9. KNOB ROW has no tempo, duty, active step, slide, step jump or second channel.
10. Undo covers recorded takes only.
11. DESK 8 TRIM is after the EQ and the send tap. The unit's GAIN is first.
12. POLY has no chorus, range, portamento or assign mode.
13. MONO has no range, no volume and no portamento switch. POLY and MONO pack switches into one hex byte.
14. CRATE has no loop, reverse, level, pan, filter or envelope. It has two velocities.
15. QUADKEY has no drum mode, arpeggiator, scenes, earlier shift or quantize switch.
16. BOOM has no fill in, A/B variation or step size.
17. ACID has no tie and no separate pitch and time modes.
18. Fixed (#133): MVERB I has a DEFEAT button and 63 programs. FEX PROG 64 has the name DEFEAT (not verified).
19. No metronome button on TABLETOP.
20. DESK 8 PRE stops on mute and follows pan. The unit's pre send does not.
21. DESK 8 has one PRE/POST switch per track. The unit switches AUX 1 only, for all channels.
22. DESK 8 has no low cut, insert, SOLO control or ALT bus.
23. DESK 8 EQ points and range differ.
24. ACID WAVE is a knob. ACID has SLIDE time and DIST knobs that the unit does not have.
25. MINIKEY modes and gate range differ. It has no rest, tie or append in step entry.

## Rests, off steps and note end (ticket #87)

| Unit | A rest or an off step | Source |
|---|---|---|
| TB-303 | A rest is one step with no sound. The GATE output is off in a rest. A normal note's gate is a little shorter than its written length | [303 p49, p51, p79] |
| TB-303, slide | A slide does not work across a rest. Slide between two equal pitches gives a tied note | [303 p44] |
| SH-101 sequencer | REST stores a rest. LEGATO stores a slur or tie. All other notes play non-legato. What GATE and the envelope do in a rest: not verified (only a figure shows it) | [SH "Sequencer", "Loading", "Playing"] |
| SQ-1 | A step with GATE off sends no signal from CV/GATE. An ACTIVE STEP off step is left out of the sequence. DUTY sets the gate length (not in two modes, where channel B sets it) | [SQ p1] |
| SQ-1, inferred | The note before an off step ends at its own DUTY time. It does not continue into the off step | from the row above |
| Juno-106 | ENV sends an envelope when you press a key. R sets the time to reach zero (1.5 ms to 12 s). The VCA switch selects ENV or GATE. Poly 2: only the last note or notes get the full release | [J106 "ENV", "VCA", "Assign Mode", "Specifications"] |

URLs: TB-303 https://archive.org/details/synthmanual-roland-tb-303-owners-manual ·
SH-101 https://archive.org/details/synthmanual-roland-sh-101-owners-manual ·
SQ-1 https://cdn.korg.com/us/support/download/files/bbfeff342894daac1ecf1c3e087b5b67.pdf ·
Juno-106 https://archive.org/details/synthmanual-roland-juno-106-owners-manual

POLY and SUCKER stay as before. The Juno-106 manual gives no rest or off step: the unit has no step
sequencer in the pages above (not found). No manual for SUCKER was read (not found).

Our code:

| Fact | Where |
|---|---|
| An empty step does not end the note (the tie). An OFF step releases it | `native/songcore/scheduler.cpp` |
| ACID, MONO, KNOB ROW: a new note writes an OFF on the next empty step. A step taken off writes one where a note rings into it | `native/tabletop/step_edit.h` (`rest_after`, `rest_at`) |
| A+B on an empty step writes OFF. A+B on an OFF removes it: a tie | `native/ui/dispatch/layers/tabletop.cpp` |
| QUADKEY GATE writes `KIL` (under one step) or an OFF on a later step | `native/tabletop/step_edit.h` |
| ACID: a held note decays to zero (decay constant 1230 ms). Release is 1 ms, accented 50 ms | `native/synths/va/acid/engine.cpp:155`, `:173`, `:174` |

## TR-808 controls (ticket #88)

Source: TR-808 owner's manual (scan), https://archive.org/details/synthmanual-roland-tr-808-owners-manual

| Sound | LEVEL | Other knobs | Switch: other sound |
|---|---|---|---|
| ACCENT | yes (sets the accent amount) | none | none |
| BD bass drum | yes | TONE, DECAY (long ring or muffled; left is shorter) | none |
| SD snare drum | yes | TONE, SNAPPY | none |
| LT low tom | yes | TUNING | LC low conga |
| MT mid tom | yes | TUNING | MC mid conga |
| HT high tom | yes | TUNING | HC high conga |
| RS rim shot | yes | none | CL claves |
| CP hand clap | yes | none | MA maracas |
| CB cow bell | yes | none | none |
| CY cymbal | yes | TONE, DECAY | none |
| OH open hi-hat | yes | DECAY | none |
| CH closed hi-hat | yes | none | none |

Cites: [808 p5, p6, p13, p24].

| Use | Fact | Cite |
|---|---|---|
| Accent | A step on the ACCENT track puts emphasis on the other sounds on that step. The ACCENT LEVEL knob sets the amount | [808 p6] |
| Write a step | Set the INSTRUMENT/TRACK selector (12 positions, AC to CH). Press step buttons. Press again to cancel | [808 p5, p15] |
| Two sounds on one position | A switch chooses the sound. Both play the same program | [808 p5] |
| Sound knobs | You can turn them while you write a pattern or a track, and in both play modes | [808 p6] |
| Tap | TAP writes hits in real time, and plays a manual intro or fill | [808 p7, p15] |
| Master volume | Acts on MASTER OUT, after the sum of the levels. It has no effect on MULTI OUT | [808 p8] |
| Separate outputs | A sound on MULTI OUT leaves the mix | [808 p8] |

Ours: the engine has 5 knob positions per sound knob (`native/synths/drums/drum-kit.h:103`). BOOM shows no
knob, switch or accent (`native/tabletop/state.h:29`, `:33`).

## Maintenance and aging (ticket #80)

| Unit | Statement in the manual | Cite |
|---|---|---|
| TR-808 | Replace the three 1.5 V batteries once a year, or the memory is lost or damaged | [808 p10, p20] |
| TB-303 | Replace the four batteries when BATTERY CHECK flashes or the sound gets worse. Memory stays if you change them within 1 minute | [303 p3] |
| SH-101 | Replace batteries when Battery Check flashes. Battery life is about 10 hours. For memory backup only, replace once a year. Change within 1 minute to keep sequence data | [SH "Power Supply / Battery Replacement"] |
| SH-101 | TUNE control ±50 cent. Service adjustment of VCO width and tune (reference A = 442 Hz), VCF width and D/A trimmers | [SHS p2, p6] |
| Juno-106 | A dealer replaces the backup battery every 5 years; the first one can need it earlier. The DCO gives a very stable pitch. Tune knob ±50 cent | [J106 "I. Memory Functions", introduction, "Specifications"] |
| SQ-1 | The FUNCTION button blinks when the batteries are nearly empty. 2 × AA, about 5 hours | [SQ p1] |
| Digitakt | The manual names a calibration that makes loud sounds | [DT p3] |

I found no statement about tuning drift or warm-up in the passages that I read. I did not read each page of
each manual for this.

## Claims of the old version that were wrong

| Old claim | What the manual says |
|---|---|
| 1402VLZ4 EQ low, mid, high frequencies: not found | 80 Hz, 2.5 kHz, 12 kHz [MK p14, p15] |
| Low cut on mic channels | Channels 1–6 [MK p9] |
| A main insert is before the main fader | I found none [MK p16–19] |
| Aux sends are mono (assumed) | A stereo channel sends a mono sum to AUX 1 and 2 [MK p15] |
| One pre/post switch for the sends | It is for AUX 1 only [MK p15] |
| TR-808: CLEAR with INSTRUMENT SELECT clears one instrument | Not in the manual. You press a step again to cancel it [808 p15] |
| TR-808: how you play while writing: not found | TAP [808 p15] |
| Undo: not found | KeyStep Pro [KSP p130] and Digitakt [DT p40] have it |
| Randomness changes the step | It sets the probability of a step [KSP p89]. Random pitch is in the arpeggio [KSP p71] |
| Launch quantize is 1, 2 or 4 bars | Scenes: 1 beat, ½, 1, 2 or 4 bars [KSP p134]. Patterns: instant or end of bar or pattern [KSP p135] |
| KeyStep and KeyStep 37 have 8 arpeggio modes with Up x2, Down x2 | Only the KeyStep has x2. The KeyStep 37 has Walk and Pattern [KS p20, KS37 p53–55] |
| Swing 50–75 % | KeyStep 53–75 %, KeyStep 37 52–75 % [KS p24, KS37 p37] |
| SQ-1 scale or voltage range: not found | It has both [SQ p1] |
| MidiVerb controls: not found | Programs, MIDI CHAN, DEFEAT, mix [MV] |
| Digitakt accent/velocity has two levels (assumed for ours to compare) | Velocity 0–127 per trig [DT p44] |
| All unit rows marked S or A | They were search summaries or assumptions. This version removes them |

## Not checked

- I did not see figures, photos or panel drawings. A fact that only a figure shows is missing.
- I did not read each page of the Digitakt, KeyStep, KeyStep 37, KeyStep Pro and Mackie manuals.
- I did not run the app, listen to a sound or make a screenshot. All "Ours" facts come from code.
- I did not read `tt/draw.cpp`, so labels and meters are not audited.

## Other things seen

- A LIVE 4 group MUTE does not call `mark_modified()` (`native/ui/dispatch/layers/tabletop.cpp:994`–`1010`, not tested).
- `docs/TABLETOP.md` differs from the code: THUMP, CHOPPER, SOUNDFONT envelope knobs, MINIKEY HOLD.
