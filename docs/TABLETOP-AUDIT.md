# TABLETOP audit: our devices and the real units (ticket #84)

Date: 2026-12-31. Code: `origin/preview` at `f3e0790f`. This document changes no code.

## How to read this

Marks in the tables:

| Mark | Meaning |
|---|---|
| **C** | Read in our code |
| **S n** | Search result summary of source n. I did not read the page |
| **A** | Assumed. It is my own knowledge or inference. Check it before you copy it |
| **not found** | My searches did not give the fact. I do not guess it |

- I read **no** unit manual page. The network proxy refused each direct fetch (HTTP 403). Every unit fact is **S** or **A**.
- "Ours: none" means: I read the TABLETOP code and found no such control.
- Size of the fix: **small** (buttons or a screen only), **medium** (new TABLETOP state, a new file key, or engine wiring), **large** (engine, song format or a new device behaviour). Each size is **A**.
- Paths: `tt/` is `native/tabletop/`, `ui/` is `native/ui/dispatch/layers/`. `tabletop.cpp` is in `ui/`.

## Units that I compare with

| Our device | Real unit | Why this unit |
|---|---|---|
| All devices | (common rows) | Transport, tempo and memory are the same question for each |
| DESK 8 | Mackie 1402VLZ4 | Compact line mixer with strips, 3-band EQ, two sends, a pre/post switch (A) |
| LIVE 4 | Pioneer DJ DJM-750MK2 | 4 channels, one filter knob each, echo (A) |
| BOOM | Roland TR-808 | The code names it (`docs/DRUMS.md`, C) |
| CRATE | Elektron Digitakt | 8 audio tracks, step grid, sample tune, start, delay and reverb sends (A) |
| ACID | Roland TB-303 | The code names it (`native/synths/va/acid/engine.cpp`, C) |
| MONO | Roland SH-101 | The code names it (`native/synths/va/mono/README.md`, C) |
| POLY | Roland Juno-106 | The code names it (`native/synths/va/poly/README.md`, C) |
| SUCKER | Roland Alpha Juno-2 / MKS-50 | The code names it (the SUCKER `README.md` in `native/synths/va/hoover/`, C) |
| FM | Korg volca fm | Small FM box with modulator and carrier knobs. Our core is a DX7 core (C); the comparison is A |
| MACRO | Mutable Instruments Braids | The code uses Braids (`CREDITS.md`, C) |
| SAMPLER | Elektron Digitakt | Same reason as CRATE |
| SOUNDFONT | none chosen | It is a sample player for a file format. I did not choose a unit |
| MIDI OUT | a controller with assignable CC knobs (no named unit) | Convention |
| MINIKEY | Arturia KeyStep / KeyStep 37 | `docs/TABLETOP.md` names it (C) |
| QUADKEY | Arturia KeyStep Pro | `docs/TABLETOP.md` names it (C) |
| ORBIT | Torso T-1 | `docs/TABLETOP.md` names it (C) |
| KNOB ROW | Korg SQ-1 | `docs/TABLETOP.md` names it (C) |
| Boxes | RE-201 (DEL), dbx 166 (COMP), Boss BF-3 (FLANGER), Juno-60 (CHORUS), Korg MS-20 (FILTER), MidiVerb (MVERB) | The code names MS-20, dbx 166, Juno and MidiVerb (C). RE-201 and BF-3 are my choice (A) |
| Macro knobs | Novation Circuit Tracks | It has macro knobs that move several values |
| Front knobs, cables | none chosen | Convention |

CHOPPER is in `docs/TABLETOP.md` but not in the code (`tt/rig.h:16`, C). THUMP in that document is BOOM in the code.

