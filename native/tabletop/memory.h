#pragma once

// A device keeps its knobs: one file a kind beside settings.json (CRATE: one a pad), read when a device
// of that kind makes its instrument. A song that has the instrument is left as it is. RESET puts the
// knobs on the device back to the plain sound of the synth.

#include <utility>

#include "tabletop/crate.h"
#include "tabletop/patches.h"
#include "tabletop/synth.h"

namespace pt::tabletop {

// Does the panel have the FILT knob? Where it has none, the filter is the mixer's.
inline bool panel_has_filter(DeviceKind kind) {
    const FieldList list = fields_of(kind);
    for (int i = 0; i < list.count; ++i)
        if (list.at[i].field == Field::FILTER) return true;
    return false;
}

// What is not the device's stays as `from` has it: the name, the mixer's strip, the table.
inline void keep_mixer_place(songcore::Instrument& to, const songcore::Instrument& from, DeviceKind kind) {
    songcore::keep_instrument_place(to, from);
    to.transposeEnabled = from.transposeEnabled;
    if (panel_has_filter(kind)) return;
    to.filterType = from.filterType;
    to.filterCut  = from.filterCut;
    to.filterRes  = from.filterRes;
}

// RESET: the plain sound of the device. The sample, the SoundFont and its sound, and the MIDI wiring
// stay. CRATE's pads keep their samples; TUNE, START and END go back.
inline void reset_sound(songcore::Instrument& ins, DeviceKind kind) {
    if (kind == DeviceKind::CRATE) {
        for (const CrateKnob k : {CrateKnob::TUNE, CrateKnob::START, CrateKnob::END})
            set_crate_value(ins, k, crate_default(k));
        return;
    }
    songcore::Instrument plain(ins.id);
    keep_mixer_place(plain, ins, kind);
    plain.instrumentType = ins.instrumentType;
    plain.root           = ins.root;
    plain.sampleFilePath = ins.sampleFilePath;
    plain.sliceMarkers   = ins.sliceMarkers;
    plain.slicingMode    = ins.slicingMode;
    plain.soundfontPath  = ins.soundfontPath;
    plain.sfBank         = ins.sfBank;
    plain.sfPreset       = ins.sfPreset;
    plain.midiChannel    = ins.midiChannel;
    plain.midiBank       = ins.midiBank;
    plain.midiProgram    = ins.midiProgram;
    plain.midiCC         = ins.midiCC;
    for (songcore::MidiCcSlot& cc : plain.midiCC) cc.value = -1;   // a CC that sends nothing
    if (const synth::va::Engine* e = engine_of(kind)) plain_sound(plain, *e);
    ins = std::move(plain);
}

}  // namespace pt::tabletop
