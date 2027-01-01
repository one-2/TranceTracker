#pragma once

// The knobs of a mixer channel, for both mixers. Each is a value of the channel's instruments, saved
// in the song: TRIM its volume, HI, MID and LOW an EQ preset, REV and DEL its sends, PAN, and FILTER
// its filter. A knob the instrument cannot do is not there. No drawing.

#include <algorithm>
#include <bitset>
#include <string>
#include <vector>

#include "effects/modules/eq-band-math.h"
#include "tabletop/live.h"

namespace pt::tabletop {

// Top to bottom, as they stand on DESK 8. LIVE 4 has no PAN.
enum class StripKnob { TRIM, HI, MID, LOW, REV, DEL, PAN, FILTER };
inline constexpr int KNOB_COUNT = 8;
inline constexpr const char* KNOB_NAMES[KNOB_COUNT] = {"TRIM", "HI", "MID", "LOW", "REV", "DEL", "PAN", "FILT"};

inline bool is_eq_knob(StripKnob k) { return k == StripKnob::HI || k == StripKnob::MID || k == StripKnob::LOW; }

// MIDI OUT makes no sound here: only its note volume and its pan leave the tracker.
inline bool knob_works(songcore::InstrumentType type, StripKnob k) {
    return type != songcore::InstrumentType::EXTERNAL || k == StripKnob::TRIM || k == StripKnob::PAN;
}

// The instruments of `ids` the knob works on.
inline std::vector<int> knob_sounds(const songcore::Project& p, const std::vector<int>& ids, StripKnob k) {
    std::vector<int> out;
    for (const int id : ids)
        if (knob_works(p.instruments[static_cast<size_t>(id)].instrumentType, k)) out.push_back(id);
    return out;
}

// What DESK 8's strip of `track` turns: its device's sounds there, else the track's first one.
inline std::vector<int> strip_sounds(const songcore::Project& p, const Rig& rig, int track) {
    const int k = track_device(rig, track);
    if (k >= 0) return track_sounds(p, rig.device[k], track);
    const int id = strip_instrument(p, rig, track);
    return id < 0 ? std::vector<int>() : std::vector<int>{id};
}

// ─── HI, MID, LOW ────────────────────────────────────────────────────────────────────────────────
// The mixer's EQ preset: a low shelf, a bell and a high shelf, a band at 0 dB off. A on a knob steps
// its band through three points. The knobs write no preset of any other shape, and none that something
// else uses too.

inline constexpr int EQ_FLAT = 120, EQ_TOP = 240, EQ_PER_DB = 10, EQ_Q = 0x80, EQ_BANDS = 3, EQ_POINTS = 3;
// By band of the preset, low to high. The first point is the one a band starts at; the last two are the
// next above and below. 80 Hz, 2.5 kHz and 12 kHz are the Mackie 1402VLZ4's (manual, PDF page 14).
inline constexpr int EQ_SHAPE[EQ_BANDS] = {EQ_LOW_SHELF, EQ_BELL, EQ_HIGH_SHELF};
inline constexpr int EQ_FREQS[EQ_BANDS][EQ_POINTS] = {{0x4A, 0x64, 0x33}, {0x90, 0xB2, 0x77}, {0xD3, 0xEC, 0xC4}};
inline constexpr const char* EQ_FREQ_NAMES[EQ_BANDS][EQ_POINTS] = {
    {"150 HZ", "300 HZ", "80 HZ"}, {"1 KHZ", "2.5 KHZ", "500 HZ"}, {"6 KHZ", "12 KHZ", "4 KHZ"}};
inline int eq_band_of(StripKnob k) { return k == StripKnob::LOW ? 0 : k == StripKnob::MID ? 1 : 2; }

// Which of its band's points `freq` is, or -1.
inline int eq_point(int band, int freq) {
    for (int i = 0; i < EQ_POINTS; ++i)
        if (EQ_FREQS[band][i] == freq) return i;
    return -1;
}

// Nothing made on it: every band as a new song has it.
inline bool eq_is_empty(const songcore::EqPreset& e) {
    const songcore::EqBand fresh;
    return std::all_of(e.bands.begin(), e.bands.end(), [&](const songcore::EqBand& b) {
        return b.type == fresh.type && b.freq == fresh.freq && b.gain == fresh.gain && b.q == fresh.q;
    });
}

inline bool eq_is_mixers(const songcore::EqPreset& e) {
    if (e.bands.size() != EQ_BANDS) return false;
    for (int i = 0; i < EQ_BANDS; ++i) {
        const songcore::EqBand& b = e.bands[static_cast<size_t>(i)];
        const bool on  = b.type == EQ_SHAPE[i] && b.gain >= 0 && b.gain <= EQ_TOP;
        const bool off = b.type == EQ_OFF && b.gain == EQ_FLAT;
        if (eq_point(i, b.freq) < 0 || b.q != EQ_Q || !(on || off)) return false;
    }
    return true;
}

// Who a mixer EQ knob belongs to: the fields that name its preset. Instruments, a return strip, or MIX.
using EqRefs = std::vector<const int*>;

inline EqRefs eq_refs(const songcore::Project& p, const std::vector<int>& ids) {
    EqRefs out;
    for (const int id : ids) out.push_back(&p.instruments[static_cast<size_t>(id)].eqSlot);
    return out;
}

// The presets an EQN or EQM of the song names. The song is walked at the first question and the answer
// kept, so keep one of these no longer than the song stands still: a frame that asks for several EQ
// knobs walks once (the box screen asked ten times, 2.3x the time of a device panel).
class EqCommands {
public:
    bool name(const songcore::Project& p, int slot) {
        if (!walked_) walk(p);
        return slot >= 0 && slot < static_cast<int>(named_.size()) && named_[static_cast<size_t>(slot)];
    }

private:
    void walk(const songcore::Project& p) {
        walked_ = true;
        const auto mark = [this](const songcore::FxSlots& fx) {
            for (const songcore::FxSlot& f : fx)
                if ((f.type == songcore::FX_EQN || f.type == songcore::FX_EQM) && f.value >= 0 &&
                    f.value < static_cast<int>(named_.size()))
                    named_[static_cast<size_t>(f.value)] = true;
        };
        for (const songcore::Phrase& phrase : p.phrases)
            for (const songcore::PhraseStep& s : phrase.steps) mark(s.fx);
        for (const songcore::Table& table : p.tables)
            for (const songcore::TableRow& r : table.rows) mark(r.fx);
    }

