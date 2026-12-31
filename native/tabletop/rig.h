#pragma once

// The devices on the tabletop and the tracks they play. A sound device owns its tracks and its
// instrument; two devices do not share them. A device needs one track: a step holds every drum and pad. The mixer and the sequencers own none.

#include <algorithm>
#include <string>

#include "songcore/drum_steps.h"
#include "songcore/model.h"
#include "tabletop/pattern_view.h"

namespace pt::tabletop {

// In the order the shelf lists them: the drum machines, and the synths between.
enum class DeviceKind { DRUM, ACID, MONO, POLY, SUCKER, FM, MACRO, SAMPLER, SOUNDFONT, MIDI, CRATE };
inline constexpr int KIND_COUNT        = 11;
inline constexpr int MAX_DEVICES       = 8;   // one a track
inline constexpr int MAX_DEVICE_TRACKS = 8;   // a drum machine of an older song has more than one
// CRATE: eight pads, a sample instrument each, four to a track.
inline constexpr int CRATE_PADS = 8;
inline constexpr const char* CRATE_TYPE = "CRATE";   // in the file, and the start of a pad's name

// A macro knob: turned from 00 to FF, it sets each of its knobs from `from` to `to`, in the knob's own
// values. `to` below `from` turns it the other way.
struct MacroTarget {
    int knob = 0, from = 0, to = 0;
};
inline constexpr int MACROS = songcore::TABLE_MACROS, MACRO_KNOBS_MOST = songcore::TABLE_MACRO_KNOBS;
struct Macro {
    int         value = 0;
    int         count = 0;
    MacroTarget target[MACRO_KNOBS_MOST];
};

struct Device {
    DeviceKind kind       = DeviceKind::DRUM;
    int        instrument = -1;   // -1: none yet; the first step takes a free one
    int        tracks[MAX_DEVICE_TRACKS] = {-1, -1, -1, -1, -1, -1, -1, -1};
    int        trackCount = 0;    // 0: the song had no free track
    int        pads[CRATE_PADS] = {-1, -1, -1, -1, -1, -1, -1, -1};   // CRATE's; `instrument` stays -1
    Macro      macro[MACROS];   // the synths'; the drum machines have none
};

static_assert(MAX_DEVICES == songcore::TABLE_DEVICES, "the file holds a whole table");
static_assert(CRATE_PADS == songcore::TABLE_PADS, "the file holds CRATE's pads");
inline constexpr int INPUTS = 8;   // the mixer's

// The sequencers. Each part has a MIDI cable to a sound device, and shows and writes its steps.
enum class SeqKind { MINIKEY, QUADKEY, ORBIT, KNOB_ROW };
inline constexpr int SEQ_KINDS = 4;
inline constexpr int MAX_PARTS = 4;
inline constexpr int ORBIT_LANES = 3;
// The drum each of ORBIT's lanes starts on, a pad by its place: KICK, CHH, CLAP on both machines.
inline constexpr int ORBIT_FIRST[ORBIT_LANES] = {0, 4, 2};
// The places on the table: the devices, the sequencers, the mixer and ADD.
inline constexpr int TABLE_PLACES = 12;
struct SeqDef {
    const char* name;
    const char* words;   // on the shelf
    int         parts;
};
inline constexpr SeqDef SEQS[SEQ_KINDS] = {{"MINIKEY", "SEQUENCER WITH ARPEGGIO", 1},
                                           {"QUADKEY", "SEQUENCER, STEP EDIT", 4},
                                           {"ORBIT", "RINGS FOR A DRUM MACHINE", 1},
                                           {"KNOB ROW", "A KNOB FOR EACH STEP", 1}};
inline const SeqDef& seq_def(SeqKind kind) { return SEQS[static_cast<int>(kind)]; }
static_assert(SEQ_KINDS == songcore::TABLE_SEQS && MAX_PARTS == songcore::TABLE_PARTS, "the file holds them");

struct Seq {
    bool placed = false;
    int  part[MAX_PARTS] = {-1, -1, -1, -1};   // the device each part's cable goes to; -1: none
    int  voice[ORBIT_LANES] = {ORBIT_FIRST[0], ORBIT_FIRST[1], ORBIT_FIRST[2]};   // ORBIT's drums
};

// The mixers: DESK 8 has a strip a track, LIVE 4 four channels, each a group of tracks.
enum class MixerKind { DESK, LIVE };
inline constexpr int MIXERS = 2;
inline constexpr const char* MIXER_NAMES[MIXERS] = {"DESK 8", "LIVE 4"};
inline constexpr const char* MIXER_WORDS[MIXERS] = {"A STRIP FOR EACH TRACK", "4 GROUPS, FILTER, ECHO"};
inline constexpr int CHANNELS = 4;
inline constexpr int FILTER_MID = 0x80;   // LIVE 4's FILTER knob does nothing here

// The devices in the order they stand on the table, the sequencers and the mixer's cables.
// One of the knobs on the table's front, and the knob of a device it turns (tabletop/front.h).
inline constexpr int FRONT_KNOBS = 3;
struct FrontKnob {
    int device = -1;   // -1: not connected
    int knob   = 0;
};

struct Rig {
    Device device[MAX_DEVICES];
    int    count = 0;
    FrontKnob front[FRONT_KNOBS];
    int    input[INPUTS] = {0, 1, 2, 3, 4, 5, 6, 7};   // the track on each input, every track once
    Seq    seq[SEQ_KINDS];                             // by SeqKind
    MixerKind mixer = MixerKind::DESK;
    // LIVE 4: the channel each track is cabled to, -1 by its sound; its FILTER knobs; and the filters
    // the instruments had before a knob took them.
    int channel[INPUTS]  = {-1, -1, -1, -1, -1, -1, -1, -1};
    int filter[CHANNELS] = {FILTER_MID, FILTER_MID, FILTER_MID, FILTER_MID};
    std::vector<songcore::TableFilter> kept;
};

inline int seq_count(const Rig& rig) {
    int n = 0;
    for (const Seq& s : rig.seq) n += s.placed;
    return n;
}
inline bool table_full(const Rig& rig) { return rig.count + seq_count(rig) + 2 >= TABLE_PLACES; }

// Plugs the cable of input `from` into input `to`; the one that was there goes to `from`.
inline void move_cable(Rig& rig, int from, int to) {
    if (from >= 0 && from < INPUTS && to >= 0 && to < INPUTS) std::swap(rig.input[from], rig.input[to]);
}

// The input the track is cabled to.
inline int input_of(const Rig& rig, int track) {
    for (int i = 0; i < INPUTS; ++i)
        if (rig.input[i] == track) return i;
    return -1;
}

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
    {"BOOM", "DRUM MACHINE", songcore::InstrumentType::BOOM, 1, 0, 36},
    {"ACID", "BASS LINE SYNTH", songcore::InstrumentType::ACID, 1, 3, 36},
    {"MONO", "ONE NOTE SYNTH", songcore::InstrumentType::MONO, 1, 4, 48},
    {"POLY", "CHORD SYNTH", songcore::InstrumentType::POLY, 1, 5, 60},
    {"SUCKER", "RAVE SYNTH", songcore::InstrumentType::HOOVER, 1, 6, 48},
    {"FM", "BELLS AND KEYS", songcore::InstrumentType::FM, 1, 0, 48},
    {"MACRO", "MANY SOUND MODELS", songcore::InstrumentType::MACRO, 1, 0, 48},
    {"SAMPLER", "PLAYS A SAMPLE", songcore::InstrumentType::SAMPLER, 1, 0, 60},
    {"SOUNDFONT", "SAMPLED INSTRUMENTS", songcore::InstrumentType::SOUNDFONT, 1, 0, 60},
    {"MIDI OUT", "YOUR OWN GEAR", songcore::InstrumentType::EXTERNAL, 1, 0, 60},
    {"CRATE", "8 PAD SAMPLER", songcore::InstrumentType::SAMPLER, 1, 0, 60},
};
inline const KindDef& kind_def(DeviceKind kind) { return KINDS[static_cast<int>(kind)]; }

