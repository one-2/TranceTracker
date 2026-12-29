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
`Soundfonts/`. A saved song does not change.

A sound that you delete stays deleted, after an app update too. To bring them back, delete `factory-sounds.txt`
(beside `Samples/`) and start the app again.

## Sounds from early-1990s hardware

TranceTracker includes none of these files. Get each file from its own page. Do not put them in this repository.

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
