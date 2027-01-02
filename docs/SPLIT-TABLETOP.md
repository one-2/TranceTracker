# TABLETOP apart from the tracker (issue #151)

Design only. No code changes. The owner decides before code moves.

## Recommendation

1. Keep one repository.
2. Keep the engine as it is: the CMake targets `pockettracker` and `songcore`.
3. Split `pt-ui` into three libraries: `pt-kit`, `pt-tracker` and `pt-tabletop`.
4. `pt-tracker` and `pt-tabletop` do not include each other. Both use `pt-kit` and the engine.
5. Then add a second app, TABLETOP, from the same repository. Both apps open the same `.ptp` file.
6. Keep TABLETOP in the tracker until the owner says to remove it.

The main work is not in the engine. The engine already has no UI include.
The main work is the TABLETOP controller. It is part of the tracker's `InputDispatcher` class.

## Coupling now

Measured at `origin/preview` 98f6f0ec. Line counts include comments and blank lines. n = one count.

| Part | Files | Lines |
|---|---|---|
| Engine: sound (`native/`, not `songcore`, `ui`, `tabletop`, vendor) | 142 | 27402 |
| Engine: sequencer (`native/songcore`) | 65 | 19810 |
| TABLETOP: `native/tabletop`, `dispatch/layers/tabletop*`, `ui/tabletop_map.h` | 30 | 11214 |
| Case faders, used by both: `dispatch/sliders.cpp`, `ui/slider_state.h` | 2 | 677 |
| `native/ui` without the two rows above and fonts (tracker and kit, not yet apart) | 194 | 43580 |
| Shell C++ (without the window icon data) | 80 | 11183 |
| Android Kotlin | 10 | 2113 |

- `help_text.h` has 4947 lines. The TABLETOP help entries are its last 1644 table lines.
- The TABLETOP tests `tabletop_test`, `onestep_test`, `slider_test` and `manual_test` have 6670 lines.

### Includes that cross (measured by a script over `#include "..."`)

| From | To | Edges | What |
|---|---|---|---|
| Engine | any UI | 0 | `pockettracker` and `songcore` also have 0 undefined `pt::ui` or `pt::tabletop` symbols |
| Sound ↔ `songcore` | each other | 29 and 17 | The two form one engine. Do not try to part them |
| TABLETOP | `songcore` | 34 | Mostly `model.h` |
| TABLETOP | sound | 1 | `strip.h` → `eq-band-math.h` |
| TABLETOP | `ui` | 21 | `canvas`, `theme`, `layout`, `playhead`, `help_topic`, `dispatch_common.h`, four tracker modules |
| `ui` | TABLETOP | 7 | `app_state.h`, `layout.cpp`, `help_topic.cpp`, `buttons.cpp`, `perf_log.cpp` |
| Shell | TABLETOP | 0 | The shell uses only `slider_state.h` |

TABLETOP takes these from tracker modules: `draw_knob` (`rack.h`), `level_to_height_px` (`mixer.h`),
`filter_types` (`instrument_editor.h`), `DrumKnob` (`drum_panel.h`).

### Link level (measured: `nm` on the `pt-ui` objects, Release, x86-64)

- The 8 TABLETOP objects need 22 symbols from 10 other objects. `canvas` has 7, `factory_files` 4, `chords` 3.
- Other objects need 24 symbols from 7 TABLETOP objects.
- This does not count inline functions in headers.

### The controller

- The 6 `layers/tabletop*.cpp` files define 133 `InputDispatcher` functions (counted by name match).
- They call 8 other dispatcher functions: `mark_modified`, `before_long_operation`, `toggle_mute_solo`,
  `toggle_tape`, `live_row_armed`, `restore_full_playback`, `on_r_combo_commit`, `give_factory_soundfont`.
- They use 3 shared members: `s_` (the app state), `host_` (the song host), `files_`.
- `AppState` holds `tabletop::State` by value.
- `layout.cpp`, `help_topic.cpp`, `chords.cpp` and `confirm.cpp` branch on TABLETOP.