inline bool is_drum(DeviceKind kind) { return kind == DeviceKind::DRUM || kind == DeviceKind::CRATE; }

// Can a step of this kind play a chord (`CHD`)? ACID and MONO play one note; a drum pad is a hit.
inline bool plays_chords(DeviceKind kind) {
    return !is_drum(kind) && kind != DeviceKind::ACID && kind != DeviceKind::MONO;
}

// The synths have two macro knobs each.
inline bool has_macros(DeviceKind kind) { return !is_drum(kind); }

// The kind as the file names it: by its instrument type, but CRATE plays samplers too.
inline std::string stored_name(DeviceKind kind) {
    return kind == DeviceKind::CRATE ? std::string(CRATE_TYPE)
                                     : std::string(songcore::instrument_type_name(kind_def(kind).type));
}

// A new drum machine has one track. In an older song it has more: BOOM's groups (above), or four of
// CRATE's pads each.
inline constexpr int CRATE_PER_TRACK = 4;

// The track that takes a hit of CRATE's pad, or -1.
inline int crate_track(const Device& d, int pad) {
    return d.trackCount > 0 ? d.tracks[std::min(pad / CRATE_PER_TRACK, d.trackCount - 1)] : -1;
}

// A pad's instrument is named for it, so a CRATE that comes back finds its pads.
inline std::string crate_pad_name(int pad) { return CRATE_TYPE + std::to_string(pad + 1); }

