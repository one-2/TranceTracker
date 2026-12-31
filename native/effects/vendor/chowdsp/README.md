# BBD delay (Chowdhury DSP)

| Source | Commit | Licence | Files |
|---|---|---|---|
| https://github.com/Chowdhury-DSP/chowdsp_utils | `34db5bd24adace1771c0e734ced13dc5624295ff` | GPLv3 (the module declaration in `chowdsp_dsp_utils.h`) | `chowdsp_BBD*.h`, `chowdsp_dsp_utils.h`, from `modules/dsp/chowdsp_dsp_utils/` |
| https://github.com/Chowdhury-DSP/BYOD | `1cf22b6ac802b9dc33cfc9f8dd6af5b3c3e40bc9` | GPL-3.0 (`LICENSE`) | `BYOD-Delay.cpp`, `BYOD-Delay.h`, from `src/processors/other/` |

The `chowdsp_utils` commit is the one that this BYOD commit names as its submodule. `LICENSE` is the
GPL-3.0 text from BYOD. `chowdsp_utils` states a licence per module and names GPLv3 without "or later".

Files are unchanged copies (the BYOD files renamed). No build compiles them: they are the reference for
the port in `../../modules/bus-bbd.h`, which uses no JUCE and no xsimd. The upstream projects publish no
checksum, so none was verified. The SHA-256 values below are of the files as fetched.

| File | SHA-256 |
|---|---|
| `chowdsp_BBDDelayLine.h` | `3a026dc5e7d7bb86ba286880ecc15738f3f842b6c64c823432272f6e8ab1e797` |
| `chowdsp_BBDDelayWrapper.h` | `f823dd1a8302443d1c4ded0287a27378d813712f2c57d6943f010cb56fe01847` |
| `chowdsp_BBDFilterBank.h` | `3c46028602b86b01d4f16f1885dc7fabe99ba493cf56e31fe8f1ed83c6a36be1` |
| `chowdsp_dsp_utils.h` | `f3d6177f2da2c26b8388959ba807f8932eb80eba8d1905ac68071fb4d53476e7` |
| `BYOD-Delay.cpp` | `2504164a0040359fe78b9dd9606a2696212cfa4f4bac56a24fa0c45505b43dfe` |
| `BYOD-Delay.h` | `821ea6276d66cbbcd4a353cc975aa599311e2b67a971db91eca96b616271c394` |
| `LICENSE` | `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986` |
