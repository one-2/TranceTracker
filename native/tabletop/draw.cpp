#include "tabletop/draw.h"

#include "songcore/drum_steps.h"
#include "tabletop/synth.h"
#include "ui/helpers.h"
#include "ui/modules/help_panel.h"
#include "ui/modules/mixer.h"
#include "ui/modules/rack.h"

namespace pt::tabletop {

using pt::ui::Argb;
using pt::ui::Canvas;
using pt::ui::TextSize;
using pt::ui::Theme;

namespace {

constexpr int PANEL_X = 8, PANEL_Y = 36, PANEL_W = 624, PANEL_H = 392;
constexpr int HINT_Y  = PANEL_Y + PANEL_H + 4;
constexpr int PAT_Y = 44, PAT_H = 20, PAT_W = 40, PAT_X = 116, PAT_STEP = 46;
constexpr int LEN_X = 494, LEN_W = 130;
constexpr int PAD_Y = 72, PAD_H = 28, PAD_W = 52, PAD_X = 14, PAD_STEP = 56;
constexpr int INFO_Y = 140;
constexpr int LANE_Y = 222, LANE_H = 9;
// ACID and MONO: two rows of knobs, a line, the accent and slide lanes, the note names.
constexpr int KNOB_Y = 92, KNOB_ROW_H = 72, KNOB_R = 16, KNOBS_X = 8, KNOBS_W = 624;
constexpr int SYNTH_INFO_Y = 226, ACCENT_Y = 258, SLIDE_Y = 280, FLAG_H = 14, NAME_Y = 306;
constexpr int LED_Y = 325, STEP_Y = 338, STEP_H = 56, STEP_W = 33, NUMBER_Y = STEP_Y + STEP_H + 8;
// The desk: eight strips and MIX.
constexpr int STRIP_X = 86, STRIP_W = 58, MIX_X = 590, STRIP_NAME_Y = 46;
constexpr int SEND_Y = 86, SEND_STEP = 54, SEND_R = 16, MUTE_Y = 224, MUTE_H = 22;
constexpr int FADER_TOP = 256, FADER_H = 142, VALUE_Y = 406;
constexpr int step_x(int i) { return 20 + i * 37 + (i / 4) * 5; }
static_assert(PAT_X + (PATTERNS - 1) * PAT_STEP + PAT_W < LEN_X, "LENGTH sits right of the patterns");
static_assert(step_x(15) + STEP_W <= PANEL_X + PANEL_W, "sixteen steps fit");
static_assert(PAD_X + (PADS - 1) * PAD_STEP + PAD_W <= PANEL_X + PANEL_W, "the pads fit");

// A drum's name in words, and that of the sound its switch selects.
constexpr const char* LONG_NAMES[synth::drums::VOICES][2] = {
    {"BASS DRUM", nullptr}, {"SNARE DRUM", nullptr}, {"LOW TOM", "LOW CONGA"}, {"MID TOM", "MID CONGA"},
    {"HIGH TOM", "HIGH CONGA"}, {"RIM SHOT", "WOOD STICKS"}, {"HAND CLAP", "SHAKER"}, {"COWBELL", nullptr},
    {"CYMBAL", nullptr}, {"OPEN HAT", nullptr}, {"CLOSED HAT", nullptr}};

void centred(Canvas& c, const std::string& text, int cx, int y, Argb ink, TextSize size = TextSize::NORMAL) {
    c.text(text, cx - c.text_width(text, size) / 2, y, ink, size);
}

void draw_title(Canvas& c, const DrawState& s) {
    const Theme&  t = s.theme;
    const Device& d = s.state.rig.device[s.state.device];
    c.text(c.cased(KINDS[s.state.device].name), 10, 7, t.textTitle);
    if (d.instrument >= 0) c.text(c.cased("INST ") + songcore::hex2(d.instrument), 150, 7, t.textParam);
    if (d.kind != DeviceKind::DRUM) {
        // Its one track, or MUTE; SHARED when other tracks play the instrument and hear the knobs.
        const int  track = d.trackCount > 0 ? d.tracks[0] : -1;
        const bool mute  = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        c.text(track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1), 286,
               7, mute ? t.meterHigh : t.textParam);
        if (d.instrument >= 0 && track >= 0 && (tracks_playing(s.project, d.instrument) & ~(1u << track)))
            c.text(c.cased("SHARED"), 362, 7, t.textTitle);
    }
    if (s.playing) c.text(">", 470, 7, t.textPlayhead);
    c.text(std::to_string(s.tempo), 492, 7, t.textValue);
    c.label("BPM", 560, 7, t.textParam);
    c.fill_rect(0, 29, pt::ui::DESIGN_W, 2, t.textEmpty);
}

void draw_hints(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.fill_rect(0, HINT_Y - 4, pt::ui::DESIGN_W, 2, t.textEmpty);
    for (int i = 0; i < 2; ++i) {
        const std::string& line = s.hints.line[i + 1].text;
        const int          y    = HINT_Y + 3 + i * pt::ui::ROW_HEIGHT;
        int                col  = 0;
        for (size_t pos = 0; pos < line.size();) {
            if (line[pos] == ' ') {
                ++pos;
                ++col;
                continue;
            }
            size_t end = pos;
            while (end < line.size() && line[end] != ' ') ++end;
            col += pt::ui::draw_control_word(c, line.data() + pos, static_cast<int>(end - pos),
                                             10 + col * pt::ui::CHAR_W, y, i == 0 ? t.textValue : t.textParam,
                                             t.textTitle);
            pos = end;
        }
    }
}

// The step playing now on `track` in the panel's pattern, 0..63, or -1.
int playing_step(const DrawState& s, int track, int pattern) {
    if (!s.playing || track < 0) return -1;
    const pt::ui::TrackPlayhead& ph = s.playheads[track];
    const int chain = songcore::chain_at(s.project, track, pattern);
    if (chain < 0 || ph.songRow != pattern || ph.chainId != chain || ph.step < 0) return -1;
    const songcore::Chain& ch = s.project.chains[static_cast<size_t>(chain)];
    for (int block = 0; block < BLOCKS; ++block)
        if (block_row(ch, block) == ph.chainRow) return block * BLOCK + ph.step;
    return -1;
}

// The eight patterns and the length. A ">" marks the pattern playing; a blinking one, the queued.
void draw_patterns(Canvas& c, const DrawState& s, int length) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    c.text(c.cased("PATTERN"), 20, PAT_Y + 4, t.textParam, TextSize::SMALL);