## 1. Common to all devices

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Tempo | TR-808: TEMPO 40–300 BPM and FINE. T-1: 24–280 BPM. KeyStep: 30–240 BPM. Digitakt: TEMPO menu | The table shows the BPM (`tt/draw.h:23`). No TABLETOP button changes it (`tabletop.cpp:1180`) | S1, S9, S7, S3; C | small |
| Tap tempo | KeyStep and KeyStep Pro: TAP button. Digitakt: FUNC + TEMPO, 4 taps | none | S7, S8, S3; C | small |
| Swing | KeyStep Pro: per sequence, max 75 %. Digitakt: 50–80 % | Only the MINIKEY arpeggio, 20–80 (`tabletop.cpp:1764`). Steps follow the track `GRV`, which TABLETOP does not set | S8, S3; C | medium |
| Metronome | KeyStep Pro: SHIFT + TAP TEMPO. Digitakt: hold FUNC + PTN. Circuit Tracks: SHIFT + CLEAR | The tracker has one (`native/ui/modules/settings_editor.cpp:57`). TABLETOP has no button for it | S8, S3, S16; C | small |
| Start, stop | TR-808: START/STOP. SQ-1: PLAY/STOP | START plays one pattern or stops all (`tabletop.cpp:1166`). This agrees | S1, S10; C | none |
| Erase a whole pattern | TR-808: PATTERN CLEAR mode. KeyStep Pro: ERASE + pattern. Digitakt: FUNC + PLAY | none. A+B removes one step, device or cable (`tabletop.cpp:2200`) | S1, S8, S3; C | medium |
| Copy a pattern | KeyStep Pro: COPY and PASTE | none on TABLETOP | S8; C | medium |
| Patterns | KeyStep Pro: 16 per sequencer. KeyStep: 8 sequences | 8 (`tt/pattern_view.h:15`); up to 64 steps | S (`docs/TABLETOP.md`); C | medium |
| Change pattern while playing | KeyStep Pro: a set launch quantize (1, 2 or 4 bars) | At the end of the pattern; a second press: next bar (`tabletop.cpp:1134`). No setting | S8; C | small |
| Undo | not found for these units | L+B undoes recorded takes only (`ui/tabletop_record.cpp:108`). A step edit or an A+B cannot be undone | C | medium |
| Save and reload | Digitakt: temporary save with FUNC + YES | No reload. A knob turn changes the song at once | S3; C | medium |

## 2. DESK 8 — Mackie 1402VLZ4

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| TRIM / gain position | Gain is the first stage, before EQ and sends | TRIM is the instrument volume. It acts after crush, drive, filter and EQ, and **after** the send tap. It does not change REV or DEL (`native/engine-mix.cpp:1654`, `:1694`) | A; C | large |
| Low cut | 75 Hz low cut on mic channels | none | S6; C | medium |
| Insert | On channels 1–6 | none | S6; C | large |
| EQ | 3 bands: low, mid, high. High ±15 dB. Low, mid and high frequencies: not found (A: 80 Hz, 2.5 kHz, 12 kHz) | Low shelf about 150 Hz, bell 1 kHz, high shelf 6 kHz, ±12 dB (`tt/strip.h:48`) | S6, A; C | small |
| Filter knob | none on this unit (A) | FILT writes the instrument's own filter (`tt/strip.h:222`). It acts **before** the EQ (`native/effects/instrument-chain.h:43`) | A; C | medium |
| Sends | Aux 1 (pre or post switch) and aux 2 (post) | REV and DEL, plus the boxes. One PRE/POST switch for all sends of a track (`tt/state.h:58`) | S6; C | medium |
| Pre-fader send | After low cut and EQ, before fader and mute | PRE is after the mute: a muted track stops its sends (`native/engine-mix.cpp:1673`) | S6; C | small |
| Send and pan | Aux sends are mono (A) | REV and DEL are panned, also at PRE (`native/engine-mix.cpp:1673`) | A; C | medium |
| Signal order on the screen | Gain, EQ, aux, pan, mute, fader (position of pan not confirmed) | TRIM, HI, MID, LOW, REV, DEL, PAN, FILT, fader, PRE/POST, MUTE. The signal order is filter, EQ, sends, TRIM, fader | S6, A; C | medium |
| What a strip acts on | The audio on its input | The instrument. On a track with no device it turns only the first instrument of the track (`tt/rig.h:421`). One INSTRUMENT edit moves the strip | A; C | large |
| EQ knobs that do nothing | Every knob always works (A) | A user's own or shared EQ preset locks HI, MID, LOW (`tt/strip.h:95`) | A; C | large |
| Mute | MUTE/ALT 3-4 routes the channel to another bus | MUTE makes the track silent | S6; C | medium |
| Solo | SOLO button; mute does not affect it | No SOLO control on screen. R+A solos (`tabletop.cpp:1186`) | S6; C | small |
| Main mix (our MIX strip) | A main fader. Also a control room fader. Main EQ: not found | MIX has a fader only (`tt/state.h:293`). Owner rule: the mix bus is one more strip with the same controls | S6; C | large |
| Master processing order | Main insert before the main fader (A; not confirmed by S6) | Master fader, then master EQ, OTT or DUST, limiter (`native/engine-mix.cpp:2081`, `native/effects/master-chain.h:54`). The fader changes how hard OTT and the limiter work | A; C | medium |

