#pragma once

// LIVE 4, the second mixer: four channels, each a group of tracks. A track goes to the channel its
// cable is plugged into, else to the one of its sound. FILTER writes the filter of the channel's
// instruments and keeps the old one in the layout; the other knobs are in strip.h; the fader writes the
// track volumes, MIX the song's master values. No drawing.

#include <algorithm>
#include <string>
#include <vector>

#include "tabletop/rig.h"

namespace pt::tabletop {

inline constexpr const char* CHANNEL_NAMES[CHANNELS] = {"DRUMS", "BASS", "SYNTH", "SAMPLE"};

// The channel a sound of this type goes to with no cable plugged.
inline int type_channel(songcore::InstrumentType type) {
    using T = songcore::InstrumentType;
    if (type == T::BOOM) return 0;
    if (type == T::ACID || type == T::MONO) return 1;
    return type == T::SAMPLER || type == T::SOUNDFONT ? 3 : 2;
}

// The device that owns the track, or -1.
inline int track_device(const Rig& rig, int track) {
    for (int k = 0; k < rig.count; ++k)
        for (int i = 0; i < rig.device[k].trackCount; ++i)
            if (rig.device[k].tracks[i] == track) return k;
    return -1;
}

// The channel of the track's sound: its device's, else the first its patterns play. -1: no sound.
// CRATE plays samples, but it is a drum machine.
inline int home_channel(const songcore::Project& p, const Rig& rig, int track) {
    const int k = track_device(rig, track);
    if (k >= 0) return is_drum(rig.device[k].kind) ? 0 : type_channel(kind_def(rig.device[k].kind).type);
    const int id = strip_instrument(p, rig, track);
    return id < 0 ? -1 : type_channel(p.instruments[static_cast<size_t>(id)].instrumentType);
}

inline int channel_of(const songcore::Project& p, const Rig& rig, int track) {
    return rig.channel[track] >= 0 ? rig.channel[track] : home_channel(p, rig, track);
}

// Bit t: track t is in the channel.
inline unsigned channel_tracks(const songcore::Project& p, const Rig& rig, int channel) {
    unsigned  mask  = 0;
    const int count = std::min(INPUTS, static_cast<int>(p.tracks.size()));
    for (int t = 0; t < count; ++t)
        if (channel_of(p, rig, t) == channel) mask |= 1u << t;
    return mask;
}

// The instruments the channel's tracks play: a device's own, else what the patterns name.
inline std::vector<int> channel_instruments(const songcore::Project& p, const Rig& rig, int channel) {
    std::vector<int> out;
    const auto       add = [&](int id) {
        if (id >= 0 && id < static_cast<int>(p.instruments.size()) &&
            std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    };
    const unsigned tracks = channel_tracks(p, rig, channel);
    for (int t = 0; t < INPUTS; ++t) {
        if (!(tracks >> t & 1)) continue;
        const int k = track_device(rig, t);
        if (k >= 0) {
            for (const int id : track_sounds(p, rig.device[k], t)) add(id);
            continue;
        }
        for (int pattern = 0; pattern < PATTERNS; ++pattern)
            for (int step = 0; step < ALL_STEPS; ++step) {
                const songcore::PhraseStep* s = find_step(p, t, pattern, step);
                if (!s || !songcore::step_has_note(*s)) continue;
                add(s->instrument);
                for (const songcore::StepHit& hit : s->more) add(hit.instrument);
            }
    }
    return out;
}

// The tracks with a cable, in the order of the cable screen: the devices' tracks in table order, then
// tracks with steps and no device. Returns how many.
inline int cable_outputs(const songcore::Project& p, const Rig& rig, int (&out)[INPUTS]) {
    int      n = 0;
    unsigned seen = 0;
    const auto add = [&](int track) {
        if (track >= INPUTS || (seen >> track & 1)) return;
        seen |= 1u << track;
        out[n++] = track;
    };
    for (int k = 0; k < rig.count; ++k)
        for (int i = 0; i < rig.device[k].trackCount; ++i) add(rig.device[k].tracks[i]);
    for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t)
        if (!track_is_free(p, t)) add(t);
    return n;
}

// ─── FILTER ──────────────────────────────────────────────────────────────────────────────────────
// Left of the middle is a low-pass, right a high-pass; the further, the more it cuts.

inline const char* filter_type_of(int knob) { return knob < FILTER_MID ? "lp" : "hp"; }
inline int filter_cut_of(int knob) { return songcore::filter_knob_cut(knob); }

// The knob turned by `by`; a turn across the middle stops there.
inline int filter_turn(int knob, int by) {
    const int now = std::clamp(knob + by, 0, 0xFF);
    return (knob > FILTER_MID && now < FILTER_MID) || (knob < FILTER_MID && now > FILTER_MID) ? FILTER_MID : now;
}

// Writes the knobs into the song: an instrument of a channel whose knob is off the middle takes its
// filter, and one that no knob holds any more gets its own back. Returns the instruments it changed.
inline std::vector<int> apply_filters(songcore::Project& p, Rig& rig) {
    std::vector<int> wanted(p.instruments.size(), FILTER_MID);
    for (int c = CHANNELS - 1; c >= 0; --c)
        if (rig.filter[c] != FILTER_MID)
            for (const int id : channel_instruments(p, rig, c))
                if (p.instruments[static_cast<size_t>(id)].instrumentType != songcore::InstrumentType::EXTERNAL)
                    wanted[static_cast<size_t>(id)] = rig.filter[c];

    std::vector<int> changed;
    const auto       write = [&](int id, const std::string& type, int cut) {
        songcore::Instrument& ins = p.instruments[static_cast<size_t>(id)];
        if (ins.filterType == type && ins.filterCut == cut) return;
        ins.filterType = type;
        ins.filterCut  = cut;
        changed.push_back(id);
    };
    for (size_t i = rig.kept.size(); i-- > 0;) {
        const songcore::TableFilter f = rig.kept[i];
        if (wanted[static_cast<size_t>(f.instrument)] != FILTER_MID) continue;
        // A knob leaves lp or hp: anything else was set on INSTRUMENT since, and stays.
        const std::string& now = p.instruments[static_cast<size_t>(f.instrument)].filterType;
        if (now == "lp" || now == "hp") write(f.instrument, f.type, f.cut);
        rig.kept.erase(rig.kept.begin() + static_cast<long>(i));
    }
    for (int id = 0; id < static_cast<int>(wanted.size()); ++id) {
        const int knob = wanted[static_cast<size_t>(id)];
        if (knob == FILTER_MID) continue;
        const songcore::Instrument& ins = p.instruments[static_cast<size_t>(id)];
        const bool held = std::any_of(rig.kept.begin(), rig.kept.end(),
                                      [&](const songcore::TableFilter& f) { return f.instrument == id; });
        if (!held) rig.kept.push_back({id, ins.filterType, ins.filterCut});
        write(id, filter_type_of(knob), filter_cut_of(knob));
    }
    return changed;
}

// All four knobs back to the middle, and every instrument its own filter.
inline std::vector<int> release_filters(songcore::Project& p, Rig& rig) {
    for (int& f : rig.filter) f = FILTER_MID;
    return apply_filters(p, rig);
}

// ─── DRIVE ───────────────────────────────────────────────────────────────────────────────────────
// A channel's knob is one stage over the sum of its tracks: each track carries the knob's value and the
// channel's number, which the engine reads. The channel's insert box goes the same way: one box over
// the sum. Returns true when a track changed.
inline bool apply_drives(songcore::Project& p, const Rig& rig) {
    bool changed = false;
    for (int t = 0; t < INPUTS && t < static_cast<int>(p.tracks.size()); ++t) {
        const int       channel = channel_of(p, rig, t);
        const int       drive   = channel < 0 ? 0 : rig.drive[channel];
        const songcore::Insert box = channel < 0 ? songcore::Insert{} : rig.insert[channel];
        const int       group   = drive == 0 && box.type == songcore::INSERT_NONE ? 0 : channel + 1;
        songcore::Track& track  = p.tracks[static_cast<size_t>(t)];
        if (track.drive == drive && track.driveGroup == group && track.insert == box) continue;
        track.drive      = drive;
        track.driveGroup = group;
        track.insert     = box;
        changed          = true;
    }
    return changed;
}

// Every channel's DRIVE off and box out, on either mixer: a change of mixer takes them with it.
inline bool release_drives(songcore::Project& p, Rig& rig) {
    for (int& d : rig.drive) d = 0;
    for (songcore::Insert& box : rig.insert) box = songcore::Insert{};
    bool changed = false;
    for (songcore::Track& track : p.tracks) {
        changed = changed || track.drive != 0 || track.driveGroup != 0 || track.insert != songcore::Insert{};
        track.drive      = 0;
        track.driveGroup = 0;
        track.insert     = songcore::Insert{};
    }
    return changed;
}

// ─── PRE / POST ──────────────────────────────────────────────────────────────────────────────────

// Where the sends of a group of tracks are taken: all before the fader, all after it, or both.
enum class GroupSend { PRE, POST, BOTH };

inline GroupSend group_send(const songcore::Project& p, unsigned tracks) {
    int count = 0, post = 0;
    for (int t = 0; t < INPUTS; ++t)
        if (tracks >> t & 1) ++count, post += songcore::track_send_post(p, t);
    return post == count ? GroupSend::POST : post == 0 ? GroupSend::PRE : GroupSend::BOTH;   // no track: POST, the default
}

// ─── The group fader ─────────────────────────────────────────────────────────────────────────────
// It stands at its loudest track. A move scales all of them, from the volumes they had when the
// fader was first touched, so their balance comes back after any number of moves.

inline int group_level(const songcore::Project& p, unsigned tracks) {
    int level = 0;
    for (int t = 0; t < INPUTS; ++t)
        if (tracks >> t & 1) level = std::max(level, p.tracks[static_cast<size_t>(t)].volume);
    return level;
}

struct GroupFader {
    unsigned tracks = 0;
    int      base[INPUTS]  = {};
    int      wrote[INPUTS] = {};
};

inline void set_group_level(songcore::Project& p, unsigned tracks, int level, GroupFader& f) {
    bool same = f.tracks == tracks;
    for (int t = 0; same && t < INPUTS; ++t)
        if (tracks >> t & 1) same = p.tracks[static_cast<size_t>(t)].volume == f.wrote[t];
    if (!same) {   // another group, or a volume that somebody else moved
        const bool silent = group_level(p, tracks) == 0;
        f.tracks          = tracks;
        for (int t = 0; t < INPUTS; ++t)
            if (tracks >> t & 1) f.base[t] = silent ? 0xFF : p.tracks[static_cast<size_t>(t)].volume;
    }
    int top = 0;
    for (int t = 0; t < INPUTS; ++t)
        if (tracks >> t & 1) top = std::max(top, f.base[t]);
    for (int t = 0; top > 0 && t < INPUTS; ++t) {
        if (!(tracks >> t & 1)) continue;
        int& volume = p.tracks[static_cast<size_t>(t)].volume;
        volume      = (f.base[t] * level + top / 2) / top;
        f.wrote[t]  = volume;
    }
}

}  // namespace pt::tabletop