    for (int i = 0; i < PATTERNS; ++i) {
        const int  x     = PAT_X + i * PAT_STEP;
        const bool shown = i == v.pattern;
        bool filled = false, playing = false, queued = false, fast = false;
        for (int k = 0; k < d.trackCount; ++k) {
            const int track = d.tracks[k];
            for (int at = 0; !filled && at < ALL_STEPS; ++at) {
                const songcore::PhraseStep* st = find_step(s.project, track, i, at);
                filled = st && d.instrument >= 0 && songcore::step_has_note(*st) && st->instrument == d.instrument;
            }
            playing = playing || (s.playing && s.playheads[track].songRow == i);
            if (s.queue && !s.queue[track].stop && s.queue[track].row == i) {
                queued = true;
                fast   = s.queue[track].immediate;
            }
        }
        c.fill_rect(x, PAT_Y, PAT_W, PAT_H, shown ? t.rowSelection : t.background);
        c.stroke_rect(x, PAT_Y, PAT_W, PAT_H, filled ? t.textValue : t.textEmpty, 2);
        const Argb ink = shown ? t.background : filled ? t.textValue : t.textParam;
        centred(c, std::to_string(i + 1), x + PAT_W / 2 + 4, PAT_Y + 3, ink);
        if (queued ? pt::ui::blink_on(s.blinkPhaseMs, fast) : playing)
            c.text(">", x + 3, PAT_Y + 3, shown ? t.background : t.textPlayhead, TextSize::SMALL);
        if (v.row == Row::PATTERN && v.slot == i)
            c.stroke_rect(x - 3, PAT_Y - 3, PAT_W + 6, PAT_H + 6, t.rowCursor, 3);
    }

    c.stroke_rect(LEN_X, PAT_Y, LEN_W, PAT_H, t.textParam, 2);
    centred(c, c.cased("LEN ") + std::to_string(length), LEN_X + LEN_W / 2, PAT_Y + 3, t.textValue);
    if (v.row == Row::PATTERN && v.slot == SLOT_LENGTH)
        c.stroke_rect(LEN_X - 3, PAT_Y - 3, LEN_W + 6, PAT_H + 6, t.rowCursor, 3);
}

