#pragma once

// The MIXER's cells — the cursor is (row, column) over a grid that is not rectangular:
//   row 0: columns 0..7 track volumes, 8 master volume
//   row 1: 0 REV return, 1 DEL return, 2..7 the optional buses' returns, 8 master EQ slot
// A column of row 1 from 2 to 7 holds a return when the project has that bus, a `+` when it is the
// first free one, and nothing otherwise: ask `mixer_cell_exists` with the project.
//   row 2: 8 OTT|DUST depth        row 3: 8 LIM pre-gain
// Everything switches on `mixer_cell_at`, with no `default`, so a new cell warns at every switch.

#include "songcore/model.h"

namespace pt::ui {

enum class MixerCell {
    NONE,         // between cells: unreachable by the D-pad, but a pair carried in can land here
    TRACK_VOL,    // the column is the track
    MASTER_VOL,
    REV_WET,
    DLY_WET,
    MASTER_EQ,
    MASTER_FX,    // OTT or DUST depth, whichever the project has switched on
    LIMITER,
    BUS_WET,      // row 1, columns 2..7: the column is the bus
};

inline MixerCell mixer_cell_at(int row, int column) {
    if (column < 0 || column > 8) return MixerCell::NONE;
    switch (row) {
        case 0:  return column < 8 ? MixerCell::TRACK_VOL : MixerCell::MASTER_VOL;
        case 1:  return column == 0   ? MixerCell::REV_WET
                      : column == 1   ? MixerCell::DLY_WET
                      : column == 8   ? MixerCell::MASTER_EQ
                                      : MixerCell::BUS_WET;
        case 2:  return column == 8 ? MixerCell::MASTER_FX : MixerCell::NONE;
        case 3:  return column == 8 ? MixerCell::LIMITER : MixerCell::NONE;
        default: return MixerCell::NONE;
    }
}

// The column `+` stands on: the lowest free bus, or −1 when none is. A slot with a type this build
// does not know is not free: adding a bus there would erase it.
inline int mixer_add_column(const songcore::Project& p) {
    for (int bus = songcore::BUS_EXTRA_FIRST; bus < songcore::BUS_COUNT; ++bus)
        if (p.fxSlots[static_cast<size_t>(bus)].type == songcore::BUS_EMPTY) return bus;
    return -1;
}

// Writing one of the two ints alone can land between cells, where the cursor vanishes. A null
// project (the tools) has no optional bus and no `+`.
inline bool mixer_cell_exists(int row, int column, const songcore::Project* p = nullptr) {
    const MixerCell cell = mixer_cell_at(row, column);
    if (cell == MixerCell::BUS_WET)
        return p && (songcore::bus_exists(*p, column) || mixer_add_column(*p) == column);
    return cell != MixerCell::NONE;
}

}  // namespace pt::ui