## 3. LIVE 4 — Pioneer DJM-750MK2

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Channel input | 4 inputs, each with a source selector (A) | 4 groups of tracks by sound type or cable (`tt/live.h:19`) | A; C | none |
| TRIM, HI, MID, LOW | On each channel (A for TRIM; EQ and ISOLATOR: S5) | TRIM and EQ on each instrument of the group, each by the same step (`tt/strip.h:258`). Not one EQ on the group bus. TRIM is after the send tap | A, S5; C | large |
| Filter | SOUND COLOR FX: one COLOR knob per channel, FILTER is one of the types, with a PARAMETER knob. Turn direction: low-pass left, high-pass right (A) | FILT: low-pass left, high-pass right (`tt/live.h:4`). It overwrites the filter of each instrument. No resonance knob | S5, A; C | large |
| Other color effects | Four types | none | S5; C | large |
| Beat FX echo | ECHO with a time in beats, TIME knob, LEVEL/DEPTH, a channel selector, on/off | ECHO is the delay's feedback only. No time, no level, no on/off (`tabletop.cpp:908`) | S5; C | medium |
| REV and DEL per channel | none as knobs (A) | REV and DEL knobs and PRE/POST per channel | A; C | medium |
| Master effect | No OTT or DUST (A) | OTT or DUST with DEPTH (`tt/state.h:63`) | A; C | small |
| Crossfader | Yes | none | S5; C | large |
| CUE and headphones | CUE per channel and master, a mix control | none | S5; C | large |
| Channel fader | A curve switch | Scales the volumes of the group's tracks (`tt/live.h:183`) | S5; C | medium |
| Master EQ / isolator | MASTER ISOLATOR | none. MIX has TYPE, DEPTH, ECHO, FADER (`tt/state.h:63`) | S5; C | medium |
| Mute | A channel has no mute button (A) | MUTE per group. R+A and R+B do nothing here (`tabletop.cpp:82`). LIVE 4 MUTE does not mark the song as changed (`tabletop.cpp:994`) | A; C | small |

## 4. BOOM — Roland TR-808

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| LEVEL per instrument | Yes | No knob on the BOOM panel (`tt/state.h:24`). The knobs are on the tracker's INSTRUMENT screen | S1; C | medium |
| TONE, DECAY, SNAPPY, TUNING | BD: tone, decay. SD: tone, snappy. Toms: tuning. CY: tone, decay. OH: decay | The engine has them (`native/synths/drums/drum-kit.h`, `DEFS`); the BOOM panel does not | S1; C | medium |
| Sound switches (LT/LC, RS/CL, CP/MA) | Yes (A) | The engine has them; the BOOM panel does not | A; C | small |
| Accent | An accent track: it accents a step for all instruments. ACCENT LEVEL knob | No accent row on BOOM (`tt/state.h:30`). ACID and CRATE have one | S1; C | medium |
| Master volume | Yes | Not on the BOOM panel. MIX on the desk | S1; C | small |
| Choose instrument, then 16 step keys | INSTRUMENT selector and 16 keys | Pad row and 16 steps, paged to 64 (`tabletop.cpp:390`). This agrees | S1; C | none |
| Play while writing | TAP and pads in play (details: not found) | REC with pads or MIDI keys (`ui/tabletop_record.cpp:274`) | C | none |
| Clear one instrument | CLEAR with INSTRUMENT SELECT | none. A+B removes one hit (`tabletop.cpp:2206`) | S2; C | small |
| Pattern length and scale | CLEAR + step key sets the length; a pre-scale selector sets the step size | LEN, 1–64 steps. No step-size control (`tt/pattern_view.h:141`) | S2; C | medium |
| 1st/2nd part, A/B variation | Yes (A, AB, B) | 8 patterns. No A/B switch | S1, S2; C | medium |
| Intro and fill in, auto fill | 4 intro/fill buttons; AUTO FILL IN every 2 to 16 bars | none | S1; C | large |
| Step resolution of knobs | Continuous knobs (A) | A sound knob has 5 positions (`docs/DRUMS.md`) | A; C | large |
| Voices at once | Some pairs share a circuit | A hit that cannot share a step takes a further track (`tt/rig.h:345`). The unit has no tracks | C | none |

