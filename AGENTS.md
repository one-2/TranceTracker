# TranceTracker: notes for agents

TranceTracker is a fork of [PocketTracker](https://github.com/conanizer/pockettracker) (GPL-3.0-or-later).
It adds send buses, effects, synth engines, a web preview and a phone test channel.

## Orders of the owner

1. **Chiptune is banned from all demos and radio.** No drums from a chip-like synth model, no dry raw
   pulse or square lead, no fast square arpeggios. The demo and radio style is hypnotic, minimal,
   repetitive, progressive Frankfurt trance. No long melodies.
2. **Every shortcut does what its label says.** A change to input or help text needs a check of both.
3. **SELECT text follows the upstream help style.** Short, plain words. No jargon. Instructions
   ("hold R, press up"), not "button X selects y". Explain a product name briefly ("MVERB: big
   reverb"). Drop needless words ("ADD BUS").
4. Do not offer an instrument that is known to be unfaithful. Use a SoundFont or samples instead.
   No Oberheim, no 909 model, no instrument that needs a ROM.
5. Where open projects already distribute a tool or its data files, use what they distribute.
6. **Make our code as fast as it can be**, without code smells. Keep SOLID and the existing abstractions;
   a middling but usable abstraction stays. Measure before and after. A gain over 4 % in third-party code
   gets a draft ticket for its maintainers; a person reviews it before anything goes upstream.
7. The owner tries a change before it goes to upstream or into `trance`.
8. **The top of the screen names a held shortcut.** While L, R, B, A, SELECT or START is held, the top
   panel says what it does, on every TOP PANEL setting. A popup prints its own buttons. The file browser
   already names its SELECT keys there, so only L and R raise the panel on it. Check: `keys_test`.
9. **The screen keeps the same size at all times.** No screen, popup, theme, skin or line of text may
   grow, shrink or push it. SCALING and a controller plugged in change it, at the user's own request.
   Checks: `screen_test`, `shell/web/smoke.mjs`, `shell/web/stream/smoke.mjs`.
10. **No touch or mouse input on the screen.** The only touch input is on the simulated hardware of the
    case: its buttons and sliders. No tap or drag on the screen. Checks: `screen_test`,
    `tools/ci/input_check.py`.
11. **TABLETOP: we rebuild hardware.** Each mixer, box, instrument and control does what the real unit
    does: the same controls, in the same signal order. Where a choice is open, do what the hardware
    does. The mix bus is one more channel strip. The tracker screens keep their own way.
12. **TABLETOP: imitate the hardware controls.** A control works as it does on the real unit (knob,
    button, hold, combination). A function that no real unit has follows a common convention.
13. **TABLETOP: few and simple controls.** The player builds muscle memory and forgets the screen. Add no
    control that the job does not need.
14. **Hardware facts come from manuals.** A fact about a real unit comes from its manual, service notes
    or an official page that you read, with a citation (document, page, URL). Never from a search
    summary or from memory.
15. **Scope: we rebuild real hardware.** A new instrument or effect is a model of a named hardware unit,
    in code that runs on an Android phone. General software synths (Surge XT, Vital and the like), plugin
    hosts and plugouts are out of scope. Check a request against these orders before any design or
    research. "Do not build" is a valid result: if the real unit cannot be modelled (ROM, licence,
    processor load), say so and stop. Do not propose a substitute. Close a ticket that a new order puts
    out of scope.

## Branches

| Branch | Use |
|---|---|
| `trance` | default branch; do not merge into it until the owner says |
| `preview` | integration branch; the web preview serves its newest good build |
| `feat/**` | work branches; only `feat/**` and `preview` start the checks on push (`fix/**` does not) |
| `mobile-test` | phone builds: `git push origin origin/preview:mobile-test` |

Open a pull request into `preview`. Merge when all checks pass.

## Build and test

```sh
cmake -S tools/tests -B build/head -DCMAKE_BUILD_TYPE=Release -DPT_WERROR=ON
cmake --build build/head -j 4
(cd build && head/bus_tests ../tools/tests/fixtures/v2_basic.ptp)
(cd build && head/alloc_test ../tools/tests/fixtures/v2_basic.ptp)
(cd build && head/repeat_test ../tools/tests/fixtures/v2_basic.ptp)
build/head/va_tests && (cd build && head/va_tracker_test)
build/head/drive_test
python3 tools/demo/make_demo.py build/demo.ptp && cmp build/demo.ptp shell/web/demo.ptp
build/head/demo_test shell/web/demo.ptp build/demo.wav build/demo-resaved.json
python3 tools/ci/demo_check.py shell/web/demo.ptp build/demo-resaved.json build/demo.wav
(cd build && head/keys_test && head/look_tests && head/screen_test)
build/head/tabletop_app_test          # the TABLETOP app reaches no tracker screen
(cd build && head/perf_test)          # docs/perf-log.md
(cd build && head/send_test ../sounds)
(cd build && head/desk_test ../sounds)
(cd build && head/tape_test)
python3 tools/ci/input_check.py
python3 tools/ci/split_check.py         # pt-tracker and pt-tabletop do not include each other
python3 tools/ci/phone_flags.py
```

`tools/tests/` matches `/tools/` in `.gitignore`: add a new file there with `git add -f`.

- `.github/workflows/engine-tests.yml` is the reference list. A version-2 project must render the same
  bytes as on upstream commit `7eb13e43`.
- Change the demo song only in `tools/demo/make_demo.py`, then write `shell/web/demo.ptp` again.
- Every line of help text has a maximum length; a `static_assert` checks it.

## Phone builds

See [docs/MOBILE-TEST.md](docs/MOBILE-TEST.md).

- Do not build a phone APK with `android.injected.*` properties. They mark it `testOnly`, and a phone
  refuses it ("Invalid"). Use `-PptAbi=arm64-v8a`.
- Each phone build has its own version code (`-PptTestBuild=N`). The literal `versionCode` stays for F-Droid.
- A debug build of the same package with another signing key must be removed first.

## CPU

| Item | Value |
|---|---|
| Failing check | standard load on a Pixel 8 Pro only: mean ≤ 25 %, p99 ≤ 50 % of the 5.33 ms block |
| Reported, never failing | the heavy load, an average phone, the other platforms |
| Numbers today | estimates from an arm64 virtual machine with assumed speed factors; no real phone measured |

See [tools/bench/README.md](tools/bench/README.md).

## Engine facts

- The radio generator (`one-2/trance-radio`) uses `native/` as its engine and pins a commit in
  `engine.pin`. A change of engine behaviour reaches the radio only when the pin moves.
- A synth engine instrument is mono per track unless the engine gives it chord voices. A chord command
  on such an instrument can be silent for all notes but the root: test it.
- Sends are taken before the instrument volume, and before the track fader unless the track is POST
  (`sendPost` in the file). A new song
  is POST on every track; a file without the key is PRE. MUTE stops them in both. Check: `send_test`.
- There is no sidechain, no group bus, and no per-part width. The limiter has no fixed ceiling.
  On the TABLETOP it is a box (LIMIT) in the MIX insert; a song can take it out.

## Sounds and licences

- Ship only files whose licence clearly allows redistribution. Record URL, commit, licence and SHA-256.
- [docs/sounds.md](docs/sounds.md) lists sources that users get themselves. Do not commit those files.
- Do not add samples from commercial sample CDs or magazine discs.

## Web preview

- The preview server publishes the newest good `preview` build by itself. Do not copy files into it.
- The stream page is described in [docs/STREAM.md](docs/STREAM.md).
- A browser pauses a hidden tab's timers. Playback needs the look-ahead in `shell/web/main-web.cpp`.

## Records

State each number with its sample size and spread. Say what you did not test.
