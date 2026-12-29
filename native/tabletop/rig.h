#pragma once

// The devices on the tabletop and the tracks they play, read from the song. A sound device owns its
// tracks and its instrument; two devices do not share them.

#include <algorithm>

#include "songcore/drum_steps.h"
#include "songcore/model.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

enum class DeviceKind { DRUM, ACID, MONO };
inline constexpr int DEVICES          = 3;
inline constexpr int MAX_DEVICE_TRACKS = 3;

struct Device {
    DeviceKind kind       = DeviceKind::DRUM;
    int        instrument = -1;   // -1: none yet; the first step takes a free one
    int        tracks[MAX_DEVICE_TRACKS] = {-1, -1, -1};
    int        trackCount = 0;    // 0: the song had no free track
};

struct Rig {
    Device device[DEVICES];
};

// What each kind plays, how many tracks it takes and which it takes first.
struct KindDef {
    DeviceKind               kind;
    const char*              name;
    songcore::InstrumentType type;
    int                      tracks;
    int                      first;
};
inline constexpr KindDef KINDS[DEVICES] = {
    {DeviceKind::DRUM, "BOOM", songcore::InstrumentType::BOOM, 3, 0},
    {DeviceKind::ACID, "ACID", songcore::InstrumentType::ACID, 1, 3},
    {DeviceKind::MONO, "MONO", songcore::InstrumentType::MONO, 1, 4},
};

// The drum machine's groups, one per track: the kick; snare, clap and rim; hats, cymbal, toms, bell.
// The open and the closed hat are one circuit on the machine, so they share a track.
inline int drum_group(int voice) {
    using namespace synth::drums;
    if (voice == BD) return 0;
    return voice == SD || voice == CP || voice == RS ? 1 : 2;
}

// The track that takes a new hit of `voice`, or -1.
inline int drum_track(const Device& d, int voice) {
    return d.trackCount > 0 ? d.tracks[std::min(drum_group(voice), d.trackCount - 1)] : -1;
}

// Bit t: track t has a note of `instrument` in one of the patterns.
inline unsigned tracks_playing(const songcore::Project& p, int instrument) {
    unsigned mask = 0;
    for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t)
        for (int pattern = 0; pattern < PATTERNS; ++pattern)
            for (int step = 0; step < ALL_STEPS; ++step) {
                const songcore::PhraseStep* s = find_step(p, t, pattern, step);
                if (s && songcore::step_has_note(*s) && s->instrument == instrument) mask |= 1u << t;
            }
    return mask;
}

// No pattern of the track holds a note or a command.
inline bool track_is_free(const songcore::Project& p, int track) {
    for (int pattern = 0; pattern < PATTERNS; ++pattern)
        for (int step = 0; step < ALL_STEPS; ++step) {
            const songcore::PhraseStep* s = find_step(p, track, pattern, step);
            if (s && !step_is_blank(*s)) return false;
        }
    return true;
}

// The instrument of `type` the patterns play, else the first of the pool; -1 when there is none.
inline int device_instrument(const songcore::Project& p, songcore::InstrumentType type) {
    int first = -1;
    for (int i = 0; i < static_cast<int>(p.instruments.size()); ++i) {
        if (p.instruments[static_cast<size_t>(i)].instrumentType != type) continue;
        if (tracks_playing(p, i) != 0) return i;
        if (first < 0) first = i;
    }
    return first;
}

// An empty slot no step names, or -1.
inline int free_instrument(const songcore::Project& p) {
    std::vector<bool> named(p.instruments.size(), false);
    for (const songcore::Phrase& ph : p.phrases)
        for (const songcore::PhraseStep& s : ph.steps)
            if (songcore::step_has_note(s) && s.instrument >= 0 && s.instrument < static_cast<int>(named.size()))
                named[static_cast<size_t>(s.instrument)] = true;
    for (size_t i = 0; i < p.instruments.size(); ++i)
        if (!named[i] && songcore::instrument_is_free(p.instruments[i]) &&
            songcore::instrument_has_default_name(p.instruments[i]))
            return static_cast<int>(i);
    return -1;
}

// The device's pattern length: its longest track's, 16 where it has no chain.
inline int pattern_length(const songcore::Project& p, const Device& d, int pattern) {
    int length = -1;
    for (int i = 0; i < d.trackCount; ++i)
        if (songcore::chain_at(p, d.tracks[i], pattern) >= 0)
            length = std::max(length, cell_length(p, d.tracks[i], pattern));
    return length < 0 ? BLOCK : length;
}

// The instrument track `track` of the desk turns: its device's, else the first its patterns play.
// -1: none.
inline int strip_instrument(const songcore::Project& p, const Rig& rig, int track) {
    for (const Device& d : rig.device)
        for (int i = 0; i < d.trackCount; ++i)
            if (d.tracks[i] == track) return d.instrument;
    for (int pattern = 0; pattern < PATTERNS; ++pattern)
        for (int step = 0; step < ALL_STEPS; ++step) {
            const songcore::PhraseStep* s = find_step(p, track, pattern, step);
            if (s && songcore::step_has_note(*s) && s->instrument >= 0 &&
                s->instrument < static_cast<int>(p.instruments.size()))
                return s->instrument;
        }
    return -1;
}

inline Rig read_rig(const songcore::Project& p) {
    Rig            rig;
    const int      tracks = static_cast<int>(p.tracks.size());
    unsigned       taken  = 0;
    const auto     take   = [&](Device& d, int track) {
        d.tracks[d.trackCount++] = track;
        taken |= 1u << track;
    };
    // First the tracks each device already plays, then free ones, its own first.
    for (int i = 0; i < DEVICES; ++i) {
        Device& d    = rig.device[i];
        d.kind       = KINDS[i].kind;
        d.instrument = device_instrument(p, KINDS[i].type);
        if (d.instrument < 0) continue;
        const unsigned playing = tracks_playing(p, d.instrument);
        for (int t = 0; t < tracks && d.trackCount < KINDS[i].tracks; ++t)
            if ((playing & ~taken) >> t & 1) take(d, t);
    }
    for (int i = 0; i < DEVICES; ++i) {
        Device& d = rig.device[i];
        for (int n = 0; n < tracks && d.trackCount < KINDS[i].tracks; ++n) {
            const int t = (KINDS[i].first + n) % tracks;
            if (!(taken >> t & 1) && track_is_free(p, t)) take(d, t);
        }
        // Group 1 takes the lowest. (std::sort warns on three.)
        for (int a = 1; a < d.trackCount; ++a)
            for (int b = a; b > 0 && d.tracks[b] < d.tracks[b - 1]; --b) std::swap(d.tracks[b], d.tracks[b - 1]);
    }
    return rig;
}

}  // namespace pt::tabletop