## 5. CRATE — Elektron Digitakt

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| TUNE | SRC page knob | ±24 semitones (`tt/crate.h:29`) | S4; C | none |
| STRT, LEN, LOOP | Start, length, loop | START, END. No loop (`tt/crate.h:29`) | S4; C | small |
| PLAY mode (for example reverse), BR, LEV | Yes | none | S4, A; C | medium |
| Filter, amp envelope, pan | FLTR page; AMP page with envelope, pan, volume | none on the panel | S4, A; C | medium |
| DEL and REV send | On the AMP page | REV, DEL | S4; C | none |
| Sample choice | SAMP knob | SAMPLE: files in the folder, A+up/down changes folder (`tabletop.cpp:551`) | S4; C | none |
| Accent / velocity | A velocity on each trig (A) | Two levels: 60 and 7F (`tt/crate.h:15`) | A; C | medium |
| Values on one step (parameter locks) | Yes (A) | none | A; C | large |
| Delete a trig | Press the TRIG key again | A on the step, or A+B (`tabletop.cpp:464`). This agrees | S3; C | none |
| Clear a pattern, mute a track | FUNC + PLAY; a pattern mute mode | No clear. R+B mutes a track that holds 4 pads, not one pad (`tabletop.cpp:92`) | S3; C | medium |
| 8 tracks, one sound each | Yes | 8 pads on 2 tracks; pads 1–4 cut each other, a same-step pair takes a further track (`tt/rig.h:165`) | A; C | large |

## 6. ACID — Roland TB-303

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| TUNING, CUT OFF, RESONANCE, ENV MOD, DECAY, ACCENT | Panel knobs. No patch memory | TUNE, CUTOFF, RESO, ENVMOD, DECAY, ACCENT (`native/synths/va/acid/engine.cpp:135`). This agrees | S11; C | none |
| Waveform | Switch: saw or square | WAVE is a knob 00–FF (same line) | S11; C | small |
| Slide time, distortion | Not on the panel | SLIDE and DIST knobs | S11; C | small |
| Knob order | not found | WAVE first, TUNE eighth | C | small |
| Entry: pitch mode and time mode | Pitches and timing are entered in two passes. Time mode has notes, ties and rests | One step holds note and time. No tie | S12; C | large |
| Rest | A rest step is silent (A) | An empty step does not end the note before it. A+B writes OFF (`tabletop.cpp:665`) | A; C | medium |
| Accent, slide per step | Yes, added to stored notes | ACCENT and SLIDE rows (`tabletop.cpp:702`, `:712`) | S12; C | none |
| Which note slides | The marked step slides into the **next** one (A) | SLIDE marks the step that is glided **into** (`tt/synth.h:21`, help TT_SLIDE) | A; C | medium |
| Octave up/down, 16-step patterns, PATTERN CLEAR | Transpose up/down per note; PATTERN CLEAR button | A+up/down moves an octave. No pattern clear | S12; C | medium |

## 7. MONO — Roland SH-101

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| VCO RANGE | Switch 16' to 2' | none | S13; C | medium |
| Source mixer: pulse, saw, sub, noise | 4 level sliders (A) | OSC holds saw and pulse in two hex digits; SUB holds octave and level in one byte (`native/synths/va/mono/engine.cpp:22`) | A; C | medium |
| PWM source switch, sub type switch | LFO / MAN / ENV; 3 sub types (A) | Byte ranges of PW and SUB | A; C | small |
| LFO waveform, envelope trigger switch | Two switches | SW holds both in one byte | S13; C | small |
| Separate depths for LFO to pitch and to filter | Two controls (A) | MOD: one knob, one side each | A; C | small |
| VCA ENV/GATE switch, volume | Yes | In SW; no volume knob | S13, A; C | small |
| Portamento | Time and AUTO/OFF/ON switch | PORTA time; AUTO only | S13; C | small |
| Arpeggio UP, DOWN, U&D and 100-step sequencer with LOAD, REST, HOLD | In the unit | Not on the panel. MINIKEY does this job | S13; C | medium |

## 8. POLY — Roland Juno-106

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| DCO: range 16'/8'/4', pulse, saw, PWM LFO/MAN | Switches and sliders | Waveform and PWM source share SWITCH with the HPF. No range | S14; C | medium |
| HPF | 4 positions | In SWITCH high digit (`native/synths/va/poly/engine.cpp:55`) | S14; C | small |
| VCF: freq, res, envelope polarity switch, ENV, LFO, KYBD | Yes | CUTOFF, RESO, ENV (below 80 inverts), LFOVCF, KYBD. Agrees | S14; C | none |
| VCA: ENV/GATE switch and level | Yes | Gate in SWITCH; no VCA level | S14; C | small |
| Chorus OFF, I, II | On the synth | none. A CHORUS box exists on a send | S14; C | medium |
| Voices | 6 | A 4-note chord from one of 16 shapes (`tt/step_edit.h:178`) | S14; C | large |
| Portamento | Yes | none | S14; C | medium |
| Patch memory: 128, WRITE, MANUAL | Yes | The engine has presets; TABLETOP has no preset control | S14; C | medium |

