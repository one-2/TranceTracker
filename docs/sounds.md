# Sounds

## Factory sounds

The app ships with these. The first start copies them into your folders. It never writes over a file.

| Folder | What | From |
|---|---|---|
| `Samples/Factory/` | drums, bass, pads, effects (WAV, FLAC) | Sonic Pi samples, VCSL |
| `Samples/Factory/BOOM/` | the BOOM drum machine, 116 WAV files ([DRUMS.md](DRUMS.md)) | Michael Fischer's TR-808 set |
| `Soundfonts/Factory.sf2` | piano, harp, strings, French horn, flute | VSCO 2 Community Edition |

The source of each file labels it public domain (CC0 1.0). For the TR-808 set, the label is from the
repository that packages it. Fischer's own text says "ABSOLUTELY FREE" and names no licence. `sounds/SOURCES.tsv` gives each file's source and SHA-256.
`tools/sounds/make_sounds.py` builds the folder.

A slot that you change to SOUNDFONT on the INSTRUMENT screen starts with `Factory.sf2`, when the file is in
`Soundfonts/`. So does the instrument of TABLETOP's SOUNDFONT device. A saved song does not change.

A sound that you delete stays deleted, after an app update too. To bring them back, delete `factory-sounds.txt`
(beside `Samples/`) and start the app again.

## CRATE kits

The `KIT` knob of TABLETOP's CRATE loads all 8 pads. The factory kits use files from `Samples/Factory/`. No file
is new. Each file is CC0 1.0 (`sounds/LICENSE-CC0.txt`). `sounds/SOURCES.tsv` gives its source URL, commit and SHA-256.

| Pad | HAUS | KLUB | TEK | DEEP |
|---|---|---|---|---|
| 1 KICK | bd_haus | bd_klub | bd_tek | bd_fat |
| 2 SNR | sn_generic | sn_dolf | sn_zome | drum_snare_soft |
| 3 CLAP | clap_solo | clap_group | clap_solo | clap_group |
| 4 SNAP | perc_snap | perc_snap2 | perc_snap | perc_snap2 |
| 5 CHH | drum_cymbal_closed | hat_cab | hat_zild | drum_cymbal_pedal |
| 6 OHH | drum_cymbal_open | hat_gnu | drum_cymbal_open | drum_cymbal_open |
| 7 CYM | drum_splash_hard | drum_cymbal_soft | ride_tri | drum_cymbal_hard |
| 8 TOM | drum_tom_mid_hard | drum_tom_lo_hard | drum_tom_hi_hard | drum_tom_lo_hard |

**Your own kit:** make a folder in `Samples/Kits/`. `KIT` shows it after the factory kits. Its first 8 audio
files, by name, go on pads 1 to 8. Name them `1 kick.wav`, `2 snare.wav` and so on.

**More sounds for kits.** TranceTracker does not include these. Check the licence on the page before you share a file.

| Source | Licence | Link |
|---|---|---|
| Sonic Pi samples | CC0 1.0 for the files that the app ships (`sounds/SOURCES.tsv`) | [etc/samples](https://github.com/sonic-pi-net/sonic-pi/tree/dev/etc/samples) |
| VCSL | CC0 1.0 for the files that the app ships (`sounds/SOURCES.tsv`) | [VCSL](https://github.com/sgossner/VCSL) |
| MusicRadar packs | free to use in music, no sharing of the files | [below](#free-packs-from-musicradar) |

## Size in each package

The factory sounds are `sounds/`: 169 files, 29.2 MB unpacked (1 MB = 1,000,000 bytes). 118 of the files
are WAV (12.9 MB), 47 are FLAC (5.4 MB) and one is the SF2 (10.8 MB). The BOOM recordings are 12.6 MB of
the WAV. The sizes are exact for one tree, so they have no spread.

| Package | The sounds add | How this figure was found |
|---|---|---|
| Linux desktop `.tar.gz` | 21.6 MB | measured: `tar czf` of `sounds/`, n = 1. The full package was not built |
| Windows `.zip` | 21.4 MB | computed: deflate level 6 on each file. Not built |
| PortMaster `.zip` | 21.4 MB | computed, the same way. Not built |
| NextUI `.pak.zip` and `nextui-sdcard.zip` | 21.4 MB each | computed, the same way. Not built |
| Miyoo Mini `.zip` | 21.4 MB | computed. This package does not build today ([PLATFORMS.md](../PLATFORMS.md)) |
| Android APK | 26.8 MB | computed; inferred: the APK keeps WAV unpacked and deflates the other files. 21.4 MB if it deflates all. Not built, rule not checked |
| Web download | 29.2 MB | computed; inferred: `tracker.data` holds the files unpacked. 21.5 MB if the server sends it with gzip (computed; the server setting is not checked). Not built |

The first start copies the sounds into your folders. The copy adds 29.1 MB on the device (computed).

## Sounds from early-1990s hardware

TranceTracker includes none of these files. Facts about the hardware behind them are not verified: we read no
manual for it. Get each file from its own page. Do not put them in this repository.

| Sound | Where | Price | Licence, as the page or its file states it |
|---|---|---|---|
| E-mu Proteus 1, pop and rock (SF2) | [Polyphone: E-mu Sound Central](https://www.polyphone.io/en/soundfonts/instrument-sets/369-proteus-1-pop-rock) | free, sign-in | "give credit"; E-mu Systems 1997 |
| E-mu Proteus 2, orchestral (SF2) | [Polyphone](https://www.polyphone.io/en/soundfonts/instrument-sets/370-proteus-2-orchestral) | free, sign-in | the same |
| E-mu Proteus 3, world (SF2) | [Polyphone](https://www.polyphone.io/en/soundfonts/instrument-sets/371-proteus-3-world) | free, sign-in | the same |
| E-mu Proteus 1, 2, 3 (SF2), official | [Digital Sound Factory](https://digitalsoundfactory.com/product/e-mu-proteus-2/) | USD 29.95 each, pack USD 99 (2026-12-29) | paid licence |
| Roland JD-800 recordings (WAV) | [Legowelt samples](https://legowelt.org/samples) | free, donations asked | no licence text found |

## Free packs from MusicRadar

Both are free to use in your music. Do not share the files. TranceTracker includes none of them.

| Pack | Where |
|---|---|
| Euphoric trance, 90s rave | [MusicRadar](https://www.musicradar.com/music-tech/samples/revisit-the-glory-days-of-90s-rave-with-this-free-euphoric-trance-sample-pack) |
| 354 free 90s samples | [SampleRadar](https://www.musicradar.com/news/sampleradar-354-free-90s-samples) |

In the app, load a sample and press A on `GET`. It opens the first page and shows its address.
`SETTINGS` > `GET ROW` hides the row.

## Use your own

| Device | Put SF2 files in | Put WAV files in |
|---|---|---|
| Linux desktop | `~/.local/share/PocketTracker/Soundfonts/` | `~/.local/share/PocketTracker/Samples/` |
| Windows | `Documents\PocketTracker\Soundfonts\` | `Documents\PocketTracker\Samples\` |
| Android and handhelds | `Soundfonts/` in the app folder | `Samples/` in the app folder |
| Web preview | the file picker under the screen | the same |

Then open the INSTRUMENT screen, go to the TYPE row and press A on LOAD. For a SoundFont, the PATCH row selects the sound. Unzip a sample pack first.
