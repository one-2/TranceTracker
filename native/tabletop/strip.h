#pragma once

// The knobs of a mixer channel, for both mixers. Each is a value of the channel's instruments, saved
// in the song: TRIM its volume, HI, MID and LOW an EQ preset, REV and DEL its sends, PAN, and FILTER
// its filter. A knob the instrument cannot do is not there. No drawing.

#include <algorithm>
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
// The mixer's EQ preset: a low shelf, a bell and a high shelf at fixed points, a band at 0 dB off.
// The knobs write no preset of any other shape, and none that something else uses too.

inline constexpr int EQ_FLAT = 120, EQ_TOP = 240, EQ_PER_DB = 10, EQ_Q = 0x80, EQ_BANDS = 3;
// By band of the preset, low to high: about 150 Hz, 1 kHz and 6 kHz.
inline constexpr int EQ_SHAPE[EQ_BANDS] = {EQ_LOW_SHELF, EQ_BELL, EQ_HIGH_SHELF};
inline constexpr int EQ_FREQ[EQ_BANDS]  = {0x4A, 0x90, 0xD3};
inline int eq_band_of(StripKnob k) { return k == StripKnob::LOW ? 0 : k == StripKnob::MID ? 1 : 2; }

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
        if (b.freq != EQ_FREQ[i] || b.q != EQ_Q || !(on || off)) return false;
    }
    return true;
}

// Does anything but the instruments of `ids` play through preset `slot`?
inline bool eq_used_elsewhere(const songcore::Project& p, int slot, const std::vector<int>& ids) {
    for (int i = 0; i < static_cast<int>(p.instruments.size()); ++i)
        if (p.instruments[static_cast<size_t>(i)].eqSlot == slot && std::find(ids.begin(), ids.end(), i) == ids.end())
            return true;
    if (p.reverbInputEq == slot || p.delayInputEq == slot || p.masterEqSlot == slot) return true;
    for (const songcore::BusSlot& bus : p.fxSlots)
        if (bus.inputEq == slot) return true;
    const auto names = [slot](const songcore::FxSlots& fx) {
        return std::any_of(fx.begin(), fx.end(), [slot](const songcore::FxSlot& f) {
            return (f.type == songcore::FX_EQN || f.type == songcore::FX_EQM) && f.value == slot;
        });
    };
    for (const songcore::Phrase& phrase : p.phrases)
        for (const songcore::PhraseStep& s : phrase.steps)
            if (names(s.fx)) return true;
    for (const songcore::Table& table : p.tables)
        for (const songcore::TableRow& r : table.rows)
            if (names(r.fx)) return true;
    return false;
}

// The preset that keeps the knobs off these instruments: one the user made, or one something else
// uses too. -1: none.
inline int eq_locked(const songcore::Project& p, const std::vector<int>& ids) {
    for (const int id : ids) {
        const int slot = p.instruments[static_cast<size_t>(id)].eqSlot;
        if (slot < 0) continue;
        if (slot >= static_cast<int>(p.eqPresets.size())) return slot;
        const songcore::EqPreset& e = p.eqPresets[static_cast<size_t>(slot)];
        if (!(eq_is_empty(e) || eq_is_mixers(e)) || eq_used_elsewhere(p, slot, ids)) return slot;
    }
    return -1;
}

// The band's gain on the instrument, 0..240. Read it only where eq_locked says no.
inline int eq_gain(const songcore::Project& p, int instrument, int band) {
    const int slot = p.instruments[static_cast<size_t>(instrument)].eqSlot;
    if (slot < 0 || slot >= static_cast<int>(p.eqPresets.size())) return EQ_FLAT;
    const songcore::EqBand& b = p.eqPresets[static_cast<size_t>(slot)].bands[static_cast<size_t>(band)];
    return b.type == EQ_OFF ? EQ_FLAT : b.gain;
}