## 9. SUCKER — Roland Alpha Juno-2 / MKS-50

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Edit method | One Alpha Dial: choose a parameter, then turn | 16 knobs on 2 pages (`native/synths/va/hoover/engine.cpp:26`) | S15; C | medium |
| DCO, HPF, VCF, envelope T1–T4 and L1–L3 | Yes | Exposed. WAVE, SUB, HPF.NS, DEPTH, LFO pack two values in one byte | S15; C | medium |
| Chorus with a rate | On the synth | none (the SUCKER README, C) | S15; C | medium |
| 6 voices, chord memory | Yes | Up to 4 notes per step | S15; C | large |
| 64 preset and 64 user tones | Yes | No preset control on TABLETOP | S15; C | medium |

## 10. FM — Korg volca fm

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Modulator attack and decay, carrier attack and decay | 4 knobs | BRIGHT and ENV only (`tt/synth.h:61`) | S17; C | medium |
| Algorithm knob | Yes, 32 algorithms | none on the panel | S17; C | small |
| LFO RATE and P.DEPTH | Yes | none | S17; C | medium |
| Program knob, VELOCITY, TRANSPOSE | Yes | none | S17; C | medium |
| Filter | No filter on the unit (A) | FILT, CUT, RES | A; C | small |
| Arpeggiator with DIV | Yes | Not on the panel | S17; C | medium |

## 11. MACRO — Mutable Instruments Braids

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Model choice | The main control chooses 1 of many models (A) | No model knob on the panel (`tt/synth.h:63`) | A; C | small |
| TIMBRE, COLOR | Two knobs, meaning per model | TIMB, COLR. Agrees | S18; C | none |
| FINE, COARSE, FM, modulation inputs | On the module (A) | none | A; C | medium |
| Filter and envelope | Not on the module (A) | FILT, CUT, RES from our instrument | A; C | none |

## 12. SAMPLER, SOUNDFONT, MIDI OUT

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| SAMPLER: choose the sample | Digitakt: SAMP knob | No SAMPLE knob. The file is chosen on INSTRUMENT (`tt/synth.h:65`) | S4; C | small |
| SAMPLER: TUNE, loop, play mode, envelope, level | On SRC and AMP pages | START, END, DRIVE, FILT, CUT, RES | S4; C | medium |
| SOUNDFONT: envelope knobs | not chosen | FILT, CUT, RES only (`tt/synth.h:68`). `docs/TABLETOP.md` says ATK, DEC, SUS, REL too: the code does not have them | C | small |
| SOUNDFONT: choose the preset | A sound module has a patch knob (A) | none on the panel | A; C | small |
| CUT and RES with filter off | A real knob always turns | Refused: `TURN FILT UP FIRST` (`tabletop.cpp:756`). Also on FM, MACRO, SAMPLER | A; C | small |
| MIDI OUT: knobs | A controller sends a CC from each knob | 4 CC knobs; the CC number is set on INSTRUMENT (`tabletop.cpp:752`) | A; C | small |
| MIDI OUT: channel on the panel, program change | Usual on controllers (A) | none | A; C | small |

## 13. MINIKEY — Arturia KeyStep / KeyStep 37

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| SEQ / ARP switch | Yes | TYPE knob (`tabletop.cpp:1739`) | S7; C | none |
| Arpeggio plays from held keys, HOLD | The arpeggio plays live; HOLD keeps it | A key only joins a list. Sound comes after WRITE puts steps in the song (`tabletop.cpp:1772`, `:1847`). No HOLD control, although `docs/TABLETOP.md` lists it | S7; C | large |
| Modes | 8: Up, Down, Inclusive, Exclusive, Random, Order, Up x2, Down x2 | 6: no Up x2, Down x2 (`tt/state.h:117`) | S (`docs/TABLETOP.md`); C | small |
| Time division, gate, swing, tempo knobs | Knobs, live | DIVIDE, GATE, SWING act on the next WRITE. No tempo | S7; C | large |
| Swing range | 50–75 % | 20–80 (`tabletop.cpp:1764`) | S7; C | small |
| Chord size | 8 notes per step (KeyStep) | 8 keys in the arpeggio; a step plays one of 16 chord shapes | S (`docs/TABLETOP.md`); C | large |
| Record: rest, tie, append, overdub | Yes; a tie by a held key | A on a key writes a note and moves on. No rest, tie or append button | S7; C | medium |
| Clear a sequence | A clear function exists; buttons: not found | none | S7; C | medium |
| Keyboard | 32 or 37 keys, octave buttons | 12 keys, A+up/down changes octave (`tt/state.h:122`) | A; C | none |

