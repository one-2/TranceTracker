# KR-106 chorus

- Source: https://github.com/kayrockscreenprinting/ultramaster_kr106
- Commit: bc15caee5843ab238a25d0969e68d57db2b1615f
- Licence: GPL-3.0 (`LICENSE`)

Files are copies; the changes are listed below. `kr106-include.h` is new: it includes them with warnings off.

| File | Path in the source | SHA-256 of the original |
|---|---|---|
| `KR106Chorus.h` | `Source/DSP/KR106Chorus.h` | `583b54651039f84b0bd5c7f8e07cf7a40de7beb2dd4a058b2c8e0b38445853c7` |
| `BBDFilter.h` | `Source/DSP/BBDFilter.h` | `f1ab0a2c279bdc906cdb4fe9f5b1105592508916fadb02397ffbbdd2cafcb1b4` |
| `KR106AnalogNoise.h` | `Source/DSP/KR106AnalogNoise.h` | `80747690d459a82d01d24cceb42f24ea269e50d52a3948e68dcc683d35d27622` |
| `LICENSE` | `LICENSE` | `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986` |

## Changes to the copied files

- `KR106Chorus.h` (2027-01-02, #95): noise, clicks and mains ripple are skipped while `mClockMul` or
  `mMainsMul` is 0. The tracker sets both to 0. Audio effect: `docs/perf/audio-diff.md`.
