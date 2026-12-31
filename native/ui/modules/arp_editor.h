#pragma once

// ARP, raised over PHRASE by R+A: a chord and the settings of the model SETTINGS chose, written into
// the phrase by songcore/arp.h. The right-hand column is what WRITE would put there.

#include <string>

#include "songcore/arp.h"
#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

// ⚠️ In the order they are drawn and walked; a model hides the ones it lacks.
enum class ArpRow {
    NOTES1, VEL1, NOTES2, VEL2, INSTRUMENT,
    TYPE,          // JD-08 MODE, Summit TYPE
    RHYTHM,
    SHUFFLE,       // JD-08 SHUFFLE, Summit SWING
    SHUFFLE_RES,
    OCTAVE, TRANSPOSE,
    GATE,          // JD-08 DURATION, Summit GATE
    RATE,
    VELOCITY,      // JD-08 VELOCITY, Summit VEL MODE
    CHANCE, SEED, START, WRITE,
    COUNT
};

inline constexpr int ARP_NOTE_COLUMNS = 4;

// Instruments that play one note of a CHD, or are not the app's to tell.
inline bool arp_plays_no_chords(songcore::InstrumentType type) {
    return type == songcore::InstrumentType::EXTERNAL || type == songcore::InstrumentType::ACID ||
           type == songcore::InstrumentType::MONO || type == songcore::InstrumentType::BOOM;
}

struct ArpEditorState {
    bool   isOpen     = false;
    ArpRow row        = ArpRow::NOTES1;
    int    column     = 0;       // the note, on the four chord rows
    bool   previewing = false;   // START is playing the stand-in
    bool   noChords   = false;   // the instrument plays one note of a CHD: set for the drawing
};

inline bool arp_row_visible(ArpRow row, songcore::ArpModel model) {
    const bool jd = model == songcore::ArpModel::JD08;
    switch (row) {
        case ArpRow::RHYTHM:
        case ArpRow::CHANCE:      return !jd;
        case ArpRow::SHUFFLE_RES:
        case ArpRow::TRANSPOSE:   return jd;
        default:                  return true;
    }
}

inline bool arp_row_has_columns(ArpRow row) { return row <= ArpRow::VEL2; }

// The chord cell a note row's column stands on (0-7).
inline int arp_note_index(ArpRow row, int column) {
    return (row >= ArpRow::NOTES2 ? ARP_NOTE_COLUMNS : 0) + column;
}

// A+DPAD: `direction` ±1, `big` for UP and DOWN. `phraseNotes` / `before` are START's big step.
void arp_edit(songcore::ArpSettings& s, songcore::ArpModel model, ArpRow row, int column, int direction,
              bool big, int phraseNotes, int before);

// A+B: back to the default; a note cell empties.
void arp_reset(songcore::ArpSettings& s, songcore::ArpModel model, ArpRow row, int column);

// A on an empty note cell: the note before it, or C-4.
void arp_insert_note(songcore::ArpSettings& s, int index);

void draw_arp_editor(Canvas& c, int x, int y, const ArpEditorState& e, const songcore::ArpSettings& s,
                     songcore::ArpModel model, int phraseId, const Theme& t);

}  // namespace pt::ui
