#pragma once

// CRATE, the pad sampler: eight pads, each its own sampler instrument, four to a track. A pad's first
// use makes its instrument and loads a shipped sample. A hit is that instrument's C-4 on the step; an
// accent is its V at 7F. The knobs are the pad's instrument's own values.

#include <string>

#include "songcore/model.h"
#include "tabletop/rig.h"

namespace pt::tabletop {

inline constexpr int CRATE_NOTE = 60;                        // C-4: the sample as recorded
inline constexpr int CRATE_PLAIN = 0x60, CRATE_ACCENT = 0x7F;
inline constexpr int CRATE_TUNE = 24;                        // notes up or down

// The shipped kit, under Samples/Factory/, and what the pads are called while they hold it.
struct CratePad {
    const char* name;
    const char* file;
};
inline constexpr CratePad CRATE_KIT[CRATE_PADS] = {
    {"KICK", "Kicks/bd_haus.flac"},           {"SNR", "Snares/sn_generic.flac"},
    {"CLAP", "Claps/clap_solo.wav"},          {"SNAP", "Snares/perc_snap.flac"},
    {"CHH", "Hats/drum_cymbal_closed.flac"},  {"OHH", "Hats/drum_cymbal_open.flac"},
    {"CYM", "Cymbals/drum_splash_hard.flac"}, {"TOM", "Percussion/drum_tom_mid_hard.flac"}};

// The factory kits, files under Samples/Factory/, pad by pad. All CC0 (sounds/SOURCES.tsv). The first is
// the kit above. A folder in Samples/Kits/ is a kit too: its first 8 files by name.
struct CrateKit {
    const char* name;
    const char* file[CRATE_PADS];
};
inline constexpr const char* CRATE_KIT_FOLDER = "Kits";
inline constexpr CrateKit CRATE_KITS[] = {
    {"HAUS", {CRATE_KIT[0].file, CRATE_KIT[1].file, CRATE_KIT[2].file, CRATE_KIT[3].file,
              CRATE_KIT[4].file, CRATE_KIT[5].file, CRATE_KIT[6].file, CRATE_KIT[7].file}},
    {"KLUB", {"Kicks/bd_klub.flac", "Snares/sn_dolf.flac", "Claps/clap_group.wav", "Snares/perc_snap2.flac",
              "Hats/hat_cab.flac", "Hats/hat_gnu.flac", "Cymbals/drum_cymbal_soft.flac",
              "Percussion/drum_tom_lo_hard.flac"}},
    {"TEK",  {"Kicks/bd_tek.flac", "Snares/sn_zome.flac", "Claps/clap_solo.wav", "Snares/perc_snap.flac",
              "Hats/hat_zild.flac", "Hats/drum_cymbal_open.flac", "Cymbals/ride_tri.flac",
              "Percussion/drum_tom_hi_hard.flac"}},
    {"DEEP", {"Kicks/bd_fat.flac", "Snares/drum_snare_soft.flac", "Claps/clap_group.wav",
              "Snares/perc_snap2.flac", "Hats/drum_cymbal_pedal.flac", "Hats/drum_cymbal_open.flac",
              "Cymbals/drum_cymbal_hard.flac", "Percussion/drum_tom_lo_hard.flac"}}};
inline constexpr int CRATE_KIT_COUNT = static_cast<int>(sizeof(CRATE_KITS) / sizeof(CRATE_KITS[0]));

enum class CrateKnob { TUNE, START, END, REV, DEL, SAMPLE, KIT };
inline constexpr int CRATE_KNOBS = 7;
inline constexpr const char* CRATE_KNOB_NAMES[CRATE_KNOBS] = {"TUNE", "START", "END", "REV", "DEL", "SAMPLE", "KIT"};

// TUNE: the notes the pad plays above the sample. A lower root plays it higher.
inline int crate_tune(const songcore::Instrument& ins) { return CRATE_NOTE - songcore::note_to_midi(ins.root); }

inline int crate_value(const songcore::Instrument& ins, CrateKnob knob) {
    switch (knob) {
        case CrateKnob::TUNE:   return crate_tune(ins);
        case CrateKnob::START:  return ins.sampleStart;
        case CrateKnob::END:    return ins.sampleEnd;
        case CrateKnob::REV:    return ins.reverbSend;
        case CrateKnob::DEL:    return ins.delaySend;
        case CrateKnob::SAMPLE:
        case CrateKnob::KIT:    break;
    }
    return 0;
}

inline int crate_default(CrateKnob knob) { return knob == CrateKnob::END ? 0xFF : 0; }

// The knob set to `value`, held in its range. Not SAMPLE or KIT: a file is loaded by the host.
inline void set_crate_value(songcore::Instrument& ins, CrateKnob knob, int value) {
    switch (knob) {
        case CrateKnob::TUNE:
            ins.root = songcore::note_from_midi(CRATE_NOTE - std::clamp(value, -CRATE_TUNE, CRATE_TUNE));
            break;
        case CrateKnob::START:  ins.sampleStart = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::END:    ins.sampleEnd = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::REV:    ins.reverbSend = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::DEL:    ins.delaySend = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::SAMPLE:
        case CrateKnob::KIT:    break;
    }
}

// The file's name without folder or type, or "" with no sample.
inline std::string crate_file_name(const songcore::Instrument& ins) {
    if (!ins.sampleFilePath) return "";
    const std::string& path = *ins.sampleFilePath;
    const size_t slash = path.find_last_of("/\\");
    const size_t from  = slash == std::string::npos ? 0 : slash + 1;
    const size_t dot   = path.find_last_of('.');
    return path.substr(from, dot == std::string::npos || dot < from ? std::string::npos : dot - from);
}

// Is `path` the file `rel` of Samples/Factory/?
inline bool is_factory_sample(const std::string& path, const char* rel) {
    const std::string tail = std::string("Factory/") + rel;
    return path.size() >= tail.size() && path.compare(path.size() - tail.size(), tail.size(), tail) == 0;
}

// The kit on the pads: a factory kit when all 8 hold its files (a pad not made yet holds the first
// kit's); the folder in Samples/Kits/ that pad 1's file is in; else "".
inline std::string crate_kit_name(const songcore::Project& p, const Device& d) {
    const auto path = [&](int pad) -> const std::string* {
        const int id = d.pads[pad];
        if (id < 0) return nullptr;
        const auto& file = p.instruments[static_cast<size_t>(id)].sampleFilePath;
        return file ? &*file : nullptr;
    };
    for (int kit = 0; kit < CRATE_KIT_COUNT; ++kit) {
        int pad = 0;
        while (pad < CRATE_PADS && (d.pads[pad] < 0 ? kit == 0
                                    : path(pad) && is_factory_sample(*path(pad), CRATE_KITS[kit].file[pad])))
            ++pad;
        if (pad == CRATE_PADS) return CRATE_KITS[kit].name;
    }
    if (!path(0)) return "";
    const std::string& first = *path(0);
    const size_t       file  = first.find_last_of("/\\");
    if (file == std::string::npos || file == 0) return "";
    const size_t folder = first.find_last_of("/\\", file - 1);
    if (folder == std::string::npos || folder == 0) return "";
    const size_t      above = first.find_last_of("/\\", folder - 1);
    const std::string kits  = first.substr(above == std::string::npos ? 0 : above + 1,
                                           folder - (above == std::string::npos ? 0 : above + 1));
    return kits == CRATE_KIT_FOLDER ? first.substr(folder + 1, file - folder - 1) : std::string();
}

// What a pad is called: the factory kit's name for it, or the start of its own file's.
inline std::string crate_label(const songcore::Project& p, const Device& d, int pad) {
    const int id = d.pads[pad];
    if (id < 0) return CRATE_KIT[pad].name;
    const songcore::Instrument& ins = p.instruments[static_cast<size_t>(id)];
    if (!ins.sampleFilePath) return "---";
    const std::string& path = *ins.sampleFilePath;
    if (is_factory_sample(path, CRATE_KIT[pad].file)) return CRATE_KIT[pad].name;
    const std::string whole = crate_kit_name(p, d);   // a factory kit: its pads keep these names
    for (const CrateKit& kit : CRATE_KITS)
        if (whole == kit.name && is_factory_sample(path, kit.file[pad])) return CRATE_KIT[pad].name;
    std::string name = crate_file_name(ins).substr(0, 4);
    for (char& ch : name) ch = ch >= 'a' && ch <= 'z' ? static_cast<char>(ch - 'a' + 'A') : ch;
    return name;
}

// Bit n: pad n plays on the step.
inline int crate_pads_on(const Device& d, const songcore::PhraseStep& s) {
    int mask = 0;
    for (int pad = 0; pad < CRATE_PADS; ++pad)
        if (step_plays(s, d.pads[pad])) mask |= 1 << pad;
    return mask;
}

}  // namespace pt::tabletop