// One of the sixteen step buttons; `past` is a step after the pattern's end.
void draw_step(Canvas& c, const Theme& t, int i, int number, bool on, bool taken, bool past, bool cursor,
               bool playhead) {
    const int x = step_x(i);
    c.fill_rect(x + 13, LED_Y, 8, 8, playhead ? t.textValue : t.background);
    c.stroke_rect(x + 13, LED_Y, 8, 8, t.textEmpty);
    c.fill_rect(x, STEP_Y, STEP_W, STEP_H, on && !past ? t.rowSelection : t.background);
    c.stroke_rect(x, STEP_Y, STEP_W, STEP_H, past ? t.textEmpty : i % 4 == 0 ? t.textValue : t.textParam, 2);
    if (taken) centred(c, "/", x + STEP_W / 2, STEP_Y + 20, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, STEP_Y - 3, STEP_W + 6, STEP_H + 6, t.rowCursor, 3);
    centred(c, std::to_string(number), x + STEP_W / 2, NUMBER_Y,
            cursor ? t.textValue : past ? t.textEmpty : t.textParam, TextSize::SMALL);
}

// X2, X3: more than one SONG cell plays the phrase under the cursor, so an edit changes them all.
void draw_uses(Canvas& c, const DrawState& s, int track, int y) {
    const DeviceView& v = s.state.cursor();
    if (!s.status.empty() || track < 0) return;
    const int id   = step_phrase(s.project, track, v.pattern, v.at());
    const int uses = id < 0 ? 0 : phrase_uses(s.project, id);
    if (uses > 1) c.text(c.cased("X") + std::to_string(uses), 360, y, s.theme.textTitle);
}

// One cell of the accent or the slide lane.
void draw_flag(Canvas& c, const Theme& t, int i, int y, bool on, Argb ink, bool past, bool cursor) {
    const int x = step_x(i) + 2;
    c.fill_rect(x, y, STEP_W - 4, FLAG_H, on && !past ? ink : t.background);
    c.stroke_rect(x, y, STEP_W - 4, FLAG_H, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, y - 3, STEP_W + 2, FLAG_H + 6, t.rowCursor, 2);
}

void draw_knobs(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const synth::va::Engine& e = synth::va::engine(songcore::va_engine_index(KINDS[s.state.device].type));
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)] : fresh;

    const int perRow = knobs_per_row(e.paramCount), w = KNOBS_W / perRow;
    for (int i = 0; i < e.paramCount; ++i) {
        const int  cx     = KNOBS_X + (i % perRow) * w + w / 2, cy = KNOB_Y + (i / perRow) * KNOB_ROW_H;
        const bool cursor = v.row == Row::KNOBS && v.knob == i;
        const int  value  = songcore::va_value(ins, e, i);
        pt::ui::draw_knob(c, cx, cy, KNOB_R, static_cast<double>(value) / e.params[i].top,
                          value == e.params[i].def && e.params[i].def == 0x80, t);
        centred(c, c.cased(e.params[i].name), cx, cy + KNOB_R + 7, cursor ? t.textValue : t.textParam,
                TextSize::SMALL);
        centred(c, songcore::hex2(value), cx, cy + KNOB_R + 23, t.textValue, TextSize::SMALL);
        if (cursor) c.stroke_rect(cx - 37, cy - KNOB_R - 5, 74, 2 * KNOB_R + 43, t.rowCursor, 3);
    }
}