## 14. QUADKEY — Arturia KeyStep Pro

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| 4 sequencer tracks | Yes | 4 parts, R+left/right (`tabletop.cpp:1983`) | S (`docs/TABLETOP.md`); C | none |
| 5 step knobs: pitch, gate, velocity, shift, randomness | Hold a step and turn; SHIFT changes all steps | Same 5 values for the step under the cursor (`tt/state.h:105`). No "all steps" | S (`docs/TABLETOP.md`); C | small |
| Time shift | Earlier or later (A) | Later only (`tt/step_edit.h`, `set_shift`) | A; C | large |
| Randomness | A random change of the step (A) | CHANCE: the note plays or not | A; C | medium |
| Drum mode: 24 lanes, lane lengths | Yes | none. A sequencer cable does not go to a drum machine (`tt/rig.h:509`), except ORBIT | S (`docs/TABLETOP.md`); C | large |
| Arpeggiator | Yes | none on QUADKEY | S (`docs/TABLETOP.md`); C | medium |
| Scenes | 16 | none as a control. L+START queues a pattern row (`tabletop.cpp:1152`) | S (`docs/TABLETOP.md`); C | medium |
| Erase notes, step, pattern; copy, paste | ERASE + keys; ERASE + pattern | A+B erases one step | S8; C | medium |
| Record quantize switch | SHIFT + RECORD | Always to the nearest step (`ui/tabletop_record.cpp:152`) | S8; C | medium |
| Swing per sequence, metronome, tap | Yes | none | S8; C | medium |
| Length | Last step 1–64 per sequence | LEN of the cabled device, 1–64 | S (`docs/TABLETOP.md`); C | none |

## 15. ORBIT — Torso T-1

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| STEPS, PULSES, ROTATE | Knobs; ROTATE is the second function of PULSES | Same three, STEPS 1–16 (`tt/orbit.h:13`, `:31`) | S9; C | none |
| Longer rings | 4 step pages (maximum: not found) | 16 at most | S9; C | small |
| Tracks | 16 | 3 rings | S9; C | large |
| VELOCITY, SUSTAIN, TIMING (swing), DELAY, CYCLES, repeats | Knobs | none | S9; C | large |
| Live generator | The sequencer plays from the knob values | A turn writes hits into the pattern (`ui/tabletop_orbit.cpp:25`). Hand-made hits ask `OVERWRITE?` | A; C | large |
| Mute | MUTE + track button | R+B mutes the drum's track, not one ring | S9; C | medium |
| Tempo knob | Yes, 24–280 BPM | none | S9; C | small |

## 16. KNOB ROW — Korg SQ-1

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| 16 knobs, 2 rows of 8 | 2 × 8 steps | 16 knobs, 2 rows (`tabletop.cpp:1972`). Agrees | S10; C | none |
| STEP MODE: gate on/off, active step, slide, step jump | A mode button and 16 step buttons | A: gate on/off only (`tabletop.cpp:1632`). No active step, slide or jump | S10; C | medium |
| A step with gate off | Silent (A) | The note before it plays on (`docs/TABLETOP.md`, C) | A; C | medium |
| SPEED (tempo) knob | Yes | none | S10; C | small |
| DUTY (gate length) knob | Yes | none; the gate holds (`tt/step_edit.h:14`) | S10; C | medium |
| Channel A and B, sequencer modes | Two channels, several orders | One row, forward only | S10, A; C | large |
| Scale or voltage range | not found | A knob moves by semitone or octave | C | none |

