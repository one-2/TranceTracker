#pragma once

// The devices on the tabletop and the tracks they play. A sound device owns its tracks and its
// instrument; two devices do not share them. The mixer owns none.

#include <algorithm>

#include "songcore/drum_steps.h"
#include "songcore/model.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

// In the order the shelf lists them: the drum machine, then the synths.
enum class DeviceKind { DRUM, ACID, MONO, POLY, SUCKER, FM, MACRO, SAMPLER, SOUNDFONT, MIDI };
inline constexpr int KIND_COUNT        = 10;
inline constexpr int MAX_DEVICES       = 8;   // one a track
inline constexpr int MAX_DEVICE_TRACKS = 3;

struct Device {
    DeviceKind kind       = DeviceKind::DRUM;
    int        instrument = -1;   // -1: none yet; the first step takes a free one
    int        tracks[MAX_DEVICE_TRACKS] = {-1, -1, -1};
    int        trackCount = 0;    // 0: the song had no free track
};

// The devices in the order they stand on the table.
struct Rig {
    Device device[MAX_DEVICES];
    int    count = 0;
};

// What each kind plays, how many tracks it takes, which it takes first and the note a first step takes.
struct KindDef {
    const char*              name;
    const char*              words;   // on the shelf
    songcore::InstrumentType type;
    int                      tracks;
    int                      first;
    int                      note;
};
inline constexpr KindDef KINDS[KIND_COUNT] = {
    {"BOOM", "DRUM MACHINE", songcore::InstrumentType::BOOM, 3, 0, 36},
    {"ACID", "BASS LINE SYNTH", songcore::InstrumentType::ACID, 1, 3, 36},
    {"MONO", "ONE NOTE SYNTH", songcore::InstrumentType::MONO, 1, 4, 48},
    {"POLY", "CHORD SYNTH", songcore::InstrumentType::POLY, 1, 5, 60},
    {"SUCKER", "RAVE SYNTH", songcore::InstrumentType::HOOVER, 1, 6, 48},
    {"FM", "BELLS AND KEYS", songcore::InstrumentType::FM, 1, 0, 48},
    {"MACRO", "MANY SOUND MODELS", songcore::InstrumentType::MACRO, 1, 0, 48},
    {"SAMPLER", "PLAYS A SAMPLE", songcore::InstrumentType::SAMPLER, 1, 0, 60},
    {"SOUNDFONT", "SAMPLED INSTRUMENTS", songcore::InstrumentType::SOUNDFONT, 1, 0, 60},
    {"MIDI OUT", "YOUR OWN GEAR", songcore::InstrumentType::EXTERNAL, 1, 0, 60},
};
inline const KindDef& kind_def(DeviceKind kind) { return KINDS[static_cast<int>(kind)]; }

// A new song's table has these, as far as there are tracks.
inline constexpr DeviceKind FIRST_SPREAD[] = {DeviceKind::DRUM, DeviceKind::ACID, DeviceKind::MONO};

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

// Bit t: a device of the table owns track t.
inline unsigned owned_tracks(const Rig& rig) {
    unsigned mask = 0;
    for (int k = 0; k < rig.count; ++k)
        for (int i = 0; i < rig.device[k].trackCount; ++i) mask |= 1u << rig.device[k].tracks[i];
    return mask;
}

// Tracks a new device can take: no device owns them and no pattern writes on them.
inline int free_tracks(const songcore::Project& p, const Rig& rig) {
    const unsigned owned = owned_tracks(rig);
    int            n     = 0;
    for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t)
        if (!(owned >> t & 1) && track_is_free(p, t)) ++n;
    return n;
}

inline bool device_has_instrument(const Rig& rig, int instrument) {
    for (int k = 0; k < rig.count; ++k)
        if (rig.device[k].instrument == instrument) return true;
    return false;
}

// Somebody made this instrument: it is not an empty slot.
inline bool instrument_in_use(const songcore::Instrument& ins) {
    return !songcore::instrument_is_free(ins) || !songcore::instrument_has_default_name(ins);
}

// The instrument of `type` no device has: one the patterns play, else the first one made; -1 when
// there is none.
inline int device_instrument(const songcore::Project& p, const Rig& rig, songcore::InstrumentType type) {
    int first = -1;
    for (int i = 0; i < static_cast<int>(p.instruments.size()); ++i) {
        const songcore::Instrument& ins = p.instruments[static_cast<size_t>(i)];
        if (ins.instrumentType != type || device_has_instrument(rig, i)) continue;
        if (tracks_playing(p, i) != 0) return i;
        if (first < 0 && instrument_in_use(ins)) first = i;
    }
    return first;
}

