#ifndef POCKETTRACKER_SONGCORE_FEEL_MEASURE_H
#define POCKETTRACKER_SONGCORE_FEEL_MEASURE_H

// What the rig's delays come to on the song itself: the first bars are walked by a second sequencer,
// as a render walks them, and nothing is played.

#include <memory>

#include "midi_feel.h"
#include "scheduler.h"

namespace songcore {

constexpr int FEEL_MEASURE_BARS = 4;

// Each device's delays over `FEEL_MEASURE_BARS` bars from song row `startRow`. With FEEL off, or
// where a device has no note in those bars, its `n` is 0.
inline FeelStats measure_feel(const Project& project, int sampleRate, int startRow) {
    FeelStats stats{};
    if (!project.midiFeel.on || project.midiFeel.devices.empty()) return stats;
    MidiRouter router;
    auto       walk = std::make_unique<Sequencer>(router, project, sampleRate);
    router.feel().count(&stats, frames_per_step(project.tempo, sampleRate) * 16 * FEEL_MEASURE_BARS);
    // A row holds one bar at least, so as many rows as bars is always enough.
    walk->scheduleSongRowRange(startRow, std::min(255, startRow + FEEL_MEASURE_BARS - 1));
    router.feel().count(nullptr, 0);
    return stats;
}

}  // namespace songcore

#endif  // POCKETTRACKER_SONGCORE_FEEL_MEASURE_H