## 17. Boxes (rack)

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| DEL: rate, intensity, volume, tone | RE-201: REPEAT RATE, INTENSITY, ECHO VOLUME, BASS, TREBLE, mode selector | DEL has `RET` only (`tt/boxes.h:47`, `:52`). Feedback is on LIVE 4; time is on EFFECTS | S19; C | medium |
| REV: decay, pre-delay, damping | not found (A: usual on a reverb unit) | REV has `RET` only (`tt/boxes.h:47`) | A; C | medium |
| COMP: threshold, ratio, attack, release, output | dbx 166: same set, plus AUTO and OverEasy | THR, RAT, ATK, REL, GAIN (`native/songcore/bus_fx.h:60`). Agrees without AUTO | S20; C | small |
| FLANGER: rate, depth, resonance, manual, mode | BF-3 | RATE, DPTH, FDBK, MAN. No MODE | S21; C | small |
| CHORUS | Juno-60: OFF, I, II; both buttons give I+II | MODE: I, II, I+II. Agrees; no OFF | S22; C | small |
| FILTER | MS-20: high-pass then low-pass in series, each with cutoff and peak | One of LP or HP, CUT, RES, DRIV | S23; C | medium |
| MVERB: program, input, mix, bypass | Original MidiVerb controls: not found | UNIT, PROG, IN | C | none |
| PREAMP | No unit; the code says so | DRIV, TONE, LVL (`native/effects/modules/bus-preamp.h`) | C | none |
| Bypass | Usual on each unit (A) | none. Removing a box removes its sends | A; C | medium |
| Signal path | Aux send, unit, aux return | Send, box, `RET`. No cable for send or return; the shelf places the box | C | medium |

## 18. Macro knobs, front knobs, cables

| Control or behaviour | The real unit | Our code (file:line) | Source | Size |
|---|---|---|---|---|
| Macro targets | Circuit Tracks: 8 macros, up to 4 values each | 2 macros, up to 8 knobs each, FROM and TO (`tt/rig.h:24`) | S16; C | small |
| Macro turn | Hardware macros change the sound, not the stored knobs (A) | A turn writes the knob values on the instrument (`tt/front.h:45`). A turn back does not restore a knob changed by hand | A; C | medium |
| Front knobs | An assignable knob takes the value only when it passes it, or jumps (A) | Relative turns: no jump (`tabletop.cpp:1240`) | A; C | none |
| MIDI cables | A cable and a channel | One part to one device, no channel (`tt/rig.h:522`) | A; C | none |
| Audio cables | Each jack takes one plug | A move swaps two inputs (`tt/rig.h:114`). No send or return cables | A; C | small |

## All differences, the most noticeable first

The order is my judgement (A). No user test was made.

1. No tempo control on TABLETOP. No tap tempo.
2. A rest or a gate-off step does not end the note on ACID, MONO, POLY, SUCKER and KNOB ROW.
3. BOOM has no knobs: no level, tone, decay, snappy, tuning or sound switch.
4. BOOM has no accent track and no ACCENT LEVEL.
5. No swing control, except in the MINIKEY arpeggio.
6. No erase or copy of a pattern or of one instrument's part.
7. MINIKEY's arpeggio does not play live and has no HOLD. It writes steps.
8. DEL and REV boxes have only `RET`. LIVE 4 ECHO is feedback only: no time, level or on/off.
9. MIX is not a channel strip: it has only a fader.
10. TRIM is after EQ, filter and the send tap. A real gain is first.
11. LIVE 4 has no crossfader, no CUE, no beat effect and no isolator.
12. Mixer EQ, FILT and TRIM change instruments, not the channel. EQ knobs can be locked by a preset.
13. ORBIT and MINIKEY write static steps; the real units generate while they play.
14. Synth panels pack two or three switches into one hex byte (MONO `OSC`, `SUB`, `SW`; POLY `SWITCH`; SUCKER `WAVE` and others).
15. No preset or patch memory control on any synth.
16. POLY and SUCKER have no chorus. POLY has no range or portamento.
17. FM has 2 of the volca's envelope controls, no algorithm and no LFO.
18. Undo covers recorded takes only.
19. No metronome button on TABLETOP.
20. ACID has no tie and no time mode. Its SLIDE mark probably sits on the other note of the pair (assumed).
21. KNOB ROW has no tempo, duty, active step, slide or step jump.
22. QUADKEY has no drum mode, no scenes, no earlier shift, no quantize switch.
23. BOOM has no fill in, A/B variation or step-size control.
24. CRATE has no loop, reverse, level, pan, filter or envelope, and only two velocities.
25. A PRE send stops when the track is muted. On the 1402VLZ4 it does not.
26. One PRE/POST switch covers all sends of a track. Sends are stereo and panned.
27. CUT and RES refuse to turn while FILT is off.
28. SAMPLER and SOUNDFONT have no sample or preset choice. SOUNDFONT has no envelope knobs.
29. Master fader is before master EQ, OTT/DUST and limiter.
30. ORBIT has 3 rings of 16 steps, no velocity, sustain or cycles.
31. EQ points differ (150 Hz, 1 kHz, 6 kHz, ±12 dB). No low cut.
32. ACID has SLIDE time and DIST knobs that the unit does not have.
33. Boxes have no bypass. FILTER is one filter, not two in series.

