# Sounds for early-1990s trance: Korg M1, Roland JD-800, E-mu Proteus

Checked 2026-12-29. Research only. No sound file was downloaded.

## Answer

| Instrument | (A) rights holder | (B) open licence and plausible right | (C) unclear or ripped | Closest open substitute (not this instrument) |
|---|---|---|---|---|
| Korg M1 | No SF2 or sample set found | None found | Several SF2 files | FreePats Lately Bass, Synth Bass #2, Upright piano KW; VCSL TX81Z pianos. No house organ found. |
| Roland JD-800 | No sample set found | None found | WAV packs, 1 SFZ repository, 1 SF2 | FreePats synth strings and pads |
| E-mu Proteus | Digital Sound Factory, paid. A GPL app cannot include it (inferred). | None found | "E-mu Sound Central" SF2 files | VSCO 2 CE and VCSL (orchestra); FreePats synth bass |

Recommendation (inferred): bundle only the CC0 substitutes. Let the user load an M1, JD-800 or Proteus file that the user owns.

## How to read this file

| Mark | Meaning |
|---|---|
| **opened** | Page opened. All such facts come from GitHub repositories, read with `gh api`. |
| **search** | Search summary only. A search tool wrote the summary. Its quotes are NOT verified as verbatim. |

The web page reader was not permitted in this sandbox. So no vendor page, Musical Artifacts page, Polyphone page or archive.org page was opened. For those sources this file has **no verified verbatim licence text**. A person must open them before any use.

No publisher of any set below publishes a checksum that I found. GitHub release assets report no digest (**opened**). "n.f." means not found.

The smallest device has 128 MB RAM. `README.md` says a loaded sample costs about 2 times its file size (**opened**, repository). The engine can load one preset of a SoundFont (`native/soundfont-trim.h`, **opened**). Memory use of the sets below is not measured.

## (A) Published or licensed by the rights holder

| Set | URL / direct file | Size, format | Publisher | Terms | Recorded sound belongs to | Mark |
|---|---|---|---|---|---|---|
| E-MU Proteus 2 (orchestra) | https://digitalsoundfactory.com/product/e-mu-proteus-2/ ; direct: paid | size n.f.; SF2; USD 29.95 | Digital Sound Factory (DSF), "exclusive license" from E-mu | see quote 1 | E-mu / Creative, licensed to DSF | search |
| E-MU Proteus Pack | DSF shop; direct: paid | size n.f.; SF2; USD 99.00 | DSF | see quote 1 | same | search |