// Is `instrument` the device's own, or one of its pads?
inline bool device_plays(const Device& d, int instrument) {
    if (instrument < 0) return false;
    if (d.instrument == instrument) return true;
    for (const int pad : d.pads)
        if (pad == instrument) return true;
    return false;
}

// A new song's table has these, as far as there are tracks.
inline constexpr DeviceKind FIRST_SPREAD[] = {DeviceKind::DRUM, DeviceKind::ACID, DeviceKind::MONO};

// The drum machine's groups, a track each where it has three: the kick; snare, clap and rim; hats, cymbal, toms, bell.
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

// An older song's machine: the tracks it has for its groups; one it took for a second sound comes
// after them.
inline int home_tracks(const Device& d) { return std::min(d.trackCount, d.kind == DeviceKind::CRATE ? 2 : 3); }

// Does the step play `instrument`: its note, or one of its further hits?
inline bool step_plays(const songcore::PhraseStep& s, int instrument) {
    if (!songcore::step_has_note(s)) return false;
    if (s.instrument == instrument) return true;
    for (const songcore::StepHit& hit : s.more)
        if (hit.instrument == instrument) return true;
    return false;
}

// Puts pad `instrument` on the step, beside what it has; it never fails. `own`: the step's first note
// sounds on its own lane too, so no pad cuts it.
inline void add_pad(songcore::PhraseStep& s, songcore::Note note, int instrument, int volume, bool own) {
    if (!songcore::step_has_note(s)) {
        s.note       = note;
        s.instrument = instrument;
        s.volume     = volume;
        s.more.clear();
        s.hits    = 0;
        s.ownLane = own;
    } else if (s.instrument == instrument) {
        s.volume = volume;
    } else {
        for (songcore::StepHit& hit : s.more)
            if (hit.instrument == instrument) {
                hit.volume = volume;
                return;
            }
        s.more.push_back({note, instrument, volume});
    }
}

// Takes pad `instrument` off the step. False: it was not on it.
inline bool remove_pad(songcore::PhraseStep& s, int instrument) {
    if (!step_plays(s, instrument)) return false;
    if (s.instrument != instrument) {
        for (size_t i = 0; i < s.more.size(); ++i)
            if (s.more[i].instrument == instrument) {
                s.more.erase(s.more.begin() + static_cast<long>(i));
                break;
            }
    } else if (!s.more.empty()) {   // the next hit takes the step's own place
        s.note       = s.more.front().note;
        s.instrument = s.more.front().instrument;
        s.volume     = s.more.front().volume;
        s.ownLane    = true;
        s.more.erase(s.more.begin());
    } else {
        s.note       = songcore::Note::EMPTY();
        s.instrument = 0;
        s.volume     = songcore::PhraseStep{}.volume;
        s.ownLane    = false;
    }
    return true;
}