void draw_synth(Canvas& c, const DrawState& s) {
    const Theme&      t      = s.theme;
    const Device&     d      = s.state.rig.device[s.state.device];
    const DeviceView& v      = s.state.cursor();
    const int         track  = d.trackCount > 0 ? d.tracks[0] : -1;
    const int         length = pattern_length(s.project, d, v.pattern);
    const int         first  = v.page * BLOCK;
    const bool        acid   = d.kind == DeviceKind::ACID;
    draw_patterns(c, s, length);
    draw_knobs(c, s);

    // The line in the middle: a message, else what the cursor is on.
    std::string info = s.status;
    if (info.empty()) {
        const std::string step = c.cased("STEP ") + std::to_string(v.at() + 1);
        if (v.row == Row::ACCENT) info = c.cased("ACCENT, ") + step;
        else if (v.row == Row::SLIDE) info = c.cased("SLIDE, ") + step;
        else info = step;
        // A transposed chain plays the stored note elsewhere.
        const int chain = track < 0 ? -1 : songcore::chain_at(s.project, track, v.pattern);
        if (chain >= 0) {
            const songcore::Chain& ch  = s.project.chains[static_cast<size_t>(chain)];
            const int              row = block_row(ch, v.page);
            if (row >= 0 && ch.transposeValues[static_cast<size_t>(row)] != 0) info += c.cased(" TSP");
        }
    }
    c.text(info, 20, SYNTH_INFO_Y, s.status.empty() ? t.textValue : t.textTitle);
    draw_uses(c, s, track, SYNTH_INFO_Y);
    // The lanes' colours.
    if (s.status.empty()) {
        if (acid) {
            c.fill_rect(430, SYNTH_INFO_Y + 4, 10, 8, t.meterHigh);
            c.text(c.cased("ACCENT"), 446, SYNTH_INFO_Y + 3, t.textParam, TextSize::SMALL);
        }
        c.fill_rect(540, SYNTH_INFO_Y + 4, 10, 8, t.textValue);
        c.text(c.cased("SLIDE"), 556, SYNTH_INFO_Y + 3, t.textParam, TextSize::SMALL);
    }

    const int head = playing_step(s, track, v.pattern);
    for (int i = 0; i < BLOCK; ++i) {
        const int  at   = first + i;
        const bool past = at >= length;
        const songcore::PhraseStep* st = track < 0 ? nullptr : find_step(s.project, track, v.pattern, at);
        const bool own = st && songcore::step_has_note(*st) && st->instrument == d.instrument;
        const bool off = st && songcore::note_is_off(st->note);
        if (acid)
            draw_flag(c, t, i, ACCENT_Y, own && st->volume >= ACCENT_FROM, t.meterHigh, past,
                      v.row == Row::ACCENT && v.step == i);
        draw_flag(c, t, i, SLIDE_Y, own && has_slide(*st), t.textValue, past, v.row == Row::SLIDE && v.step == i);
        if (own || off) {
            std::string name = songcore::note_name(st->note);
            if (name.size() == 3 && name[1] == '-') name.erase(1, 1);   // "A-1" reads "A1"
            centred(c, name, step_x(i) + STEP_W / 2, NAME_Y,
                    past ? t.textEmpty : v.step == i ? t.textValue : t.textParam, TextSize::SMALL);
        }
        draw_step(c, t, i, at + 1, own, st && songcore::step_has_note(*st) && !own, past,
                  v.row == Row::STEPS && v.step == i, head == at);
    }
}

