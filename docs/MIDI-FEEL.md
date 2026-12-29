# HUMANISE and MIDI FEEL

Two settings make notes late. Both are off by default. Off renders the same bytes as before.
Both are saved in the project. Both use a fixed random function, so a render repeats exactly.

| Setting | Where | What it does |
|---|---|---|
| HUMANISE | PROJECT screen | Each note is late by a random time from 0 up to the amount. No rig needed. |
| MIDI FEEL | PROJECT > MIDI FEEL | Each note of a patched instrument is late as in a hardware MIDI rig. |

With both on, the two delays add.

## HUMANISE

| Item | Value |
|---|---|
| Amounts | OFF, 5, 10, 20, 30 ms (assumed: a choice, not measured data) |
| Draw | uniform from 0 to the amount, one for each note |
| Mean delay | half the amount (by the model) |
| Measured at 20 ms, n = 96 notes | mean 10.72 ms, min 0.09 ms, max 19.61 ms |
| Project file | `"humanise": <ms>`; a file value is limited to 0 to 50 |

The random time comes from the note's place: time from the start of play, track, instrument and
pitch. A repeated loop therefore draws new times. A new render of the same song draws the same times.

## MIDI FEEL

### Model

A sequencer has 4 MIDI OUT sockets, A to D. Each socket has one cable. A rig has up to 8 boxes.
Each box plays one instrument and hangs on one socket.

```
delay = wait for the cable
      + time to send the note
      + THRU hops x THRU time
      + response time of the box
      + random jitter (0 to JITTER)
```

| Part | Rule |
|---|---|
| Cable | 1 byte takes 320 us. A note-on is 3 bytes: 960 us. |
| Queue | Notes on one tick leave one after another: socket by socket, then down each cable in your order. |
| RUN STAT | A note to the same box as the message before it takes 2 bytes: 640 us. |
| SERIES | Daisy chain. A box has one hop for each box above it. |
| PARALLEL | THRU box. Each box has one hop. All boxes still share one cable, so the queue stays. |
| Chord | Its notes are 640 us apart (960 us with RUN STAT off), unless the song already strums it. |

### Settings

| Name | Default | Range | Why it is there |
|---|---|---|---|
| FEEL | OFF | ON, OFF | Compare with the rig off. |
| RUN STAT | ON | ON, OFF | Changes the queue by 320 us a note. |
| SEED | 00 | 00 to FF | Picks another set of random times. |
| JITTER | 0.5 ms | 0 to 20 ms | The random part of a real rig. |
| THRU | 0.003 ms | 0 to 2 ms | A THRU socket or a software copy. |
| RESP (each box) | 3.0 ms | 0 to 25 ms | Differs from box to box. |
| SERIES / PARALLEL (each socket) | SERIES | | The connection. |
| Order of the boxes | the order added | | The send order and the hops. |

The screen shows MEAN and SPRD (max minus min) for each box, over 4 bars from the start of the song
part under the SONG cursor. The footer shows the note count n and the min and max of the box under
the cursor. HUMANISE is part of these numbers when it is on.

## The bar grid

A note can only come late. The sequencer's own times never move. The delay is added to the event
that goes to the sound engine or the MIDI cable. No delay adds up over bars (test: `test_no_drift`,
16 bars). The mean delay shifts the whole part late. The metronome is not delayed.

Events of one track keep their order. A note-off is as late as the note before it on that track.

## Where the numbers come from

"Snippet" means: a web search returned the text. I did not open the page.

| Number | Value used | Source | Status |
|---|---|---|---|
| Baud rate, bits a byte | 31,250 baud, 10 bits, 320 us | [Cornell MIDI notes](https://people.ece.cornell.edu/land/courses/ece4760/FinalProjects/s2000/selan/midi.html) | known standard; snippet |
| THRU socket | 0.003 ms a hop | [Music Technology: MIDI timing delays](https://www.muzines.co.uk/articles/midi-timing-delays/10529): about 0.5 us to a few us | snippet |
| Software THRU | about 1 ms | same article | snippet |
| Sequencer jitter | 0.5 ms | [Don Solaris, REAPER jitter study](https://www.donsolaris.com/?author=1): Atari ST mean 0.03 ms, max 0.25 ms; ASR-10 mean 0.347 ms, max 2.7 ms. n not given | 0.5 is my assumption; snippet |
| Synth response | 3.0 ms | [Sound On Sound, The Truth About Latency](https://www.soundonsound.com/techniques/truth-about-latency-part-1): Korg M1 3.2 ms | snippet, n = 1 synth |
| Synth response range | about 2 to 14 ms | [Music Technology, Delaying Tactics, 1992](http://www.muzines.co.uk/articles/delaying-tactics/2337): monotimbral synths; 40 ms or more under load | snippet, n not given |
| Sampler response | 3.0 ms (same as synth) | I do not know. I found no measured value for an early-1990s sampler. | assumption |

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
