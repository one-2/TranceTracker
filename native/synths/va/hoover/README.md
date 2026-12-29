# SUCKER

The engine was called HOOVER. A project file still stores `HOOVER`, so that an older build opens it.

A Roland Alpha Juno-1/2 (MKS-50) voice. The sound engine is DCO-2's. `engine.cpp` runs one voice of it, without the chorus. A chord (CHD) runs one instance for each of its notes, up to 4.

## Licence

`dco2/` is **GPL-3.0-only** (version 3, not "or later"). So the combined app is GPL version 3 only while this engine is
in it. The text of GPL version 3 is in the repository's `LICENSE`.

## Parameters

Each value is 00..FF. A "nibble" parameter holds two settings: the first hex digit and the second.

| Name | First digit | Second digit |
|---|---|---|
| WAVE | pulse 0..3; add 4: pitch envelope inverted | saw 0..5 (3 = PWM saw) |
| SUB | sub wave 0..5; add 6: VCA follows the gate, not the envelope | sub level 0..3 |
| HPF.NS | noise 0..3 | HPF 0..3 (0 = bass boost, 1 = flat) |
| DEPTH | VCF envelope depth | DCO (pitch) envelope depth |
| LFO | LFO rate | DCO (pitch) LFO depth |

PW, PWM, CUTOFF, RESO, T1, L1, T2, L2, T3, L3, T4 are the synth's own 00..7F. PWM 00
sets the pulse width by hand with PW. Velocity sets the VCA level (the synth's DYN modes).

Not exposed, fixed at 0: aftertouch, key follow, VCF LFO depth, LFO delay, bender, portamento, VCF envelope mode.
The range is fixed at 8'. The presets are our own, set by the numbers: nobody has listened to them yet.

## Source

- https://github.com/fredconte-code/dco-2, commit `3233613cd16d1dfc1f2a41ed6660c9133c16fdc4`, GPL-3.0-only
  (`LICENSING.md` there: `app/` is GPL-3.0-only). Copyright (c) 2026 Conte Audio Lab.
- Scan: the orchestrator scanned that commit on the host: ClamAV 1.5.5, database of 2026-12-29, 3628216 signatures,
  3700 files (five repositories together), 0 infected. The sandbox that copied the files has no ClamAV database.
- Nothing from the source was run or built.
- No Roland ROM, no ROM-derived table and no factory patch is copied. The tables are DCO-2's own, computed by its
  `app/tools/gen_tables.py`. DCO-2's ROM loader and its 512 tones are not copied.
- `aj_os.cpp` is DCO-2's reimplementation of the behaviour of the synth's OS. It holds the arithmetic and some fixed
  values of that OS (pitch offsets, the RAM layout, the state after boot). DCO-2 states that no Roland code is used.

## Copied files

SHA-256 of the originals (in `app/engine/`). All are changed: each header says how.

| Original | Here | SHA-256 of the original |
|---|---|---|
| aj_os.c | dco2/aj_os.cpp | `dc1b196c8485107d6f140bc10fb4f7a48a53427644e02674070bea71f8d1d9d3` |
| aj_voice.c | dco2/aj_dco.cpp | `9db33c38b030b546b111b5684e43b2210e5d7c289025f52dd098a12cfa999ea0` |
| aj_engine.h | dco2/aj_engine.h | `36cd89bb184ff60880f12ee5a2cbe31c3c36b19080a0d565c85f6438716c55fe` |
| aj_math.h | dco2/aj_math.h | `186c5267d8fb96a3d121e643eac7427ae6266fd22050b89c0e4308463093ff79` |
| aj_tables.c | dco2/aj_tables.cpp | `10b773acb60e3d249503df97d8461d9a1a3dd064b0cca344560f44862bbf21ba` |
| aj_params.c | dco2/aj_params.cpp | `29dbea87b2209258b59579fa7fef0f9f782fb4234e740c3aafc36c3e9e6cd936` |
| aj_params.h | dco2/aj_params.h | `63e0894d3e85b0f38ff7a41fcaa4fda7180166c3dedd9ac322f16a809b92c148` |
