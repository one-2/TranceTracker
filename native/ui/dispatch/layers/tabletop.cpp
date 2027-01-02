// TABLETOP (native/tabletop/, docs/TABLETOP.md): a popup over PROJECT with its own buttons. It writes
// only the steps and commands it shows, and the chains, phrases and instrument a new step needs.

#include "ui/dispatch/tabletop_controller.h"

#include "tabletop/knob_lanes.h"

#include "songcore/drum_steps.h"
#include "songcore/project_ops.h"   // the echo of a new song
#include "tabletop/crate.h"
#include "tabletop/front.h"
#include "tabletop/manual.h"
#include "tabletop/memory.h"
#include "tabletop/pattern_view.h"
#include "tabletop/rig.h"
#include "tabletop/step_edit.h"
#include "tabletop/swing.h"
#include "tabletop/synth.h"

namespace pt::ui {

namespace tt = pt::tabletop;

void TabletopController::open_tabletop() {
    tt::State& t = s_.tabletop;
    t.open       = true;
    t.away       = false;
    t.used       = -1;
    t.screen     = tt::Screen::TABLE;
    t.manual     = -1;
    tabletop_first_steps();
    t.rig        = tt::song_rig(host_.project());
    tt::check_macros(t.rig);
    t.held       = -1;
    t.laneEdit   = -1;
    t.midiHeld   = -1;
    t.cablePage  = 0;
    t.liveBefore = host_.live_mode();
    t.stash      = tt::Stash{};
    t.groupFader = tt::GroupFader{};
    t.jack       = 0;
    t.boxFor     = -1;
    t.insertFor  = -1;
    t.rec.end();
    t.rec.armed  = false;
    t.rec.device = -1;
    tabletopKeys_.owner = this;
    host_.set_midi_in_recorder(&tabletopKeys_);
    // A view stays where it was while the same kind of device stands there.
    for (int i = 0; i < t.rig.count; ++i)
        if (t.view[i].kind != static_cast<int>(t.rig.device[i].kind))
            t.view[i] = tt::fresh_view(t.rig.device[i].kind, t.view[0].pattern);
    t.cell   = std::clamp(t.cell, 0, tt::table_count(t.rig) - 1);
    t.device = std::clamp(t.cell, 0, std::max(t.rig.count - 1, 0));
    // While the song plays, each panel shows the pattern its tracks are on.
    for (int i = 0; host_.playing_song() && i < t.rig.count; ++i) {
        if (t.rig.device[i].trackCount == 0) continue;
        const int row = host_.playheads(t.rig.device[i].tracks[0]).songRow;
        if (row >= 0 && row < tt::PATTERNS) t.view[i].pattern = row;
    }
    for (int i = 0; i < t.rig.count; ++i) tabletop_clamp_page(i);
}

// A page the pattern still has.
void TabletopController::tabletop_clamp_page(int device) {
    if (device >= s_.tabletop.rig.count) return;
    tt::DeviceView& v      = s_.tabletop.view[device];
    const int       length = tt::pattern_length(host_.project(), s_.tabletop.rig.device[device], v.pattern);
    v.page = std::clamp(v.page, 0, std::max(0, (length - 1) / tt::BLOCK));
}

// Stopped, SONG's LIVE mode goes back to what it was. Playing, it stays: the song must not move on.
void TabletopController::close_tabletop() {
    tabletop_record_end();
    tabletop_remember();
    s_.tabletop.used      = -1;
    s_.tabletop.rec.armed = false;
    host_.set_midi_in_recorder(nullptr);
    s_.tabletop.open = false;
    if (!host_.is_playing()) host_.set_live_mode(s_.tabletop.liveBefore);
}

void TabletopController::tabletop_to_project() {
    s_.tabletop.held     = -1;
    s_.tabletop.midiHeld = -1;
    close_tabletop();
    s_.tabletop.away = true;
    s_.currentScreen = ScreenType::PROJECT;
}

void TabletopController::tabletop_return() {
    tt::State&       t      = s_.tabletop;
    const tt::Screen screen = t.screen;
    const int        page   = t.cablePage, jack = t.jack;
    const bool       live   = t.liveBefore;   // from before the first opening
    open_tabletop();
    t.screen     = screen;
    t.cablePage  = page;
    t.jack       = jack;
    t.liveBefore = live;
}

bool TabletopController::tabletop_away() const {
    // In the TABLETOP app PROJECT and SETTINGS are always above it.
    return (s_.tabletop.away || s_.caps.tabletopOnly) && !s_.tabletop.open &&
           (s_.currentScreen == ScreenType::PROJECT || s_.currentScreen == ScreenType::SETTINGS);
}

// The track that R+B and R+A act on: the desk's strip, or the device's. On BOOM's panel it is the one
// the drum under the cursor plays on. -1: none.
int TabletopController::tabletop_focus() const {
    const tt::State& t = s_.tabletop;
    if (t.screen == tt::Screen::SEQ) return t.rig.seq[t.seq].part[t.seqView[t.seq].part];
    return t.panel() || t.screen == tt::Screen::MACRO ? t.device : -1;
}

int TabletopController::tabletop_track() const {
    const tt::State& t = s_.tabletop;
    if (t.desk()) return t.live() ? -1 : t.strip_track();   // LIVE 4 mutes whole groups; a return: -1
    if (t.screen == tt::Screen::INSERT)
        return t.insertAt >= 0 && t.insertAt < tt::STRIPS ? t.rig.input[t.insertAt] : -1;
    if (t.screen == tt::Screen::TABLE) {
        if (tt::table_item(t.rig, t.cell) != tt::Item::DEVICE) return -1;
        return t.rig.device[t.cell].trackCount > 0 ? t.rig.device[t.cell].tracks[0] : -1;
    }
    // The device on screen: a panel's, or the one the sequencer's part is cabled to.
    const int device = tabletop_focus();
    if (device < 0) return -1;
    const tt::Device& d = t.rig.device[device];
    if (d.kind == tt::DeviceKind::DRUM) return tt::drum_track(d, tt::PAD_VOICE[t.view[device].pad]);
    if (d.kind == tt::DeviceKind::CRATE) return tt::crate_track(d, t.view[device].pad);
    return d.trackCount > 0 ? d.tracks[0] : -1;
}

// The table, with its cursor on the device or sequencer that was open.
void TabletopController::tabletop_to_table() {
    tt::State& t = s_.tabletop;
    if (t.screen == tt::Screen::SEQ) t.cell = tt::seq_cell(t.rig, static_cast<tt::SeqKind>(t.seq));
    else if (t.screen == tt::Screen::DEVICE && t.device < t.rig.count) t.cell = t.device;
    t.screen = tt::Screen::TABLE;
}

// Every button of the device's panel works on a sequencer's part too, on the device it is cabled to.
void TabletopController::tabletop_seq_sync() {
    tt::State& t      = s_.tabletop;
    tt::SeqRow& row   = t.seqView[t.seq].row;
    // ORBIT has no steps to stand on: its cursor starts on a ring.
    if (!tt::seq_has_row(static_cast<tt::SeqKind>(t.seq), row))
        row = t.seq == static_cast<int>(tt::SeqKind::ORBIT) ? tt::SeqRow::KNOBS : tt::SeqRow::STEPS;
    const int  device = t.rig.seq[t.seq].part[t.seqView[t.seq].part];
    if (device < 0) {
        // Nothing under the parts to stand on: QUADKEY's cursor goes to them.
        if (t.seq == static_cast<int>(tt::SeqKind::QUADKEY)) t.seqView[t.seq].row = tt::SeqRow::PARTS;
        return;
    }
    t.device = device;
    tabletop_clamp_page(device);
}

void TabletopController::tabletop_open_desk() {
    // A box taken off takes its strip with it.
    const int bus = tt::strip_bus(s_.tabletop.strip);
    if (bus >= 0 && !songcore::bus_exists(host_.project(), bus)) s_.tabletop.strip = tt::STRIP_RETURN;
    s_.tabletop.deskFrom = s_.tabletop.screen;
    s_.tabletop.screen   = tt::Screen::DESK;
}

void TabletopController::tabletop_device(int by) {
    s_.tabletop.device = step_wrapping(s_.tabletop.device, by, s_.tabletop.rig.count);
    s_.tabletop.cell   = s_.tabletop.device;
    tabletop_clamp_page(s_.tabletop.device);
}

// The table into the song.
void TabletopController::tabletop_save_layout() {
    // LIVE 4's DRIVE follows the tracks of each channel.
    if (s_.tabletop.rig.mixer == tt::MixerKind::LIVE && tt::apply_drives(host_.edit_project(), s_.tabletop.rig)) {
        host_.push_globals();
        mark_modified();
    }
    const songcore::TableLayout layout = tt::to_layout(s_.tabletop.rig);
    if (host_.project().tabletop == layout) return;
    host_.edit_project().tabletop = layout;
    host_.push_globals();   // a song with a table has more voice slots
    mark_modified();
}

// Puts the shelf's device on the table.
void TabletopController::tabletop_place(tt::DeviceKind kind) {
    tt::State& t = s_.tabletop;
    tabletop_remember();   // a second device of a kind gets the knobs of the first
    switch (tt::place_device(host_.project(), t.rig, kind)) {
        case tt::PlaceError::TABLE_FULL: set_status(s_, "THE TABLE IS FULL", false); return;
        case tt::PlaceError::NO_TRACKS: {
            const int need = tt::kind_def(kind).tracks;
            set_status(s_, need == 1 ? std::string("NO FREE TRACK")
                                     : "NEEDS " + std::to_string(need) + " FREE TRACKS", false);
            return;
        }
        case tt::PlaceError::NONE: break;
    }
    const int at = t.rig.count - 1;
    int       pattern = t.cursor().pattern;
    const tt::Device& d = t.rig.device[at];
    if (host_.playing_song()) {
        const int row = host_.playheads(d.tracks[0]).songRow;
        if (row >= 0 && row < tt::PATTERNS) pattern = row;
    }
    t.view[at] = tt::fresh_view(kind, pattern);
    t.device   = at;
    tabletop_clamp_page(at);
    t.screen = tt::Screen::TABLE;
    t.cell   = at;
    tabletop_save_layout();
}

void TabletopController::tabletop_place_seq(tt::SeqKind kind) {
    tt::State& t = s_.tabletop;
    if (!t.rig.seq[static_cast<int>(kind)].placed && tt::table_full(t.rig)) {
        set_status(s_, "THE TABLE IS FULL", false);
        return;
    }
    if (!tt::place_seq(t.rig, kind)) {
        set_status(s_, "ALREADY ON THE TABLE", false);
        return;
    }
    t.seq                      = static_cast<int>(kind);
    t.seqView[static_cast<int>(kind)] = tt::SeqView{};
    t.screen                   = tt::Screen::TABLE;
    t.cell                     = tt::seq_cell(t.rig, kind);
    tabletop_save_layout();
}

// Takes what is under the table's cursor off it. Its steps stay in the song.
void TabletopController::tabletop_remove() {
    tt::State& t = s_.tabletop;
    if (tt::table_item(t.rig, t.cell) == tt::Item::SEQ) {
        t.rig.seq[static_cast<int>(tt::table_seq(t.rig, t.cell))] = tt::Seq{};
        tabletop_save_layout();
        set_status(s_, "OFF THE TABLE. STEPS STAY", true);
        return;
    }
    if (tt::table_item(t.rig, t.cell) != tt::Item::DEVICE) return;
    tabletop_used(t.cell);
    tabletop_remember();
    t.used = -1;
    for (int i = t.cell; i + 1 < t.rig.count; ++i) t.view[i] = t.view[i + 1];
    t.view[t.rig.count - 1] = tt::DeviceView{};
    t.view[t.rig.count - 1].pattern = t.cursor().pattern;
    tt::remove_device(t.rig, t.cell);
    sliders_drop_device(t.cell);
    t.device = std::clamp(t.cell, 0, std::max(t.rig.count - 1, 0));
    tabletop_save_layout();
    set_status(s_, "OFF THE TABLE. STEPS STAY", true);
}

// The device's instrument, taking a free slot and making it one where there is none. -1: none free.
int TabletopController::tabletop_instrument(int device) {
    tt::Device& d = s_.tabletop.rig.device[device < 0 ? s_.tabletop.device : device];
    if (d.instrument >= 0) return d.instrument;
    const int slot = tt::free_instrument(host_.project(), s_.tabletop.rig);
    if (slot < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return -1;
    }
    const tt::KindDef& kind = tt::kind_def(d.kind);
    host_.set_instrument_type(slot, kind.type, /*keepSettings=*/true);
    give_factory_soundfont(slot);
    tabletop_factory_sample(slot, d.kind);
    host_.edit_project().instruments[static_cast<size_t>(slot)].name = kind.name;
    host_.push_instrument(slot);
    d.instrument = slot;
    tabletop_recall_sound(slot, d.kind, tabletop_memory(d.kind));
    tabletop_recall_macros(d);
    if (host_.project().tabletop.present) tabletop_save_layout();
    mark_modified();
    return slot;
}

// A new SAMPLER sounds at once, as a new SOUNDFONT does. Without the file it stays empty.
void TabletopController::tabletop_factory_sample(int slot, tt::DeviceKind kind) {
    if (kind != tt::DeviceKind::SAMPLER) return;
    const auto&       path = host_.project().instruments[static_cast<size_t>(slot)].sampleFilePath;
    const std::string file = files_.samples_directory() + "/Factory/Pads/tbd_highkey_c4.flac";
    if ((!path || !files_.file_exists(*path)) && files_.file_exists(file)) host_.load_sample(slot, file);
}

// ─── The devices' memory (tabletop/memory.h) ─────────────────────────────────────────────────────

std::string TabletopController::tabletop_memory(tt::DeviceKind kind, int pad) {
    return files_.parent_path(files_.settings_path()) + "/device-" + tt::stored_name(kind) +
           (pad < 0 ? std::string() : std::to_string(pad + 1)) + ".json";
}

// The knobs of `path` on the new instrument `slot`; the mixer's part of it stays.
void TabletopController::tabletop_recall_sound(int slot, tt::DeviceKind kind, const std::string& path) {
    std::string text;
    if (!files_.file_exists(path) || !files_.read_file(path, text)) return;
    const auto j = songcore::json::parse(text, nullptr, false);
    if (!j.is_object() || songcore::parse_instrument_preset(j).instrument.instrumentType != tt::kind_def(kind).type)
        return;
    const songcore::Instrument before = host_.project().instruments[static_cast<size_t>(slot)];
    before_long_operation();   // it may load a sample or a SoundFont
    const bool loaded = host_.load_instrument_preset(slot, path);
    if (!loaded && kind == tt::DeviceKind::SOUNDFONT) give_factory_soundfont(slot);
    tabletop_factory_sample(slot, kind);   // a memory with no sample, or one that is gone
    tt::keep_mixer_place(host_.edit_project().instruments[static_cast<size_t>(slot)], before, kind);
    host_.push_instrument(slot);
}

// The macro knobs of a device that has none set.
void TabletopController::tabletop_recall_macros(tt::Device& d) {
    for (const tt::Macro& m : d.macro)
        if (m.count > 0 || m.value != 0) return;
    std::string text;
    if (!tt::has_macros(d.kind) || !files_.read_file(tabletop_memory(d.kind), text)) return;
    const auto j = songcore::json::parse(text, nullptr, false);
    if (!j.is_object()) return;
    const auto all = j.find("macros");
    if (all == j.end() || !all->is_array()) return;
    for (size_t m = 0; m < all->size() && m < tt::MACROS; ++m) {
        std::vector<int> v;   // the value, then knob, from and to of each target
        for (const auto& n : (*all)[m])
            if (n.is_number_integer()) v.push_back(n.get<int>());
        if (v.empty()) continue;
        d.macro[m].value = std::clamp(v[0], 0, 0xFF);
        for (size_t i = 1; i + 2 < v.size() && d.macro[m].count < tt::MACRO_KNOBS_MOST; i += 3)
            d.macro[m].target[d.macro[m].count++] = {v[i], v[i + 1], v[i + 2]};
    }
    tt::Rig one;
    one.device[0] = d;
    one.count     = 1;
    tt::check_macros(one);   // a file of another build may name a knob that is not there
    d = one.device[0];
}

// A device with no instrument whose kind has a memory gets it now, so its knobs show what they are.
void TabletopController::tabletop_recall(int device) {
    tt::State& t = s_.tabletop;
    if (!t.open || device < 0 || device >= t.rig.count || t.rig.device[device].trackCount == 0) return;
    const tt::Device& d     = t.rig.device[device];
    const int         pads  = d.kind == tt::DeviceKind::CRATE ? tt::CRATE_PADS : 1;
    for (int pad = 0; pad < pads; ++pad) {
        const bool crate = d.kind == tt::DeviceKind::CRATE;
        if ((crate ? d.pads[pad] : d.instrument) >= 0) continue;
        if (!files_.file_exists(tabletop_memory(d.kind, crate ? pad : -1)) ||
            tt::free_instrument(host_.project(), t.rig) < 0)
            continue;
        if (crate) tabletop_pad_instrument(pad, device);
        else tabletop_instrument(device);
    }
}

// The player turned a knob of `device`: it is the one of its kind to keep.
void TabletopController::tabletop_used(int device) {
    if (s_.tabletop.used != device) tabletop_remember();
    s_.tabletop.used = device;
}

void TabletopController::tabletop_remember() {
    const tt::State& t = s_.tabletop;
    if (t.used < 0 || t.used >= t.rig.count) return;
    const tt::Device& d     = t.rig.device[t.used];
    const bool        crate = d.kind == tt::DeviceKind::CRATE;
    const Project&    p     = host_.project();
    for (int pad = 0; pad < (crate ? tt::CRATE_PADS : 1); ++pad) {
        const int id = crate ? d.pads[pad] : d.instrument;
        if (id < 0) continue;
        songcore::InstrumentPreset preset;
        preset.instrument = p.instruments[static_cast<size_t>(id)];
        for (const songcore::TableFilter& f : t.rig.kept)   // LIVE 4's FILTER is the mixer's
            if (f.instrument == id) {
                preset.instrument.filterType = f.type;
                preset.instrument.filterCut  = f.cut;
            }
        auto j = songcore::json::parse(songcore::serialize_instrument_preset(preset, p.tempo));
        for (const tt::Macro& m : d.macro) {
            std::vector<int> v{m.value};
            for (int i = 0; i < m.count; ++i)
                v.insert(v.end(), {m.target[i].knob, m.target[i].from, m.target[i].to});
            if (tt::has_macros(d.kind)) j["macros"].push_back(v);
        }
        const std::string path = tabletop_memory(d.kind, crate ? pad : -1);
        const std::string text = j.dump();
        std::string       old;
        if (!files_.read_file(path, old) || old != text) files_.write_file(path, text);
    }
}

// RESET, answered with yes: every knob of the device plain.
void TabletopController::tabletop_reset() {
    tt::State& t = s_.tabletop;
    if (!t.panel()) return;
    const int device = t.device;
    tabletop_recall(device);
    tt::Device& d     = t.rig.device[device];
    const bool  crate = d.kind == tt::DeviceKind::CRATE;
    if (!crate && tabletop_instrument(device) < 0) return;
    tabletop_used(device);
    for (int pad = 0; pad < (crate ? tt::CRATE_PADS : 1); ++pad) {
        const int id = crate ? d.pads[pad] : d.instrument;
        if (id < 0) continue;
        tt::reset_sound(host_.edit_project().instruments[static_cast<size_t>(id)], d.kind);
        host_.push_instrument(id);
    }
    for (tt::Macro& m : d.macro) m.value = 0;   // the knobs they move stay chosen
    tabletop_remember();
    tabletop_save_layout();
    mark_modified();
    set_status(s_, "SOUND RESET", true);
}

void TabletopController::tabletop_hear() {
    const bool crate = s_.tabletop.rig.device[s_.tabletop.device].kind == tt::DeviceKind::CRATE;
    const int  id    = crate ? tabletop_pad_instrument(s_.tabletop.cursor().pad) : tabletop_instrument();
    if (id < 0) return;
    const tt::DeviceView& v     = s_.tabletop.cursor();
    const int             track = tabletop_track();
    songcore::Note        note{tt::PAD_VOICE[v.pad], 4};
    int                   chord = -1;
    if (crate) {
        note = songcore::note_from_midi(tt::CRATE_NOTE);
    } else if (s_.tabletop.rig.device[s_.tabletop.device].kind != tt::DeviceKind::DRUM) {
        // The step's note, else the one a new step would take.
        const songcore::PhraseStep* own = tabletop_own_note();
        note = own ? own->note : songcore::note_from_midi(v.note);
        const int fx = own ? tt::fx_at(*own, songcore::FX_CHD) : -1;
        if (fx >= 0) chord = own->fx[static_cast<size_t>(fx)].value;
    }
    const bool cell = track >= 0 && songcore::chain_at(host_.project(), track, v.pattern) >= 0;
    host_.set_preview_track(cell ? track : -1);
    host_.preview_note(id, note, /*durationFrames=*/0, /*rootAudition=*/false, /*tableIdOverride=*/-1, chord);
}

// ─── A step to write ─────────────────────────────────────────────────────────────────────────────

// Can the step under the cursor be written on `track`? A new chain, or one that ends before the step,
// gets the device's length first.
bool TabletopController::tabletop_step_fits(int track, int length) {
    const Project&        p = host_.project();
    const tt::DeviceView& v = s_.tabletop.cursor();
    const bool lengthen = songcore::chain_at(p, track, v.pattern) < 0 ? length != tt::BLOCK
                                                                      : !tt::step_heard(p, track, v.pattern, v.at());
    return !lengthen || tabletop_length_fits(track, length);
}

songcore::PhraseStep* TabletopController::tabletop_step(int track, int length) {
    Project&              p = host_.edit_project();
    const tt::DeviceView& v = s_.tabletop.cursor();
    if (!tabletop_step_fits(track, length)) return nullptr;
    const bool lengthen = songcore::chain_at(p, track, v.pattern) < 0 ? length != tt::BLOCK
                                                                      : !tt::step_heard(p, track, v.pattern, v.at());
    if (lengthen) tt::set_length(p, track, v.pattern, length, s_.tabletop.stash);
    songcore::PhraseStep* step = tt::make_step(p, track, v.pattern, v.at());
    if (!step) set_status(s_, "NO FREE PHRASE", false);
    return step;
}

namespace {

const char* length_words(tt::LengthError e) {
    switch (e) {
        case tt::LengthError::TOO_LONG:  return "PATTERN IS OVER 64 STEPS";
        case tt::LengthError::OWN_HOP:   return "PHRASE HAS ITS OWN HOP";
        case tt::LengthError::REPEATS:   return "CHAIN REPEATS THE PHRASE";
        case tt::LengthError::STEP_FULL: return "STEP FULL, NO FREE FX COLUMN";
        case tt::LengthError::NO_PHRASE: return "NO FREE PHRASE";
        case tt::LengthError::NONE:      break;
    }
    return "";
}

}  // namespace

// The step for a hit of `voice` that no step holds yet, ready to write; null when it has no place, and
// the status line says why. `slot` is BOOM's instrument.
songcore::PhraseStep* TabletopController::tabletop_hit_step(int device, int slot, int voice, int pattern, int at,
                                                         int length) {
    tt::State&        t = s_.tabletop;
    const tt::Device& d = t.rig.device[device];
    Project&          p = host_.edit_project();
    const int         track = tt::hit_track(p, d, slot, voice, pattern, at);
    if (track < 0) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return nullptr;
    }
    // A new or a shorter track gets the pattern's length first.
    if (songcore::chain_at(p, track, pattern) < 0 ? length != tt::BLOCK
                                                     : !tt::step_heard(p, track, pattern, at)) {
        int             needs = 0;
        tt::LengthError e     = tt::check_length(p, track, pattern, length, t.stash, needs);
        if (e == tt::LengthError::NONE && needs > tt::free_phrases(p)) e = tt::LengthError::NO_PHRASE;
        if (e != tt::LengthError::NONE) {
            set_status(s_, length_words(e), false);
            return nullptr;
        }
        tt::set_length(p, track, pattern, length, t.stash);
    }
    songcore::PhraseStep* step = tt::make_step(p, track, pattern, at);
    if (!step) {
        set_status(s_, "NO FREE PHRASE", false);
        return nullptr;
    }
    return step;
}