    std::bitset<256> named_;
    bool             walked_ = false;
};

// Does anything but the holders of `mine` play through preset `slot`?
inline bool eq_used_elsewhere(const songcore::Project& p, int slot, const EqRefs& mine, EqCommands& commands) {
    const auto other = [&](const int& ref) {
        return ref == slot && std::find(mine.begin(), mine.end(), &ref) == mine.end();
    };
    for (const songcore::Instrument& ins : p.instruments)
        if (other(ins.eqSlot)) return true;
    if (other(p.reverbInputEq) || other(p.delayInputEq) || other(p.masterEqSlot)) return true;
    for (const songcore::BusSlot& bus : p.fxSlots)
        if (bus.inputEq == slot || other(bus.eqSlot)) return true;
    return commands.name(p, slot);
}

// The preset that keeps the knobs off these holders: one the user made, or one something else uses
// too. -1: none.
inline int eq_locked(const songcore::Project& p, const EqRefs& refs, EqCommands& commands) {
    for (const int* ref : refs) {
        const int slot = *ref;
        if (slot < 0) continue;
        if (slot >= static_cast<int>(p.eqPresets.size())) return slot;
        const songcore::EqPreset& e = p.eqPresets[static_cast<size_t>(slot)];
        if (!(eq_is_empty(e) || eq_is_mixers(e)) || eq_used_elsewhere(p, slot, refs, commands)) return slot;
    }
    return -1;
}
inline int eq_locked(const songcore::Project& p, const EqRefs& refs) {
    EqCommands commands;
    return eq_locked(p, refs, commands);
}
inline int eq_locked(const songcore::Project& p, const std::vector<int>& ids) { return eq_locked(p, eq_refs(p, ids)); }

// The band of preset `slot`: its gain 0..240 and its point's code. Read them only where eq_locked says no.
inline int eq_slot_gain(const songcore::Project& p, int slot, int band) {
    if (slot < 0 || slot >= static_cast<int>(p.eqPresets.size())) return EQ_FLAT;
    const songcore::EqBand& b = p.eqPresets[static_cast<size_t>(slot)].bands[static_cast<size_t>(band)];
    return b.type == EQ_OFF ? EQ_FLAT : b.gain;
}
inline int eq_slot_freq(const songcore::Project& p, int slot, int band) {
    if (slot >= 0 && slot < static_cast<int>(p.eqPresets.size())) {
        const songcore::EqPreset& e = p.eqPresets[static_cast<size_t>(slot)];
        if (eq_is_mixers(e)) return e.bands[static_cast<size_t>(band)].freq;
    }
    return EQ_FREQS[band][0];
}

// The band's gain on the instrument.
inline int eq_gain(const songcore::Project& p, int instrument, int band) {
    return eq_slot_gain(p, p.instruments[static_cast<size_t>(instrument)].eqSlot, band);
}

// A preset nothing was made on and nothing uses, the last one first; -1: none.
inline int eq_free_slot(const songcore::Project& p) {
    EqCommands commands;
    for (int slot = static_cast<int>(p.eqPresets.size()) - 1; slot >= 0; --slot)
        if (eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) && !eq_used_elsewhere(p, slot, {}, commands)) return slot;
    return -1;
}

