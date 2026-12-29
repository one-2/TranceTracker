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
