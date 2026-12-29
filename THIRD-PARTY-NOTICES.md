# Third-party notices

See also `CREDITS.md`.

## Ultramaster KR-106 (POLY synth engine)

- URL: https://github.com/kayrockscreenprinting/ultramaster_kr106
- Commit: `bc15caee5843ab238a25d0969e68d57db2b1615f`
- Licence: GPL-3.0 (text: `LICENSE`)
- Copyright: Karl LaRocca and the authors in the project's `AUTHORS` file
- Used in: `native/synths/va/poly/`
- Copied without changes into `native/synths/va/poly/kr106/`: `J106DACHzTable.h`, `KR106ADSR.h`,
  `KR106LFO.h`, `KR106Noise.h`, `KR106Oscillators.h`, `KR106Resampler.h`, `KR106VCA.h`,
  `KR106VCF_OPTIMIZED.h`, `KR106VcfFreqJ106.h`, `KR106_HPF.h`
- Ported in part into `native/synths/va/poly/engine.cpp`: `KR106Voice.h`, `KR106_DSP.h`
- SHA-256 of the originals, the scan record and the tables from the CPU ROM:
  `native/synths/va/poly/README.md`
- The half-band resampler coefficients are the same as Laurent de Soras' HIIR library (WTFPL).

## DCO-2 (HOOVER synth engine)

- Where: `native/synths/va/hoover/` (files and SHA-256 sums: its `README.md`).
- Source: https://github.com/fredconte-code/dco-2, commit `3233613cd16d1dfc1f2a41ed6660c9133c16fdc4`.
- Copyright (c) 2026 Conte Audio Lab.
- Licence: GNU General Public License version 3 only (GPL-3.0-only). Full text: `LICENSE`.
- Effect on this app: the combined app is GPL version 3 only while this engine is in it. The rest of the app stays
  GPL-3.0-or-later.
- Changes (2026-12-29): cut to one voice; ROM loader, MIDI input, voice allocator, chorus and tone banks removed.
- No Roland ROM, ROM-derived table or factory patch is included.