// A preset nothing was made on and nothing uses, the last one first; -1: none.
inline int eq_free_slot(const songcore::Project& p) {
    for (int slot = static_cast<int>(p.eqPresets.size()) - 1; slot >= 0; --slot)
        if (eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) && !eq_used_elsewhere(p, slot, {})) return slot;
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

// HI, MID or LOW of `ids`, each preset moved by the same amount.
inline Turned turn_eq(songcore::Project& p, const std::vector<int>& ids, int band, int by, bool reset) {
    Turned out;
    if (const int slot = eq_locked(p, ids); slot >= 0) {
        const bool own = slot >= static_cast<int>(p.eqPresets.size()) ||
                         !(eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) ||
                           eq_is_mixers(p.eqPresets[static_cast<size_t>(slot)]));
        out.refused = "EQ " + songcore::hex2(slot) + (own ? " IS YOUR OWN" : " IS SHARED");
        return out;
    }
    // One write for each preset, and one for each instrument that has none yet; planned before any
    // is made, so nothing is half done when the presets run out.
    struct Write {
        int              slot, gain;
        std::vector<int> ids;
    };
    std::vector<Write> writes;
    int                wanted = 0;
    for (const int id : ids) {
        const int slot = p.instruments[static_cast<size_t>(id)].eqSlot;
        const int was  = eq_gain(p, id, band);
        const int now  = reset ? EQ_FLAT : eq_turn(was, by);
        if (now == was) continue;
        const auto same = std::find_if(writes.begin(), writes.end(), [slot](const Write& w) { return w.slot == slot; });
        if (slot >= 0 && same != writes.end()) {
            same->ids.push_back(id);
            continue;
        }
        wanted += slot < 0;
        writes.push_back({slot, now, {id}});
    }
    int free = 0;
    for (int slot = 0; wanted > 0 && free < wanted && slot < static_cast<int>(p.eqPresets.size()); ++slot)
        free += eq_is_empty(p.eqPresets[static_cast<size_t>(slot)]) && !eq_used_elsewhere(p, slot, {});
    if (free < wanted) {
        out.refused = "NO FREE EQ";
        return out;
    }
    for (Write& w : writes) {
        const int             slot = w.slot >= 0 ? w.slot : eq_free_slot(p);
        songcore::EqPreset&   e    = p.eqPresets[static_cast<size_t>(slot)];
        if (!eq_is_mixers(e))
            for (int i = 0; i < EQ_BANDS; ++i)
                e.bands[static_cast<size_t>(i)] = songcore::EqBand{EQ_OFF, EQ_FREQ[i], EQ_FLAT, EQ_Q};
        songcore::EqBand& b = e.bands[static_cast<size_t>(band)];
        b.type              = w.gain == EQ_FLAT ? static_cast<int>(EQ_OFF) : EQ_SHAPE[band];
        b.gain              = w.gain;
        // All three flat: the instrument has no EQ again, and the preset is free.
        const bool flat = std::all_of(e.bands.begin(), e.bands.end(),
                                      [](const songcore::EqBand& x) { return x.type == EQ_OFF; });
        if (flat) e.bands.assign(EQ_BANDS, songcore::EqBand{});
        for (const int id : w.ids) p.instruments[static_cast<size_t>(id)].eqSlot = flat ? -1 : slot;
        out.presets.push_back(slot);
        out.instruments.insert(out.instruments.end(), w.ids.begin(), w.ids.end());
    }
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
// else each moves by `by` from its own.
inline Turned turn_knob(songcore::Project& p, Rig& rig, const std::vector<int>& sounds, StripKnob k, int by,
                        bool reset, bool together) {
    Turned                 out;
    const std::vector<int> ids = knob_sounds(p, sounds, k);
    if (ids.empty()) {
        out.refused = sounds.empty() ? "NO SOUND HERE" : "NOT ON MIDI OUT";
        return out;
    }
    if (is_eq_knob(k)) return turn_eq(p, ids, eq_band_of(k), by, reset);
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
