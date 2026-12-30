# HUMANISE and MIDI FEEL

Two settings make notes late. Both are off by default. Off renders the same bytes as before.
Both are saved in the project. Both use a fixed random function, so a render repeats exactly.

| Setting | Where | What it does |
|---|---|---|
| HUMANISE | PROJECT screen | Each note is late by a random time from 0 up to the amount. No rig needed. |
| MIDI FEEL | PROJECT > MIDI FEEL | Each note of a patched instrument is late as in a hardware MIDI rig. |

With both on, the two delays add.

## Source marks

Every range and value below has a mark.

| Mark | Meaning |
|---|---|
| sourced | A named page gives the number. We saw its text in a search result only, and did not open the page. |
| derived | Arithmetic on a sourced number. |
| assumed | Our choice. No source for it. |
| measured | Measured on this program. |

**No response figure for a sampler was found.** **No figure for the jitter of a synth or sampler
response was found.** The jitter figures that were found are for sequencers.

## HUMANISE

| Item | Value | Mark |
|---|---|---|
| Amounts | OFF, 5, 10, 20, 30 ms | assumed |
| Project file | `"humanise": <ms>`, limited to 0 to 50 ms | assumed |
| Draw | uniform from 0 to the amount, one for each note | assumed |
| Mean delay | half the amount | derived from the draw |
| At 20 ms, n = 96 notes | mean 10.72 ms, min 0.09 ms, max 19.61 ms | measured |

The random time comes from the note's place: time from the start of play, track, instrument and
pitch. A repeated loop therefore draws new times. A new render of the same song draws the same times.

## MIDI FEEL

### Model

A sequencer has 4 MIDI OUT sockets, A to D (assumed). Each socket has one cable. A rig has up to 8
boxes (assumed). Each box plays one instrument and hangs on one socket.

```
delay = wait for the cable
      + time to send the note
      + THRU hops x THRU time
      + response time of the box
      + random jitter (0 to JITTER)
```

| Part | Rule | Mark |
|---|---|---|
| Cable | 1 byte takes 320 us. A note-on is 3 bytes: 960 us. | 320 us sourced; 3 bytes assumed (the MIDI rule, no page recorded); 960 us derived |
| Queue | Notes on one tick leave one after another: socket by socket, then down each cable in your order. | assumed |
| RUN STAT | A note to the same box as the message before it takes 2 bytes: 640 us. | assumed (the MIDI rule, no page recorded) |
| SERIES | Daisy chain. A box has one hop for each box above it. | assumed |
| PARALLEL | THRU box. Each box has one hop. All boxes still share one cable, so the queue stays. | assumed |
| Chord | Its notes are 640 us apart (960 us with RUN STAT off), unless the song already strums it. | derived |

### Settings

| Name | Default | Mark of the default | Range | Mark of the range | Why it is there |
|---|---|---|---|---|---|
| FEEL | OFF | assumed | ON, OFF | | Compare with the rig off. |
| RUN STAT | ON | assumed | ON, OFF | | Changes the queue by 320 us a note. |
| SEED | 00 | assumed | 00 to FF | assumed | Picks another set of random times. |
| JITTER | 0.5 ms | assumed | 0 to 20 ms | assumed | The random part of a real rig. |
| THRU | 0.003 ms | sourced | 0 to 2 ms | assumed | A THRU socket or a software copy. |
| RESP, a synth | 3.0 ms | sourced, n = 1 synth (3.2 ms, rounded) | 0 to 25 ms | assumed | Differs from box to box. |
| RESP, a sampler | 3.0 ms | assumed: no figure found | 0 to 25 ms | assumed | The same control. |
| SERIES / PARALLEL (each socket) | SERIES | assumed | | | The connection. |
| Order of the boxes | the order added | assumed | | | The send order and the hops. |

The screen shows MEAN and SPRD (max minus min) for each box, over 4 bars from the start of the song
part under the SONG cursor. The footer shows the note count n and the min and max of the box under
the cursor. HUMANISE is part of these numbers when it is on.

## The bar grid

A note can only come late. The sequencer's own times never move. The delay is added to the event
that goes to the sound engine or the MIDI cable. No delay adds up over bars (test: `test_no_drift`,
16 bars). The mean delay shifts the whole part late. The metronome is not delayed.

Events of one track keep their order. A note-off is as late as the note before it on that track.

## Where the numbers come from

| Number | Value used | Source | Mark |
|---|---|---|---|
| Baud rate, bits a byte | 31,250 baud, 10 bits, 320 us | [Cornell MIDI notes](https://people.ece.cornell.edu/land/courses/ece4760/FinalProjects/s2000/selan/midi.html) | sourced (also the known standard) |
| THRU socket | 0.003 ms a hop | [Music Technology: MIDI timing delays](https://www.muzines.co.uk/articles/midi-timing-delays/10529): about 0.5 us to a few us | sourced |
| Software THRU | about 1 ms (not a default; inside the THRU range) | same article | sourced |
| JITTER | 0.5 ms | [Don Solaris, REAPER jitter study](https://www.donsolaris.com/?author=1): sequencers. Atari ST mean 0.03 ms, max 0.25 ms; ASR-10 sequencer mean 0.347 ms, max 2.7 ms. n not given | assumed. The source figures are sequencer jitter |
| Synth response | 3.0 ms | [Sound On Sound, The Truth About Latency](https://www.soundonsound.com/techniques/truth-about-latency-part-1): Korg M1 3.2 ms | sourced, n = 1 synth |
| Synth response spread between models | about 2 to 14 ms; 40 ms or more under load | [Music Technology, Delaying Tactics, 1992](http://www.muzines.co.uk/articles/delaying-tactics/2337): monotimbral synths | sourced, n not given. The program does not use it |
| Sampler response | 3.0 ms (same as synth) | none found | assumed |
| Jitter of a synth or sampler response | none of its own; JITTER covers all | none found | assumed |

To settle the sampler value: send note-ons to the sampler, record the MIDI line and the audio output
on one stereo recorder, and measure the gap for 100 notes or more.

The model does not have: a slow response under a heavy load, jitter that differs for each box, MIDI
clock, controller data on the cable (only notes take cable time).

## Limits

| Limit | Status |
|---|---|
| An EXTERNAL instrument is real gear. The rig does not delay it. HUMANISE does. | tested for the rig |
| A muted track uses cable time in live play. A render skips it. The delays can differ. | read in the code, not tested |
| RESAMPLE renders the picked tracks only. Only they use cable time. | read in the code, not tested |
| A LIVE launch can drop an off-grid note that the delay moved past the launch point. | inferred, not tested |
| Auditions and live keys are not delayed. | read in the code |
| MIDI clock out was not checked. | not checked |

Code: `native/songcore/midi_feel.h`. Tests: `tools/tests/feel_test.cpp`, `tools/tests/feel_ui_test.cpp`.
