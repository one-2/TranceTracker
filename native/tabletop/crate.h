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

enum class CrateKnob { TUNE, START, END, REV, DEL, SAMPLE };
inline constexpr int CRATE_KNOBS = 6;
inline constexpr const char* CRATE_KNOB_NAMES[CRATE_KNOBS] = {"TUNE", "START", "END", "REV", "DEL", "SAMPLE"};

// TUNE: the notes the pad plays above the sample. A lower root plays it higher.
inline int crate_tune(const songcore::Instrument& ins) { return CRATE_NOTE - songcore::note_to_midi(ins.root); }

inline int crate_value(const songcore::Instrument& ins, CrateKnob knob) {
    switch (knob) {
        case CrateKnob::TUNE:   return crate_tune(ins);
        case CrateKnob::START:  return ins.sampleStart;
        case CrateKnob::END:    return ins.sampleEnd;
        case CrateKnob::REV:    return ins.reverbSend;
        case CrateKnob::DEL:    return ins.delaySend;
        case CrateKnob::SAMPLE: break;
    }
    return 0;
}

inline int crate_default(CrateKnob knob) { return knob == CrateKnob::END ? 0xFF : 0; }

// The knob set to `value`, held in its range. Not SAMPLE: a file is loaded by the host.
inline void set_crate_value(songcore::Instrument& ins, CrateKnob knob, int value) {
    switch (knob) {
        case CrateKnob::TUNE:
            ins.root = songcore::note_from_midi(CRATE_NOTE - std::clamp(value, -CRATE_TUNE, CRATE_TUNE));
            break;
        case CrateKnob::START:  ins.sampleStart = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::END:    ins.sampleEnd = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::REV:    ins.reverbSend = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::DEL:    ins.delaySend = std::clamp(value, 0, 0xFF); break;
        case CrateKnob::SAMPLE: break;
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

// What a pad is called: the kit's name, or the start of its own file's.
inline std::string crate_label(const songcore::Project& p, const Device& d, int pad) {
    const int id = d.pads[pad];
    if (id < 0) return CRATE_KIT[pad].name;
    const songcore::Instrument& ins = p.instruments[static_cast<size_t>(id)];
    if (!ins.sampleFilePath) return "---";
    const std::string& path = *ins.sampleFilePath;
    const std::string  kit  = CRATE_KIT[pad].file;
    if (path.size() >= kit.size() && path.compare(path.size() - kit.size(), kit.size(), kit) == 0)
        return CRATE_KIT[pad].name;
    std::string name = crate_file_name(ins).substr(0, 4);
    for (char& ch : name) ch = ch >= 'a' && ch <= 'z' ? static_cast<char>(ch - 'a' + 'A') : ch;
    return name;
}

// The pad whose note is on the step, or -1.
inline int crate_pad_on(const Device& d, const songcore::PhraseStep& s) {
    if (!songcore::step_has_note(s)) return -1;
    for (int pad = 0; pad < CRATE_PADS; ++pad)
        if (d.pads[pad] == s.instrument) return pad;
    return -1;
}

}  // namespace pt::tabletop