void draw_drums(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const int         voice = PAD_VOICE[v.pad];
    const synth::drums::Patch fresh;
    const synth::drums::Patch& patch =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)].drum : fresh;

    const int length = pattern_length(s.project, d, v.pattern);
    const int first  = v.page * BLOCK;   // the step on the left button
    draw_patterns(c, s, length);

    for (int i = 0; i < PADS; ++i) {
        const int  x   = PAD_X + i * PAD_STEP;
        const bool lit = i == v.pad;
        c.fill_rect(x, PAD_Y, PAD_W, PAD_H, lit ? t.rowSelection : t.background);
        c.stroke_rect(x, PAD_Y, PAD_W, PAD_H, t.textParam, 2);
        if (lit && v.row == Row::PADS) c.stroke_rect(x - 3, PAD_Y - 3, PAD_W + 6, PAD_H + 6, t.rowCursor, 3);
        centred(c, synth::drums::voice_name(patch, PAD_VOICE[i]), x + PAD_W / 2, PAD_Y + 7,
                lit ? t.background : t.textValue);
    }

    // Under each group, its track: MUTE while the track is muted.
    for (int group = 0, left = 0; group < 3; ++group) {
        int last = left;
        while (last + 1 < PADS && drum_group(PAD_VOICE[last + 1]) == group) ++last;
        const int x = PAD_X + left * PAD_STEP, w = (last - left) * PAD_STEP + PAD_W;
        const int track = drum_track(d, PAD_VOICE[left]);
        const bool mute = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        c.fill_rect(x, PAD_Y + PAD_H + 5, w, 2, mute ? t.meterHigh : t.textParam);
        centred(c, track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1),
                x + w / 2, PAD_Y + PAD_H + 11, mute ? t.meterHigh : t.textParam, TextSize::SMALL);
        left = last + 1;
    }

    // The line in the middle: a message, else the drum and the step.
    std::string info = s.status;
    if (info.empty()) {
        const bool other = (patch.other >> voice & 1) && LONG_NAMES[voice][1];
        info = c.cased(LONG_NAMES[voice][other ? 1 : 0]);
        if (v.row == Row::STEPS) info += c.cased(", STEP ") + std::to_string(v.at() + 1);
    }
    c.text(info, 20, INFO_Y, s.status.empty() ? t.textValue : t.textTitle);
    draw_uses(c, s, drum_track(d, voice), INFO_Y);

    // Every drum's steps at once, the pad's lane framed.
    bool taken[BLOCK] = {};
    int  mask[BLOCK]  = {};
    for (int i = 0; i < BLOCK; ++i) {
        for (int track = 0; track < d.trackCount; ++track)
            if (const songcore::PhraseStep* st = find_step(s.project, d.tracks[track], v.pattern, first + i))
                mask[i] |= songcore::drum_step_mask(*st, d.instrument);
        const int track = drum_track(d, voice);
        if (const songcore::PhraseStep* st = track < 0 ? nullptr
                                                       : find_step(s.project, track, v.pattern, first + i))
            taken[i] = songcore::step_has_note(*st) && st->instrument != d.instrument;
    }
    for (int lane = 0; lane < PADS; ++lane) {
        const int y = LANE_Y + lane * LANE_H;
        for (int i = 0; i < BLOCK; ++i)
            c.fill_rect(step_x(i) + 4, y, 25, LANE_H - 2,
                        !(mask[i] >> PAD_VOICE[lane] & 1) ? t.background
                        : first + i >= length             ? t.textEmpty
                        : lane == v.pad                   ? t.textValue
                                                          : t.textParam);
    }
    c.stroke_rect(16, LANE_Y + v.pad * LANE_H - 2, 610, LANE_H + 2, t.rowCursor);

    const int head = playing_step(s, drum_track(d, voice), v.pattern);
    for (int i = 0; i < BLOCK; ++i)
        draw_step(c, t, i, first + i + 1, mask[i] >> voice & 1, taken[i], first + i >= length,
                  v.row == Row::STEPS && v.step == i, head == first + i);
}

// What a strip is called: the drum group, the synth, else the start of its instrument's type.
std::string strip_name(const DrawState& s, int track, int instrument) {
    static const char* const GROUPS[MAX_DEVICE_TRACKS] = {"BD", "SD", "HH"};
    for (const Device& d : s.state.rig.device)
        for (int i = 0; i < d.trackCount; ++i)
            if (d.tracks[i] == track)
                return d.kind == DeviceKind::DRUM ? GROUPS[i] : d.kind == DeviceKind::ACID ? "ACD" : "MON";
    if (instrument < 0) return "---";
    return std::string(
               songcore::instrument_type_label(s.project.instruments[static_cast<size_t>(instrument)].instrumentType))
        .substr(0, 3);
}

// A fader with its meters beside it; `level` 0..255, `peaks` 1 or 2 of them.
void draw_fader(Canvas& c, const Theme& t, int cx, int level, const float* peaks, int meters, bool cursor) {
    const int slot = cx - 12;
    c.fill_rect(slot - 1, FADER_TOP, 4, FADER_H, t.textEmpty);
    const int cap = FADER_TOP + (FADER_H - 12) * (255 - level) / 255;
    c.fill_rect(slot - 9, cap, 20, 12, t.textValue);
    c.fill_rect(slot - 9, cap + 5, 20, 2, t.background);
    for (int m = 0; m < meters; ++m) {
        const int x = cx + 2 + m * 10;
        c.stroke_rect(x, FADER_TOP, 9, FADER_H, t.textEmpty);
        const int lit = pt::ui::level_to_height_px(peaks ? peaks[m] : 0.0f, FADER_H - 2);
        for (int dy = 0; dy < lit; dy += 5)
            c.fill_rect(x + 2, FADER_TOP + FADER_H - 4 - dy, 5, 3, pt::ui::segment_color(dy, FADER_H - 2, t));
    }
    centred(c, songcore::hex2(level), cx, VALUE_Y, t.textValue, TextSize::SMALL);
    if (cursor) c.stroke_rect(cx - 26, FADER_TOP - 5, 52, VALUE_Y - FADER_TOP + 20, t.rowCursor, 3);
}

