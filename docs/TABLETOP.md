# TABLETOP: design

TABLETOP is a popup inside the tracker. It shows a table with a mixer, drum machines, sequencers and
instruments. You cable them and play them with the ten buttons. It owns no notes: every step is in a
phrase, so the tracker screens and the tabletop show one song.

This is a design. No app code changes. The images are drawings, not screenshots of a working screen.

Labels in this document: **measured** (I ran it), **read** (in the code or manual of this tree),
**inferred**, **assumed**,
**not verified** (no manual or official page that we read supports it).

## Principle: we rebuild hardware

This rule of the owner comes before the design below. Each mixer, box, instrument and control of
TABLETOP does what the real unit does: the same controls, in the same signal order. Where a choice is
open, do what the hardware does. Model on open projects of real units.

The controls imitate the hardware too: do what the hardware does. A function that no real unit has
follows a common convention.

The controls are as few and as simple as possible. The player builds muscle memory and forgets the
screen.

Every fact about a real unit has a citation to its manual or an official page, or says **not verified**.
A citation such as `[808 p6]` is PDF page 6 of that document. `[J106 "DCO"]` is a section of a text with no
page marks. The documents: [808](https://archive.org/details/synthmanual-roland-tr-808-owners-manual) (TR-808 owner's manual),
[303](https://archive.org/details/synthmanual-roland-tb-303-owners-manual) (TB-303 owner's manual),
[J106](https://archive.org/details/synthmanual-roland-juno-106-owners-manual) (Juno-106 owner's manual),
[SQ](https://cdn.korg.com/us/support/download/files/bbfeff342894daac1ecf1c3e087b5b67.pdf) (SQ-1 owner's manual).
Others have their link where they are cited. [TABLETOP-AUDIT.md](TABLETOP-AUDIT.md#manuals) lists all.

The mixer follows the rule: the mix bus is one more channel strip, with the same controls as the other
channels. It has no sends.

The tracker screens keep their own way.

## Contents

1. [Screens and jam flow](#1-screens-and-jam-flow)
2. [Devices](#2-devices)
3. [Song data](#3-song-data)
4. [Platforms](#4-platforms)
5. [Build plan and choices](#5-build-plan-and-choices)

## 1. Screens and jam flow

### Rules

- The screen size does not change.
- Only the buttons control it. There is no touch or mouse action on the screen.
- A drum machine or an instrument (a **sound device**) owns one track and its instrument slots. Two sound
  devices do not share them. Sequencers and mixers own none.
- Every voice of every device can play on one step. A device does not cut or block another device.
- Every screen stands in the tracker's frame (`native/ui/layout.h`): the top panel, the screen in the editor
  place (510×392), and the right bar with BPM, the note monitor and the letter map. The manual pages cover
  the whole screen.
- The top panel is the tracker's: the visualizer or the guide, as TOP PANEL says. A held button raises it.
  The guide says what the buttons do on the control under the cursor.

### Screens

| Image | Screen |
|---|---|
| ![Table](tabletop/01-table.png) | **Table.** The devices you placed, their tracks and some of their cables. `TRACKS 7/8` is the track budget. |
| ![Shelf](tabletop/02-shelf.png) | **Add device.** Five kinds. Each device shows how many tracks it uses. |
| ![Cables](tabletop/03-cables.png) | **Cables.** MIDI from a sequencer part to a device. Audio from a device to a mixer input. |
| ![THUMP](tabletop/04-drum.png) | **Drum machine.** Voices, knobs, all 8 lanes, 16 steps of one voice. |
| ![QUADKEY](tabletop/05-quadkey.png) | **Sequencer with 4 parts.** Step edit: pitch, gate, velocity, shift, chance. |
| ![MINIKEY](tabletop/06-minikey.png) | **Small sequencer and arpeggiator.** |
| ![ORBIT](tabletop/07-orbit.png) | **Ring sequencer**. |
| ![KNOB ROW](tabletop/08-knobrow.png) | **16-knob sequencer**. |
| ![ACID](tabletop/09-synth.png) | **Instrument.** Knobs and its own 16 steps. |
| ![DESK 8](tabletop/10-desk.png) | **Mixer 1.** Line desk. |
| ![LIVE 4](tabletop/11-live4.png) | **Mixer 2.** Performance mixer. |
| ![PHOSPHOR](tabletop/12-drum-phosphor.png) | The drum machine in the PHOSPHOR theme. |
| ![AMBER](tabletop/13-desk-amber.png) | The desk in the AMBER theme. |
| ![Phone](tabletop/14-phone.png) | Pixel 8 Pro layout at half size. The button art is a stand-in. |

Draw the images again with `python3 docs/tabletop/make.py`. It needs a C++17 compiler. It uses the
canvas, fonts and themes of the tracker.

### Jam flow

1. On PROJECT, move to the `TABLETOP` row and press A.
2. On an empty place, press A. Choose a device. The tabletop refuses a device when no track is free.
3. The tabletop cables the new device to the first free mixer input. Change cables on the
   cable screen.
4. Press START. The song plays in LIVE mode.
5. Open a device. Move to a step and press A.
6. Move to a pattern button and press A. The pattern starts when the current one ends. Press A again to
   start it at the next bar. This is how LIVE mode queues (read).
7. Mute with R+B. Solo with R+A. Release R first to keep it. L+R plays all again. These are the chords
   of the tracker (read).
8. Move to a knob. Hold A and press a direction.
9. Record (section 5, step 7):
   - **Step record:** enter notes at the cursor.
   - **Live record:** play pads or a MIDI keyboard. The notes go to the nearest step.
   - **Take:** each track writes the chains it played into its SONG column, below an empty row. A muted
     bar writes a silent chain. A column holds 256 rows: 7.4 minutes of 1-bar chains at 138 BPM.
   - **Knobs (ACID, MONO, POLY, SUCKER):** see Knob lanes. Audio goes out with the existing RENDER.

### Buttons

| Buttons | Action |
|---|---|
| D-pad | Move the cursor |
| A | Step on or off. Press a button. Take or plug a cable |
| Hold A, press left or right | Value −1 or +1. A note moves 1 semitone |
| Hold A, press up or down | Value +16 or −16. A note moves 1 octave. `LEN`: +8 or −8 steps |
| A and B | Delete a step, a device or a cable. On an empty step: note OFF |
| B | Back. On the table: go to PROJECT |
| Hold B, press left or right | Steps 1–16, 17–32, 33–48, 49–64 |
| Hold B, press up or down | Queue the next or previous pattern |
| Hold R, press left or right | Previous or next device, also from the mixer |
| Hold R, press up or down | Table, or mixer |
| Hold R, press up, on the table, the cables or the boxes | PROJECT. Again: SETTINGS |
| Hold R, press down, on SETTINGS, then on PROJECT | Back to the TABLETOP screen you left |
| R+B, R+A, L+R | Mute, solo, play all |
| R+START | REC on or off |
| L+B | Undo the last take, wipe or copy |
| L+A, on a step | Copy the pattern to the next empty one |
| SELECT+B, on a step | Wipe the pattern. It asks first |
| START | Play or stop. An empty song runs too: a step you add then plays |
| L+START | Queue the whole pattern row |
| SELECT | Help for the control under the cursor |

B acts when you release it, because B also pages. Each line of this table needs a help entry in
`help_text.h` and a check in `keys_test`.

### The letter map

The map at the bottom right shows where R and the D-pad go. The lit letter is the screen you are on.

| Screen | Letters, top to bottom (`[x]` is lit) |
|---|---|
| Table | `S` / `P` / `X [T] C` / `V` |
| PROJECT, after R+up | `S` / `[P]` / `X T C` / `V` |
| Device (BOOM) | `P` / `T` / the devices, up to 5 / `V` |
| Sequencer | `P` / `T` / QUADKEY: `1 2 3 4`; others: their letter / `V` |
| Mixer | where it was opened from / that screen / `[V]` |
| Boxes, one box | `P` / `X` / the boxes / `V` |

`S` SETTINGS, `P` PROJECT, `T` table, `X` boxes, `C` cables, `V` mixer. A device, sequencer or box shows the
first letter of its name, so two can be the same. On PROJECT after R+up, R+left and R+right do nothing.

### Record

REC is the last button of the pattern row. R+START flips it from anywhere on a device or a sequencer.

| Setting | A+direction on REC | Default |
|---|---|---|
| What a take writes: the pattern's notes, or SONG rows | left, right | Notes |
| Where it ends: after one loop, or at REC off or STOP | up, down | One loop |

- Only the device on screen records. REC follows the screen.
- Stopped, a pad or a MIDI key writes the step under the cursor. The cursor moves on. Keys held together
  share a step.
- Playing, the note goes to the nearest step. A synth key that is let go writes an OFF on a later empty step.
- A take to SONG writes the chain each track of the device played, one row a pass, below the patterns and
  after an empty row. A pass muted for more than half of it gets a silent chain.
- L+B, or A+B on REC, undoes the last take. The tabletop keeps 32 takes until another song is loaded.

#### Knob lanes

Each synth (ACID, MONO, POLY, SUCKER) has one knob lane in each pattern: the automation of its knobs.

| Control | Where | Gestures |
|---|---|---|
| REC | pattern row | as above |
| DUB (overdub) | pattern row, right of REC | A on or off. Lit: on |
| AUTO length, `AUTO 16 LOCK` or `AUTO 12 FREE` | beside CHORD | A lock on or off. A+←/→ 1 step, A+↑/↓ 8 steps (unlocked). A+B locks |
| AUTO boxes | third row, under SLIDE | A sets the step. A+B clears it. B+←/→ pages an unlocked lane |
| A step being set, `EDIT STEP 5, B: DONE` | the knobs | A+direction turns the knob on that step. A+B takes that knob off. B leaves |

- A lit box: the step changes a knob. A half box: the step only puts knobs back where the instrument has them.
- A step set by hand changes that step only: the next step of the lane gets back what it had.
- The knobs show the step's values while it is set, and the playing step's values while REC records.
- While a step is set, a case slider and `M1`/`M2` also write on that step. Any other gesture ends the edit
  and does its own job.
- With REC on (to notes) and the song playing, a knob turn goes on the step that plays. The knob of the
  instrument does not move. A value holds to the next change. Each round of the lane starts from the
  instrument's knobs.
- Locked (the default), the lane has the pattern's length. Unlocked, it loops on its own 1 to 64 steps.
- DUB on (the default) adds to the lane. Off, the take clears the steps it passes. A knob turned then
  is held, and written on the first step of each round. The sequencer walks about 250 ms ahead, so the old
  values of knobs you do not turn still sound while they are cleared.
- The file key is `knobLanes`. Upstream PocketTracker loads the file and plays it without the lanes.
- A device taken off the table leaves its lanes, as it leaves its steps.

### Length

`LEN` is on the pattern row. Hold A and press left or right: 1 step. Hold A and press up or down: 8 steps.
A+B gives 16. The range is 1 to 64.

### Wipe and copy

Both work with the cursor on the steps of a device or a sequencer: STEPS, ACCENT, SLIDE, CHORD, and the
rings of ORBIT. Both act on the pattern on screen, on every track of that device only.

- **L+A copies** the pattern to the next empty pattern, after 8 comes 1. It then selects the copy. While
  the song plays, the copy is queued, as with a pattern button. The copy has its own chains, phrases and
  knob lanes.
  L+A is the tracker's paste key. The tracker's clone, L+B then A, is not usable here: L+B is undo.
- **SELECT+B wipes** the pattern, after `WIPE PATTERN?` with A=YES and B=NO. SELECT+B is the delete of
  the file browser. Notes, hits, accents, and the commands the sequencers write go. `LEN`, `SWG`, PARAM
  changes, knob lanes and other commands stay. A phrase that another SONG row also plays is wiped for both.
- **L+B undoes** both. It is in the same list of 32 as the takes.
- An empty pattern holds no note, hit, command, PARAM change or knob change. A length or a swing alone does not count.

### Length while the song plays

A new `LEN` applies at once. A step is read from the song up to 250 ms before it sounds (read:
`HORIZON_MS`). When the new length ends before the step the track is on, the track goes on at the step
`position modulo length`, with no gap and no restart. Not covered: a queued pattern finishes the old
pass first, and a pass that is made longer in its last 250 ms takes the new length one pass later.

### Swing

`SWG` stands between `LEN` and `REC` on every device and sequencer. Hold A and press left or right: 50, 54,
58, 62, 66, 71, 75. A+B gives 50. This is our convention, not a copy of one unit.

- It is one value for all patterns of the device. It writes `GRV` on step 1 of each pattern, in the last
  free FX column. A new pattern gets it too.
- The groove is a 16TH groove of the tracker, in an unused slot (from 7F down) when no slot holds it.
- `--` means a groove of your own on step 1. A turn replaces the command. The groove stays.
- A step 1 with three commands refuses: `STEP 1 FULL, NO FREE FX COLUMN`.
- MINIKEY keeps its arpeggio `SWING` knob. That one moves the notes that WRITE writes.

### Tempo and metronome

- Every screen shows the BPM in the right bar, as the tracker does. PROJECT has TEMPO.
- `CLK`, after `REC`, is the metronome button of ACID, QUADKEY, CRATE and SAMPLER. A switches it. A with ←/→ or
  ↑/↓ is its level. A+B sets the level to 80.
- It is the metronome of SETTINGS: one for the whole app. It is in no render and in no tape take.

| Unit | Our device | What the manual has | What we have |
|---|---|---|---|
| KeyStep Pro | QUADKEY | Shift + Tap Tempo/Metronome, on or off [KSP p39]. Level knob [KSP p139]. Time division, time signature, count-in, output [KSP p140] | On, off, level |
| Digitakt | CRATE, SAMPLER | ACTIVE, TIME SIG., PREROLL BARS, VOL. FUNC + PTN [DT p36], held, on or off [DT p80] | On, off, level |
| TB-303 | ACID | A metronome sounds while you write the timing with TAP [303 p36] | On, off, level |
| KeyStep, KeyStep 37 | MINIKEY | No metronome found in the text of the manual | none |
| TR-808, SH-101, Juno-106, SQ-1 | BOOM, MONO, POLY, KNOB ROW | No metronome found in the text of the manual (a scan can hide a word) | none |
| All other units | the other devices | **not verified**: no manual | none |

[KSP] is the [KeyStep Pro manual 2.0](https://downloads.arturia.net/products/keystep-pro/manual/keystep-pro_Manual_2_0_EN.pdf),
[DT] the [Digitakt manual, OS 1.54](https://www.elektron.se/media/2026/10/Digitakt-User-Manual_ENG_OS1.54_260930.pdf),
[KeyStep](https://downloads.arturia.net/products/keystep/manual/KeyStep_Manual_1_1_2_EN.pdf) and
[KeyStep 37](https://dl.arturia.net/products/keystep-37/manual/keystep-37_Manual_1_1_EN.pdf).
[303] is the [TB-303 owner's manual](https://archive.org/details/synthmanual-roland-tb-303-owners-manual). Page numbers
are PDF pages.

### ORBIT

ORBIT has one cable, to BOOM or CRATE. It has three rings. Each ring has one drum of the machine.

- PULSES, ROTATE and STEPS (1 to 16) make the ring. A turn writes that drum's hits over the whole pattern.
- The song holds the hits only. ORBIT reads the ring back from them.
- Hits that no ring makes show `--`. The first turn asks `OVERWRITE?`.
- A step where PHRASE put another instrument stays as it is. The ring shows an empty circle there and says
  `SOME STEPS ARE TAKEN`.

### KNOB ROW

KNOB ROW has one cable, to a synth. It has 16 knobs, one for each step of the page.

- A turns a step on or off. A with a direction turns the knob: by a semitone, or by an octave.
- A step that is off keeps the note of its knob until you close the song. The song does not hold it.
- A step that is off adds no note. A step you turn off is a rest: the note before it ends there.

### Rests

This applies to ACID, MONO and every sound that KNOB ROW plays (ticket #87, facts in `TABLETOP-AUDIT.md`).

- A new note is one step long. The tabletop writes an OFF on the next empty step.
- A step you turn off is a rest. A note that rings into it gets an OFF there.
- An empty step holds the note before it on: a tie. Delete an OFF to make one.
- GATE on QUADKEY starts at one step for ACID and MONO. A+B gives that default.
- The song plays as written. A song saved before sounds the same.
- POLY, SUCKER and the others stay as before. We found no rest in the Juno-106 text [J106 "ENV",
  "Assign Mode"]. For the other units: not verified.
- SLIDE on a note after a rest does not slide, as on the TB-303 [303 p44].

### Case sliders

The case has 2 sliders next to the keys. They replace the front knobs of the table.

| Do this | Result |
|---|---|
| Put the cursor on a knob, hold R, move a slider | The slider turns that knob |
| Hold L, move a slider | The slider is free |

- A slider uses pick-up. It writes nothing until it passes the value of the knob.
- The song keeps the connections (`sliders`). A removed device takes its connections with it.
- A song with front knobs loads. Its first 2 connections move to the sliders.
- A song with 3 slider connections loads. It keeps the first 2.
- A build without on-screen buttons has no sliders.

### Macro knobs

Each synth, SAMPLER, SOUNDFONT and MIDI OUT panel has 2 macro knobs, `M1` and `M2`, on the step line.
BOOM and CRATE have none. A macro knob moves up to 8 knobs of its device.

| Buttons | On `M1` or `M2` |
|---|---|
| A | Open its list |
| Hold A, press an arrow | Turn it. Left and right: 1. Up and down: 16 |
| A and B | Turn it to 00 |

The list has one row for each knob: the knob, FROM, TO and the value now.

| Buttons | In the list |
|---|---|
| A on `+ ADD A KNOB` | Add the knob under the panel cursor, or the next one |
| Hold A, press an arrow | Change the knob, FROM or TO |
| A and B | Take the knob out. The knob keeps its value |
| Hold R, press left or right | `M1` or `M2` |
| B | Back to the panel |

- A turn from 00 to FF moves each knob from FROM to TO. TO below FROM turns the knob the other way.
- A new knob has FROM at its value and TO at the top, so it does not move until the macro turns. A knob
  at the top gets TO at the bottom.
- A turn writes the knob values on the instrument. The engine has no macro.
- A CC knob with no CC stays as it is.
- A case slider connects to `M1` or `M2` as to any knob.
- The `tabletop` key keeps the lists. A device that goes off the table loses its lists. Its knob values
  stay on the instrument.

### Condition of a synth

Your synths are yours. Each has an age on SETTINGS: NEW (the start value), PRE-LOVED, BEAT-UP or BUSTED. Each
has its own character, a number in `settings.json`. It is the same in every song and after a restart.

- Units: BOOM, ACID, POLY, MONO, SUCKER. FM, MACRO, SAMPLER, SOUNDFONT, MIDI OUT and CRATE are digital: they
  have none.
- It works on a song with a tabletop only. Other songs render the same bytes as before (measured,
  `condition_test`).
- A change works from the next note. A RENDER uses the same condition.
- NEW is in factory adjustment. Only ACID and MONO move, by at most 1 cent.

**What the manuals say** (archive.org scans of Roland documents). A row marked not verified is a value that
we used but cannot support now:

| Unit | Statement | Source |
|---|---|---|
| ACID (TB-303) | Pitch adjustment: 1 octave of CV is 1.000 V ±3 mV (±3.6 cent) | not verified: no TB-303 service notes read |
| ACID (TB-303) | Replace the batteries when BATTERY CHECK flashes or the sound "becomes inferior" | [owner's manual](https://archive.org/details/synthmanual-roland-tb-303-owners-manual), PDF page 3 |
| MONO (SH-101) | D/A adjustment: ±1 mV (±1.2 cent). TUNE control ±50 cent | [service manual](https://archive.org/details/roland_Roland_SH101_Service_Manual), PDF pages 2 and 6. The cent values for mV are our arithmetic |
| POLY (Juno-106) | The DCO "guarantees an extremely stable pitch". TUNE ±50 cent | [owner's manual](https://archive.org/details/synthmanual-roland-juno-106-owners-manual), introduction and "Specifications" |
| POLY (Juno-106) | VCF adjustment: within ±10 cent. Allow at least 10 minutes of warm-up | not verified: no Juno-106 service notes read |

**Our design values, not hardware facts.** No manual we read says how far a unit drifts with age. These are
the most a unit is off. Its character sets each value between. BUSTED stays inside the ±50 cent of TUNE.

| Age | VCO pitch: ACID, MONO | DCO pitch: POLY, SUCKER | BOOM drum pitch | CUTOFF, of 255 | Level loss |
|---|---|---|---|---|---|
| NEW | 1 cent | 0 | 0 | 0 | 0 dB |
| PRE-LOVED | 8 cent | 2 cent | 12 cent | 5 | 0.5 dB |
| BEAT-UP | 20 cent | 5 cent | 30 cent | 12 | 1.5 dB |
| BUSTED | 45 cent | 10 cent | 60 cent | 24 | 3.1 dB |

- A DCO unit has one tune for all notes (our design). Each note of a chord has its own filter and level.
- There is no slow drift and no warm-up.

**Maintenance.** One fault: ACID, `BAT LOW`. The manual gives the cause (above). What it does to the sound is
our design: 30 cent flat, CUTOFF 12 lower, level 3.1 dB down. The other units have no fault option.

### Related branches

I did not read these branches. They are not in this clone. The notes on the board name them.

| Branch work | Use here |
|---|---|
| Rack panel per synth engine, small synth drawings | The instrument screens |
| MIDI cable screen with a timing model | The MIDI half of the cable screen |
| Drum machines from open-source code | Voices for THUMP |
| Arpeggio generator | The ARP mode of MINIKEY and QUADKEY |

### Starter table and manual

- The first opening of TABLETOP on a new install, on a blank song, lays a table: BOOM, ACID, MONO, DESK 8,
  the LIMIT box on MIX and a one-bar loop at 138 BPM (`ui/dispatch/layers/tabletop_starter.cpp`). The
  manual opens on its first page. `starter.seen`, beside the settings, stops a second time.
- The manual has a page for each major screen (`tabletop/manual.cpp`). SELECT shows the help, SELECT
  again the page. ←/→ turns, START plays, B or SELECT closes.

## 2. Devices

All names are ours. No maker logo or brand lettering appears.

### Mixers

| | DESK 8 | LIVE 4 |
|---|---|---|
| Type | Line desk | Performance mixer |
| Channels | 8, one per track | 4, each a group of tracks |
| Channel controls, top to bottom | TRIM, DRIV, HI, MID, LOW, REV, DEL, PAN, FILT, meter and fader, PRE / POST, MUTE | TRIM, DRIV, HI, MID, LOW, REV, DEL, FILT, meter and fader, PRE / POST, MUTE |
| Master | DRIV, fader, meters | OTT or DUST with DEPTH, ECHO feedback, DRIV, fader, meters |
| Behaviour | PRE: the fader leaves the sends as they are. POST: the fader turns them. A muted channel stops its sends | A knob moves every sound of the group by the same amount. The group fader keeps the balance of its tracks |
| Writes | Track volume, mute and PRE / POST; the instrument values below | The same, and the song master values |

PRE / POST is a value of the track, so it is saved in the song. A new song starts at POST. A song saved
without this value stays at PRE. A switches it. A+B sets
POST. It holds for REV, DEL and the boxes. On LIVE 4 it holds for all tracks of the channel. A channel whose
tracks differ shows `BOTH`, and A sets all of them to POST.

Every knob but DRIV is a value of the instrument, so it is saved in the song:

| Knob | Instrument value |
|---|---|
| TRIM | Volume. It does not lower the sends (read) |
| HI, MID, LOW | An EQ preset: high shelf near 6 kHz, bell near 1 kHz, low shelf near 150 Hz. 1 dB a press, 4 dB up or down, ±12 dB |
| REV, DEL | The sends |
| PAN | Pan (DESK 8 only) |
| FILT | Filter. Left of the middle is low-pass, right is high-pass, the middle is off |

- MIDI OUT has TRIM and PAN only. The other places show `---`.
- The EQ knobs make an EQ preset, from slot 7F down, when an instrument has none. All three at 0 take it off
  again.
- The EQ knobs write no preset of another shape, and none that another instrument, a bus, the master EQ or
  an `EQN` or `EQM` command also uses. The strip shows `EQ` and the slot number there.
- When FILT returns to the middle, the instrument gets its own filter back. The layout keeps the old value.
  A change of mixer takes all FILT knobs off. A filter type that no knob makes, set on INSTRUMENT since, stays.
- The engine runs one master effect, OTT or DUST (read).

DRIV is the desk drive (Airwindows Mackity). `00` is off and leaves the audio as it was. `FF` is +40 dB.
It is a value of the track, the send bus or the song.

- A channel is driven after TRIM, the filter, the EQ and the pan, and before the fader. Its sends get the
  driven sound. A LIVE 4 group has one drive stage for the sum of its tracks.
- A box, REV and DEL have their own DRIV on the box screen. It drives the output of the bus.
- DRIV on MIX drives the sum before the master fader. Stems do not have it.
- A change of mixer sets the channel drives to `00`.

#### Return and MIX strips

Both mixers have a second page. Go right past MIX. It has a strip for REV, DEL and each box on an AUX,
and the MIX strip. The EFFECTS screen keeps the setup of the sends.

| Strip | Controls, top to bottom |
|---|---|
| Return | INS, DRIV, HI, MID, LOW, REV, DEL, PAN, FILT, meter and fader (RET level), PRE / POST, MUTE |
| MIX | INS, DRIV, HI, MID, LOW, PAN, FILT, meter and fader, TAPE |

- Signal order of a return: the box, drive, insert, EQ, filter, PRE send, fader, pan, POST send.
- A return starts at PRE. PRE sends ignore the fader, MUTE and PAN. POST sends follow them.
- REV has no REV knob. DEL has no DEL knob. A send that makes a loop is refused.
- PAN is a balance: it lowers the far side.
- MIX EQ is the master EQ of the song. MIX has no sends. OTT and DUST stay after the EQ.
- A neutral knob does nothing and leaves the audio as it was.

A on an EQ knob moves its band, on each strip. The top of the screen names the point. The 80 Hz,
2.5 kHz and 12 kHz points are the bands of the Mackie 1402VLZ4 (manual, page 14,
<https://mackie.com/img/file_resources/1402VLZ4_OM.pdf>). That desk has fixed bands. The other points
and the switch are our design.

| Band | Points |
|---|---|
| HI | 6, 12, 4 kHz |
| MID | 1, 2.5 kHz, 500 Hz |
| LOW | 150, 300, 80 Hz |

#### Insert jack

Each strip has one insert jack, `INS`. A on an empty jack opens the shelf. A on a box opens its knobs.
A+B takes the box out. A tracker song has no boxes, so it sounds as before.

| Box | Knobs | Effect of the engine |
|---|---|---|
| COMP | THR, RAT, ATK, REL, GAIN | COMP bus |
| LIMIT | GAIN | Master limiter |
| CRUSH | BITS, RATE | Instrument crush |
| DIST | DRIV | Instrument drive |
| OTT | DPTH | Master OTT |
| DUST | DPTH | Master DUST. It delays its strip by 100 samples |

| Strip | Place of the jack |
|---|---|
| Channel | After DRIV, before the fader. HI, MID, LOW and FILT are instrument values, so they come first |
| Return | After DRIV, before EQ |
| MIX | After DRIV, before FILT and PAN. The MIX EQ is in the master chain, so it comes after the box |
| MIX with LIMIT | LIMIT stays at the end of the master chain. GAIN is the LIM value of the tracker |

- A new song and an existing song have LIMIT on MIX. Take it out to free the jack. Loud mixes then clip.
  A LIM value above 00 runs the limiter also with the jack empty.
- On DESK 8 the box belongs to the track. On LIVE 4 the group has one box for the sum of its tracks. A
  change of mixer takes the channel boxes out.
- An empty jack costs no CPU. No CPU budget limits the boxes.
- The knobs of a box do not map to the case sliders.

The box screens of REV and DEL have HI, MID and LOW for the input EQ of the bus. A user-made EQ preset
shows `EQ` and the slot number, and the knobs do not write it.

### Drum machines

| | THUMP | CRATE | CHOPPER |
|---|---|---|---|
| Type | Drum synth | Pad sampler | Break slicer |
| Sounds | 8 voices: MACRO models `KICK`, `SNAR`, `CYMB`, `DRUM` | 8 pads, one sample each | 1 sample, 16 slices |
| Tracks | 1 | 1 | 1 |
| Knobs | PITCH, TIMB, COLR, DECAY, LEVEL, REV, DEL | TUNE, START, END, REV, DEL | TUNE, DECAY, REV, DEL |
| Step extras | Accent (velocity) | Accent | Reverse (`BCK`), stutter (`RPT`) |
| Files needed | None | Yours, or a set with a licence that allows it | The same |

- Each step has its own instrument number (read), so one track holds several voices. The demo song plays
  its kit on 2 tracks this way (read, `tools/demo/make_demo.py`).
- The demo song uses the MACRO drum models today (read). I infer that they are not "chip-like". The owner
  decides that. I did not listen to `DRUM` as `RIM` or `TOM`.
- No 909 model. An 808-type voice comes in only if it is faithful.
- LEVEL is the instrument volume. It does not lower the sends (read).

### BOOM on the table

BOOM has a column for AC and one for each drum, as the TR-808 has [808 p5, p6, p13]. The sources are in
[TABLETOP-AUDIT.md](TABLETOP-AUDIT.md). `LEV` is LEVEL, `DEC` DECAY, `SNAP` SNAPPY, `TUNE` TUNING.

| Row, top to bottom | What it does |
|---|---|
| Knobs | LEVEL, then TONE, DECAY, SNAPPY or TUNING. A switch: LC, MC, HC, CL, MA. On AC: ACCENT LEVEL |
| Pads | The instrument selector. AC is the first place |
| Steps | The hits of the picked drum. On AC: the accent track |

| Press | Does |
|---|---|
| ↑ on the pads | to the knobs of this column |
| A+←/→ on a knob | turns it by 1 (LEVEL) or one place (of 5). A switch: → the named sound, ← the first |
| A+↑/↓ on LEVEL | turns it by 16 |
| A+B on a knob | default: LEVEL C0, ACCENT LEVEL 80, other knobs 3, switch down |
| A on a step with AC picked | accent on or off, for all drums of the step |

- The knobs are saved in the instrument (`drum`), as the tracker's BOOM panel writes them.
- An accent is V `7F` on a step with drums. On a step with no drum it is bit 11 of `hits`, and V `7F` when
  the first drum comes. An older build does not read that bit.
- The tracker's BOOM panel does not show an accent that has no drum yet.

### All sounds on one step

One track belongs to one device. A step of that track holds more than one hit.

| Case | Stored as | Played as |
|---|---|---|
| CRATE: a further pad | The step's `more` list: note, instrument, volume | A voice of its own for each pad |
| BOOM: a drum beyond the `HIT` columns | The step's `hits` bits | As a `HIT` command |
| BOOM: closed and open hat | The same | Our rule: the closed hat stops the open one. Not verified for the TR-808 |
| Two devices | One track each | A device does not stop another device's voice |

- The engine has more voice slots while the song has a tabletop. A song without a tabletop renders the same
  bytes as before (measured, `render_ptp`).
- R+B and R+A on a drum panel mute or solo the whole machine.
- PHRASE shows one note and the `HIT` columns. It does not show the further hits.
- A step where PHRASE put another instrument on the device's track stays as it is. The status line says
  `STEP HAS ANOTHER SOUND`.
- A song from an older build keeps its tracks (BOOM up to 3, CRATE 2, and further tracks for second sounds).
  When no track is free, an older drum machine gives an empty track to a new device.
- An older build does not read the further hits. It plays the song without them.

### Sequencers: what the two models do

Read from the manuals. `[KS p20]` is PDF page 20 of the KeyStep manual 1.1.2. `[KSP p89]` is PDF page 89 of
the KeyStep Pro manual 2.0.

| Behaviour | KeyStep | KeyStep Pro |
|---|---|---|
| Tracks | 1 sequencer or arpeggiator, on a SEQ / ARP switch [KS p11] | 4. Track 1: Seq or Drum. Tracks 2–4: Seq or Arp [KSP p69] |
| Patterns | 8 sequences [KS p11] | 16 per sequencer [KSP p80], 16 scenes [KSP p133] |
| Steps | 1–64 [KS p34] | Up to 64 [KSP p80]. Last Step sets the length [KSP p81] |
| Notes per step | Up to 8 [KS p22–23] | Up to 16 [KSP p80] |
| Drum mode | not verified | 24 tracks. In Poly mode each has its own length. In Mono mode all have one length [KSP p98] |
| Step entry | Record, then keys. Tap writes a rest or a tie [KS p29–31]. Real-time record quantizes to the nearest step [KS p32] | Step record [KSP p86], real-time record [KSP p87], step buttons [KSP p90] |
| Step edit | not verified | 5 encoders: Pitch, Gate, Velocity, Time Shift (earlier or later), Randomness (probability of the step) [KSP p89]. Shift + encoder changes all steps [KSP p86] |
| Arpeggiator | Up, Down, Inclusive, Exclusive, Random, Order, Up x2, Down x2; up to 32 notes [KS p20]. Hold keeps it [KS p21] | Up, Down, Exclu, Inclu, Rand, Order, Poly [KSP p72]. Hold, up to 16 notes [KSP p70] |
| Time | Time Div with 8 settings, Rate 30–240 BPM [KS p12] | Tempo 30–240 BPM [KSP p138] |
| Gate | 10–90 % [KS p24] | Per step [KSP p89] |
| Swing | Off (50 %) or 53–75 % [KS p24] | 50–75 %, with an offset per track [KSP p139] |

The KeyStep 37 differs: swing 52–75 % [KS37 p37], and arpeggio modes Up, Down, Inclusive, Exclusive, Random,
Walk, Pattern, Order [KS37 p53–55].

Manuals:

- KS: [KeyStep manual 1.1.2](https://downloads.arturia.net/products/keystep/manual/KeyStep_Manual_1_1_2_EN.pdf)
- KS37: [KeyStep 37 manual 1.1](https://dl.arturia.net/products/keystep-37/manual/keystep-37_Manual_1_1_EN.pdf)
- KSP: [KeyStep Pro manual 2.0](https://downloads.arturia.net/products/keystep-pro/manual/keystep-pro_Manual_2_0_EN.pdf)

### Sequencers: ours

| | MINIKEY | QUADKEY | ORBIT | KNOB ROW |
|---|---|---|---|---|
| Model | KeyStep | KeyStep Pro | Euclidean ring, as Torso T-1 (not verified) | Knob per step, as Korg SQ-1 [SQ p1]. 2×8 layout: inferred |
| Parts | 1 | 4 | 3 lanes | 1 |
| Patterns | 8 | 16, plus rows as scenes | 8 | 8 |
| Controls | SEQ or ARP, mode, divide, gate, swing, HOLD | Pitch, gate, velocity, shift, chance, length | Pulses, rotate, steps | 16 pitches, 16 gates |
| Good for | Arp and bass lines | The whole table | Fast rhythm changes | Turning a line by ear |

Differences from the models, forced by the tracker:

- A chord is one of 16 shapes with up to 4 notes (read). Free chords of 8 notes are not possible.
- Time shift only delays a step (`LAT`). It cannot move a step earlier.
- Drum mode has 8 voices on 1 track, not 24 lanes.
- Swing and time division are the track groove (`GRV`).

ORBIT uses the same even-rhythm idea as the phrase fill of the tracker (read, `phrase_fill.h`).

### Instruments

Each instrument type is one device with knobs and its own 16 steps.

| Device | Knobs | Notes at once |
|---|---|---|
| ACID | WAVE, CUTOFF, RESO, ENVMOD, DECAY, ACCENT, SLIDE, TUNE, DIST (read) | 1 |
| MONO | The engine parameters, 2 pages | 1 |
| POLY, HOOVER (another branch renames it SUCKER) | The engine parameters, 2 pages | A 4-note chord |
| FM | BRIGHT, ENV, CUT, RES | A 4-note chord |
| MACRO | TIMB, COLR, CUT, RES | A 4-note chord |
| SAMPLER | START, END, CUT, RES, DRIVE | A 4-note chord |
| SOUNDFONT | ATK, DEC, SUS, REL, CUT, RES | A 4-note chord |
| MIDI OUT | CC A–D | Depends on the gear |

**KIT.** CRATE has a `KIT` knob. A + left or right loads the last or next kit on all 8 pads. A+B loads the first kit.
A pad keeps REV and DEL. TUNE, START and END go back. `SAMPLE` still loads one file to one pad. The kits:
[sounds.md](sounds.md#crate-kits).

**PATCH.** Only a unit with patch memory has it. POLY has it: the Juno-106 has 128 patches [J106 introduction,
"I. Memory Functions"]. It is above the pattern row. A + left or right picks one of 10 patches. A+B loads
the patch again. ACID and MONO have none. SUCKER, FM and MACRO have none until a manual shows patch memory
(not verified).

**A device keeps its knobs.** Add it again, in this song or another: its knobs are back. So are its macro knobs.
The mixer strip and the steps do not come along. With two devices of one kind, the last one used wins. A song
that has the device's instrument keeps its own sound. The file is `device-<KIND>.json` beside `settings.json`
(CRATE: one a pad).

**RESET.** Every device panel has it, at the right of the title. Press up from the pattern row (POLY: up, then
right). A asks `RESET SOUND?`. A again resets. The knobs go to the plain sound of the synth, and the macro knobs
to 00. SAMPLER and CRATE keep their samples. SOUNDFONT keeps its file and sound. MIDI OUT keeps its channel and
CC numbers. The steps and the mixer strip stay.

**CHORD.** A device that plays chords has a CHORD control for the step under the cursor: POLY, SUCKER, FM,
MACRO, SAMPLER, SOUNDFONT and MIDI OUT. A sequencer cabled to such a device has it too.

- Press up from the step to reach it. Hold A and press left or right: none, or one of the 16 `CHD` shapes.
  A+B takes the chord off. Left and right alone move the step.
- It writes `CHD` in a free FX slot of the step. A step with three commands shows `CHORD: FX FULL`.
- A step with no note has no chord. A note that is taken off takes its `CHD` with it.
- An inversion set on PHRASE stays when the shape changes.
- ACID and MONO play one note. Their screens say so. BOOM and CRATE have no CHORD.

### Boxes

A box is a send bus: FILTER, COMP, CHORUS, FLANGER, MVERB or BBD, plus the fixed REV and DEL. Cable a
box to a mixer AUX to add the bus. Delete the box to remove it. The tabletop asks first, because this
removes every send to the bus. The CPU budget of the tracker applies: a box can show `NO CPU FOR BUS`.

R+← on the table opens the rack: REV, DEL and the six AUX. A on an empty AUX picks a box from the shelf.
A on a box opens its knobs, its drive (`DRIV`), its return level (`RET`) and the send of each device on the table. A+B takes a
box off after the question of the tracker.

## 3. Song data

### The model

```
pattern n  =  SONG row n−1          (16 patterns = rows 00–0F)
track cell =  one chain
chain      =  1–4 phrases           (16–64 steps)
step       =  note, instrument, V, FX1–FX3
```

The tabletop keeps LIVE mode on. A launched chain repeats until you queue another (read). In SONG mode,
filled rows play one after another, so patterns 1, 2, 3 are also an arrangement.

A sequencer cabled to a device shows the tracks of that device. The sequencer and the device then edit
the same phrases. A moved cable moves no notes.

### Mapping

| On a device | In the song | Cost |
|---|---|---|
| Step on | Note and instrument | — |
| Pitch | Note | — |
| Velocity | V column, 00–7F | — |
| Accent (ACID) | V 64 (hex) or more | — |
| Slide | `LEG` or `PSL` | 1 FX slot |
| Gate, whole steps | OFF on the next empty row | — |
| Gate, part of a step | `KIL` tics (12 tics = 1 step) | 1 FX slot |
| Shift late | `LAT` | 1 FX slot |
| Chance | `CHA` | 1 FX slot |
| Ratchet | `RPT` | 1 FX slot |
| Chord | `CHD` | 1 FX slot |
| Length 1–15, or a shorter last phrase | `HOP 00` on the first row after the end | 1 FX slot on that row |
| Time division, swing | `GRV` on the first row | 1 FX slot on that row |
| Knob | Instrument parameter | Saved in the song |
| Fader, MUTE, PRE / POST | Track volume, track mute, send tap | — |
| REV, DEL, PAN | Instrument sends and pan | — |

### Safe editing

- The tabletop changes only the cells and commands that it shows. All others stay.
- A step with 3 commands shows `FX 3/3`. The tabletop refuses a fourth. It removes nothing.
- A phrase in several chains shows `x2`, `x3`. An edit changes all of them, as on the tracker screens.
- A chain with a transpose shows `TSP`. The step shows the stored note.
- At the first step of a pattern, the tabletop takes a free chain and a free phrase.

### A song that already exists

The tabletop reads the tracks and makes one device for each instrument type it finds. Tracks that share
an instrument join one device. If a share remains, the knob shows `SHARED` and every strip that uses the
instrument moves. The layout can set the first pattern row, so patterns need not start at row 00.

### The layout

The layout holds devices, places, tracks, instrument slots, cables and the first pattern row. Proposed:
one optional `tabletop` key in the `.ptp` file. The loader ignores unknown keys (read,
`project_io.h:4`). So a build without TABLETOP opens the song, and drops the layout when it saves. The
steps stay. The key changes no rendered byte.

### Where the limits bind

| Limit | Value | Where it binds | Change needed to lift it |
|---|---|---|---|
| Tracks | 8 | 8 sound devices fit | 16 tracks: file format, SONG and MIXER screens, 8 engine voices, CPU, upstream compatibility |
| Notes per track | 1, or one 4-note chord. TABLETOP drum machines hold further hits in the step | A synth: one note or one chord a step | A multi-note step for synths |
| Steps per phrase | 16 | Longer patterns use chains. Device steps page by 16 | None |
| FX slots per step | 3 | Gate, shift and chance fill a step | A 4th slot: file format and PHRASE screen width |
| Phrases | 256 | 8 tracks × 16 patterns × 1 phrase = 128. 8 × 8 × 4 = 256, the whole pool. 8 × 16 × 4 = 512 does not fit | A wider pool breaks the 2-digit hex numbers |
| Chains | 256 | 8 × 16 = 128 | None |
| Instruments | 128 | Does not bind | None |
| Send buses | 8, with a CPU budget | Boxes on the table | None |
| Track strip | Volume, mute and send tap only | DESK REV, DEL and PAN are instrument values. One device per instrument keeps this correct | A track strip in the engine and the file |
| Master effect | OTT or DUST | LIVE 4 offers one at a time | A second master slot |

## 4. Platforms

### Companion app first, separate app later

```
native/tabletop/
  rig.*           devices, cables, the layout key
  pattern_view.*  reads and writes steps in the Project (no drawing: testable alone)
  draw.*          draws into ui::Canvas
  input.*         button events to actions
```

The module sees the tracker through one small interface:

```cpp
struct TabletopHost {
    songcore::Project& edit_project();
    void play(); void stop(); bool playing() const;
    void queue_row(int row, unsigned track_mask);
    int  playing_step(int track) const;
    void preview_note(int instrument, songcore::Note note);
};
```

- In the tracker: one row in `ui/overlays.h`, one input layer in `ui/dispatch/route.cpp`, one PROJECT
  row. CONFIRM, help and the keyboard stay above the popup.
- Split later: a second entry point links `native/tabletop`, `songcore` and the canvas, and opens a
  `.ptp`. The two apps then share a song through the file. They do not share live state. MIDI clock can
  keep their tempo together.

### Per platform

| Platform | What it gets |
|---|---|
| Pixel 8 Pro (Android) | The whole tabletop in the portrait skin. Simulated buttons. MIDI keyboard and MIDI OUT |
| Handhelds | The same popup, on real buttons. Fewer boxes run: the bus budget is 5 units on Miyoo Mini and 12 on PortMaster and NextUI (read, `platform_caps.h`; assumed values there). 6 boxes cost at most 24 |
| Desktop | The same, on keys or a gamepad |
| Web | The same popup on keys and on-page buttons. No MIDI: no KEYS IN, no MIDI OUT (read, `main-web.cpp`) |

### Screen size on the Pixel 8 Pro

The canvas stays 640×480. The sizes below come from `ui/touch_layout.h` with the values of the DARK skin
(measured on this host). They assume a full screen with no system bars.

| Display mode | Frame with SCALING `BILINEAR` (the default) | Frame with `INT` |
|---|---|---|
| 1344×2992 (not verified) | 1282×962 | 1280×960 |
| 1008×2244 (assumed second mode) | 962×722 | 640×480 |

At 489 PPI (not verified) and a 2× frame, normal text (15 canvas px) is 1.56 mm high. Small text (10 px) is 1.04 mm
(calculated). Use small text only for names that you learn once. I did not look at it on a phone.

### Drawing and cost

The tabletop draws with rectangles and the bitmap font, as the tracker does. It adds two primitives, disc
and line, for knobs and cables. It draws the whole screen again when something changes. A playing step
light at 138 BPM changes 9.2 times each second. Meters change each frame, as on MIXER.

**Measured** on this x86 host (Threadripper PRO 9975WX, 64 threads, load average 17, release build):

| Frame | Median | Spread | Sample |
|---|---|---|---|
| Mock-up screens (13 screens) | 0.08–0.14 ms | p99 0.10–0.46 ms, max 3.15 ms | n=500 per screen, 1 run |
| Tracker INSTRUMENT screen, `look_tests --cost`, art off | 0.036 ms | range 0.035–0.038 ms | 9 runs of 1000 |

The mock-ups draw less detail than a finished screen: no cursor logic, no song reads.

- It adds no frame buffer and no new texture upload.
- A phone: **not measured**. Assumed: a phone core is at most 5 times slower on this code.
- Audio: the popup adds no audio work. The devices cost what their instruments and buses cost. The CPU
  numbers of the tracker are estimates; no real phone is measured (read, `AGENTS.md`).

## 5. Build plan and choices

### Plan

Line counts are **assumed**. They include tests and help text. For scale, `mixer.cpp` is 416 lines and
`instrument_editor.cpp` is 645 (measured).

| Step | What you can play | Lines | Risk |
|---|---|---|---|
| 1 | Popup from PROJECT. THUMP on 3 tracks, pattern 1, steps on and off, START, mute | 900 | Medium: first popup with its own input; it writes the song |
| 2 | Patterns 1–8: queue, next bar, length | 350 | Medium: LIVE mode and `HOP` |
| 3 | ACID and MONO with knobs and 16 steps. Move between devices | 500 | Low |
| 4 | DESK 8 | 350 | Low |
| 5 | Table, shelf, cables, saved layout. CRATE and CHOPPER. Other instrument types | 900 | Medium: new file key, track budget |
| 6 | QUADKEY and MINIKEY: step edit, 64 steps, chords, scenes | 900 | High: the tabletop must not damage FX cells |
| 7 | Record: pads, MIDI keyboard, take | 500 | High: timing; a take writes many rows |
| 8 | LIVE 4, ORBIT, KNOB ROW, boxes | 700 | Medium |
| 9 | Separate app | 400 | Low to medium |

Total: about 5500 lines (assumed). Step 1 is a usable drum machine. You try each step before the next.

Tests for each step: a headless test writes steps through `pattern_view`, renders the song, and checks
that every field it does not own is unchanged. `keys_test` gets a check for each help line.

### Choices for the owner

| # | Choice | Options | Recommendation |
|---|---|---|---|
| 1 | Drum voices on 8 tracks | a) Voice groups: 8 voices on 3 tracks. b) Raise the tracker to 16 tracks | a. It needs no engine or format change |
| 2 | Where patterns live | a) SONG rows in LIVE mode. b) A separate pattern bank in the layout | a. One song, visible on SONG |
| 3 | Mixer strip controls | a) Instrument values, one device per instrument. b) New track strip in the engine | a first. Choose b if you want one instrument on two strips |
| 4 | A knob turn during a jam | a) Changes the song, as on INSTRUMENT. b) Returns at STOP | a. One rule in the whole app |
| 5 | Where the layout is saved | a) A key in the `.ptp`. b) A second file beside it | a. It moves with the song |
| 6 | Panel look | a) Theme colours. b) Fixed colours per device (wood, silver) | a. All 8 themes work, and OLED stays black |

## Not checked

- No tabletop code exists. No step of the jam flow runs.
- No mock-up was viewed on a phone or a handheld.
- The KeyStep and KeyStep Pro facts come from the manuals. The Torso T-1 behaviour is not checked against a manual.
- The related branches were not read. They can change the drum voices, the rack panels and the cables.
- The MACRO voices as a drum machine were not listened to. No chord or voice group was played.