Quote 1, a DSF statement on the KVR forum (https://www.kvraudio.com/forum/viewtopic.php?t=189835&start=30), **search**: "It is NOT OK to re distribute the SoundFont banks". I did not find the DSF licence agreement.

Other official items. None of them is a usable sample set.

| Item | What it is | Mark |
|---|---|---|
| Korg M1 software (KORG Collection), M1 packet for KROME | Paid software, and programs for Korg hardware. No official M1 WAV or SF2 found. A Korg download licence bars copying and redistribution of the "Licensed Program". | search |
| Roland Cloud JD-800 | Paid software synth. No official JD-800 sample pack found. https://www.rolandcloud.com/Terms bars distribution without written consent. Roland sample packs: "sample content cannot be shared or repackaged" (summary wording). | search |
| Creative / E-mu SoundFont CDs | Licence text n.f. I cannot say what the CDs permit. Test: read the licence file on an original CD. | search |

## (B) Clear open licence and a plausible right to give it

**Empty for Korg M1, Roland JD-800 and E-mu Proteus.**

One search summary named a "VCSL M1 (2024 Version)" CC0 entry on Musical Artifacts. A second search did not find it. The VCSL repository has no path with "M1" or "Korg" (**opened**). Treat the entry as unconfirmed.

### Closest substitutes: FreePats (CC0, opened)

Publisher: FreePats project. Each repository is `https://github.com/freepats/<repo>`. Direct file: `<repo URL>/releases/download/<tag>/<file>`.

Licence text, verbatim from each `README.txt` or `README.md`: "Published under the terms of Creative Commons CC0 public domain dedication: https://creativecommons.org/publicdomain/zero/1.0/". `fm-piano2` says: "Distributed under a Creative Commons CC0 1.0 license."

Sizes are the download archive, in bytes. The unpacked SF2 size is not checked. The app cannot read `.7z`, so a build step must unpack it.

| For | Repo | Tag / file | Bytes | Commit | Sound made with; rights given by |
|---|---|---|---|---|---|
| bass | lately-bass | 2024-04-09/LatelyBass-SF2-20240409.7z | 2047154 | e27530de | Dexed, imitates a TX81Z patch; Yingchun Soul |
| bass | synth-bass-1 | 2019-07-23/SynthBass1-SF2-20190723.7z | 3382236 | 17095d4d | ZynAddSubFX / Yoshimi; roberto@zenvoid.org |
| bass | synth-bass-2 | 2021-04-05/SynthBass2-SF2-20210405.7z | 1766956 | 66e5cee7 | Hexter, imitates DX7 "BASS 1"; roberto |
| bass, lead | synth-bass-lead | 2020-05-22/SynthBassLead-SF2-20200522.7z | 6446819 | 426f32da | Surge; Elf of Happy and Love |
| strings | synth-strings-1 | 2020-05-28/SynthStrings1-SF2-20200528.7z | 4411732 | c0ecbfd6 | ZynAddSubFX / Yoshimi; FreePats |
| strings | synth-strings-2 | 2020-05-28/SynthStrings2-SF2-20200528.7z | 7804213 | 1f4f3ba2 | ZynAddSubFX / Yoshimi; FreePats |
| pad | sweep-pad | 2019-08-13/SweepPad-SF2-20190813.7z | 7588540 | ed3e294f | ZynAddSubFX / Yoshimi; roberto |
| pad | new-age | 2019-07-30/NewAge-SF2-20190730.7z | 7792228 | f277fa24 | ZynAddSubFX / Yoshimi; roberto |
| pad | synth-pad-choir | 2020-05-16/SynthPadChoir-SF2-20200516.7z | 12594157 | b801f7fc | ZynAddSubFX; Elf of Happy and Love |
| pad | synth-pad-bowed | 2019-07-19/SynthPadBowed-SF2-20190719.7z | 22310184 | 1646e448 | ZynAddSubFX / Yoshimi; Strix SoundFont Team |
| e-piano | fm-piano1 | 2019-09-16/FM-Piano1-SF2-20190916.7z | 13727542 | 89a92d10 | Hexter, imitates DX7 "E. Piano 1"; roberto |
| e-piano | fm-piano2 | 2016-11-12/FM-Piano2-SF2-20161112.7z | 4815653 | 2e1241f5 | Hexter; roberto |
| brass | synth-brass-1 | 2021-04-26/SynthBrass1-SF2-20210426.7z | 5493409 | a2d2111d | README not read |
| piano | upright-piano-KW | v1.0.0/UprightPianoKW-20220221-compact.zip (SFZ; format inside not checked) | 2187306 | 570f6c60 | Recording of a Kawai upright; Gonzalo and Roberto |

Note (assumed): the DX7 and TX81Z imitations copy Yamaha factory patches. The audio comes from free software. I did not assess rights in the patch settings.

### Closest substitutes: Versilian (CC0, opened)

| Set | URL / direct file | Size, format | Commit | Rights |
|---|---|---|---|---|
| VSCO 2 CE 1.1.0 (orchestra) | https://github.com/sgossner/VSCO-2-CE ; https://api.github.com/repos/sgossner/VSCO-2-CE/zipball/1.1.0 | strings 755245420 B (n=767 files), brass 637192684 (n=815), woodwinds 334320678 (n=380); WAV, SFZ. Not SF2. | 52ceb823 | Recorded by Sam Gossner and Simon Dalzell |
| VCSL 1.2.2-RC | https://github.com/sgossner/VCSL ; https://api.github.com/repos/sgossner/VCSL/zipball/v1.2.2-RC | organ paths 290558300 B (n=147); WAV | 7f9e4b50 | Versilian Studios and contributors |
| VCSL TX81Z "FM Piano", "Piano 1", "Clavisynth" | folder `Electrophones/TX81Z` | 67573368 B (n=66), 36072933 (n=66), 30814906 (n=58); WAV | 7f9e4b50 | User-made patches, sampled from Yamaha FM hardware |

Sizes are of repository files at HEAD, not of the release zip. The whole sets do not fit 128 MB. A small subset must be cut.

VCSL `README.md`, verbatim: "This collection is under a Creative Commons 0 license. Essentially it's Public Domain- you can do whatever you want with these sounds (even make commercial software), no royalties, no credit, no special terms." For VSCO 2 CE, GitHub reports CC0-1.0.

## (C) Unclear or ripped

**A set recorded or ripped from the maker's instrument or ROM stays the maker's material. "Free", "CC0" or "give credit" from an uploader does not change that.** Do not bundle these.

### Korg M1: the recorded sound is Korg's in every row

| Set | URL / direct file | Size, format | Uploader and stated terms | Mark |
|---|---|---|---|---|
| Korg M1 Piano 16 (Lite Version) | https://musical-artifacts.com/artifacts/1728 ; direct n.f. | n.f.; SF2 | Jose Luis Murgier (sampling), Mike77154 (SF2). "Licensing gray area", non-free, Korg holds rights, no commercial use | search |
| Another M1 Piano 16 (Stupidly Good sampled) | https://musical-artifacts.com/artifacts/1738 ; direct n.f. | n.f.; SF2 | Credits "Samples Gratis". Gray area, non-free | search |
| Korg M1 House Piano | https://musical-artifacts.com/artifacts/1725 ; direct n.f. | n.f.; SF2 | Gray area, non-free | search |
| KORG M1 GM soundfont Second Beta | https://musical-artifacts.com/artifacts/2458 ; direct n.f. | 420 MB or 7.26 MB (the summaries disagree); SF2 | Unknown licence | search |
| KORG M1 Waveforms Soundfont | https://musical-artifacts.com/artifacts/9388 ; https://ia800800.us.archive.org/view_archive.php?archive=%2F24%2Fitems%2Fkorg-m1-waveforms-soundfont%2FKORG+M1+waveforms+Soundfont.zip (zip listing) | SF2 about 6.6 MB, plus drum WAV | Licence n.f. | search |
| Failed Muso M1 piano | https://www.failedmuso.com/korg-m1-piano-samples/ ; direct n.f. | n.f.; SF2, NN-XT | From a KVR user's recording of an M1. Licence n.f. | search |
| Sample Focus M1 organ and bass shots | https://samplefocus.com/tag/korg-m1 | single samples; WAV assumed | Site calls them royalty-free. Terms not read | search |

### Roland JD-800: the recorded sound is Roland's waveform material

Sounds that a user programmed on a JD-800 still use Roland's ROM waveforms (assumed: true for every patch without a sample card).

| Set | URL / direct file | Size, format | Publisher and terms | Mark |
|---|---|---|---|---|
| publicsamples/Roland-JD-800 | https://github.com/publicsamples/Roland-JD-800 ; `.../releases/download/1.0/jd800.zip.001` and `.002` | 1000000000 + 660903830 B; SFZ, EXS24, Kontakt, NN-XT; 13 patches. Commit 932bc83c. Too large. | "publicsamples". Public-domain text, quote 2 | opened |
| Legowelt JD-800 pack | https://legowelt.org/samples ; direct n.f. | 194 MB or 203 MB zip; 350 WAV, 24-bit | Legowelt. Free, "please consider a donation". No licence text found | search |
| Roland JD-800 GM WIP Complete Soundfont | https://musical-artifacts.com/artifacts/10075 ; direct n.f. | 26.1 MB; SF2 | Tagged "Non-free" | search |
| SL-JD80 (Roland Cloud) samples | listed on Musical Artifacts; URL not confirmed | n.f. | Unknown licence | search |
| Sample Focus JD-800 strings and pads | https://samplefocus.com/collections/roland-jd800-sounds | single samples | Site calls them royalty-free. Terms not read | search |

Quote 2, `LICENSE`, verbatim, first paragraph (**opened**): "This is free and unencumbered content released into the public domain. Anyone is free to copy, modify, publish, use, compile, sell, or distribute this content, either in source code form or as a compiled binary, for any purpose, commercial or non-commercial, and by any means." The uploader can give only the rights that the uploader has. Roland's waveforms are not among them (inferred).

### E-mu Proteus: the recorded sound is E-mu / Creative material (DSF holds a licence)

| Set | URL / direct file | Size, format | Publisher and terms | Mark |
|---|---|---|---|---|
| Proteus 1 - pop/rock | https://www.polyphone.io/en/soundfonts/instrument-sets/369-proteus-1-pop-rock ; direct n.f. | 4.35 MB; SF2 | "E-mu Sound Central", "give credit" | search |
| Proteus 2 - orchestral | https://www.polyphone.io/en/soundfonts/instrument-sets/370-proteus-2-orchestral ; direct n.f. | 8.25 or 8.35 MB; SF2 | same; dated E-mu Systems 1997 | search |
| Proteus 3 - world | https://www.polyphone.io/en/soundfonts/instrument-sets/371-proteus-3-world ; direct n.f. | 4.08 MB; SF2 | same | search |
| Proteus pack | https://musical-artifacts.com/artifacts/764 ; direct n.f. | n.f. | Stated CC BY 4.0; compiled from unofficial sources | search |

The three Polyphone files are the best candidates to move to (A). They fit the smallest device by file size. I did not find proof that E-mu uploaded them or permits redistribution. Test: open each page, read the copyright fields inside the SF2 (`ICOP`, `ICMT`), and ask Creative or DSF in writing.

### General MIDI bank with a permissive licence but uncertain sources

GeneralUser GS 2.0.3, S. Christian Collins. https://github.com/mrbumpy409/GeneralUser-GS ; direct `https://github.com/mrbumpy409/GeneralUser-GS/raw/684543d5e5efaef08d02be50dcda8d552478fa60/GeneralUser-GS.sf2` ; 32319396 B; SF2; git blob 298b552d (**opened**). It is not from M1, JD-800 or Proteus.

`documentation/LICENSE.txt`, verbatim parts: "You may use GeneralUser GS without restriction for your own music creation, private or commercial. [...] Please feel free to use it in your software projects, and to modify the SoundFont bank or its packaging to suit your needs." and "I cannot be 100% sure where all of the samples originated [...] This uncertainty may concern you if you intend to use GeneralUser GS in a commercial software product."

## Not checked

- No vendor, Musical Artifacts, Polyphone or archive.org page was opened.
- Korg, Roland, Creative and DSF licence agreements: full text not read.
- GPL-3.0 compatibility of the GeneralUser GS licence.
- Sound quality, preset contents, unpacked SF2 size, RAM use on a device.
- Whether TinySoundFont plays each set correctly. SFZ and WAV sets need conversion or the sampler.
- freepats.zenvoid.org (it may hold an organ bank that is not on GitHub).