// The drum under the cursor on the step under it: on, or off. `remove` only takes it off.
void TabletopController::tabletop_toggle(bool remove) {
    tt::Device&           d     = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v     = s_.tabletop.cursor();
    const int             voice = tt::PAD_VOICE[v.pad];
    const int             at    = v.at();
    Project&              p     = host_.edit_project();

    // Off, from whichever of the machine's tracks has it.
    bool removed = false;
    for (int i = 0; d.instrument >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* has = tt::find_step(p, d.tracks[i], v.pattern, at);
        const int mask = has ? songcore::drum_step_mask(*has, d.instrument) : 0;
        if (!(mask >> voice & 1)) continue;
        songcore::PhraseStep* step = tt::make_step(p, d.tracks[i], v.pattern, at);
        if (step && songcore::drum_step_set(*step, d.instrument, mask & ~(1 << voice))) removed = true;
    }
    if (removed) {
        mark_modified();
        return;
    }
    if (remove) return;

    if (tt::drum_track(d, voice) < 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const int length = tt::pattern_length(p, d, v.pattern);
    if (at >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    const int id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p, s_.tabletop.rig);
    if (id < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    const bool accent = tabletop_drum_accent(s_.tabletop.device, v.pattern, at);
    songcore::PhraseStep* step = tabletop_hit_step(s_.tabletop.device, id, voice, v.pattern, at, length);
    if (!step) return;
    // Before the step names the slot: from then on it is not free.
    tabletop_instrument();
    songcore::drum_step_set(*step, id, songcore::drum_step_mask(*step, id) | 1 << voice);
    if (accent) songcore::drum_step_set_accent(*step, id, true);
    mark_modified();
    // A new hit is heard, unless the song already plays.
    if (!host_.is_playing()) tabletop_hear();
}

// ─── BOOM's knobs and accent ─────────────────────────────────────────────────────────────────────

// The accent track is one for the whole machine; an older song's machine has more than one track.
bool TabletopController::tabletop_drum_accent(int device, int pattern, int at) const {
    const tt::Device& d = s_.tabletop.rig.device[device];
    for (int i = 0; i < d.trackCount; ++i)
        if (const songcore::PhraseStep* s = tt::find_step(host_.project(), d.tracks[i], pattern, at))
            if (songcore::drum_step_accent(*s, d.instrument)) return true;
    return false;
}

// AC on the step under the cursor: on, or off. `remove` only takes it off.
void TabletopController::tabletop_boom_accent(bool remove) {
    tt::Device&           d  = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v  = s_.tabletop.cursor();
    const int             at = v.at();
    Project&              p  = host_.edit_project();
    const bool            on = tabletop_drum_accent(s_.tabletop.device, v.pattern, at);
    if (remove && !on) return;

    const int length = tt::pattern_length(p, d, v.pattern);
    if (!on && at >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    // Every step of the machine that has drums, and off: the waiting ones too.
    bool wrote = false;
    for (int i = 0; i < d.trackCount; ++i) {
        const songcore::PhraseStep* has = tt::find_step(p, d.tracks[i], v.pattern, at);
        if (!has || !(on ? songcore::drum_step_accent(*has, d.instrument)
                         : d.instrument >= 0 && songcore::drum_step_mask(*has, d.instrument) != 0))
            continue;
        if (songcore::PhraseStep* step = tt::make_step(p, d.tracks[i], v.pattern, at)) {
            songcore::drum_step_set_accent(*step, d.instrument, !on);
            wrote = true;
        }
    }
    if (!wrote && !on) {   // no drum there yet: the accent waits on the step
        const int id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p, s_.tabletop.rig);
        if (id < 0) {
            set_status(s_, "NO FREE INSTRUMENT", false);
            return;
        }
        songcore::PhraseStep* step =
            tabletop_hit_step(s_.tabletop.device, id, tt::PAD_VOICE[v.pad], v.pattern, at, length);
        if (!step) return;
        tabletop_instrument();
        songcore::drum_step_set_accent(*step, id, true);
        wrote = true;
    }
    if (wrote) mark_modified();
}

// The knob under the cursor. LEVEL and ACCENT LEVEL by 1 or 16; a recorded knob has five places; the
// switch goes where the arrow points.
void TabletopController::tabletop_boom_turn(int small, int big, bool reset) {
    const tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v = s_.tabletop.cursor();
    const synth::drums::Patch fresh;
    synth::drums::Patch patch =
        d.instrument >= 0 ? host_.project().instruments[static_cast<size_t>(d.instrument)].drum : fresh;
    const synth::drums::Patch before = patch;

    const int  voice = tt::PAD_VOICE[v.pad];
    const int  by    = big ? big : small;   // one place, or one way
    const auto byte  = [&](uint8_t& value, uint8_t dflt) {
        value = static_cast<uint8_t>(reset ? dflt : std::clamp(value + (big ? big * 16 : small), 0, 0xFF));
    };
    int k = 0;
    if (v.ac) {
        byte(patch.accent, fresh.accent);
    } else {
        switch (tt::boom_knob(tt::boom_column(v), v.knob, k)) {
            case DrumKnob::LEVEL: byte(patch.level[voice], fresh.level[voice]); break;
            case DrumKnob::TONE:
                patch.knob[voice][k] = static_cast<uint8_t>(
                    reset ? fresh.knob[voice][k] : std::clamp(patch.knob[voice][k] + by, 0, synth::drums::STEPS - 1));
                break;
            case DrumKnob::SWITCH:
                patch.other = static_cast<uint16_t>(!reset && by > 0 ? patch.other | 1u << voice
                                                                     : patch.other & ~(1u << voice));
                break;
            case DrumKnob::NONE: break;
        }
    }
    if (patch == before) return;
    const int id = tabletop_instrument();   // the first turn makes the instrument
    if (id < 0) return;
    tabletop_used(s_.tabletop.device);
    host_.edit_project().instruments[static_cast<size_t>(id)].drum = patch;
    host_.push_instrument(id);
    mark_modified();
}

bool TabletopController::tabletop_boom_gesture(Gesture g) {
    tt::DeviceView& v = s_.tabletop.cursor();
    const auto select = [&](int by) {
        const int column = step_wrapping(tt::boom_column(v), by, tt::BOOM_COLUMNS);
        v.ac = column == 0;
        if (column > 0) v.pad = column - 1;
    };
    if (v.row == tt::Row::PATTERN) {
        if (g != Gesture::DPAD_DOWN) return false;
        v.row  = tt::Row::KNOBS;
        v.knob = 0;   // LEVEL, the top one
        return true;
    }
    if (v.row == tt::Row::PADS) {
        switch (g) {
            case Gesture::DPAD_LEFT:  select(-1); return true;
            case Gesture::DPAD_RIGHT: select(+1); return true;
            case Gesture::DPAD_UP:
                v.row  = tt::Row::KNOBS;
                v.knob = tt::boom_knob_at_or_above(tt::boom_column(v), tt::BOOM_KNOBS - 1);
                return true;
            case Gesture::A:
            case Gesture::A_A:
            case Gesture::A_START:    return v.ac;   // AC is a track, not a sound
            default:                  return false;
        }
    }
    if (v.row == tt::Row::STEPS) {
        if (!v.ac) return false;
        switch (g) {
            case Gesture::A:
            case Gesture::A_A:     tabletop_boom_accent(/*remove=*/false); return true;
            case Gesture::A_B:     tabletop_boom_accent(/*remove=*/true); return true;
            case Gesture::A_START: return true;
            default:               return false;
        }
    }
    if (v.row != tt::Row::KNOBS) return false;
    int index = 0;
    switch (g) {
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
            select(g == Gesture::DPAD_LEFT ? -1 : +1);
            v.knob = tt::boom_knob_at_or_above(tt::boom_column(v), v.knob);
            return true;
        case Gesture::DPAD_UP:
            if (v.knob > 0) --v.knob;
            else v.row = tt::Row::PATTERN;
            return true;
        case Gesture::DPAD_DOWN:
            if (v.knob + 1 < tt::BOOM_KNOBS && tt::boom_knob(tt::boom_column(v), v.knob + 1, index) != DrumKnob::NONE)
                ++v.knob;
            else v.row = tt::Row::PADS;
            return true;
        case Gesture::A:
        case Gesture::A_A:     return true;
        case Gesture::A_LEFT:  tabletop_boom_turn(-1, 0, false); return true;
        case Gesture::A_RIGHT: tabletop_boom_turn(+1, 0, false); return true;
        case Gesture::A_DOWN:  tabletop_boom_turn(0, -1, false); return true;
        case Gesture::A_UP:    tabletop_boom_turn(0, +1, false); return true;
        case Gesture::A_B:     tabletop_boom_turn(0, 0, true); return true;
        case Gesture::A_START:
            if (!v.ac) tabletop_hear();
            return true;
        default: return false;
    }
}

// ─── CRATE ───────────────────────────────────────────────────────────────────────────────────────

// The pad's instrument: a sampler with the kit's sample, made on first use. -1: none free.
int TabletopController::tabletop_pad_instrument(int pad, int device, const std::string& chosen) {
    tt::Device& d = s_.tabletop.rig.device[device < 0 ? s_.tabletop.device : device];
    if (d.pads[pad] >= 0) return d.pads[pad];
    const int slot = tt::free_instrument(host_.project(), s_.tabletop.rig);
    if (slot < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return -1;
    }
    host_.set_instrument_type(slot, songcore::InstrumentType::SAMPLER, /*keepSettings=*/true);
    songcore::Instrument& ins = host_.edit_project().instruments[static_cast<size_t>(slot)];
    ins.name             = tt::crate_pad_name(pad);
    ins.transposeEnabled = false;   // a kit: the song's transpose and scale leave it
    const std::string file =
        !chosen.empty() ? chosen : files_.samples_directory() + "/Factory/" + tt::CRATE_KIT[pad].file;
    before_long_operation();
    if (!files_.file_exists(file) || !host_.load_sample(slot, file))
        set_status(s_, "NO SAMPLE: PICK ONE", false);
    host_.push_instrument(slot);
    d.pads[pad] = slot;
    if (chosen.empty()) tabletop_recall_sound(slot, d.kind, tabletop_memory(d.kind, pad));
    tabletop_save_layout();
    mark_modified();
    return slot;
}

// The pad under the cursor on the step under it: on, or off. `remove` only takes it off.
void TabletopController::tabletop_crate_toggle(bool remove) {
    tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView& v = s_.tabletop.cursor();
    if (tt::crate_track(d, v.pad) < 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const Project& p = host_.project();
    // Off, from whichever of the machine's tracks has it.
    bool removed = false;
    for (int i = 0; d.pads[v.pad] >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* has = tt::find_step(p, d.tracks[i], v.pattern, v.at());
        if (!has || !tt::step_plays(*has, d.pads[v.pad])) continue;
        songcore::PhraseStep* step = tt::make_step(host_.edit_project(), d.tracks[i], v.pattern, v.at());   // it is there
        removed = tt::remove_pad(*step, d.pads[v.pad]) || removed;
    }
    if (removed) {
        mark_modified();
        return;
    }
    if (remove) return;
    const int length = tt::pattern_length(p, d, v.pattern);
    if (v.at() >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    if (d.pads[v.pad] < 0 && tt::free_instrument(p, s_.tabletop.rig) < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    songcore::PhraseStep* step = tabletop_hit_step(s_.tabletop.device, -1, v.pad, v.pattern, v.at(), length);
    if (!step) return;
    const int id     = tabletop_pad_instrument(v.pad);   // before the step names the slot
    tt::add_pad(*step, songcore::note_from_midi(tt::CRATE_NOTE), id, tt::CRATE_PLAIN, d.trackCount == 1);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

void TabletopController::tabletop_crate_accent() {
    const tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v = s_.tabletop.cursor();
    for (int i = 0; d.pads[v.pad] >= 0 && i < d.trackCount; ++i) {
        const songcore::PhraseStep* has = tt::find_step(host_.project(), d.tracks[i], v.pattern, v.at());
        if (!has || !tt::step_plays(*has, d.pads[v.pad])) continue;
        songcore::PhraseStep* step = tt::make_step(host_.edit_project(), d.tracks[i], v.pattern, v.at());
        int& volume = *tt::pad_volume(*step, d.pads[v.pad]);
        volume      = volume >= tt::CRATE_ACCENT ? tt::CRATE_PLAIN : tt::CRATE_ACCENT;
        mark_modified();
        return;
    }
    set_status(s_, "NO HIT ON THIS STEP", false);
}

void TabletopController::tabletop_crate_knob(int small, int big, bool reset) {
    const tt::DeviceView& v    = s_.tabletop.cursor();
    const tt::CrateKnob   knob = static_cast<tt::CrateKnob>(v.knob);
    if (knob == tt::CrateKnob::SAMPLE) {
        tabletop_crate_sample(small, big, reset);
        return;
    }
    if (knob == tt::CrateKnob::KIT) {
        if (small != 0 || reset) tabletop_crate_kit(small, reset);
        return;
    }
    tabletop_turn_crate(s_.tabletop.device, v.pad, knob, small, big, reset);
}

// A knob of a pad: TUNE, START, END, REV or DEL.
void TabletopController::tabletop_turn_crate(int device, int pad, tt::CrateKnob knob, int small, int big, bool reset) {
    tabletop_recall(device);
    const songcore::Instrument fresh;
    const int id  = s_.tabletop.rig.device[device].pads[pad];
    const int was = tt::crate_value(id < 0 ? fresh : host_.project().instruments[static_cast<size_t>(id)], knob);
    const int by  = small + big * (knob == tt::CrateKnob::TUNE ? 12 : 16);
    const int low = knob == tt::CrateKnob::TUNE ? -tt::CRATE_TUNE : 0;
    const int top = knob == tt::CrateKnob::TUNE ? tt::CRATE_TUNE : 0xFF;
    const int now = reset ? tt::crate_default(knob) : std::clamp(was + by, low, top);
    if (now == was) return;
    const int made = tabletop_pad_instrument(pad, device);
    if (made < 0) return;
    tt::set_crate_value(host_.edit_project().instruments[static_cast<size_t>(made)], knob, now);
    tabletop_used(device);
    host_.push_instrument(made);
    mark_modified();
}

// SAMPLE: `small` picks the file before or after in the pad's folder, `big` the folder beside it, and
// a reset the kit's file.
void TabletopController::tabletop_crate_sample(int small, int big, bool reset) {
    tt::Device&           d   = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v   = s_.tabletop.cursor();
    const std::string     kit = files_.samples_directory() + "/Factory/" + tt::CRATE_KIT[v.pad].file;
    const int             id  = d.pads[v.pad];
    std::string           now = kit;
    if (id >= 0 && host_.project().instruments[static_cast<size_t>(id)].sampleFilePath)
        now = *host_.project().instruments[static_cast<size_t>(id)].sampleFilePath;
    const std::string was = now;

    // The samples or the folders of `folder`, by name.
    const auto list = [&](const std::string& folder, bool folders) {
        std::vector<std::string> out;
        for (const FileInfo& f : files_.list_files(folder)) {
            if (f.isDirectory != folders || f.isAction) continue;
            const std::string ext = songcore::to_lower_ascii(f.extension);
            if (folders || ext == "wav" || pt::sample_decoder_for(ext.c_str()) != pt::SampleDecoder::NONE)
                out.push_back(f.path);
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    // The entry `by` places on from `at`, stopping at the ends; the first when `at` is not listed.
    const auto beside = [](const std::vector<std::string>& all, const std::string& at, int by) {
        const auto it = std::find(all.begin(), all.end(), at);
        const int  i  = it == all.end() ? 0 : static_cast<int>(it - all.begin()) + by;
        return all[static_cast<size_t>(std::clamp(i, 0, static_cast<int>(all.size()) - 1))];
    };

    if (reset) {
        now = kit;
    } else if (big != 0) {
        std::string       folder = files_.parent_path(now);
        const std::string up     = files_.parent_path(folder);
        std::vector<std::string> folders = list(up, true);
        folders.erase(std::remove_if(folders.begin(), folders.end(),
                                     [&](const std::string& f) { return list(f, false).empty(); }),
                      folders.end());
        if (folders.empty()) return;
        const std::string next = beside(folders, folder, big);
        if (next == folder) return;
        now = list(next, false).front();
    } else {
        const std::vector<std::string> files = list(files_.parent_path(now), false);
        if (files.empty()) return;
        now = beside(files, now, small);
    }
    if (now == was && id >= 0) return;
    const int pad = tabletop_pad_instrument(v.pad);
    if (pad < 0) return;
    before_long_operation();
    if (!files_.file_exists(now) || !host_.load_sample(pad, now)) {
        set_status(s_, "CANNOT LOAD THE SAMPLE", false);
        return;
    }
    tabletop_used(s_.tabletop.device);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// KIT: all 8 pads at once. The factory kits, then the folders of Samples/Kits/ by name; `by` steps
// through them, a reset loads the first. A pad keeps REV and DEL; TUNE, START and END go to plain.
void TabletopController::tabletop_crate_kit(int by, bool reset) {
    struct Kit {
        std::string              name;
        std::vector<std::string> files;   // pad by pad
    };
    std::vector<Kit> kits;
    for (const tt::CrateKit& k : tt::CRATE_KITS) {
        Kit kit{k.name, {}};
        for (const char* file : k.file) kit.files.push_back(files_.samples_directory() + "/Factory/" + file);
        kits.push_back(std::move(kit));
    }
    std::vector<Kit> own;
    for (const FileInfo& folder : files_.list_files(files_.samples_directory() + "/" + tt::CRATE_KIT_FOLDER)) {
        if (!folder.isDirectory || folder.isAction) continue;
        Kit kit{folder.name, {}};
        for (const FileInfo& f : files_.list_files(folder.path)) {
            if (f.isDirectory || f.isAction) continue;
            const std::string ext = songcore::to_lower_ascii(f.extension);
            if (ext == "wav" || pt::sample_decoder_for(ext.c_str()) != pt::SampleDecoder::NONE)
                kit.files.push_back(f.path);
        }
        if (kit.files.empty()) continue;
        std::sort(kit.files.begin(), kit.files.end());
        if (kit.files.size() > static_cast<size_t>(tt::CRATE_PADS)) kit.files.resize(tt::CRATE_PADS);
        own.push_back(std::move(kit));
    }
    std::sort(own.begin(), own.end(), [](const Kit& a, const Kit& b) { return a.name < b.name; });
    kits.insert(kits.end(), own.begin(), own.end());

    const int         device = s_.tabletop.device;
    const tt::Device& d      = s_.tabletop.rig.device[device];
    const std::string shown  = tt::crate_kit_name(host_.project(), d);
    int               now    = -1;
    for (int i = 0; now < 0 && i < static_cast<int>(kits.size()); ++i)
        if (kits[static_cast<size_t>(i)].name == shown) now = i;
    const int next = reset ? 0 : std::clamp(now + by, 0, static_cast<int>(kits.size()) - 1);
    if (next == now && !reset) return;
    const Kit& kit = kits[static_cast<size_t>(next)];

    // All 8 pads need an instrument before any of them changes.
    tt::Rig taken = s_.tabletop.rig;
    for (size_t pad = 0; pad < kit.files.size(); ++pad) {
        if (taken.device[device].pads[pad] >= 0) continue;
        const int slot = tt::free_instrument(host_.project(), taken);
        if (slot < 0) {
            set_status(s_, "NO FREE INSTRUMENT", false);
            return;
        }
        taken.device[device].pads[pad] = slot;
    }

    bool failed = false;
    before_long_operation();
    for (size_t i = 0; i < kit.files.size(); ++i) {
        const int          pad  = static_cast<int>(i);
        const std::string& file = kit.files[i];
        if (!files_.file_exists(file)) {
            failed = true;
            continue;
        }
        const bool made = d.pads[pad] >= 0;
        const int  id   = tabletop_pad_instrument(pad, device, file);
        if (id < 0) return;
        if (made && !host_.load_sample(id, file)) {
            failed = true;
            continue;
        }
        songcore::Instrument& ins = host_.edit_project().instruments[static_cast<size_t>(id)];
        if (!ins.sampleFilePath) failed = true;
        tt::set_crate_value(ins, tt::CrateKnob::TUNE, 0);
        tt::set_crate_value(ins, tt::CrateKnob::START, 0);
        tt::set_crate_value(ins, tt::CrateKnob::END, 0xFF);
        host_.push_instrument(id);
    }
    if (failed) set_status(s_, "CANNOT LOAD THE SAMPLE", false);
    tabletop_used(device);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// PATCH: the patch `by` places on, or the same one again. It sets every knob of the synth; the mixer
// and the sends stay.
void TabletopController::tabletop_patch(int by, bool again) {
    const tt::Device&          d = s_.tabletop.rig.device[s_.tabletop.device];
    const synth::va::Engine*   e = tt::engine_of(d.kind);
    if (!e || !tt::has_patches(d.kind)) return;
    const int now  = d.instrument < 0
                         ? 0
                         : songcore::va_preset(host_.project().instruments[static_cast<size_t>(d.instrument)], *e);
    const int next = again ? now : std::clamp(now + by, 1, e->presetCount);
    if (next < 1 || (next == now && !again)) return;
    const int id = tabletop_instrument();
    if (id < 0) return;
    tabletop_used(s_.tabletop.device);
    songcore::va_apply_preset(host_.edit_project().instruments[static_cast<size_t>(id)], *e, next);
    host_.push_instrument(id);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// ─── The synths ──────────────────────────────────────────────────────────────────────────────────

songcore::PhraseStep* TabletopController::tabletop_own_note() {
    const tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView& v = s_.tabletop.cursor();
    if (d.instrument < 0 || d.trackCount == 0) return nullptr;
    const songcore::PhraseStep* has = tt::find_step(host_.project(), d.tracks[0], v.pattern, v.at());
    if (!has || !songcore::step_has_note(*has) || has->instrument != d.instrument) return nullptr;
    return tt::make_step(host_.edit_project(), d.tracks[0], v.pattern, v.at());   // it is there
}

// Does a rest end the note here? On ACID and MONO, and for every sound KNOB ROW plays.
bool TabletopController::tabletop_rests() const {
    const tt::State& t = s_.tabletop;
    if (t.screen == tt::Screen::SEQ && t.seq == static_cast<int>(tt::SeqKind::KNOB_ROW)) return true;
    return tt::kind_rests(t.rig.device[t.device].kind);
}

// A: the step's note off, else a note on it.
void TabletopController::tabletop_note() {
    tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView& v = s_.tabletop.cursor();
    if (songcore::PhraseStep* own = tabletop_own_note()) {
        v.note            = songcore::note_to_midi(own->note);   // A again brings it back
        own->note         = songcore::Note::EMPTY();
        own->instrument   = 0;
        own->volume       = songcore::PhraseStep{}.volume;
        tt::set_slide(*own, false);
        tt::clear_fx(*own, songcore::FX_CHD);
        if (tabletop_rests())
            tt::rest_at(host_.edit_project(), d.tracks[0], v.pattern, v.at(),
                        tt::pattern_length(host_.project(), d, v.pattern));
        mark_modified();
        return;
    }
    if (d.trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    const Project& p      = host_.project();
    const int      track  = d.tracks[0];
    const int      length = tt::pattern_length(p, d, v.pattern);
    if (v.at() >= length) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    if (const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, v.at()))
        if (songcore::step_has_note(*has)) {
            set_status(s_, "STEP HAS ANOTHER SOUND", false);
            return;
        }
    if (d.instrument < 0 && tt::free_instrument(p, s_.tabletop.rig) < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    songcore::PhraseStep* step = tabletop_step(track, length);
    if (!step) return;
    const int id     = tabletop_instrument();   // before the step names the slot
    step->note       = songcore::note_from_midi(v.note);
    step->instrument = id;
    songcore::new_note_volume(host_.project().instruments[static_cast<size_t>(id)], *step);
    if (tabletop_rests()) tt::rest_after(host_.edit_project(), track, v.pattern, v.at(), length);
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// A+B: a note or an OFF is taken away; an empty step gets an OFF, which ends the note before it.
void TabletopController::tabletop_erase() {
    tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView& v = s_.tabletop.cursor();
    if (tabletop_own_note()) {
        tabletop_note();
        return;
    }
    if (d.trackCount == 0) return;
    const Project& p      = host_.project();
    const int      track  = d.tracks[0];
    const int      length = tt::pattern_length(p, d, v.pattern);
    const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, v.at());
    if (has && songcore::step_has_note(*has)) {
        set_status(s_, "STEP HAS ANOTHER SOUND", false);
        return;
    }
    if (v.at() >= length) return;
    const bool off = has && songcore::note_is_off(has->note);
    if (songcore::PhraseStep* step = tabletop_step(track, length)) {
        step->note = off ? songcore::Note::EMPTY() : songcore::Note::OFF();
        mark_modified();
    }
}

void TabletopController::tabletop_pitch(int semitones) {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) return;
    const int was = songcore::note_to_midi(step->note);
    const int now = std::clamp(was + semitones, tt::LOW_NOTE, tt::HIGH_NOTE);
    if (now == was) return;
    step->note                  = songcore::note_from_midi(now);
    s_.tabletop.cursor().note   = now;
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

void TabletopController::tabletop_accent() {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    step->volume = step->volume >= tt::ACCENT_FROM ? tt::ACCENT_OFF : tt::ACCENT_ON;
    mark_modified();
}

void TabletopController::tabletop_slide() {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    if (tt::set_slide(*step, !tt::has_slide(*step))) mark_modified();
    else set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
}

// The chord of the note on the step under the cursor: the next shape or the one before, or none.
void TabletopController::tabletop_chord(int by, bool reset) {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    const int was = tt::chord_of(*step);
    const int now = reset ? tt::CHORD_NONE : std::clamp(was + by, tt::CHORD_NONE, tt::CHORD_TOP);
    if (now == was) return;
    if (!tt::set_chord(*step, now)) {
        set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
        return;
    }
    mark_modified();
    if (!host_.is_playing()) tabletop_hear();
}

// The knob under the cursor: `by` up or down, or back to its default. The first turn makes the
// instrument.
void TabletopController::tabletop_knob(int by, bool reset) {
    tabletop_turn_knob(s_.tabletop.device, s_.tabletop.cursor().knob, by, reset);
}

void TabletopController::tabletop_turn_knob(int device, int knob, int by, bool reset, int to) {
    tabletop_recall(device);
    tabletop_record_tick();
    if (s_.tabletop.editing_lane() && device == s_.tabletop.device) {   // a step is set: on that step
        tabletop_lane_turn(s_.tabletop.laneEdit, knob, by, reset, to);
        return;
    }
    if (tabletop_lane_records(device)) {   // REC, and the song plays: the turn goes on the step
        tabletop_lane_play(knob, by, reset, to);
        return;
    }
    const tt::Device& d = s_.tabletop.rig.device[device];
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? host_.project().instruments[static_cast<size_t>(d.instrument)] : fresh;
    const tt::Knob k = tt::knob_at(ins, d.kind, knob);
    if (k.field >= tt::Field::CC_A && tt::knob_cc(ins, k.field) < 0) {
        set_status(s_, "SET THE CC ON INSTRUMENT", false);
        return;
    }
    if (!reset && (k.field == tt::Field::CUT || k.field == tt::Field::RES) && ins.filterType == "off") {
        set_status(s_, "TURN FILT UP FIRST", false);
        return;
    }
    int now = reset ? k.def : std::clamp(k.value + by, std::min(k.def, 0), k.top);
    if (!reset && k.field == tt::Field::VA)
        now = synth::va::snap(k.value, std::clamp(k.value + by, 0, 255), static_cast<uint8_t>(k.top));
    if (now == k.value) return;
    const int id = tabletop_instrument(device);
    if (id < 0) return;
    tabletop_used(device);
    tt::set_knob(host_.edit_project().instruments[static_cast<size_t>(id)], d.kind, knob, now);
    host_.push_instrument(id);
    mark_modified();
}

// ─── The desk ────────────────────────────────────────────────────────────────────────────────────

// A knob of a channel, written into the song and sent to the engine. `together`: tabletop/strip.h.
void TabletopController::tabletop_strip_knob(const std::vector<int>& sounds, tt::StripKnob knob, int by, bool reset,
                                          bool together, bool step) {
    Project&         p      = host_.edit_project();
    const auto       kept   = s_.tabletop.rig.kept;
    const tt::Turned turned = tt::turn_knob(p, s_.tabletop.rig, sounds, knob, by, reset, together, step);
    if (!turned.refused.empty()) {
        set_status(s_, turned.refused, false);
        return;
    }
    for (const int slot : turned.presets)
        for (int band = 0; band < tt::EQ_BANDS; ++band) {
            const songcore::EqBand& b = p.eqPresets[static_cast<size_t>(slot)].bands[static_cast<size_t>(band)];
            host_.set_eq_band(slot, band, b.type, b.freq, b.gain, b.q);
        }
    for (const int id : turned.instruments) host_.push_instrument(id);
    if (s_.tabletop.rig.kept != kept) tabletop_save_layout();   // FILT keeps the old filter
    if (turned.any()) mark_modified();
}

// The knobs are the instrument's own values; the faders are the track's and the song's volume. A
// return's strip and MIX are tabletop/returns.h.
void TabletopController::tabletop_desk_turn(int by, bool reset) {
    const tt::State& t   = s_.tabletop;
    const tt::DeskRow row = t.desk_row();
    if (row == tt::DeskRow::MUTE) return;
    if (row == tt::DeskRow::INSERT) {   // a jack: nothing to turn, and empty is its default
        if (reset) tabletop_take_insert();
        return;
    }
    if (t.strip >= tt::STRIPS) {
        tabletop_return_turn(by, reset, /*step=*/false);
        return;
    }
    if (row == tt::DeskRow::SEND) {   // a switch: nothing to turn, and POST is its default
        if (reset) tabletop_set_send(1u << t.strip_track(), /*post=*/true);
        return;
    }
    Project& p = host_.edit_project();

    if (row == tt::DeskRow::DRIVE) {   // the channel's own knob, with or without a sound
        songcore::Track& track = p.tracks[static_cast<size_t>(t.strip_track())];
        const int        now   = reset ? 0 : std::clamp(track.drive + by, 0, 255);
        if (now == track.drive) return;
        track.drive      = now;
        track.driveGroup = 0;   // DESK 8: a stage a track
        host_.push_globals();
        mark_modified();
        return;
    }
    if (row != tt::DeskRow::FADER) {
        const tt::StripKnob knob = tt::desk_knob(row);
        // CRATE plays four pads on the track: REV, DEL and PAN give them one value.
        const bool together = knob == tt::StripKnob::REV || knob == tt::StripKnob::DEL || knob == tt::StripKnob::PAN;
        tabletop_strip_knob(tt::strip_sounds(p, t.rig, t.strip_track()), knob, by, reset, together);
        return;
    }
    int&      value = p.tracks[static_cast<size_t>(t.strip_track())].volume;
    const int now   = reset ? 0xFF : std::clamp(value + by, 0, 255);
    if (now == value) return;
    value = now;
    host_.push_globals();
    mark_modified();
}

// The knob, fader or switch under the cursor on a return's strip or on MIX. `step`: A on it.
void TabletopController::tabletop_return_turn(int by, bool reset, bool step) {
    const tt::State&  t   = s_.tabletop;
    const tt::DeskRow row = t.desk_row();
    const int         bus = tt::strip_bus(t.strip);   // -1: MIX
    if (row == tt::DeskRow::MUTE) return;
    Project& p = host_.edit_project();

    if (row == tt::DeskRow::SEND) {   // a switch: A flips it, and PRE is its default
        bool& post = p.fxSlots[static_cast<size_t>(bus)].sendPost;
        const bool now = step ? !post : !reset && post;
        if (now == post) return;
        post = now;
    } else if (row == tt::DeskRow::DRIVE) {
        if (step) return;
        int&      drive = tt::strip_drive(p, bus);
        const int now   = reset ? 0 : std::clamp(drive + by, 0, 255);
        if (now == drive) return;
        drive = now;
    } else {
        const int k = row == tt::DeskRow::FADER ? tt::KNOB_COUNT : static_cast<int>(row);
        const tt::StripTurned turned = tt::turn_strip(p, bus, k, by, reset, step);
        if (!turned.refused.empty()) set_status(s_, turned.refused, false);
        if (!turned.changed) return;
    }
    host_.push_globals();   // the EQ presets go with it
    mark_modified();
}

// PRE or POST for every track of `tracks`, pushed to the engine as a mute is.
void TabletopController::tabletop_set_send(unsigned tracks, bool post) {
    Project& p       = host_.edit_project();
    bool     changed = false;
    for (int i = 0; i < tt::INPUTS; ++i)
        if ((tracks >> i & 1) && songcore::track_send_post(p, i) != post) {
            songcore::set_track_send_post(p, i, post);
            changed = true;
        }
    if (!changed) return;
    host_.push_globals();
    mark_modified();
}

void TabletopController::tabletop_desk_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    // R with left or right leaves either mixer for a device, as it steps between devices on a panel.
    if ((g == Gesture::R_LEFT || g == Gesture::R_RIGHT) && t.rig.count > 0) {
        tabletop_device(g == Gesture::R_LEFT ? -1 : +1);
        t.screen = tt::Screen::DEVICE;
        return;
    }
    // LIVE 4's returns are DESK 8's page of them.
    if (t.live() && !tt::on_returns_page(t.strip)) {
        tabletop_live_gesture(g);
        return;
    }
    const auto up_down = [&](int by) {
        t.deskRow = tt::is_mix_strip(t.strip)    ? tt::row_step(tt::DESK_MIX_ROWS, t.desk_row(), by)
                    : tt::on_returns_page(t.strip) ? tt::row_step(tt::DESK_RETURN_ROWS, t.desk_row(), by)
                                                   : tt::row_step(tt::DESK_ROWS, t.desk_row(), by);
    };
    const auto across = [&](int by) {
        t.strip = tt::strip_step(host_.project(), t.strip, by);
        // Off the returns' page, LIVE 4 goes on at its own: its MIX on the left, DRUMS on the right.
        if (t.live() && !tt::on_returns_page(t.strip)) {
            t.channel = by < 0 ? tt::LIVE_MIX : 0;
            t.strip   = 0;
        }
    };
    switch (g) {
        case Gesture::DPAD_LEFT:  across(-1); break;
        case Gesture::DPAD_RIGHT: across(+1); break;
        case Gesture::DPAD_UP:   up_down(-1); break;
        case Gesture::DPAD_DOWN: up_down(+1); break;

        case Gesture::A:
        case Gesture::A_A:
            if (t.desk_row() == tt::DeskRow::INSERT) {
                tabletop_open_insert();
            } else if (tt::is_mix_strip(t.strip) && t.desk_row() == tt::DeskRow::MUTE) {
                toggle_tape();
            } else if (t.desk_row() == tt::DeskRow::MUTE) {
                toggle_mute_solo(/*solo=*/false);
                on_r_combo_commit();   // not part of an R chord: nothing to take back
            } else if (t.desk_row() == tt::DeskRow::SEND && t.strip < tt::STRIPS) {
                tabletop_set_send(1u << t.strip_track(), !songcore::track_send_post(host_.project(), t.strip_track()));
            } else if (t.strip >= tt::STRIPS) {
                const tt::DeskRow row = t.desk_row();   // A presses the switches: PRE / POST and the EQ's points
                if (row == tt::DeskRow::SEND || row == tt::DeskRow::HI || row == tt::DeskRow::MID ||
                    row == tt::DeskRow::LOW)
                    tabletop_return_turn(0, false, /*step=*/true);
            } else if (static_cast<int>(t.desk_row()) < tt::KNOB_COUNT && tt::is_eq_knob(tt::desk_knob(t.desk_row()))) {
                tabletop_strip_knob(tt::strip_sounds(host_.project(), t.rig, t.strip_track()),
                                    tt::desk_knob(t.desk_row()), 0, false, /*together=*/false, /*step=*/true);
            }
            break;
        case Gesture::A_LEFT:  tabletop_desk_turn(-1, false); break;
        case Gesture::A_RIGHT: tabletop_desk_turn(+1, false); break;
        case Gesture::A_DOWN:  tabletop_desk_turn(-16, false); break;
        case Gesture::A_UP:    tabletop_desk_turn(+16, false); break;
        case Gesture::A_B:     tabletop_desk_turn(0, true); break;

        case Gesture::B:
        case Gesture::R_UP:
            t.screen = t.deskFrom;
            break;
        default: tabletop_common(g); break;
    }
}

// ─── LIVE 4 ──────────────────────────────────────────────────────────────────────────────────────

// Another mixer in the place of the one on the table. The mixer's filters come off with it.
void TabletopController::tabletop_place_mixer(tt::MixerKind kind) {
    tt::State& t = s_.tabletop;
    if (t.rig.mixer == kind) {
        set_status(s_, "ALREADY ON THE TABLE", false);
        return;
    }
    for (const int id : tt::release_filters(host_.edit_project(), t.rig)) host_.push_instrument(id);
    if (tt::release_drives(host_.edit_project(), t.rig)) {
        host_.push_globals();
        mark_modified();
    }
    t.rig.mixer = kind;
    t.held      = -1;
    t.jack      = 0;
    t.screen    = tt::Screen::TABLE;
    t.cell      = t.rig.count + tt::seq_count(t.rig);
    tabletop_save_layout();
}

// The knob or fader under LIVE 4's cursor: `by` up or down, or back to its default.
void TabletopController::tabletop_live_turn(int by, bool reset) {
    tt::State& t = s_.tabletop;
    if (t.on_insert_row()) {
        if (reset) tabletop_take_insert();
        return;
    }
    Project& p = host_.edit_project();

    if (t.channel == tt::LIVE_MIX) {
        int* value = nullptr;
        int  def   = 0;
        switch (t.mixRow) {
            case tt::MixRow::TYPE: {
                const int now = reset ? 0 : 1 - std::clamp(p.masterBusFx, 0, 1);
                if (now == p.masterBusFx) return;
                p.masterBusFx = now;
                break;
            }
            case tt::MixRow::DEPTH: value = p.masterBusFx == 0 ? &p.ottDepth : &p.dustDepth; break;
            case tt::MixRow::ECHO:  value = &p.delay.feedback; def = ::kDelayPresets[0].cells.feedback; break;
            case tt::MixRow::FADER: value = &p.masterVolume; def = 0xFF; break;
            case tt::MixRow::DRIVE: value = &p.masterDrive; break;
            case tt::MixRow::TAPE:  return;   // a button: nothing to turn
            case tt::MixRow::INSERT: return;   // above
        }
        if (value) {
            const int now = reset ? def : std::clamp(*value + by, 0, 255);
            if (now == *value) return;
            *value = now;
        }
        host_.push_globals();
        mark_modified();
        return;
    }

    const unsigned tracks = tt::channel_tracks(p, t.rig, t.channel);
    switch (t.liveRow) {
        case tt::LiveRow::DRIVE: {
            if (tracks == 0) {
                set_status(s_, "NO SOUND HERE", false);
                return;
            }
            int&      knob = t.rig.drive[t.channel];
            const int now  = reset ? 0 : std::clamp(knob + by, 0, 255);
            if (now == knob) return;
            knob = now;
            tabletop_save_layout();   // and into the channel's tracks
            mark_modified();
            break;
        }
        case tt::LiveRow::FILTER: {
            int&      knob = t.rig.filter[t.channel];
            const int now  = reset ? tt::FILTER_MID : tt::filter_turn(knob, by);
            if (now == knob) return;
            const std::vector<int> ids = tt::channel_instruments(p, t.rig, t.channel);
            if (now != tt::FILTER_MID && tt::knob_sounds(p, ids, tt::StripKnob::FILTER).empty()) {
                set_status(s_, ids.empty() ? "NO SOUND HERE" : "NOT ON MIDI OUT", false);
                return;
            }
            knob = now;
            const std::vector<int> changed = tt::apply_filters(p, t.rig);
            for (const int id : changed) host_.push_instrument(id);
            tabletop_save_layout();
            if (!changed.empty()) mark_modified();
            break;
        }
        case tt::LiveRow::TRIM:
        case tt::LiveRow::HI:
        case tt::LiveRow::MID:
        case tt::LiveRow::LOW:
        case tt::LiveRow::REV:
        case tt::LiveRow::DEL:
            tabletop_strip_knob(tt::channel_instruments(p, t.rig, t.channel), tt::live_knob(t.liveRow), by, reset,
                                /*together=*/false);
            break;
        case tt::LiveRow::FADER: {
            if (tracks == 0) {
                set_status(s_, "NO SOUND HERE", false);
                return;
            }
            const int was = tt::group_level(p, tracks);
            const int now = reset ? 0xFF : std::clamp(was + by, 0, 255);
            if (now == was) return;
            tt::set_group_level(p, tracks, now, t.groupFader);
            host_.push_globals();
            mark_modified();
            break;
        }
        case tt::LiveRow::SEND:
            if (reset) tabletop_set_send(tracks, /*post=*/true);
            break;
        case tt::LiveRow::MUTE:
        case tt::LiveRow::INSERT: break;
    }
}

void TabletopController::tabletop_live_gesture(Gesture g) {
    tt::State& t   = s_.tabletop;
    const bool mix = t.channel == tt::LIVE_MIX;
    const auto up_down = [&](int by) {
        if (mix) t.mixRow = tt::row_step(tt::LIVE_MIX_ROWS, t.mixRow, by);
        else t.liveRow = tt::row_step(tt::LIVE_ROWS, t.liveRow, by);
    };
    switch (g) {
        // The channels and MIX, then the page of the returns.
        case Gesture::DPAD_LEFT:
            if (t.channel == 0) t.strip = tt::STRIP_MIX_RETURNS;
            else --t.channel;
            break;
        case Gesture::DPAD_RIGHT:
            if (t.channel == tt::LIVE_MIX) t.strip = tt::STRIP_RETURN;
            else ++t.channel;
            break;
        case Gesture::DPAD_UP:    up_down(-1); break;
        case Gesture::DPAD_DOWN:  up_down(+1); break;

        case Gesture::A:
        case Gesture::A_A:
            if (t.on_insert_row()) tabletop_open_insert();
            else if (mix && t.mixRow == tt::MixRow::TYPE) tabletop_live_turn(1, false);
            else if (mix && t.mixRow == tt::MixRow::TAPE) toggle_tape();
            else if (!mix && t.liveRow == tt::LiveRow::SEND) {
                // The whole group after the fader, or, when it all is, before it.
                const unsigned tracks = tt::channel_tracks(host_.project(), t.rig, t.channel);
                if (tracks == 0) set_status(s_, "NO SOUND HERE", false);
                else tabletop_set_send(tracks, tt::group_send(host_.project(), tracks) != tt::GroupSend::POST);
            }
            else if (!mix && static_cast<int>(t.liveRow) <= static_cast<int>(tt::LiveRow::LOW) &&
                     tt::is_eq_knob(tt::live_knob(t.liveRow))) {
                tabletop_strip_knob(tt::channel_instruments(host_.project(), t.rig, t.channel), tt::live_knob(t.liveRow),
                                    0, false, /*together=*/false, /*step=*/true);
            }
            else if (!mix && t.liveRow == tt::LiveRow::MUTE) {
                // The whole group off, or, when it all is, on.
                Project&       p      = host_.edit_project();
                const unsigned tracks = tt::channel_tracks(p, t.rig, t.channel);
                if (tracks == 0) {
                    set_status(s_, "NO SOUND HERE", false);
                    break;
                }
                bool all = true;
                for (int i = 0; i < tt::INPUTS; ++i)
                    if (tracks >> i & 1) all = all && p.tracks[static_cast<size_t>(i)].mute;
                for (int i = 0; i < tt::INPUTS; ++i)
                    if (tracks >> i & 1) p.tracks[static_cast<size_t>(i)].mute = !all;
                host_.push_globals();
            }
            break;
        case Gesture::A_LEFT:  tabletop_live_turn(-1, false); break;
        case Gesture::A_RIGHT: tabletop_live_turn(+1, false); break;
        case Gesture::A_DOWN:  tabletop_live_turn(-16, false); break;
        case Gesture::A_UP:    tabletop_live_turn(+16, false); break;
        case Gesture::A_B:     tabletop_live_turn(0, true); break;

        case Gesture::B:
        case Gesture::R_UP:
            t.screen = t.deskFrom;
            break;
        default: tabletop_common(g); break;
    }
}

// LIVE 4's cables: each track into one of its four channels.
void TabletopController::tabletop_live_cable_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    int        out[tt::INPUTS];
    const int  n = tt::cable_outputs(host_.project(), t.rig, out);
    t.jack       = std::clamp(t.jack, 0, std::max(n - 1, 0));

    // Plugs the track's cable into `channel`; -1 takes it back to the channel of its sound.
    const auto plug = [&](int channel) {
        const int track = t.held >= 0 ? t.held : out[t.jack];
        t.rig.channel[track] = channel == tt::home_channel(host_.project(), t.rig, track) ? -1 : channel;
        t.held = -1;
        // The filters follow the track to its new channel.
        const std::vector<int> changed = tt::apply_filters(host_.edit_project(), t.rig);
        for (const int id : changed) host_.push_instrument(id);
        tabletop_save_layout();
        if (!changed.empty()) mark_modified();
    };
    switch (g) {
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN: {
            const int by = g == Gesture::DPAD_UP ? -1 : 1;
            if (t.held >= 0) t.target = step_wrapping(t.target, by, tt::CHANNELS);
            else if (n > 0) t.jack = step_wrapping(t.jack, by, n);
            break;
        }
        case Gesture::A:
        case Gesture::A_A:
            if (n == 0) break;
            if (t.held >= 0) {
                plug(t.target);
            } else {
                t.held   = out[t.jack];
                t.target = std::max(tt::channel_of(host_.project(), t.rig, t.held), 0);
            }
            break;
        case Gesture::A_B:
            if (n > 0) plug(-1);
            break;
        case Gesture::B:
            if (t.held >= 0) t.held = -1;
            else tabletop_to_table();
            break;
        case Gesture::R_LEFT:
            t.held = -1;
            tabletop_to_table();
            break;
        case Gesture::R_DOWN:
            t.held = -1;
            tabletop_open_desk();
            break;
        case Gesture::R_UP:   tabletop_to_project(); break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

// ─── Length ──────────────────────────────────────────────────────────────────────────────────────

bool TabletopController::tabletop_length_fits(int track, int length) {
    int needs = 0;
    tt::LengthError e = tt::check_length(host_.project(), track, s_.tabletop.cursor().pattern, length,
                                         s_.tabletop.stash, needs);
    if (e == tt::LengthError::NONE && needs > tt::free_phrases(host_.project())) e = tt::LengthError::NO_PHRASE;
    if (e != tt::LengthError::NONE) set_status(s_, length_words(e), false);
    return e == tt::LengthError::NONE;
}

// The machine's pattern made `length` long: every track that has a chain in it, or its first track.
void TabletopController::tabletop_set_length(int length) {
    const tt::Device& d       = s_.tabletop.rig.device[s_.tabletop.device];
    const int         pattern = s_.tabletop.cursor().pattern;
    Project&          p       = host_.edit_project();
    length = std::clamp(length, 1, tt::ALL_STEPS);
    if (d.trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    int tracks[tt::MAX_DEVICE_TRACKS] = {}, count = 0;
    for (int i = 0; i < d.trackCount; ++i)
        if (songcore::chain_at(p, d.tracks[i], pattern) >= 0) tracks[count++] = d.tracks[i];
    if (count == 0 && length == tt::BLOCK) return;   // an empty pattern is 16 already
    if (count == 0) tracks[count++] = d.tracks[0];

    // All of them, or none.
    int needed = 0;
    for (int i = 0; i < count; ++i) {
        if (!tabletop_length_fits(tracks[i], length)) return;
        int needs = 0;
        tt::check_length(p, tracks[i], pattern, length, s_.tabletop.stash, needs);
        needed += needs;
    }
    if (needed > tt::free_phrases(p)) {
        set_status(s_, "NO FREE PHRASE", false);
        return;
    }
    for (int i = 0; i < count; ++i) tt::set_length(p, tracks[i], pattern, length, s_.tabletop.stash);
    for (int i = 0; i < count; ++i) host_.relength(tracks[i], pattern, length);
    mark_modified();
    tabletop_clamp_page(s_.tabletop.device);
}

// SWING on the PATTERN row: one place up or down the groove, A+B straight. A groove of the user's own
// counts as straight.
void TabletopController::tabletop_swing(int by, bool reset) {
    const tt::Device& d       = s_.tabletop.rig.device[s_.tabletop.device];
    const int         pattern = s_.tabletop.cursor().pattern;
    const int         now     = tt::device_swing(host_.project(), d, pattern);
    const int         next    = reset ? 0 : std::clamp(std::max(now, 0) + by, 0, tt::SWING_RUNGS - 1);
    if (next == now) return;
    switch (tt::set_device_swing(host_.edit_project(), d, pattern, next)) {
        case tt::SwingError::NONE:      mark_modified(); break;
        case tt::SwingError::NO_TRACK:  set_status(s_, "NO FREE TRACK", false); break;
        case tt::SwingError::STEP_FULL: set_status(s_, "STEP 1 FULL, NO FREE FX COLUMN", false); break;
        case tt::SwingError::NO_GROOVE: set_status(s_, "NO FREE GROOVE", false); break;
        case tt::SwingError::NO_PHRASE: set_status(s_, "NO FREE PHRASE", false); break;
    }
}

// CLK: the metronome of SETTINGS, on A. A with a direction is its level knob.
bool TabletopController::tabletop_click_gesture(Gesture g) {
    bool& on    = s_.settings.metronomeEnabled;
    int&  level = s_.settings.metronomeVolume;
    switch (g) {
        case Gesture::A:
        case Gesture::A_A:     on = !on; break;
        case Gesture::A_LEFT:  level = std::max(level - 1, 0); break;
        case Gesture::A_RIGHT: level = std::min(level + 1, 0xFF); break;
        case Gesture::A_DOWN:  level = std::max(level - 16, 0); break;
        case Gesture::A_UP:    level = std::min(level + 16, 0xFF); break;
        case Gesture::A_B:     level = SettingsValues{}.metronomeVolume; break;
        default:               return false;
    }
    char words[24];
    std::snprintf(words, sizeof words, "CLICK %s, LEVEL %02X", on ? "ON" : "OFF", level);
    set_status(s_, words, true);
    return true;
}

// ─── Patterns and the transport ──────────────────────────────────────────────────────────────────

void TabletopController::tabletop_all_show(int pattern) {
    for (tt::DeviceView& v : s_.tabletop.view) v.pattern = pattern;
    for (int i = 0; i < s_.tabletop.rig.count; ++i) tabletop_clamp_page(i);
}

// Puts `pattern` on the panel. While the song plays, the device's tracks queue it: it starts when
// their pattern ends, or at the next bar when it is already queued.
void TabletopController::tabletop_pattern(int pattern) {
    tt::DeviceView&   v = s_.tabletop.cursor();
    const tt::Device& d = s_.tabletop.rig.device[s_.tabletop.device];
    v.pattern = std::clamp(pattern, 0, tt::PATTERNS - 1);
    tabletop_clamp_page(s_.tabletop.device);
    // Stopped, the pattern is every panel's: START plays one SONG row.
    if (!host_.playing_song()) {
        tabletop_all_show(v.pattern);
        return;
    }
    if (d.trackCount == 0) return;
    host_.set_live_mode(true);
    const songcore::LiveSlot q    = host_.live_queue(d.tracks[0]);
    const bool               now  = q.armed() && !q.stop && q.targetRow == v.pattern;
    for (int i = 0; i < d.trackCount; ++i) host_.queue_live(d.tracks[i], v.pattern, now);
}

// L+START: every track goes to the pattern on the panel; stopped, it starts there.
void TabletopController::tabletop_queue_row() {
    const int pattern = s_.tabletop.cursor().pattern;
    tabletop_all_show(pattern);
    if (s_.tabletop.rec.armed && !s_.tabletop.rec.song) tabletop_record_cells();
    if (!host_.playing_song()) {
        if (host_.is_playing()) host_.stop();   // a chain or a phrase on its own
        host_.play_song_live(pattern, 0xFF);
        return;
    }
    host_.set_live_mode(true);
    host_.queue_live_row(pattern, live_row_armed(pattern));
}

// START: the pattern plays in LIVE mode, or everything stops.
void TabletopController::tabletop_start() {
    if (host_.is_playing()) {
        host_.stop();
        host_.set_live_mode(s_.tabletop.liveBefore);
        return;
    }
    const int pattern = s_.tabletop.cursor().pattern;
    tabletop_all_show(pattern);
    if (s_.tabletop.rec.armed && !s_.tabletop.rec.song) tabletop_record_cells();
    host_.play_song_live(pattern, 0xFF);
}

// ─── The screens' buttons ────────────────────────────────────────────────────────────────────────

// What every screen but the shelf does with the transport and the mutes.
bool TabletopController::tabletop_common(Gesture g) {
    switch (g) {
        case Gesture::START:   tabletop_start(); return true;
        case Gesture::L_START: tabletop_queue_row(); return true;
        case Gesture::SELECT:  s_.helpFull = true; return true;
        case Gesture::R_A:     toggle_mute_solo(/*solo=*/true); return true;
        case Gesture::R_B:     toggle_mute_solo(/*solo=*/false); return true;
        case Gesture::L_R:     restore_full_playback(); return true;
        default:               return false;
    }
}

// ─── The macro knobs ─────────────────────────────────────────────────────────────────────────────

// The first turn makes the instrument, as a knob's does.
void TabletopController::tabletop_macro_turn(int device, int macro, int by, bool reset) {
    tabletop_recall(device);
    tt::Macro& m = s_.tabletop.rig.device[device].macro[macro];
    if (m.count == 0) {
        set_status(s_, "NO KNOB IN M" + std::to_string(macro + 1), false);
        return;
    }
    const int now = reset ? 0 : std::clamp(m.value + by, 0, 255);
    if (now == m.value) return;
    const int id = tabletop_instrument(device);
    if (id < 0) return;
    m.value = now;
    tabletop_record_tick();
    const bool editing = s_.tabletop.editing_lane() && device == s_.tabletop.device;
    if (editing || tabletop_lane_records(device)) {   // each knob it moves goes on a step of the lane
        const tt::DeviceKind kind = s_.tabletop.rig.device[device].kind;
        songcore::Instrument moved = host_.project().instruments[static_cast<size_t>(id)];
        tt::apply_macro(moved, kind, m);
        for (int i = 0; i < m.count; ++i) {
            const int knob = m.target[i].knob, to = tt::knob_at(moved, kind, knob).value;
            if (editing) tabletop_lane_turn(s_.tabletop.laneEdit, knob, 0, false, to);
            else tabletop_lane_play(knob, 0, false, to);
        }
        tabletop_save_layout();
        return;
    }
    tabletop_used(device);
    tt::apply_macro(host_.edit_project().instruments[static_cast<size_t>(id)], s_.tabletop.rig.device[device].kind, m);
    host_.push_instrument(id);
    tabletop_save_layout();
    mark_modified();
}

// The macro's screen: its knob, the knobs it moves with their FROM and TO, and ADD.
void TabletopController::tabletop_macro_gesture(Gesture g) {
    tt::State&        t     = s_.tabletop;
    tabletop_used(t.device);   // the macro knobs are part of what it keeps
    tt::Device&       d     = t.rig.device[t.device];
    const int         which = t.cursor().macro;
    tt::Macro&        m     = d.macro[which];
    const int         rows  = 1 + m.count + (m.count < tt::MACRO_KNOBS_MOST ? 1 : 0);
    t.macroRow              = std::clamp(t.macroRow, 0, rows - 1);
    const bool onTarget     = t.macroRow >= 1 && t.macroRow <= m.count;

    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? host_.project().instruments[static_cast<size_t>(d.instrument)] : fresh;
    // The next knob from `from`, `by` up or down, that no other target of the macro has; -1: none.
    const auto unused = [&](int from, int by) {
        const int count = tt::knob_count(d.kind);
        for (int i = 0, k = from; i < count; ++i, k = step_wrapping(k, by, count)) {
            bool had = false;
            for (int n = 0; n < m.count; ++n) had = had || (n != t.macroRow - 1 && m.target[n].knob == k);
            if (!had) return k;
        }
        return -1;
    };
    // A knob joins standing where it is, so it moves only when the macro is turned.
    const auto joined = [&](int knob) {
        const tt::Knob k = tt::knob_at(ins, d.kind, knob);
        return tt::MacroTarget{knob, std::max(k.value, tt::knob_low(k)), k.value >= k.top ? tt::knob_low(k) : k.top};
    };
    const auto turn = [&](int small, int big) {
        if (t.macroRow == 0) {
            tabletop_macro_turn(t.device, which, big ? big * 16 : small, /*reset=*/false);
            return;
        }
        if (!onTarget) return;
        tt::MacroTarget& target = m.target[t.macroRow - 1];
        if (t.macroCol == 0) {
            const int by   = small + big > 0 ? 1 : -1;
            const int next = unused(step_wrapping(target.knob, by, tt::knob_count(d.kind)), by);
            if (next < 0 || next == target.knob) return;
            target = joined(next);
        } else {
            const tt::Knob k     = tt::knob_at(ins, d.kind, target.knob);
            int&           value = t.macroCol == 1 ? target.from : target.to;
            const int      now   = std::clamp(value + (big ? big * 16 : small), tt::knob_low(k), k.top);
            if (now == value) return;
            value = now;
        }
        tabletop_save_layout();
    };

    switch (g) {
        case Gesture::DPAD_UP:    t.macroRow = step_wrapping(t.macroRow, -1, rows); break;
        case Gesture::DPAD_DOWN:  t.macroRow = step_wrapping(t.macroRow, +1, rows); break;
        case Gesture::DPAD_LEFT:  if (onTarget) t.macroCol = step_wrapping(t.macroCol, -1, 3); break;
        case Gesture::DPAD_RIGHT: if (onTarget) t.macroCol = step_wrapping(t.macroCol, +1, 3); break;
        case Gesture::A:
        case Gesture::A_A:
            if (t.macroRow <= m.count) {
                tabletop_hear();
                break;
            }
            {   // ADD: the knob the panel's cursor is on, or the next one the macro does not have
                const int knob = unused(t.cursor().knob, +1);
                if (knob < 0) {
                    set_status(s_, "NO MORE KNOBS", false);
                    break;
                }
                m.target[m.count++] = joined(knob);
                t.macroCol          = 0;
                tabletop_save_layout();
            }
            break;
        case Gesture::A_LEFT:  turn(-1, 0); break;
        case Gesture::A_RIGHT: turn(+1, 0); break;
        case Gesture::A_DOWN:  turn(0, -1); break;
        case Gesture::A_UP:    turn(0, +1); break;
        case Gesture::A_B:
            if (t.macroRow == 0) {
                if (m.count > 0) tabletop_macro_turn(t.device, which, 0, /*reset=*/true);
            } else if (onTarget) {   // the knob stays where it is
                for (int i = t.macroRow - 1; i + 1 < m.count; ++i) m.target[i] = m.target[i + 1];
                m.target[--m.count] = tt::MacroTarget{};
                tabletop_save_layout();
            }
            break;
        case Gesture::A_START: tabletop_hear(); break;
        case Gesture::R_LEFT:
        case Gesture::R_RIGHT:
            t.cursor().macro = step_wrapping(which, g == Gesture::R_LEFT ? -1 : 1, tt::MACROS);
            t.macroRow       = 0;
            break;
        case Gesture::R_DOWN: tabletop_open_desk(); break;
        case Gesture::R_UP:
        case Gesture::B:      t.screen = tt::Screen::DEVICE; break;
        default:              tabletop_common(g); break;
    }
}

void TabletopController::tabletop_table_gesture(Gesture g) {
    tt::State& t     = s_.tabletop;
    const int  count = tt::table_count(t.rig);
    const auto onto  = [&](int cell) {
        t.cell = cell;
        if (cell < t.rig.count) t.device = cell;
    };
    switch (g) {
        case Gesture::DPAD_LEFT:  onto(step_wrapping(t.cell, -1, count)); break;
        case Gesture::DPAD_RIGHT: onto(step_wrapping(t.cell, +1, count)); break;
        case Gesture::DPAD_UP:
            if (t.cell >= tt::TABLE_COLUMNS) onto(t.cell - tt::TABLE_COLUMNS);
            break;
        case Gesture::DPAD_DOWN:
            if (t.cell + tt::TABLE_COLUMNS < count) onto(t.cell + tt::TABLE_COLUMNS);
            break;
        case Gesture::A:
        case Gesture::A_A:
            switch (tt::table_item(t.rig, t.cell)) {
                case tt::Item::DEVICE:
                    t.device = t.cell;
                    t.screen = tt::Screen::DEVICE;
                    tabletop_clamp_page(t.device);
                    break;
                case tt::Item::SEQ:
                    t.seq    = static_cast<int>(tt::table_seq(t.rig, t.cell));
                    t.screen = tt::Screen::SEQ;
                    tabletop_seq_sync();
                    break;
                case tt::Item::MIXER: tabletop_open_desk(); break;
                case tt::Item::ADD:
                    t.screen = tt::Screen::SHELF;
                    t.boxFor = -1;
                    t.insertFor = -1;
                    break;
            }
            break;
        case Gesture::A_B:    tabletop_remove(); break;
        case Gesture::R_RIGHT:
            t.screen    = tt::Screen::CABLES;
            t.cablePage = 0;
            t.held      = -1;
            t.midiHeld  = -1;
            break;
        case Gesture::R_LEFT: t.screen = tt::Screen::RACK; break;
        case Gesture::R_DOWN: tabletop_open_desk(); break;
        case Gesture::R_UP:   tabletop_to_project(); break;
        case Gesture::B:
            if (s_.caps.tabletopOnly) tabletop_to_project();   // R+down comes back, as the map says
            else close_tabletop();
            break;
        default:              tabletop_common(g); break;
    }
}

void TabletopController::tabletop_shelf_gesture(Gesture g) {
    tt::State&     t = s_.tabletop;
    tt::DeviceKind list[tt::KIND_COUNT];
    tt::shelf_list(t.tab, s_.caps.midi, list);
    const int n = tt::shelf_count(t.tab, s_.caps.midi);
    if (t.insertFor >= 0) {   // opened for an insert jack: the boxes that go in one, no tabs
        switch (g) {
            case Gesture::DPAD_UP:   t.item = step_wrapping(t.item, -1, songcore::INSERT_TYPE_LAST); break;
            case Gesture::DPAD_DOWN: t.item = step_wrapping(t.item, +1, songcore::INSERT_TYPE_LAST); break;
            case Gesture::A:
            case Gesture::A_A:    tabletop_fit_insert(songcore::INSERT_COMP + t.item); break;
            case Gesture::B:
                t.insertFor = -1;
                t.screen    = tt::Screen::DESK;
                break;
            case Gesture::START:  tabletop_start(); break;
            case Gesture::SELECT: s_.helpFull = true; break;
            default:              break;
        }
        return;
    }
    switch (g) {
        case Gesture::DPAD_UP:   t.item = step_wrapping(t.item, -1, n); break;
        case Gesture::DPAD_DOWN: t.item = step_wrapping(t.item, +1, n); break;
        case Gesture::DPAD_LEFT:
        case Gesture::DPAD_RIGHT:
            t.tab  = step_wrapping(t.tab, g == Gesture::DPAD_LEFT ? -1 : 1, tt::SHELF_KINDS);
            t.item = 0;
            break;
        case Gesture::A:
        case Gesture::A_A:
            if (t.tab == tt::SHELF_BOXES) tabletop_place_box(tt::BOX_TYPE[std::min(t.item, n - 1)]);
            else if (t.tab == tt::SHELF_MIXERS) tabletop_place_mixer(static_cast<tt::MixerKind>(std::min(t.item, n - 1)));
            else if (t.tab == tt::SHELF_SEQS) tabletop_place_seq(static_cast<tt::SeqKind>(std::min(t.item, n - 1)));
            else tabletop_place(list[std::min(t.item, n - 1)]);
            break;
        case Gesture::B:
            t.screen = t.boxFor >= 0 ? tt::Screen::RACK : tt::Screen::TABLE;
            t.boxFor = -1;
            break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

// The cables from the tracks into the mixer. A takes one up and plugs it in elsewhere.
void TabletopController::tabletop_cable_gesture(Gesture g) {
    tt::State& t = s_.tabletop;
    if ((g == Gesture::DPAD_LEFT || g == Gesture::DPAD_RIGHT) && t.held < 0 && t.midiHeld < 0) {
        t.cablePage = 1 - t.cablePage;
        return;
    }
    if (t.cablePage == 1) {
        tabletop_midi_gesture(g);
        return;
    }
    if (t.live()) {
        tabletop_live_cable_gesture(g);
        return;
    }
    switch (g) {
        case Gesture::DPAD_UP:   t.jack = step_wrapping(t.jack, -1, tt::INPUTS); break;
        case Gesture::DPAD_DOWN: t.jack = step_wrapping(t.jack, +1, tt::INPUTS); break;
        case Gesture::A:
        case Gesture::A_A:
            if (t.held < 0) {
                t.held = t.jack;
            } else {
                tt::move_cable(t.rig, t.held, t.jack);
                t.held = -1;
                tabletop_save_layout();
            }
            break;
        // The cable here, or the one in the hand, back to its own input.
        case Gesture::A_B: {
            const int at = t.held >= 0 ? t.held : t.jack;
            tt::move_cable(t.rig, at, t.rig.input[at]);
            t.held = -1;
            tabletop_save_layout();
            break;
        }
        case Gesture::B:
            if (t.held >= 0) t.held = -1;
            else tabletop_to_table();
            break;
        case Gesture::R_LEFT:
            t.held = -1;
            tabletop_to_table();
            break;
        case Gesture::R_DOWN:
            t.held = -1;
            tabletop_open_desk();
            break;
        case Gesture::R_UP:   tabletop_to_project(); break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

// The MIDI cables, from a sequencer's parts to the synths. A takes a part's cable and plugs it in.
void TabletopController::tabletop_midi_gesture(Gesture g) {
    tt::State&  t = s_.tabletop;
    tt::PartRef parts[tt::SEQ_KINDS * tt::MAX_PARTS];
    int         targets[tt::MAX_DEVICES];
    const int   n = tt::part_list(t.rig, parts), m = tt::midi_targets(t.rig, targets);
    t.plug = std::clamp(t.plug, 0, std::max(n - 1, 0));

    // Plugs the cable of the part under the cursor, or in the hand, into `device`.
    const auto plug = [&](int device) {
        const tt::PartRef& at = parts[t.midiHeld >= 0 ? t.midiHeld : t.plug];
        tt::cable_part(t.rig, at.seq, at.part, device);
        t.midiHeld = -1;
        tabletop_save_layout();
    };
    const auto fits = [&](int part, int device) {
        return tt::seq_takes(parts[part].seq, t.rig.device[device].kind);
    };
    switch (g) {
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN: {
            const int by = g == Gesture::DPAD_UP ? -1 : 1;
            if (t.midiHeld >= 0)
                for (int i = 0; i < m; ++i) {
                    t.target = step_wrapping(t.target, by, m);
                    if (fits(t.midiHeld, targets[t.target])) break;
                }
            else if (n > 0) t.plug = step_wrapping(t.plug, by, n);
            break;
        }
        case Gesture::A:
        case Gesture::A_A: {
            if (n == 0) break;
            if (t.midiHeld >= 0) {
                plug(targets[std::min(t.target, m - 1)]);
                break;
            }
            int first = 0;
            while (first < m && !fits(t.plug, targets[first])) ++first;
            if (first == m) {
                set_status(s_, parts[t.plug].seq == tt::SeqKind::ORBIT ? "NO DRUM MACHINE ON THE TABLE"
                                                                       : "NO SYNTH ON THE TABLE", false);
                break;
            }
            t.midiHeld = t.plug;
            t.target   = first;
            const int device = t.rig.seq[static_cast<int>(parts[t.plug].seq)].part[parts[t.plug].part];
            for (int i = 0; i < m; ++i)
                if (targets[i] == device) t.target = i;
            break;
        }
        case Gesture::A_B:
            if (n > 0) plug(-1);
            break;
        case Gesture::B:
            if (t.midiHeld >= 0) t.midiHeld = -1;
            else tabletop_to_table();
            break;
        case Gesture::R_LEFT:
            t.midiHeld = -1;
            tabletop_to_table();
            break;
        case Gesture::R_DOWN:
            t.midiHeld = -1;
            tabletop_open_desk();
            break;
        case Gesture::R_UP:   tabletop_to_project(); break;
        case Gesture::START:  tabletop_start(); break;
        case Gesture::SELECT: s_.helpFull = true; break;
        default:              break;
    }
}

// ─── The sequencers ──────────────────────────────────────────────────────────────────────────────

// The note of KNOB ROW's knob on the step under the cursor, whether the step is on or off.
int TabletopController::tabletop_knob_at() {
    tt::State&           t = s_.tabletop;
    const tt::Device&    d = t.rig.device[t.device];
    const int            kept = t.knobNote[t.cursor().pattern][t.cursor().at()];
    if (const songcore::PhraseStep* own = tabletop_own_note()) return songcore::note_to_midi(own->note);
    return kept > 0 ? kept - 1 : tt::kind_def(d.kind).note;
}

// KNOB ROW's A: the step on with its knob's note, or off, and the knob keeps the note.
void TabletopController::tabletop_knob_gate() {
    tt::State& t    = s_.tabletop;
    const int  note = tabletop_knob_at();
    t.knobNote[t.cursor().pattern][t.cursor().at()] = note + 1;
    t.cursor().note = note;
    tabletop_seq_note();
}

// And its knob: `by` semitones, or back to the note a new step takes.
void TabletopController::tabletop_knob_note(int by, bool reset) {
    tt::State&   t    = s_.tabletop;
    const int    was  = tabletop_knob_at();
    const int    def  = tt::kind_def(t.rig.device[t.device].kind).note;
    const int    now  = reset ? def : std::clamp(was + by, tt::LOW_NOTE, tt::HIGH_NOTE);
    int&         kept = t.knobNote[t.cursor().pattern][t.cursor().at()];
    if (tabletop_own_note()) {
        tabletop_pitch(now - was);
        kept = now + 1;
        return;
    }
    // Off: only the knob turns, and the note is heard.
    kept            = now + 1;
    t.cursor().note = now;
    // A device with no sound yet stays without one: turning a knob writes nothing.
    if (now != was && !host_.is_playing() && t.rig.device[t.device].instrument >= 0) tabletop_hear();
}

// A: the step's note off, with its gate, shift and chance, else a note on it.
void TabletopController::tabletop_seq_note() {
    songcore::PhraseStep* own = tabletop_own_note();
    if (!own) {
        tabletop_note();
        return;
    }
    const tt::Device&     d = s_.tabletop.rig.device[s_.tabletop.device];
    tt::DeviceView&       v = s_.tabletop.cursor();
    Project&              p = host_.edit_project();
    const int off = tt::off_row(p, d.tracks[0], v.pattern, v.at(), tt::pattern_length(p, d, v.pattern));
    if (off >= 0) tt::make_step(p, d.tracks[0], v.pattern, off)->note = songcore::Note::EMPTY();
    tt::set_chance(*own, tt::CHANCE_ALL);
    tt::clear_fx(*own, songcore::FX_KILL);
    tt::clear_fx(*own, songcore::FX_LAT);
    tt::clear_fx(*own, songcore::FX_CHD);
    v.note          = songcore::note_to_midi(own->note);   // A again brings it back
    own->note       = songcore::Note::EMPTY();
    own->instrument = 0;
    own->volume     = songcore::PhraseStep{}.volume;
    if (tabletop_rests()) tt::rest_at(p, d.tracks[0], v.pattern, v.at(), tt::pattern_length(p, d, v.pattern));
    mark_modified();
}

// A knob of QUADKEY: `by` presses up or down on the step under the cursor, or back to its default.
void TabletopController::tabletop_step_knob(tt::StepKnob knob, int by, bool reset) {
    songcore::PhraseStep* step = tabletop_own_note();
    if (!step) {
        set_status(s_, "NO NOTE ON THIS STEP", false);
        return;
    }
    const tt::Device&      d = s_.tabletop.rig.device[s_.tabletop.device];
    const tt::DeviceView&  v = s_.tabletop.cursor();
    Project&               p = host_.edit_project();
    const songcore::PhraseStep before = *step;
    switch (knob) {
        case tt::StepKnob::PITCH:
            // By a semitone or an octave.
            if (reset) tabletop_pitch(tt::kind_def(d.kind).note - songcore::note_to_midi(step->note));
            else tabletop_pitch(by == 16 ? 12 : by == -16 ? -12 : by);
            return;
        case tt::StepKnob::GATE: {
            const int track = d.tracks[0], length = tt::pattern_length(p, d, v.pattern);
            const int steps = tt::gate_steps(p, track, v.pattern, v.at(), length);
            const int was   = tt::gate_of(p, track, v.pattern, v.at(), length);
            // A new note's gate: one step where a rest is silent, else HOLD.
            int       now   = !reset ? was : tabletop_rests() && steps > 0 ? tt::STEP_TICS : tt::GATE_HOLD;
            for (int i = 0; !reset && i < (by < -1 || by > 1 ? 4 : 1); ++i) now = tt::gate_next(now, by, steps);
            if (now == was) return;
            if (!tt::set_gate(p, track, v.pattern, v.at(), length, now))
                set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
            else mark_modified();
            return;
        }
        case tt::StepKnob::VEL: {
            songcore::PhraseStep fresh;
            songcore::new_note_volume(p.instruments[static_cast<size_t>(d.instrument)], fresh);
            step->volume = reset ? fresh.volume : std::clamp(step->volume + by, 0, 0x7F);
            break;
        }
        case tt::StepKnob::SHIFT: {
            const int was = tt::shift_of(*step);
            const int now = reset ? 0 : std::clamp(was + by, 0, std::max(was, tt::STEP_TICS - 1));
            if (now == was) return;
            if (!tt::set_shift(*step, now)) set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
            break;
        }
        case tt::StepKnob::CHANCE: {
            const int was = tt::chance_of(*step);
            const int now = reset ? tt::CHANCE_ALL : std::clamp(was + by, 0, tt::CHANCE_ALL);
            if (now == was) return;
            if (!tt::set_chance(*step, now)) set_status(s_, "FX1 IS TAKEN", false);
            break;
        }
    }
    if (step->volume != before.volume || step->fx != before.fx) mark_modified();
}

// MINIKEY's knobs: TYPE, the gate, and the settings of the arpeggio.
void TabletopController::tabletop_mini_knob(int by, bool reset) {
    tt::State&         t    = s_.tabletop;
    const tt::MiniKnob knob = static_cast<tt::MiniKnob>(t.seqView[t.seq].knob);
    if (knob == tt::MiniKnob::TYPE) {
        t.arp = !reset && !t.arp;
        return;
    }
    if (!t.arp) {   // the step's own gate
        if (knob == tt::MiniKnob::GATE) tabletop_step_knob(tt::StepKnob::GATE, by, reset);
        return;
    }
    songcore::ArpSettings&      s = t.chord;
    const songcore::ArpSettings def = tt::mini_arp();
    switch (knob) {
        case tt::MiniKnob::MODE: {
            int at = 0;
            while (at < tt::ARP_MODE_COUNT - 1 && tt::ARP_MODE[at] != s.smType) ++at;
            s.smType = reset ? def.smType : tt::ARP_MODE[std::clamp(at + by, 0, tt::ARP_MODE_COUNT - 1)];
            break;
        }
        case tt::MiniKnob::DIVIDE: {
            constexpr int rates = static_cast<int>(std::size(songcore::ARP_SUMMIT_RATES));
            int           at    = 0;
            while (at < rates - 1 && songcore::ARP_SUMMIT_RATES[at] != s.smRate) ++at;
            s.smRate = reset ? def.smRate : songcore::ARP_SUMMIT_RATES[std::clamp(at + by, 0, rates - 1)];
            break;
        }
        case tt::MiniKnob::GATE:  s.smGate = reset ? def.smGate : std::clamp(s.smGate + by, 1, 127); break;
        case tt::MiniKnob::SWING: s.smSwing = reset ? def.smSwing : std::clamp(s.smSwing + by, 20, 80); break;
        case tt::MiniKnob::OCT:   s.smOctaves = reset ? def.smOctaves : std::clamp(s.smOctaves + by, 1, 6); break;
        case tt::MiniKnob::TYPE:  break;
    }
}

// A on a key. Stepping, the note goes on the step and the cursor moves on; arpeggiating, the key joins
// the chord or leaves it. On WRITE, the arpeggio is written.
void TabletopController::tabletop_mini_key() {
    tt::State&      t   = s_.tabletop;
    const int       key = t.seqView[t.seq].key;
    tt::Device&     d   = t.rig.device[t.device];
    tt::DeviceView& v   = t.cursor();
    if (t.arp && key == tt::KEY_WRITE) {
        tabletop_arp_write(/*confirmed=*/false);
        return;
    }
    const int midi = std::clamp((t.octave + 1) * 12 + key, tt::LOW_NOTE, tt::HIGH_NOTE);
    if (t.arp) {
        std::array<int, songcore::ARP_NOTES>& notes = t.chord.notes;
        const auto had = std::find(notes.begin(), notes.end(), midi);
        if (had != notes.end()) {   // the others close up: ORDER is the order they were pressed
            std::copy(had + 1, notes.end(), had);
            notes.back() = -1;
            return;
        }
        const auto room = std::find(notes.begin(), notes.end(), -1);
        if (room == notes.end()) {
            set_status(s_, "8 KEYS AT MOST", false);
            return;
        }
        *room = midi;
        // Heard when the synth has its instrument: a key makes none.
        if (d.instrument >= 0 && !host_.is_playing()) {
            const int  track = tabletop_track();
            const bool cell  = track >= 0 && songcore::chain_at(host_.project(), track, v.pattern) >= 0;
            host_.set_preview_track(cell ? track : -1);
            host_.preview_note(d.instrument, songcore::note_from_midi(midi), /*durationFrames=*/0);
        }
        return;
    }
    tt::Recorder& r = t.rec;
    if (r.armed && !r.song && host_.playing_song()) {
        // Live record: the key sounds, and its note goes to the nearest step.
        const int id = tabletop_instrument();
        if (id >= 0) {
            host_.set_preview_track(tabletop_track());
            host_.preview_note(id, songcore::note_from_midi(midi), /*durationFrames=*/0);
        }
        tabletop_record_hit(midi, -1, -1, /*advance=*/false);
        return;
    }
    const tt::Snapshot before = tt::snapshot(host_.project());
    if (songcore::PhraseStep* own = tabletop_own_note()) {
        v.note = midi;
        if (songcore::note_to_midi(own->note) != midi) {
            own->note = songcore::note_from_midi(midi);
            mark_modified();
            if (!host_.is_playing()) tabletop_hear();
        }
    } else {
        const int was = v.note;
        v.note        = midi;
        tabletop_note();
        if (!tabletop_own_note()) {   // refused: the status line says why
            v.note = was;
            return;
        }
    }
    if (r.armed && !r.song) {
        tabletop_record_add(before, /*note=*/true);
        tabletop_record_advance();
        return;
    }
    // A HOP on the first row leaves a pattern of no steps: there is nowhere to move on to.
    const int length = std::max(tt::pattern_length(host_.project(), d, v.pattern), 1);
    const int next   = (v.at() + 1) % length;
    v.page           = next / tt::BLOCK;
    v.step           = next % tt::BLOCK;
}

// WRITE: the arpeggio of the chord on the 16 steps of the page, as far as the pattern goes. It writes
// over its own notes after asking, and not at all over another sound or another command.
void TabletopController::tabletop_arp_write(bool confirmed) {
    tt::State&      t = s_.tabletop;
    tt::Device&     d = t.rig.device[t.device];
    tt::DeviceView& v = t.cursor();
    if (d.trackCount == 0) {
        set_status(s_, "NO FREE TRACK", false);
        return;
    }
    if (!songcore::arp_has_notes(t.chord)) {
        set_status(s_, "PRESS A KEY FIRST", false);
        return;
    }
    const Project& p  = host_.project();
    const int      id = d.instrument >= 0 ? d.instrument : tt::free_instrument(p, t.rig);
    if (id < 0) {
        set_status(s_, "NO FREE INSTRUMENT", false);
        return;
    }
    const songcore::ArpResult r = tt::mini_write(
        t.chord, id, d.instrument >= 0 ? p.instruments[static_cast<size_t>(id)].instrumentType
                                       : tt::kind_def(d.kind).type, v.page);
    if (r.error) {
        set_status(s_, r.error, false);
        return;
    }
    const int track = d.tracks[0];
    const int first = v.page * tt::BLOCK;
    const int rows  = std::min(tt::BLOCK, tt::pattern_length(p, d, v.pattern) - first);
    bool      holds = false;
    if (rows <= 0) {
        set_status(s_, "STEP IS PAST THE END", false);
        return;
    }
    for (int row = 0; row < rows; ++row) {
        const songcore::PhraseStep* has = tt::find_step(p, track, v.pattern, first + row);
        if (!has) continue;
        // SWING's GRV, on step 1, stays beside what the arpeggio writes.
        const int grv = first + row == 0 ? tt::fx_at(*has, songcore::FX_GRV) : -1;
        if (grv >= 0 && tt::free_fx(r.steps[static_cast<size_t>(row)]) < 0) {
            set_status(s_, "STEP FULL, NO FREE FX COLUMN", false);
            return;
        }
        if (songcore::step_has_note(*has) && has->instrument != id) {
            set_status(s_, "STEPS HOLD ANOTHER SOUND", false);
            return;
        }
        for (const songcore::FxSlot& f : has->fx)
            if (!tt::sequencer_writes(f) && !(first + row == 0 && f.type == songcore::FX_GRV)) {
                set_status(s_, "STEPS HOLD OTHER COMMANDS", false);
                return;
            }
        songcore::PhraseStep rest = *has;   // the swing stays, so it asks for no yes
        if (first + row == 0) tt::clear_fx(rest, songcore::FX_GRV);
        holds = holds || !tt::step_is_blank(rest);
    }
    if (holds && !confirmed) {
        s_.confirm.open(ConfirmDialogState::Kind::ARP_OVERWRITE);
        return;
    }
    Project& q = host_.edit_project();
    if (!tt::make_step(q, track, v.pattern, first)) {
        set_status(s_, "NO FREE PHRASE", false);
        return;
    }
    tabletop_instrument();   // before the steps name the slot
    for (int row = 0; row < rows; ++row)
        if (songcore::PhraseStep* step = tt::make_step(q, track, v.pattern, first + row)) {
            songcore::PhraseStep next = r.steps[static_cast<size_t>(row)];
            // A step with no note before and after keeps the columns it does not show.
            if (!songcore::step_has_note(next) && !songcore::step_has_note(*step)) {
                next.instrument = step->instrument;
                next.volume     = step->volume;
            }
            const int grv = first + row == 0 ? tt::fx_at(*step, songcore::FX_GRV) : -1;
            if (grv >= 0) {   // in its own column, where the arpeggio leaves that free
                songcore::FxSlot& same = next.fx[static_cast<size_t>(grv)];
                if (same.type == songcore::FX_NONE) same = step->fx[static_cast<size_t>(grv)];
                else tt::set_fx(next, songcore::FX_GRV, step->fx[static_cast<size_t>(grv)].value);
            }
            *step = next;
        }
    mark_modified();
    set_status(s_, "WRITTEN, STEPS " + std::to_string(first + 1) + " TO " + std::to_string(first + rows), true);
}

void TabletopController::tabletop_seq_gesture(Gesture g) {
    tt::State&       t    = s_.tabletop;
    const tt::SeqKind kind = static_cast<tt::SeqKind>(t.seq);
    const tt::Seq&   seq  = t.rig.seq[t.seq];
    if (!seq.placed) {
        t.screen = tt::Screen::TABLE;
        return;
    }
    tt::SeqView& sv = t.seqView[t.seq];
    tabletop_seq_sync();
    if (kind == tt::SeqKind::ORBIT) {
        tabletop_orbit_gesture(g);
        return;
    }
    const bool mini    = kind == tt::SeqKind::MINIKEY;
    const bool knobRow = kind == tt::SeqKind::KNOB_ROW;
    const bool wired   = seq.part[sv.part] >= 0;
    tt::DeviceView& v = t.cursor();

    const bool chords = wired && tt::plays_chords(t.rig.device[t.device].kind);
    // The cursor was on CHORD, and the part now plays a device with one note.
    if (sv.row == tt::SeqRow::CHORD && !chords) sv.row = tt::SeqRow::STEPS;

    const auto row_by = [&](int by) {
        for (int r = static_cast<int>(sv.row) + by; r >= 0 && r <= static_cast<int>(tt::SeqRow::STEPS); r += by)
            if (tt::seq_has_row(kind, static_cast<tt::SeqRow>(r)) &&
                (chords || static_cast<tt::SeqRow>(r) != tt::SeqRow::CHORD)) {
                sv.row = static_cast<tt::SeqRow>(r);
                return;
            }
    };
    const auto move = [&](int by) {
        switch (sv.row) {
            case tt::SeqRow::PATTERN: v.slot = step_wrapping(v.slot, by, t.slots()); break;
            case tt::SeqRow::PARTS:
                sv.part = step_wrapping(sv.part, by, tt::seq_def(kind).parts);
                tabletop_seq_sync();
                break;
            case tt::SeqRow::KNOBS:
                sv.knob = step_wrapping(sv.knob, by,
                                        !mini ? tt::STEP_KNOBS : t.arp ? tt::MINI_KNOBS : tt::MINI_SEQ_KNOBS);
                break;
            case tt::SeqRow::KEYS:
                sv.key = step_wrapping(sv.key, by, t.arp ? tt::PIANO_KEYS + 1 : tt::PIANO_KEYS);
                break;
            case tt::SeqRow::CHORD:
            case tt::SeqRow::STEPS: v.step = step_wrapping(v.step, by, tt::BLOCK); break;
        }
    };

    switch (g) {
        case Gesture::DPAD_LEFT:  if (wired || sv.row == tt::SeqRow::PARTS) move(-1); return;
        case Gesture::DPAD_RIGHT: if (wired || sv.row == tt::SeqRow::PARTS) move(+1); return;
        // KNOB ROW's steps stand in two rows of eight.
        case Gesture::DPAD_UP:
            if (knobRow && sv.row == tt::SeqRow::STEPS && v.step >= tt::BLOCK / 2) v.step -= tt::BLOCK / 2;
            else if (wired) row_by(-1);
            return;
        case Gesture::DPAD_DOWN:
            if (knobRow && sv.row == tt::SeqRow::STEPS && v.step < tt::BLOCK / 2) v.step += tt::BLOCK / 2;
            else if (wired) row_by(+1);
            return;
        case Gesture::R_UP:
        case Gesture::B:          tabletop_to_table(); return;
        case Gesture::R_DOWN:     tabletop_open_desk(); return;
        case Gesture::R_LEFT:
        case Gesture::R_RIGHT:
            if (!mini) {
                sv.part = step_wrapping(sv.part, g == Gesture::R_LEFT ? -1 : 1, tt::seq_def(kind).parts);
                tabletop_seq_sync();
            }
            return;
        default: break;
    }
    if (tabletop_common(g)) return;
    if (g == Gesture::L_B) {
        tabletop_undo();
        return;
    }
    // The rest writes to the part's synth.
    if (!wired) {
        set_status(s_, "NO CABLE ON THIS PART", false);
        return;
    }
    if (g == Gesture::R_START) {
        tabletop_record_switch();
        return;
    }
    if (sv.row == tt::SeqRow::PATTERN && v.slot == tt::SLOT_REC &&
        (g == Gesture::A || g == Gesture::A_A || g == Gesture::A_LEFT || g == Gesture::A_RIGHT ||
         g == Gesture::A_UP || g == Gesture::A_DOWN || g == Gesture::A_B)) {
        tabletop_rec_gesture(g);
        return;
    }
    if (sv.row == tt::SeqRow::PATTERN && v.slot == tt::SLOT_CLICK && tabletop_click_gesture(g)) return;
    const tt::Device& d        = t.rig.device[t.device];
    const bool        onLength = sv.row == tt::SeqRow::PATTERN && v.slot == tt::SLOT_LENGTH;
    const bool        onSwing  = sv.row == tt::SeqRow::PATTERN && v.slot == tt::SLOT_SWING;
    const auto        length   = [&] { return tt::pattern_length(host_.project(), d, v.pattern); };
    // A with a direction: the value under the cursor.
    const auto turn = [&](int small, int big) {
        if (onLength) tabletop_set_length(length() + (big ? big * tt::LENGTH_BIG : small));
        else if (onSwing) { if (small) tabletop_swing(small, /*reset=*/false); }
        else if (sv.row == tt::SeqRow::CHORD) { if (small) tabletop_chord(small, /*reset=*/false); }
        else if (sv.row == tt::SeqRow::STEPS && knobRow) tabletop_knob_note(big ? big * 12 : small, /*reset=*/false);
        else if (sv.row == tt::SeqRow::STEPS) tabletop_pitch(big ? big * 12 : small);
        else if (sv.row == tt::SeqRow::KEYS) t.octave = std::clamp(t.octave + big, 0, 8);
        else if (sv.row == tt::SeqRow::KNOBS && mini) tabletop_mini_knob(big ? big * 16 : small, /*reset=*/false);
        else if (sv.row == tt::SeqRow::KNOBS)
            tabletop_step_knob(static_cast<tt::StepKnob>(sv.knob), big ? big * 16 : small, /*reset=*/false);
    };

    switch (g) {
        case Gesture::A:
        case Gesture::A_A:
            switch (sv.row) {
                case tt::SeqRow::PATTERN:
                    if (v.slot < tt::PATTERNS) tabletop_pattern(v.slot);
                    break;
                case tt::SeqRow::PARTS: break;
                case tt::SeqRow::KNOBS:
                    if (mini && sv.knob == static_cast<int>(tt::MiniKnob::TYPE)) tabletop_mini_knob(1, false);
                    break;
                case tt::SeqRow::KEYS:  tabletop_mini_key(); break;
                case tt::SeqRow::CHORD: tabletop_hear(); break;
                case tt::SeqRow::STEPS:
                    if (knobRow) tabletop_knob_gate();
                    else tabletop_seq_note();
                    break;
            }
            break;
        case Gesture::A_LEFT:  turn(-1, 0); break;
        case Gesture::A_RIGHT: turn(+1, 0); break;
        case Gesture::A_DOWN:  turn(0, -1); break;
        case Gesture::A_UP:    turn(0, +1); break;
        case Gesture::A_B:
            if (sv.row == tt::SeqRow::CHORD) {
                tabletop_chord(0, /*reset=*/true);
            } else if (sv.row == tt::SeqRow::STEPS && knobRow) {
                tabletop_knob_note(0, /*reset=*/true);
            } else if (sv.row == tt::SeqRow::STEPS) {
                if (tabletop_own_note()) tabletop_seq_note();
                else tabletop_erase();
            } else if (sv.row == tt::SeqRow::KNOBS) {
                if (mini) tabletop_mini_knob(0, /*reset=*/true);
                else tabletop_step_knob(static_cast<tt::StepKnob>(sv.knob), 0, /*reset=*/true);
            } else if (sv.row == tt::SeqRow::KEYS) {
                if (t.arp) t.chord.notes.fill(-1);
            } else if (onLength) {
                tabletop_set_length(tt::BLOCK);
            } else if (onSwing) {
                tabletop_swing(0, /*reset=*/true);
            }
            break;
        case Gesture::A_START:
            if (sv.row != tt::SeqRow::PATTERN) tabletop_hear();
            break;

        case Gesture::B_UP:   tabletop_pattern(v.pattern + 1); break;
        case Gesture::B_DOWN: tabletop_pattern(v.pattern - 1); break;
        case Gesture::B_LEFT:
            --v.page;
            tabletop_clamp_page(t.device);
            break;
        case Gesture::B_RIGHT:
            ++v.page;
            tabletop_clamp_page(t.device);
            break;
        default: break;
    }
}

GestureResult TabletopController::tabletop_layer(Gesture g) {
    // The manual covers the screen: it turns, plays and closes, and nothing under it moves.
    if (int& page = s_.tabletop.manual; page >= 0) {
        switch (g) {
            case Gesture::DPAD_LEFT:  page = step_wrapping(page, -1, tt::PAGES); break;
            case Gesture::DPAD_RIGHT: page = step_wrapping(page, +1, tt::PAGES); break;
            case Gesture::START:      tabletop_start(); break;
            case Gesture::B:
            case Gesture::SELECT:     page = -1; break;
            default:                  break;
        }
        return GestureResult::TAKEN;
    }
    // The chords of a step section: L+A copies the pattern, SELECT+B wipes it.
    if ((g == Gesture::L_A || g == Gesture::SELECT_B) && tabletop_on_steps()) {
        if (g == Gesture::L_A) tabletop_duplicate();
        else s_.confirm.open(ConfirmDialogState::Kind::WIPE_PATTERN);
        return GestureResult::TAKEN;
    }
    switch (s_.tabletop.screen) {
        case tt::Screen::TABLE: tabletop_table_gesture(g); break;
        case tt::Screen::SHELF: tabletop_shelf_gesture(g); break;
        case tt::Screen::DESK:  tabletop_desk_gesture(g); break;
        case tt::Screen::CABLES: tabletop_cable_gesture(g); break;
        case tt::Screen::SEQ:    tabletop_seq_gesture(g); break;
        case tt::Screen::RACK:   tabletop_rack_gesture(g); break;
        case tt::Screen::BOX:    tabletop_box_gesture(g); break;
        case tt::Screen::INSERT: tabletop_insert_gesture(g); break;
        case tt::Screen::MACRO:
            if (s_.tabletop.device < s_.tabletop.rig.count) tabletop_macro_gesture(g);
            else s_.tabletop.screen = tt::Screen::TABLE;
            break;
        case tt::Screen::DEVICE:
            if (s_.tabletop.panel()) tabletop_panel_gesture(g);
            else s_.tabletop.screen = tt::Screen::TABLE;
            break;
    }
    tabletop_recall(tabletop_focus());
    // A device's view is shared with screens that have no CLK or OVERDUB: there its cursor is on REC.
    int& slot = s_.tabletop.cursor().slot;
    if ((!s_.tabletop.has_click() && slot == tt::SLOT_CLICK) || (!s_.tabletop.has_lanes() && slot == tt::SLOT_OVERDUB))
        slot = tt::SLOT_REC;
    return GestureResult::TAKEN;   // nothing reaches the screen behind
}

void TabletopController::tabletop_panel_gesture(Gesture g) {
    tt::DeviceView&   v    = s_.tabletop.cursor();
    const tt::Device& d    = s_.tabletop.rig.device[s_.tabletop.device];
    const bool        drum  = d.kind == tt::DeviceKind::DRUM;
    const bool        crate = d.kind == tt::DeviceKind::CRATE;
    const int         pads  = crate ? tt::CRATE_PADS : tt::PADS;
    const int         knobs = drum ? 0 : crate ? tt::CRATE_KNOBS : tt::knob_count(d.kind);
    const int  perRow = tt::knobs_per_row(knobs);
    const auto length = [&] { return tt::pattern_length(host_.project(), d, v.pattern); };
    const auto move   = [&](int by) {
        switch (v.row) {
            case tt::Row::RESET:
            case tt::Row::PATCH:   // the title line: PATCH and RESET
                if (tt::has_patches(d.kind)) v.row = v.row == tt::Row::PATCH ? tt::Row::RESET : tt::Row::PATCH;
                break;
            case tt::Row::PATTERN: v.slot = s_.tabletop.slot_step(v.slot, by); break;
            case tt::Row::PADS:    v.pad = step_wrapping(v.pad, by, pads); break;
            case tt::Row::KNOBS:   v.knob = step_wrapping(v.knob, by, knobs); break;
            case tt::Row::MACRO:   v.macro = step_wrapping(v.macro, by, tt::MACROS); break;
            case tt::Row::CHORD:
            case tt::Row::STEPS:
            case tt::Row::ACCENT:
            case tt::Row::SLIDE:
            case tt::Row::AUTO:    v.step = step_wrapping(v.step, by, tt::BLOCK); break;
            case tt::Row::LANE:    break;   // one box
        }
    };
    const bool onLength = v.row == tt::Row::PATTERN && v.slot == tt::SLOT_LENGTH;
    const bool onSwing  = v.row == tt::Row::PATTERN && v.slot == tt::SLOT_SWING;
    const bool onKnob   = v.row == tt::Row::KNOBS;
    const auto laneLength = [&] { return tt::lane_length(host_.project(), d, v.pattern, length()); };
    const auto laneLocked = [&] { return tt::lane_locked(host_.project(), d, v.pattern); };
    const auto lanePage   = [&] {
        return tt::lane_page(host_.project(), d, v.pattern, v.page, v.lanePage, length());
    };
    // A with a direction: the value under the cursor.
    const auto turn = [&](int small, int big) {
        if (onLength) tabletop_set_length(length() + (big ? big * tt::LENGTH_BIG : small));
        else if (onSwing) { if (small) tabletop_swing(small, /*reset=*/false); }
        else if (v.row == tt::Row::LANE) {
            if (laneLocked()) set_status(s_, "PRESS A TO UNLOCK", false);
            else tabletop_lane_length(laneLength() + (big ? big * tt::LENGTH_BIG : small));
        }
        else if (onKnob && crate) tabletop_crate_knob(small, big, /*reset=*/false);
        else if (onKnob) tabletop_knob(big ? big * 16 : small, /*reset=*/false);
        else if (v.row == tt::Row::PATCH) { if (small) tabletop_patch(small, /*again=*/false); }
        else if (v.row == tt::Row::MACRO)
            tabletop_macro_turn(s_.tabletop.device, v.macro, big ? big * 16 : small, /*reset=*/false);
        else if (v.row == tt::Row::CHORD) { if (small) tabletop_chord(small, /*reset=*/false); }
        else if (!tt::is_drum(d.kind) && v.row == tt::Row::STEPS) tabletop_pitch(big ? big * 12 : small);
    };

    // A step of the knob lane is being set: its gestures. Any other one ends that and does its own job.
    if (s_.tabletop.editing_lane() && tabletop_lane_edit_gesture(g)) return;
    s_.tabletop.laneEdit = -1;

    if (g == Gesture::R_START) {
        tabletop_record_switch();
        return;
    }
    if (g == Gesture::L_B) {
        tabletop_undo();
        return;
    }
    if (v.row == tt::Row::PATTERN && v.slot == tt::SLOT_OVERDUB && (g == Gesture::A || g == Gesture::A_A)) {
        tabletop_overdub_switch();
        return;
    }
    if (v.row == tt::Row::PATTERN && v.slot == tt::SLOT_REC &&
        (g == Gesture::A || g == Gesture::A_A || g == Gesture::A_LEFT || g == Gesture::A_RIGHT ||
         g == Gesture::A_UP || g == Gesture::A_DOWN || g == Gesture::A_B)) {
        tabletop_rec_gesture(g);
        return;
    }
    if (v.row == tt::Row::PATTERN && v.slot == tt::SLOT_CLICK && tabletop_click_gesture(g)) return;

    if (drum && tabletop_boom_gesture(g)) return;

    switch (g) {
        case Gesture::DPAD_LEFT:  move(-1); break;
        case Gesture::DPAD_RIGHT: move(+1); break;
        case Gesture::DPAD_UP:
            if (onKnob && v.knob >= perRow) v.knob -= perRow;
            else v.row = tt::row_beside(d.kind, v.row, -1);
            break;
        case Gesture::DPAD_DOWN:
            if (onKnob && v.knob < perRow && knobs > perRow) v.knob = std::min(v.knob + perRow, knobs - 1);
            else v.row = tt::row_beside(d.kind, v.row, +1);
            break;

        case Gesture::A:
        case Gesture::A_A:
            switch (v.row) {
                case tt::Row::RESET:  s_.confirm.open(ConfirmDialogState::Kind::RESET_SOUND); break;
                case tt::Row::PATCH:  tabletop_hear(); break;
                case tt::Row::PATTERN:
                    if (v.slot < tt::PATTERNS) tabletop_pattern(v.slot);
                    break;
                case tt::Row::PADS:
                    tabletop_hear();
                    tabletop_record_hit(crate ? v.pad : tt::PAD_VOICE[v.pad], -1, -1, /*advance=*/true);
                    break;
                case tt::Row::KNOBS:  break;
                case tt::Row::MACRO:
                    s_.tabletop.screen   = tt::Screen::MACRO;
                    s_.tabletop.macroRow = 0;
                    s_.tabletop.macroCol = 0;
                    break;
                case tt::Row::CHORD:  tabletop_hear(); break;
                case tt::Row::STEPS:
                    if (drum) tabletop_toggle(/*remove=*/false);
                    else if (crate) tabletop_crate_toggle(/*remove=*/false);
                    else tabletop_note();
                    break;
                case tt::Row::ACCENT:
                    if (crate) tabletop_crate_accent();
                    else tabletop_accent();
                    break;
                case tt::Row::SLIDE:  tabletop_slide(); break;
                case tt::Row::LANE:   tabletop_lane_lock(!laneLocked()); break;
                case tt::Row::AUTO: {
                    const int step = lanePage() * tt::BLOCK + v.step;
                    if (!tt::has_lane(d)) set_status(s_, "NO FREE TRACK", false);
                    else if (step >= laneLength()) set_status(s_, "STEP IS PAST THE END", false);
                    else if (tabletop_instrument() >= 0) s_.tabletop.laneEdit = step;
                    break;
                }
            }
            break;
        case Gesture::A_LEFT:  turn(-1, 0); break;
        case Gesture::A_RIGHT: turn(+1, 0); break;
        case Gesture::A_DOWN:  turn(0, -1); break;
        case Gesture::A_UP:    turn(0, +1); break;
        case Gesture::A_B:
            if (v.row == tt::Row::PATCH) {
                tabletop_patch(0, /*again=*/true);
            } else if (v.row == tt::Row::MACRO) {
                if (d.macro[v.macro].count > 0) tabletop_macro_turn(s_.tabletop.device, v.macro, 0, /*reset=*/true);
            } else if (v.row == tt::Row::CHORD) {
                tabletop_chord(0, /*reset=*/true);
            } else if (v.row == tt::Row::LANE) {
                tabletop_lane_lock(true);
            } else if (v.row == tt::Row::AUTO) {
                tabletop_lane_clear(lanePage() * tt::BLOCK + v.step);
            } else if (v.row == tt::Row::STEPS) {
                if (drum) tabletop_toggle(/*remove=*/true);
                else if (crate) tabletop_crate_toggle(/*remove=*/true);
                else tabletop_erase();
            } else if (onKnob && crate) {
                tabletop_crate_knob(0, 0, /*reset=*/true);
            } else if (onKnob) {
                tabletop_knob(0, /*reset=*/true);
            } else if (onLength) {
                tabletop_set_length(tt::BLOCK);
            } else if (onSwing) {
                tabletop_swing(0, /*reset=*/true);
            }
            break;
        case Gesture::A_START:
            if (v.row != tt::Row::PATTERN) tabletop_hear();
            break;

        case Gesture::B_UP:   tabletop_pattern(v.pattern + 1); break;
        case Gesture::B_DOWN: tabletop_pattern(v.pattern - 1); break;
        case Gesture::B_LEFT:
        case Gesture::B_RIGHT: {
            const int by = g == Gesture::B_LEFT ? -1 : 1;
            // An unlocked lane's boxes have pages of their own: it may be longer than the pattern.
            if (v.row == tt::Row::AUTO && !laneLocked()) {
                v.lanePage = std::clamp(lanePage() + by, 0, (laneLength() - 1) / tt::BLOCK);
                break;
            }
            v.page += by;
            tabletop_clamp_page(s_.tabletop.device);
            break;
        }
        case Gesture::R_LEFT:  tabletop_device(-1); break;
        case Gesture::R_RIGHT: tabletop_device(+1); break;
        case Gesture::R_DOWN:  tabletop_open_desk(); break;

        case Gesture::R_UP:
        case Gesture::B:       tabletop_to_table(); break;

        default:               tabletop_common(g); break;
    }
}

}  // namespace pt::ui