// The volume of pad `instrument` on the step, or null.
inline int* pad_volume(songcore::PhraseStep& s, int instrument) {
    if (!step_plays(s, instrument)) return nullptr;
    if (s.instrument == instrument) return &s.volume;
    for (songcore::StepHit& hit : s.more)
        if (hit.instrument == instrument) return &hit.volume;
    return nullptr;
}

// The volume of the further hit of `instrument` on the step, or 0.
inline int more_volume(const songcore::PhraseStep& s, int instrument) {
    for (const songcore::StepHit& hit : s.more)
        if (hit.instrument == instrument) return hit.volume;
    return 0;
}

// Is `instrument` on a step of `track`, in one of the patterns?
inline bool track_names(const songcore::Project& p, int track, int instrument) {
    for (int pattern = 0; pattern < PATTERNS; ++pattern)
        for (int step = 0; step < ALL_STEPS; ++step) {
            const songcore::PhraseStep* s = find_step(p, track, pattern, step);
            if (s && step_plays(*s, instrument)) return true;
        }
    return false;
}

// Bit t: track t has a note of `instrument` in one of the patterns.
inline unsigned tracks_playing(const songcore::Project& p, int instrument) {
    unsigned mask = 0;
    for (int t = 0; t < static_cast<int>(p.tracks.size()); ++t)
        for (int pattern = 0; pattern < PATTERNS; ++pattern)
            for (int step = 0; step < ALL_STEPS; ++step) {
                const songcore::PhraseStep* s = find_step(p, t, pattern, step);
                if (s && step_plays(*s, instrument)) mask |= 1u << t;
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

// Does no SONG cell of the track, in any row, lead to a step that passes `busy`?
template <typename Busy>
inline bool song_column_is_free(const songcore::Project& p, int track, Busy busy) {
    for (const int chain : p.tracks[static_cast<size_t>(track)].chainRefs) {
        if (chain < 0 || chain >= static_cast<int>(p.chains.size())) continue;
        for (const int id : p.chains[static_cast<size_t>(chain)].phraseRefs) {
            if (id < 0 || id >= static_cast<int>(p.phrases.size())) continue;
            for (const songcore::PhraseStep& s : p.phrases[static_cast<size_t>(id)].steps)
                if (busy(s)) return false;
        }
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

// Does the track hold a hit of the group of `voice`?
inline bool holds_group(const songcore::Project& p, const Device& d, int track, int voice) {
    for (int pattern = 0; pattern < PATTERNS; ++pattern)
        for (int step = 0; step < ALL_STEPS; ++step) {
            const songcore::PhraseStep* s = find_step(p, track, pattern, step);
            if (!s || !songcore::step_has_note(*s)) continue;
            if (d.kind == DeviceKind::CRATE) {
                for (int pad = 0; pad < CRATE_PADS; ++pad)
                    if (step_plays(*s, d.pads[pad]) && pad / CRATE_PER_TRACK == voice / CRATE_PER_TRACK) return true;
            } else {
                const int mask = songcore::drum_step_mask(*s, d.instrument);
                for (int v = 0; v < synth::drums::VOICES; ++v)
                    if ((mask >> v & 1) && drum_group(v) == drum_group(voice)) return true;
            }
        }
    return false;
}

// ─── Where a hit goes ────────────────────────────────────────────────────────────────────────────
// Every hit has a place: a step takes all of a machine's drums and pads.

// A track that has nothing to play: no note, and no command but a length's HOP 00.
inline bool spare_is_empty(const songcore::Project& p, int track) {
    return song_column_is_free(p, track, [](const songcore::PhraseStep& s) {
        if (s.note != songcore::Note::EMPTY()) return true;
        for (const songcore::FxSlot& f : s.fx)
            if (f.type != songcore::FX_NONE && !(f.type == songcore::FX_HOP && f.value == 0)) return true;
        return false;
    });
}

// The track for a hit of `voice` (a BOOM drum, or a CRATE pad) on a step: its own. BOOM's `slot` leaves
// a step with another instrument's note, which only the tracker's screens write, to a further track of
// an older machine. -1: there is none.
inline int hit_track(const songcore::Project& p, const Device& d, int slot, int voice, int pattern, int step) {
    const int home = d.kind == DeviceKind::CRATE ? crate_track(d, voice) : drum_track(d, voice);
    if (home < 0 || d.kind == DeviceKind::CRATE) return home;
    const auto takes = [&](int track) {
        const songcore::PhraseStep* s = find_step(p, track, pattern, step);
        return !s || !songcore::drum_step_taken(*s, slot);
    };
    if (takes(home)) return home;
    for (int i = 0; i < d.trackCount; ++i)
        if (takes(d.tracks[i])) return d.tracks[i];
    return -1;
}

inline bool device_has_instrument(const Rig& rig, int instrument) {
    for (int k = 0; k < rig.count; ++k)
        if (device_plays(rig.device[k], instrument)) return true;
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
            if (songcore::step_has_note(s)) {
                if (s.instrument >= 0 && s.instrument < static_cast<int>(named.size()))
                    named[static_cast<size_t>(s.instrument)] = true;
                for (const songcore::StepHit& hit : s.more)
                    if (hit.instrument >= 0 && hit.instrument < static_cast<int>(named.size()))
                        named[static_cast<size_t>(hit.instrument)] = true;
            }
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

// The sounds a device plays on `track`: its instrument, or the pads of CRATE's group there and those
// with a hit on it.
inline std::vector<int> track_sounds(const songcore::Project& p, const Device& d, int track) {
    std::vector<int> out;
    for (int pad = 0; d.kind == DeviceKind::CRATE && pad < CRATE_PADS; ++pad)
        if (d.pads[pad] >= 0 && (crate_track(d, pad) == track || track_names(p, track, d.pads[pad])))
            out.push_back(d.pads[pad]);
    if (d.kind != DeviceKind::CRATE && d.instrument >= 0) out.push_back(d.instrument);
    return out;
}

// The instrument track `track` of the desk turns: its device's, else the first its patterns play.
// -1: none.
inline int strip_instrument(const songcore::Project& p, const Rig& rig, int track) {
    for (int k = 0; k < rig.count; ++k)
        for (int i = 0; i < rig.device[k].trackCount; ++i)
            if (rig.device[k].tracks[i] == track) {
                const std::vector<int> sounds = track_sounds(p, rig.device[k], track);
                return sounds.empty() ? -1 : sounds.front();
            }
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
    unsigned playing = d.instrument < 0 ? 0u : tracks_playing(p, d.instrument);
    for (const int pad : d.pads)
        if (pad >= 0) playing |= tracks_playing(p, pad);
    playing &= ~owned_tracks(rig);
    const int most = is_drum(d.kind) ? MAX_DEVICE_TRACKS : kind_def(d.kind).tracks;
    for (int t = 0; t < static_cast<int>(p.tracks.size()) && d.trackCount < most; ++t)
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

// No track is free: a drum machine of an older song gives up one that plays nothing, keeping one.
inline void give_up_a_track(const songcore::Project& p, Rig& rig, Device& to) {
    for (int k = 0; k < rig.count; ++k) {
        Device& from = rig.device[k];
        for (int i = from.trackCount - 1; is_drum(from.kind) && from.trackCount > 1 && i >= 0; --i) {
            const int track = from.tracks[i];
            if (!spare_is_empty(p, track)) continue;
            for (int n = i; n + 1 < from.trackCount; ++n) from.tracks[n] = from.tracks[n + 1];
            from.tracks[--from.trackCount] = -1;
            take_track(to, track);
            return;
        }
    }
}

enum class PlaceError { NONE, TABLE_FULL, NO_TRACKS };

// Puts a device of `kind` last on the table. It gets back an instrument of its kind that is off the
// table, with the tracks that play it; else it takes free tracks, all the kind needs or nothing.
inline PlaceError place_device(const songcore::Project& p, Rig& rig, DeviceKind kind) {
    if (rig.count >= MAX_DEVICES || table_full(rig)) return PlaceError::TABLE_FULL;
    Device d;
    d.kind = kind;
    if (kind == DeviceKind::CRATE) {
        // Its pads are the samplers that carry their names.
        for (int pad = 0; pad < CRATE_PADS; ++pad)
            for (int i = 0; d.pads[pad] < 0 && i < static_cast<int>(p.instruments.size()); ++i)
                if (p.instruments[static_cast<size_t>(i)].instrumentType == songcore::InstrumentType::SAMPLER &&
                    p.instruments[static_cast<size_t>(i)].name == crate_pad_name(pad) && !device_has_instrument(rig, i))
                    d.pads[pad] = i;
    } else {
        d.instrument = device_instrument(p, rig, kind_def(kind).type);
    }
    take_playing_tracks(p, rig, d);
    const bool adopted = d.trackCount > 0;
    take_free_tracks(p, rig, d);
    if (d.trackCount == 0) give_up_a_track(p, rig, d);
    if (d.trackCount == 0 || (!adopted && d.trackCount < kind_def(kind).tracks)) return PlaceError::NO_TRACKS;
    rig.device[rig.count++] = d;
    return PlaceError::NONE;
}

// Takes the device off the table. The song keeps its steps and its instrument; its MIDI cables come
// out, the others stay on their devices.
inline void remove_device(Rig& rig, int index) {
    if (index < 0 || index >= rig.count) return;
    for (int k = index; k + 1 < rig.count; ++k) rig.device[k] = rig.device[k + 1];
    rig.device[--rig.count] = Device{};
    for (Seq& s : rig.seq)
        for (int& device : s.part)
            if (device >= index) device = device == index ? -1 : device - 1;
    for (FrontKnob& f : rig.front)
        if (f.device >= index) f.device = f.device == index ? -1 : f.device - 1;
}

// ─── The MIDI cables ─────────────────────────────────────────────────────────────────────────────

// The drum machines have steps of their own, and no notes for a sequencer to give.
inline bool takes_midi(DeviceKind kind) { return !is_drum(kind); }

// What a sequencer's cable goes into: ORBIT plays drum machines, the others play notes.
inline bool seq_takes(SeqKind seq, DeviceKind kind) { return seq == SeqKind::ORBIT ? is_drum(kind) : takes_midi(kind); }

inline bool device_cabled(const Rig& rig, int device) {
    for (const Seq& s : rig.seq)
        for (const int at : s.part)
            if (s.placed && at == device) return true;
    return false;
}

// Plugs the part's cable into `device`; -1 pulls it out.
inline void cable_part(Rig& rig, SeqKind kind, int part, int device) {
    if (part < 0 || part >= seq_def(kind).parts || device >= rig.count) return;
    if (device >= 0 && !seq_takes(kind, rig.device[device].kind)) return;
    rig.seq[static_cast<int>(kind)].part[part] = device;
}

// Puts the sequencer on the table, its parts cabled to the devices it plays that no sequencer does.
// False: it is there already.
inline bool place_seq(Rig& rig, SeqKind kind) {
    Seq& s = rig.seq[static_cast<int>(kind)];
    if (s.placed) return false;
    s        = Seq{};
    s.placed = true;
    int part = 0;
    for (int k = 0; k < rig.count && part < seq_def(kind).parts; ++k)
        if (seq_takes(kind, rig.device[k].kind) && !device_cabled(rig, k)) s.part[part++] = k;
    return true;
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
        if (static_cast<DeviceKind>(k) == DeviceKind::CRATE) continue;   // only the shelf puts it there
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

// ─── The saved layout ────────────────────────────────────────────────────────────────────────────

inline songcore::TableLayout to_layout(const Rig& rig) {
    songcore::TableLayout out;
    out.present = true;
    for (int k = 0; k < rig.count; ++k) {
        const Device& d = rig.device[k];
        songcore::TableDevice t;
        t.type       = stored_name(d.kind);
        t.instrument = d.instrument;
        t.tracks.assign(d.tracks, d.tracks + d.trackCount);
        if (d.kind == DeviceKind::CRATE) t.pads.assign(d.pads, d.pads + CRATE_PADS);
        for (const Macro& m : d.macro)
            if (m.count > 0 || m.value != 0) {
                for (const Macro& made : d.macro) {
                    songcore::TableMacro saved;
                    saved.value = made.value;
                    for (int i = 0; i < made.count; ++i)
                        saved.knobs.insert(saved.knobs.end(),
                                           {made.target[i].knob, made.target[i].from, made.target[i].to});
                    t.macros.push_back(saved);
                }
                break;
            }
        out.devices.push_back(t);
    }
    bool own = true;   // every track on its own input
    for (int i = 0; i < INPUTS; ++i) own = own && rig.input[i] == i;
    if (!own) out.inputs.assign(rig.input, rig.input + INPUTS);
    for (int k = 0; k < SEQ_KINDS; ++k) {
        if (!rig.seq[k].placed) continue;
        songcore::TableSeq s;
        s.type = SEQS[k].name;
        s.parts.assign(rig.seq[k].part, rig.seq[k].part + SEQS[k].parts);
        const int* voice = rig.seq[k].voice;
        if (static_cast<SeqKind>(k) == SeqKind::ORBIT && !std::equal(voice, voice + ORBIT_LANES, ORBIT_FIRST))
            s.voices.assign(voice, voice + ORBIT_LANES);
        out.seqs.push_back(s);
    }
    if (rig.mixer == MixerKind::LIVE) out.mixer = MIXER_NAMES[static_cast<int>(MixerKind::LIVE)];
    for (const int c : rig.channel)
        if (c >= 0) { out.channels.assign(rig.channel, rig.channel + INPUTS); break; }
    for (const int f : rig.filter)
        if (f != FILTER_MID) { out.filters.assign(rig.filter, rig.filter + CHANNELS); break; }
    out.kept = rig.kept;
    for (const FrontKnob& f : rig.front)
        if (f.device >= 0) {
            for (const FrontKnob& k : rig.front) {
                out.front.push_back(k.device);
                out.front.push_back(k.device < 0 ? 0 : k.knob);
            }
            break;
        }
    return out;
}

// The saved table, made to fit the song as it is now: the tracker's screens may have changed it.
inline Rig layout_rig(const songcore::Project& p) {
    Rig rig;
    const int tracks = static_cast<int>(p.tracks.size());
    std::vector<int> builtAs;   // the place each saved device got, or -1: the cables name saved ones
    for (const songcore::TableDevice& t : p.tabletop.devices) {
        int k = 0;
        while (k < KIND_COUNT && t.type != stored_name(static_cast<DeviceKind>(k))) ++k;
        if (k == KIND_COUNT || rig.count >= MAX_DEVICES) {
            builtAs.push_back(-1);
            continue;
        }
        builtAs.push_back(rig.count);
        Device d;
        d.kind = static_cast<DeviceKind>(k);
        for (size_t m = 0; has_macros(d.kind) && m < t.macros.size() && m < MACROS; ++m) {
            d.macro[m].value = t.macros[m].value;
            const std::vector<int>& knobs = t.macros[m].knobs;
            for (size_t i = 0; i + 2 < knobs.size() && d.macro[m].count < MACRO_KNOBS_MOST; i += 3)
                d.macro[m].target[d.macro[m].count++] = {knobs[i], knobs[i + 1], knobs[i + 2]};
        }
        const unsigned owned = owned_tracks(rig);
        unsigned       mine  = 0;
        const int most = is_drum(d.kind) ? MAX_DEVICE_TRACKS : KINDS[k].tracks;
        for (const int track : t.tracks)
            if (track >= 0 && track < tracks && track < INPUTS && !((owned | mine) >> track & 1) &&
                d.trackCount < most) {
                take_track(d, track);
                mine |= 1u << track;
            }
        if (d.kind == DeviceKind::CRATE) {
            for (size_t pad = 0; pad < t.pads.size() && pad < CRATE_PADS; ++pad) {
                const int i = t.pads[pad];
                if (i >= 0 && i < static_cast<int>(p.instruments.size()) && !device_has_instrument(rig, i) &&
                    !device_plays(d, i) &&
                    p.instruments[static_cast<size_t>(i)].instrumentType == songcore::InstrumentType::SAMPLER)
                    d.pads[pad] = i;
            }
            rig.device[rig.count++] = d;
            continue;
        }
        const bool kept = t.instrument >= 0 && t.instrument < static_cast<int>(p.instruments.size()) &&
                          p.instruments[static_cast<size_t>(t.instrument)].instrumentType == KINDS[k].type &&
                          !device_has_instrument(rig, t.instrument);
        if (kept) {
            d.instrument = t.instrument;
        } else {
            // Gone or changed, or none yet: one of its type that plays on its tracks.
            for (int i = 0; d.instrument < 0 && i < static_cast<int>(p.instruments.size()); ++i)
                if (p.instruments[static_cast<size_t>(i)].instrumentType == KINDS[k].type &&
                    !device_has_instrument(rig, i) && (tracks_playing(p, i) & mine))
                    d.instrument = i;
        }
        rig.device[rig.count++] = d;
    }
    // The cables, when each track is on one input.
    if (static_cast<int>(p.tabletop.inputs.size()) == INPUTS) {
        unsigned seen = 0;
        for (const int track : p.tabletop.inputs)
            if (track >= 0 && track < INPUTS) seen |= 1u << track;
        if (seen == (1u << INPUTS) - 1)
            for (int i = 0; i < INPUTS; ++i) rig.input[i] = p.tabletop.inputs[static_cast<size_t>(i)];
    }
    if (p.tabletop.mixer == MIXER_NAMES[static_cast<int>(MixerKind::LIVE)]) rig.mixer = MixerKind::LIVE;
    for (size_t i = 0; i < p.tabletop.channels.size() && i < INPUTS; ++i)
        if (p.tabletop.channels[i] >= 0 && p.tabletop.channels[i] < CHANNELS) rig.channel[i] = p.tabletop.channels[i];
    for (size_t i = 0; i < p.tabletop.filters.size() && i < CHANNELS; ++i)
        rig.filter[i] = std::clamp(p.tabletop.filters[i], 0, 0xFF);
    for (const songcore::TableFilter& f : p.tabletop.kept)
        if (f.instrument >= 0 && f.instrument < static_cast<int>(p.instruments.size())) rig.kept.push_back(f);
    for (size_t i = 0; i < FRONT_KNOBS && 2 * i + 1 < p.tabletop.front.size(); ++i) {
        const int saved = p.tabletop.front[2 * i];
        if (saved >= 0 && saved < static_cast<int>(builtAs.size()) && builtAs[static_cast<size_t>(saved)] >= 0)
            rig.front[i] = {builtAs[static_cast<size_t>(saved)], p.tabletop.front[2 * i + 1]};
    }
    for (const songcore::TableSeq& t : p.tabletop.seqs) {
        int k = 0;
        while (k < SEQ_KINDS && t.type != SEQS[k].name) ++k;
        if (k == SEQ_KINDS || rig.seq[k].placed || table_full(rig)) continue;
        rig.seq[k].placed = true;
        for (size_t lane = 0; lane < t.voices.size() && lane < ORBIT_LANES; ++lane)
            if (t.voices[lane] >= 0 && t.voices[lane] < synth::drums::VOICES) rig.seq[k].voice[lane] = t.voices[lane];
        for (size_t part = 0; part < t.parts.size(); ++part) {
            const int saved = t.parts[part];
            if (saved >= 0 && saved < static_cast<int>(builtAs.size()))
                cable_part(rig, static_cast<SeqKind>(k), static_cast<int>(part), builtAs[static_cast<size_t>(saved)]);
        }
    }
    return rig;
}

// The table of the song: as saved, else read from its patterns.
inline Rig song_rig(const songcore::Project& p) { return p.tabletop.present ? layout_rig(p) : read_rig(p); }

}  // namespace pt::tabletop