### Types that cross

- TABLETOP takes `Project`, `Phrase`, `PhraseStep`, `Chain`, `Note`, `FxSlot`, `Instrument`,
  `Track`, `Insert`, `EqBand`, `KnobLane` and the bus types from `songcore`.
- TABLETOP takes `Canvas`, `Theme`, `TrackPlayhead`, `LiveQueue` and `HelpTopic` from `ui`.
- The tracker takes `tabletop::State`, `Screen`, `Rig` and `DeviceKind` from TABLETOP.

### What TABLETOP takes from the tracker's song model

TABLETOP has no sequence format of its own. It writes the tracker's song.

| TABLETOP thing | Song model |
|---|---|
| Pattern 1 to 8 | SONG row 00 to 07, then chain, phrase, 16 steps |
| Length | `HOP 00` on a step |
| Accent, slide | `7F` in the V column, `LEG 00` |
| Device | One or more tracks and an instrument |
| Mixer, boxes | Track fields, master fields, `fxSlots`, `eqPresets` |
| Swing, tempo | `grooves`, `tempo` |
| Knob automation | `Project::knobLanes`. The engine plays it |
| Devices and cables | `Project::tabletop`. The engine reads only `present` (`setTableVoices`) |

So `songcore` stays whole in the engine, with `TableLayout` and `KnobLane`. The file format does not change.

## Target

| Library | Holds | Uses |
|---|---|---|
| engine (`pockettracker`, `songcore`) | DSP, synths, effects, song model, file read and write, sequencer, render | vendor |
| `pt-kit` | canvas, theme, fonts, buttons, key map, files, settings, autosave, frame with top panel and right bar, help drawing, confirm, keyboard, file browser, PROJECT, SETTINGS, faders, knob and meter drawing | engine |
| `pt-tracker` | SONG, CHAIN, PHRASE, TABLE, INSTRUMENT, MIXER and the other tracker screens, their input and help text | kit |
| `pt-tabletop` | `native/tabletop`, the TABLETOP controller and its help text | kit |
| `pt-ui` | an empty target that links the three, so tests and the stream page keep one name | all three |

| App | Holds |
|---|---|
| TranceTracker | kit, tracker, tabletop (as now) |
| TABLETOP | kit, tabletop |

- One interface, `Page`, joins kit and TABLETOP: open, handle a gesture, draw, help topic, map letters.
- One interface, `Host`, gives the controller the 8 functions and 3 members above.
- The two apps share the file, not the live state (as `docs/TABLETOP.md`, "Companion app first").
- On Android the second app has its own application ID and its own folder grant. The user picks the
  same folder in both. Both apps edit on the phone.
- No new library dependency. No new touch input. The screen size does not change.

## Steps

Each step is one pull request or more. Each merges alone. "Same" means byte-identical audio and pixels
against the parent commit. Sizes are assumed, except the measured line counts.

| # | Step | Size | Risk |
|---|---|---|---|
| 1 | Add the "same" check (below). Add TABLETOP songs and the missing TABLETOP screens to it | 200 to 300 new lines | Low |
| 2 | Move the four shared drawing helpers to kit headers. Give `perf_log` a callback in place of `rig.h` | about 150 lines | Low |
| 3 | Add `Page`. Replace the TABLETOP branches in layout, help, chords, buttons and confirm. Hold TABLETOP's state by pointer | 300 to 500 lines | Medium: the order of gestures can change |
| 4 | Move the controller into `TabletopController` with `Host`. One pull request for each layer file | 4343 lines: boxes 274, starter 93, orbit 239, lanes 296, record 613, main 2828 | High: a large diff. Open branches conflict |
| 5 | Move the TABLETOP help entries to `tabletop/`. Join the two tables at compile time. Keep the `HelpTopic` order | 1644 lines moved | Medium: the `static_assert` checks count and order |
| 6 | Split the CMake list into the three libraries. Move no directory | about 100 lines | Low |
| 7 | Add the TABLETOP app: entry point, Gradle flavor, package, CI build | 300 to 600 lines | Medium: a second release to keep up |