void draw_desk(Canvas& c, const DrawState& s) {
    const Theme&  t   = s.theme;
    const DeskRow row = s.state.desk_row();

    int instruments[STRIPS];
    for (int i = 0; i < STRIPS; ++i) instruments[i] = strip_instrument(s.project, s.state.rig, i);

    static const char* const SENDS[3] = {"REV", "DEL", "PAN"};
    for (int k = 0; k < 3; ++k)
        c.text(c.cased(SENDS[k]), 16, SEND_Y + k * SEND_STEP - 5, t.textParam, TextSize::SMALL);
    c.fill_rect(MIX_X - 34, PANEL_Y + 6, 2, PANEL_H - 12, t.textEmpty);

    for (int i = 0; i < STRIPS; ++i) {
        const int  cx  = STRIP_X + i * STRIP_W;
        const int  id  = instruments[i];
        const bool here = i == s.state.strip;
        centred(c, c.cased(strip_name(s, i, id)), cx, STRIP_NAME_Y, here ? t.textValue : t.textParam);
        for (int k = 0; k < 3; ++k) {
            const int cy = SEND_Y + k * SEND_STEP;
            if (id < 0) {
                centred(c, "---", cx, cy - 6, t.textEmpty, TextSize::SMALL);
            } else {
                const songcore::Instrument& ins = s.project.instruments[static_cast<size_t>(id)];
                const int value = k == 0 ? ins.reverbSend : k == 1 ? ins.delaySend : ins.pan;
                pt::ui::draw_knob(c, cx, cy, SEND_R, value / 255.0, k == 2, t);
            }
            if (here && static_cast<int>(row) == k)
                c.stroke_rect(cx - 25, cy - 25, 50, 50, t.rowCursor, 3);
        }
        const bool mute = s.project.tracks[static_cast<size_t>(i)].mute;
        c.fill_rect(cx - 24, MUTE_Y, 48, MUTE_H, mute ? t.meterHigh : t.background);
        c.stroke_rect(cx - 24, MUTE_Y, 48, MUTE_H, t.textParam, 2);
        centred(c, c.cased("MUTE"), cx, MUTE_Y + 6, mute ? t.background : t.textParam, TextSize::SMALL);
        if (here && row == DeskRow::MUTE) c.stroke_rect(cx - 27, MUTE_Y - 3, 54, MUTE_H + 6, t.rowCursor, 3);

        const float peak = s.trackPeaks ? std::max(s.trackPeaks[i * 2], s.trackPeaks[i * 2 + 1]) : 0.0f;
        draw_fader(c, t, cx, s.project.tracks[static_cast<size_t>(i)].volume, &peak, 1,
                   here && row == DeskRow::FADER);
    }

    centred(c, c.cased("MIX"), MIX_X, STRIP_NAME_Y, s.state.strip == STRIP_MIX ? t.textValue : t.textTitle);
    draw_fader(c, t, MIX_X, s.project.masterVolume, s.masterPeaks, 2, s.state.strip == STRIP_MIX);
}

// The desk's title: a message, or SHARED while the knob under the cursor moves more than its strip.
void draw_desk_title(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.text(c.cased("DESK 8"), 10, 7, t.textTitle);
    std::string note = s.status;
    if (note.empty() && static_cast<int>(s.state.desk_row()) < static_cast<int>(DeskRow::MUTE)) {
        const int id = strip_instrument(s.project, s.state.rig, s.state.strip);
        for (int i = 0; id >= 0 && i < STRIPS; ++i)
            if (i != s.state.strip && strip_instrument(s.project, s.state.rig, i) == id) note = c.cased("SHARED");
    }
    c.text(note, 140, 7, t.textTitle);
    if (s.playing) c.text(">", 470, 7, t.textPlayhead);
    c.text(std::to_string(s.tempo), 492, 7, t.textValue);
    c.label("BPM", 560, 7, t.textParam);
    c.fill_rect(0, 29, pt::ui::DESIGN_W, 2, t.textEmpty);
}

}  // namespace

void draw(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.fill_rect(0, 0, pt::ui::DESIGN_W, pt::ui::DESIGN_H, t.background);
    if (s.state.desk) draw_desk_title(c, s);
    else draw_title(c, s);
    c.fill_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, t.rowEvery4th);
    c.stroke_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, t.textEmpty, 2);
    if (s.state.desk) draw_desk(c, s);
    else if (s.state.rig.device[s.state.device].kind == DeviceKind::DRUM) draw_drums(c, s);
    else draw_synth(c, s);
    draw_hints(c, s);
}

}  // namespace pt::tabletop