// Is there a knob to turn on these sounds? Else the strip shows --- or the number of their EQ.
inline bool has_knob(const songcore::Project& p, const std::vector<int>& sounds, StripKnob k) {
    const std::vector<int> ids = knob_sounds(p, sounds, k);
    return !ids.empty() && !(is_eq_knob(k) && eq_locked(p, ids) >= 0);
}

// ─── A turn ──────────────────────────────────────────────────────────────────────────────────────

struct Turned {
    std::vector<int> instruments;   // changed: the engine needs them again
    std::vector<int> presets;       // and these EQ presets
    std::string      refused;       // why nothing was written, or empty
    bool             any() const { return !instruments.empty(); }
};

// `by` is the knob's 1 or 16: 1 dB or 4 dB here. A turn across 0 dB stops there.
inline int eq_turn(int gain, int by) {
    const int db  = by >= 16 ? 4 : by <= -16 ? -4 : by;
    const int now = std::clamp(gain + db * EQ_PER_DB, 0, EQ_TOP);
    return (gain > EQ_FLAT && now < EQ_FLAT) || (gain < EQ_FLAT && now > EQ_FLAT) ? EQ_FLAT : now;
}

// HI, MID or LOW of the holders, each preset moved by the same amount; `step`: the band goes to its next
// point, the first holder's, and keeps its gain. `instruments` of the result counts into `refs`.
inline Turned turn_eq_refs(songcore::Project& p, const std::vector<int*>& refs, int band, int by, bool reset,
                           bool step) {
    Turned       out;
    const EqRefs mine(refs.begin(), refs.end());
    if (const int slot = eq_locked(p, mine); slot >= 0) {
        const bool own = slot >= static_cast<int>(p.eqPresets.size()) ||
                         !(eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) ||
                           eq_is_mixers(p.eqPresets[static_cast<size_t>(slot)]));
        out.refused = "EQ " + songcore::hex2(slot) + (own ? " IS YOUR OWN" : " IS SHARED");
        return out;
    }
    // One write for each preset, and one for each holder that has none yet; planned before any is made,
    // so nothing is half done when the presets run out.
    struct Write {
        int              slot, gain, freq;
        std::vector<int> ids;
    };
    std::vector<Write> writes;
    int                wanted = 0;
    const int          stepped =
        !step || refs.empty() ? 0
                              : EQ_FREQS[band][(eq_point(band, eq_slot_freq(p, *refs.front(), band)) + 1) % EQ_POINTS];
    for (int id = 0; id < static_cast<int>(refs.size()); ++id) {
        const int slot = *refs[static_cast<size_t>(id)];
        const int was  = eq_slot_gain(p, slot, band);
        const int now  = step ? was : reset ? EQ_FLAT : eq_turn(was, by);
        const int freq = step ? stepped : eq_slot_freq(p, slot, band);
        if (now == was && freq == eq_slot_freq(p, slot, band)) continue;
        const auto same = std::find_if(writes.begin(), writes.end(), [slot](const Write& w) { return w.slot == slot; });
        if (slot >= 0 && same != writes.end()) {
            same->ids.push_back(id);
            continue;
        }
        wanted += slot < 0;
        writes.push_back({slot, now, freq, {id}});
    }
    int        free = 0;
    EqCommands commands;
    for (int slot = 0; wanted > 0 && free < wanted && slot < static_cast<int>(p.eqPresets.size()); ++slot)
        free += eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) && !eq_used_elsewhere(p, slot, {}, commands);
    if (free < wanted) {
        out.refused = "NO FREE EQ";
        return out;
    }
    for (Write& w : writes) {
        const int             slot = w.slot >= 0 ? w.slot : eq_free_slot(p);
        songcore::EqPreset&   e    = p.eqPresets[static_cast<size_t>(slot)];
        if (!eq_is_mixers(e))
            for (int i = 0; i < EQ_BANDS; ++i)
                e.bands[static_cast<size_t>(i)] = songcore::EqBand{EQ_OFF, EQ_FREQS[i][0], EQ_FLAT, EQ_Q};
        songcore::EqBand& b = e.bands[static_cast<size_t>(band)];
        b.type              = w.gain == EQ_FLAT ? static_cast<int>(EQ_OFF) : EQ_SHAPE[band];
        b.gain              = w.gain;
        b.freq              = w.freq;
        // All three flat and at their first points: no EQ again, and the preset is free.
        bool flat = true;
        for (int i = 0; i < EQ_BANDS; ++i)
            flat = flat && e.bands[static_cast<size_t>(i)].type == EQ_OFF &&
                   e.bands[static_cast<size_t>(i)].freq == EQ_FREQS[i][0];
        if (flat) e.bands.assign(EQ_BANDS, songcore::EqBand{});
        for (const int id : w.ids) *refs[static_cast<size_t>(id)] = flat ? -1 : slot;
        out.presets.push_back(slot);
        out.instruments.insert(out.instruments.end(), w.ids.begin(), w.ids.end());
    }
    return out;
}