- Step 1 comes first. Steps 2 and 3 come before step 4. Steps 5 to 7 follow in order.
- A thin form of step 7 exists before steps 5 and 6 (issue #160): the same code with `-PptTabletop`, its
  own application ID, name and icon, and `PlatformCaps::tabletopOnly`. It has no separate library.
- Step 4, first pull request: add `Host` and the empty controller. Then move one file at a time.
- Step 7 does not change the tracker's output. The TABLETOP screens of both apps must be the same.
- Start step 4 when few TABLETOP branches are open. 21 remote branches with commits since 2026-12-26
  are not merged by ancestry and change these files. Some can be squash-merged already.
- The history since 2026-12-01 has 48 commits that change a `tabletop` path. 42 of them also change
  `input_dispatcher`, `help_text`, `help_topic`, `layout` or `app_state`. Steps 3 to 5 lower this.

## Tests, CI and builds

### The "same" check (step 1)

- Audio: build `render_ptp` from the parent and from the head. Render and `cmp`.
- The fixtures and the demo song have no `tabletop` key. No render comparison covers TABLETOP now.
  Add the starter song and a full song from `tools/bench/tabletop_load.cpp --save`.
- Pixels: run `screen_test --shots` on both and `cmp` each image. Measured: 169 images, 2 runs of one
  build, 0 differ. 19 file names contain `tabletop` or `tt`. They do not cover all TABLETOP screens.
- Run both on one machine with one compiler. arm64 and x86-64 audio differ.

### Other changes

| Item | Change |
|---|---|
| Tests | `pt-ui` keeps its name. No test calls a `tabletop_*` function (grep, 0 matches). Tests include headers that can move |
| `keys_test` | No new help line. It must pass after steps 3, 4 and 5 |
| `tools/ci/input_check.py` | Add `native/tabletop/**`. It does not scan that folder now. Do this in step 1 |
| New libraries | Copy the `pt-ui` flags: `-fno-fast-math -ffp-contract=off`, `/fp:precise`, `PT_WERROR`, `PT_HANDHELD` |
| Android | Steps 1 to 6: none in Gradle. Step 7: two APKs in `ci.yml`, `mobile-test.yml`, `release.yml` |
| Desktop, handheld, web | Steps 1 to 6: none expected. A TABLETOP package for them is a separate choice |
| trance-radio, stream page | Engine paths and target names stay. `pt-ui` stays |

## What stays

- One repository, one version number, one `.ptp` format.
- The engine's paths, target names and compiler flags.
- The tracker screens, their shortcuts and help text.
- TABLETOP's controls, help text and screens.
- The TABLETOP button on PROJECT.
- One screen size. Touch only on the simulated buttons.

## Rejected

| Option | Reason |
|---|---|
| Two or three repositories now | Each song model change then needs a pin move in two places, as `engine.pin` does for the radio |
| Copy the tracker UI into a TABLETOP app | Two copies of file, settings and help code |
| TABLETOP with its own song format | The tracker then cannot open a TABLETOP song |

## Choices for the owner

1. Make a second app (step 7), or stop after step 6 with one app and clean libraries.
2. Remove TABLETOP from the tracker after step 7. This changes pixels, so it is not a step above.
3. Name and icon of the second app.
4. The owner also wrote "Ig the tracker just becomes the engines". I do not know what it means. This
   design keeps the tracker screens. If it means "remove the tracker screens", say so before step 2.

## Not checked

- No step is tried. The sizes of steps 1, 2, 3, 6 and 7 are assumed.
- Which tracker screens TABLETOP can open (INSTRUMENT, EQ, send editor). Check in step 3. Each one
  goes to `pt-kit`, or the TABLETOP app does without it.
- Android, SDL desktop, handheld, web and Windows builds. ASan. The render comparisons against old commits.
- The `trance-radio` repository and its CMake.
- Two apps that hold the same file open at once.
- APK size of the second app. F-Droid rules for a second app.