// An empty slot no step names and no device has, or -1.
inline int free_instrument(const songcore::Project& p, const Rig& rig) {
    std::vector<bool> named(p.instruments.size(), false);
    for (const songcore::Phrase& ph : p.phrases)
        for (const songcore::PhraseStep& s : ph.steps)
            if (songcore::step_has_note(s) && s.instrument >= 0 && s.instrument < static_cast<int>(named.size()))
                named[static_cast<size_t>(s.instrument)] = true;
    for (size_t i = 0; i < p.instruments.size(); ++i)
        if (!named[i] && !instrument_in_use(p.instruments[i]) && !device_has_instrument(rig, static_cast<int>(i)))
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
    for (int k = 0; k < rig.count; ++k)
        for (int i = 0; i < rig.device[k].trackCount; ++i)
            if (rig.device[k].tracks[i] == track) return rig.device[k].instrument;
    for (int pattern = 0; pattern < PATTERNS; ++pattern)
        for (int step = 0; step < ALL_STEPS; ++step) {
            const songcore::PhraseStep* s = find_step(p, track, pattern, step);
            if (s && songcore::step_has_note(*s) && s->instrument >= 0 &&
                s->instrument < static_cast<int>(p.instruments.size()))
                return s->instrument;
        }
    return -1;
}

inline void take_track(Device& d, int track) {
    if (d.trackCount < MAX_DEVICE_TRACKS) d.tracks[d.trackCount++] = track;
}

// The tracks that play the device's instrument, up to what the kind takes.
inline void take_playing_tracks(const songcore::Project& p, Rig& rig, Device& d) {
    if (d.instrument < 0) return;
    const unsigned playing = tracks_playing(p, d.instrument) & ~owned_tracks(rig);
    for (int t = 0; t < static_cast<int>(p.tracks.size()) && d.trackCount < kind_def(d.kind).tracks; ++t)
        if (playing >> t & 1) take_track(d, t);
}

// Free tracks up to what the kind takes, its own first. `d` may not be in the rig yet.
inline void take_free_tracks(const songcore::Project& p, const Rig& rig, Device& d) {
    const int tracks = static_cast<int>(p.tracks.size());
    unsigned  owned  = owned_tracks(rig);
    for (int i = 0; i < d.trackCount; ++i) owned |= 1u << d.tracks[i];
    for (int n = 0; n < tracks && d.trackCount < kind_def(d.kind).tracks; ++n) {
        const int t = (kind_def(d.kind).first + n) % tracks;
        if (!(owned >> t & 1) && track_is_free(p, t)) take_track(d, t);
    }
    // Group 1 takes the lowest. (std::sort warns on three.)
    for (int a = 1; a < d.trackCount; ++a)
        for (int b = a; b > 0 && d.tracks[b] < d.tracks[b - 1]; --b) std::swap(d.tracks[b], d.tracks[b - 1]);
}

enum class PlaceError { NONE, TABLE_FULL, NO_TRACKS };

// Puts a device of `kind` last on the table. It gets back an instrument of its kind that is off the
// table, with the tracks that play it; else it takes free tracks, all the kind needs or nothing.
inline PlaceError place_device(const songcore::Project& p, Rig& rig, DeviceKind kind) {
    if (rig.count >= MAX_DEVICES) return PlaceError::TABLE_FULL;
    Device d;
    d.kind       = kind;
    d.instrument = device_instrument(p, rig, kind_def(kind).type);
    take_playing_tracks(p, rig, d);
    const bool adopted = d.trackCount > 0;
    take_free_tracks(p, rig, d);
    if (d.trackCount == 0 || (!adopted && d.trackCount < kind_def(kind).tracks)) return PlaceError::NO_TRACKS;
    rig.device[rig.count++] = d;
    return PlaceError::NONE;
}

// Takes the device off the table. The song keeps its steps and its instrument.
inline void remove_device(Rig& rig, int index) {
    if (index < 0 || index >= rig.count) return;
    for (int k = index; k + 1 < rig.count; ++k) rig.device[k] = rig.device[k + 1];
    rig.device[--rig.count] = Device{};
}

// The table of a song with no saved layout: a device for each kind of instrument the patterns play,
// and the first spread as far as there are tracks for it.
inline Rig read_rig(const songcore::Project& p) {
    Rig rig;
    const auto spread = [](DeviceKind kind) {
        for (const DeviceKind k : FIRST_SPREAD)
            if (k == kind) return true;
        return false;
    };
    // First the tracks each device already plays, then free ones.
    for (int k = 0; k < KIND_COUNT && rig.count < MAX_DEVICES; ++k) {
        Device d;
        d.kind       = static_cast<DeviceKind>(k);
        d.instrument = device_instrument(p, rig, KINDS[k].type);
        take_playing_tracks(p, rig, d);
        if (d.trackCount > 0 || spread(d.kind)) rig.device[rig.count++] = d;
    }
    for (int k = 0; k < rig.count; ++k)
        if (spread(rig.device[k].kind)) take_free_tracks(p, rig, rig.device[k]);
    // A device with no track and no sound of its own is left out.
    for (int k = rig.count - 1; k >= 0; --k)
        if (rig.device[k].trackCount == 0 && rig.device[k].instrument < 0) remove_device(rig, k);
    return rig;
}

}  // namespace pt::tabletop