// HI, MID or LOW of the instruments `ids`.
inline Turned turn_eq(songcore::Project& p, const std::vector<int>& ids, int band, int by, bool reset,
                      bool step = false) {
    std::vector<int*> refs;
    for (const int id : ids) refs.push_back(&p.instruments[static_cast<size_t>(id)].eqSlot);
    Turned out = turn_eq_refs(p, refs, band, by, reset, step);
    for (int& id : out.instruments) id = ids[static_cast<size_t>(id)];
    return out;
}

// ─── FILTER on DESK 8 ────────────────────────────────────────────────────────────────────────────
// The knob is the instrument's filter itself. The table keeps the old one, as for LIVE 4, so the
// knob's middle brings it back.

inline bool filter_held(const songcore::Project& p, const Rig& rig, int instrument) {
    const std::string& type = p.instruments[static_cast<size_t>(instrument)].filterType;
    return (type == "lp" || type == "hp") &&
           std::any_of(rig.kept.begin(), rig.kept.end(),
                       [&](const songcore::TableFilter& f) { return f.instrument == instrument; });
}

// Where the knob stands: the middle while no mixer knob holds the instrument's filter.
inline int filter_knob(const songcore::Project& p, const Rig& rig, int instrument) {
    if (!filter_held(p, rig, instrument)) return FILTER_MID;
    const songcore::Instrument& ins = p.instruments[static_cast<size_t>(instrument)];
    return ins.filterType == "lp" ? std::min(ins.filterCut / 2, FILTER_MID - 1)
                                  : std::min(FILTER_MID + ins.filterCut / 2, 0xFF);
}