## Not checked

- No manual page was read. Verify each **S** and **A** row before you build from it.
- I did not run the app, listen to a sound or make a screenshot. All "Ours" rows come from reading code.
- I did not read `tt/draw.cpp`, so labels and meters on screen are not audited.
- The engine internals of the synths and effects were not compared with the units' sound.

## Other things seen

- `tabletop.cpp:994`: a LIVE 4 group MUTE does not call `mark_modified()`.
- `docs/TABLETOP.md` differs from the code: THUMP, CHOPPER, SOUNDFONT envelope knobs, MINIKEY HOLD.

## Sources

All are search result summaries of 2026-12-31.

| n | Source |
|---|---|
| S1 | https://support.roland.com/hc/en-us/articles/201963539-TR-808-Technical-Specifications |
| S2 | https://archive.org/stream/synthmanual-roland-tr-808-owners-manual/rolandtr-808ownersmanual_djvu.txt and https://djjondent.blogspot.com/2020/09/how-to-program-roland-tr-808-quick.html |
| S3 | https://www.elektron.se/media/2026/10/Digitakt-User-Manual_ENG_OS1.54_260930.pdf and https://www.elektron.se/wp-content/uploads/2024/09/Digitakt_Quick_Guide_ENG_230308.pdf |
| S4 | https://www.manualslib.com/manual/2166470/Elektron-Digitakt.html?page=41 (the search mixed Digitakt and Digitakt II) |
| S5 | https://www.bax-shop.nl/downloads/products/9000-0034-9970/djm-750mk2_manual_en.pdf |
| S6 | https://mackie.com/img/file_resources/1402VLZ4_OM.pdf and https://mackie.com/img/file_resources/1402VLZ4_SS.pdf |
| S7 | https://dl.arturia.net/products/keystep-37/manual/keystep-37_Manual_1_1_EN.pdf and https://downloads.arturia.net/products/keystep/manual/KeyStep_Manual_1_1_2_EN.pdf |
| S8 | https://www.manualslib.com/manual/1903353/Arturia-Keystep-Pro.html and https://www.arturia.com/images/kb/articles_faq/keystep_pro_2.0/ksp_2.0_CheatSheet-v3.pdf |
| S9 | https://www.manualslib.com/manual/2576697/Torso-Electronics-T-1.html and https://www.bhphotovideo.com/lit_files/976203.pdf |
| S10 | https://www.libble.eu/korg-sq-1/online-manual-825625/ |
| S11 | https://en.wikipedia.org/wiki/Roland_TB-303 |
| S12 | https://archive.org/stream/synthmanual-roland-tb-303-owners-manual/rolandtb-303ownersmanual_djvu.txt and https://www.musicradar.com/news/producers-guide-roland-tb-303 |
| S13 | https://www.manualslib.com/manual/3730269/Roland-Sh-101.html and https://archive.org/stream/roland_Roland_SH101_Service_Manual/Roland_SH101_Service_Manual_djvu.txt |
| S14 | https://www.manualslib.com/manual/1185829/Roland-Juno-106.html and https://en.wikipedia.org/wiki/Roland_Juno-106 |
| S15 | https://en.wikipedia.org/wiki/Roland_Alpha_Juno and https://www.vintagesynth.com/roland/alpha-juno-2 |
| S16 | https://userguides.novationmusic.com/hc/en-gb/articles/26207162799506-Mixing-and-performing-on-your-Circuit-Tracks |
| S17 | https://cdn.korg.com/us/support/download/files/f160e38a8112b463f6546dad35091bd5.pdf |
| S18 | https://pichenette.readthedocs.io/en/latest/modules/braids/manual/ |
| S19 | https://help.uaudio.com/hc/en-us/articles/33538271334164-Roland-RE-201-Space-Echo-Manual and https://musicradar.com/news/producers-guide-roland-space-echo |
| S20 | https://www.manualslib.com/manual/799442/Dbx-166xs.html |
| S21 | https://static.roland.com/assets/media/pdf/BF-3_eng01_W.pdf |
| S22 | https://rolandcloud.com/news/juno-60-chorus-software-effect |
| S23 | https://en.wikipedia.org/wiki/Korg_MS-20 and https://docs.cherryaudio.com/cherry-audio/instruments/ps-20/filters |

"S (`docs/TABLETOP.md`)" means: the table in that file. Its authors read search summaries only.
