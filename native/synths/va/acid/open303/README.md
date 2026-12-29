# DSP classes from Open303

- Source: https://github.com/RobinSchmidt/Open303
- Commit: `313bf0d9ade7c1dcb6b3a74f5ea1780a29d70074`
- Licence: MIT, Copyright (c) 2009 Robin Schmidt. Text in `License.txt`. Compatible with GPL-3.0.
- Scan: ClamAV 1.5.5, database of 2026-12-29, 3628216 signatures. The scan covered this commit, on the
  host, before the copy. 0 infected.

## Copied files

From `Source/DSPCode/` (`License.txt` from the root). The only change: CRLF line endings became LF.
The SHA-256 values are of the originals.

| File | SHA-256 of the original |
|---|---|
| `rosic_TeeBeeFilter.h` | `23d607d7ca6c88f35def900ca1c731a77f3400f736fad2490d2d07c81bb4f179` |
| `rosic_TeeBeeFilter.cpp` | `242ada8952245d4ad140b38886ae681b51a2906d5f95c54e60a47c83ea340e99` |
| `rosic_OnePoleFilter.h` | `c396e2f3d5984d0f54f164801662cb873cfe42165370e6bcbb6fbdaadf7bee57` |
| `rosic_OnePoleFilter.cpp` | `e3845e45a185d1cccabc74473a556363f00c9959a4c685d7166793b719743c47` |
| `rosic_BiquadFilter.h` | `8406934b4ccba5988c0015b3c255bcd6ed2d671288a0c40de7ff67998f90f8af` |
| `rosic_BiquadFilter.cpp` | `8c44b23b9e2acd06605672ac6c674b8cdeb19fabcdaa600bfec004476ff9f903` |
| `rosic_EllipticQuarterBandFilter.h` | `211cf45903f59d9205787d4764c74c3e0c3a23464f20ee6c74bf4400933b19cf` |
| `rosic_EllipticQuarterBandFilter.cpp` | `257094979fc9c505fe1b8c7ea0c016729610227add3a5d2edb0d849cafc48b7b` |
| `rosic_LeakyIntegrator.h` | `6c285b26cc9b933f46285d343b0ffffa2aea72c98829ed5884b820495f1cabcc` |
| `rosic_LeakyIntegrator.cpp` | `323d22893201ad12b79985918e2da990a2e36112dcd188b2027d47fe0d31800a` |
| `rosic_DecayEnvelope.h` | `8ed76e433db86daf3f2bc47700c1c2aefda7859794b399d617f84af57e5cda80` |
| `rosic_DecayEnvelope.cpp` | `b54795c1a2961c657486ef68f839a75ec45ecf33ae781c5300e146d64e333b11` |
| `rosic_AnalogEnvelope.h` | `d1eefca4f71a1dd69377993af2b130d69dfce90a4247b61ff15a31945b706df4` |
| `rosic_AnalogEnvelope.cpp` | `f11064605256bfc3779affcf1a1af7e546838568d870ea52fdfc5497942b7593` |
| `License.txt` | `375931a5a91cb4e96137f0c5c7b95f041576f33838f581019320d1559bfde064` |

## Written for this tree (not copied)

- `GlobalDefinitions.h` and `rosic_RealFunctions.h`: small replacements for the upstream headers of the
  same names.
- `../engine.cpp`: the voice. It follows `rosic_Open303.cpp` and `rosic_Open303.h` (the order of the
  blocks, the constants, the envelope-modulation formula). The two band-limited wave shapes follow
  `rosic_MipMappedWaveTable.cpp`. The same MIT notice applies to those parts.

Not taken: the sequencer, the note list, the VST plug-in, the FFT code.