inline Turned turn_filter(songcore::Project& p, Rig& rig, const std::vector<int>& ids, int by, bool reset) {
    Turned    out;
    const int was  = filter_knob(p, rig, ids.front());
    const int knob = reset ? FILTER_MID : filter_turn(was, by);
    for (const int id : ids) {
        songcore::Instrument& ins  = p.instruments[static_cast<size_t>(id)];
        const bool            held = filter_held(p, rig, id);
        const auto kept = std::find_if(rig.kept.begin(), rig.kept.end(),
                                       [id](const songcore::TableFilter& f) { return f.instrument == id; });
        std::string type = ins.filterType;
        int         cut  = ins.filterCut;
        if (knob == FILTER_MID) {
            if (kept == rig.kept.end()) continue;
            // A filter changed on INSTRUMENT since is the user's: it stays.
            if (held) type = kept->type, cut = kept->cut;
            rig.kept.erase(kept);
        } else {
            if (!held) {
                if (kept != rig.kept.end()) *kept = {id, ins.filterType, ins.filterCut};
                else rig.kept.push_back({id, ins.filterType, ins.filterCut});
            }
            type = filter_type_of(knob);
            cut  = filter_cut_of(knob);
        }
        if (ins.filterType == type && ins.filterCut == cut) continue;
        ins.filterType = type;
        ins.filterCut  = cut;
        out.instruments.push_back(id);
    }
    return out;
}

// ─── The other knobs ─────────────────────────────────────────────────────────────────────────────

// TRIM, REV, DEL or PAN of one instrument.
template <typename Instrument>
auto knob_cell(Instrument& ins, StripKnob k) -> decltype(&ins.volume) {
    return k == StripKnob::TRIM ? &ins.volume
           : k == StripKnob::REV ? &ins.reverbSend
           : k == StripKnob::DEL ? &ins.delaySend
                            : &ins.pan;
}

inline int knob_default(StripKnob k) {
    const songcore::Instrument fresh;
    return *knob_cell(fresh, k);
}

// A turn of knob `k` on the channel's instruments. `together`: all take the first one's new value;
// else each moves by `by` from its own. `step`: A on an EQ knob, its band's next point.
inline Turned turn_knob(songcore::Project& p, Rig& rig, const std::vector<int>& sounds, StripKnob k, int by,
                        bool reset, bool together, bool step = false) {
    Turned                 out;
    const std::vector<int> ids = knob_sounds(p, sounds, k);
    if (ids.empty()) {
        out.refused = sounds.empty() ? "NO SOUND HERE" : "NOT ON MIDI OUT";
        return out;
    }
    if (is_eq_knob(k)) return turn_eq(p, ids, eq_band_of(k), by, reset, step);
    if (k == StripKnob::FILTER) return turn_filter(p, rig, ids, by, reset);
    const auto next  = [&](int value) { return reset ? knob_default(k) : std::clamp(value + by, 0, 0xFF); };
    const int  first = *knob_cell(p.instruments[static_cast<size_t>(ids.front())], k);
    if (together && next(first) == first) return out;
    for (const int id : ids) {
        int&      value = *knob_cell(p.instruments[static_cast<size_t>(id)], k);
        const int now   = together ? next(first) : next(value);
        if (now == value) continue;
        value = now;
        out.instruments.push_back(id);
    }
    return out;
}

}  // namespace pt::tabletop
