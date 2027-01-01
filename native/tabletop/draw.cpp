#include "tabletop/swing.h"
#include "tabletop/draw.h"

#include "tabletop/knob_lanes.h"

#include <cmath>

#include "songcore/drum_steps.h"
#include "tabletop/crate.h"
#include "tabletop/front.h"
#include "tabletop/manual.h"
#include "tabletop/step_edit.h"
#include "tabletop/synth.h"
#include "ui/helpers.h"
#include "ui/layout.h"
#include "ui/modules/mixer.h"
#include "ui/modules/rack.h"

namespace pt::tabletop {

using pt::ui::Argb;
using pt::ui::Canvas;
using pt::ui::TextSize;
using pt::ui::Theme;

namespace {

// The tracker's frame (ui/layout.h) stands around the panel: this draws in the editor's place, a title row
// and the panel under it.
constexpr int PANEL_X = pt::ui::SIDE_SPACER, PANEL_Y = pt::ui::EDITOR_Y + 24;
constexpr int PANEL_W = pt::ui::EDITOR_CLIP_RIGHT - 1 - PANEL_X;
constexpr int PANEL_H = pt::ui::DESIGN_H - pt::ui::SCREEN_SPACER - PANEL_Y;
constexpr int CENTER_X = PANEL_X + PANEL_W / 2;
constexpr int TITLE_Y  = pt::ui::EDITOR_Y + pt::ui::TEXT_PADDING;
constexpr int PAT_Y = PANEL_Y + 2, PAT_H = 20, PAT_W = 26, PAT_X = PANEL_X, PAT_STEP = 28;
constexpr int LEN_X = 236, LEN_W = 74, SWG_X = 314, SWG_W = 74, REC_X = 392, REC_W = 70, CLK_X = 466, CLK_W = 40;
constexpr int PAD_Y = 134, PAD_H = 28;   // CRATE's pads
// The PATTERN row of a synth with knob lanes: DUB, the overdub switch, stands beside REC.
constexpr int LL_LEN_X = 236, LL_LEN_W = 66, LL_SWG_X = 306, LL_SWG_W = 66, LL_REC_X = 376, LL_REC_W = 40,
              LL_OVR_X = 420, LL_OVR_W = 40, LL_CLK_X = 466, LL_CLK_W = 40;
static_assert(LL_REC_X + LL_REC_W < LL_OVR_X && LL_OVR_X + LL_OVR_W < LL_CLK_X && LL_CLK_X + LL_CLK_W <= PANEL_X + PANEL_W,
              "REC, DUB, CLK");
// BOOM: a column for AC and each drum: three knob places, the selector button, then the steps' lanes.
constexpr int BKNOB_Y = 134, BKNOB_H = 28, BPAD_Y = 221, BPAD_H = 21, BPAD_W = 39, BPAD_X = PANEL_X, BPAD_STEP = 41;
constexpr int BINFO_Y = 262, BLANE_Y = 280, BLANE_H = 7;
static_assert(BKNOB_Y + BOOM_KNOBS * BKNOB_H <= BPAD_Y - 3, "BOOM's knobs stand above its pads");
static_assert(BPAD_X + (BOOM_COLUMNS - 1) * BPAD_STEP + BPAD_W <= PANEL_X + PANEL_W, "BOOM's columns fit");
constexpr int RESET_X = 442, RESET_W = 66;   // on the title line
// The synths: two rows of knobs, a line, the accent and slide lanes, the note names.
constexpr int KNOB_Y = 154, KNOB_ROW_H = 70, KNOB_R = 16, KNOBS_X = PANEL_X, KNOBS_W = PANEL_W;
constexpr int SYNTH_INFO_Y = 282, ACCENT_Y = 312, SLIDE_Y = 332, FLAG_H = 14, NAME_Y = 348;
// CHORD: on a panel between the knobs and the lanes, on a sequencer at the right of its line of words.
constexpr int CHORD_X = PANEL_X, CHORD_Y = 301, CHORD_W = 290, CHORD_H = 24, SEQ_CHORD_X = 336, SEQ_CHORD_W = 172;
static_assert(CHORD_Y + CHORD_H + 3 < SLIDE_Y && SYNTH_INFO_Y + 16 <= CHORD_Y - 3, "CHORD fits between");
constexpr int LED_Y = 370, STEP_Y = 383, STEP_H = 56, STEP_W = 27, NUMBER_Y = STEP_Y + STEP_H + 8;
// The mixers: a channel is a column of small knobs, a meter beside its fader, the PRE / POST switch of
// its sends and MUTE. The names of the knobs stand left of the first channel.
constexpr int STRIP_NAME_Y = 110, KNOB_TOP = 152, KNOB_STEP = 20, MIX_KNOB_R = 7;
constexpr int CELL_KNOB_DX = 8, CELL_TEXT_DX = 16, CELL_HALF = 25;   // in a knob's cell, 50 wide
constexpr int VALUE_Y = 420, SEND_Y = 436, SEND_H = 16, MUTE_Y = 455, MUTE_H = 18;
// DESK 8: eight strips and MIX.
constexpr int STRIP_LEFT = 58, STRIP_W = 2 * CELL_HALF, MIX_X = 483, FADER_TOP = 330, FADER_H = 84;
// LIVE 4: four channels and MIX.
constexpr int CH_LEFT = 58, CH_STEP = 91, LIVE_MIX_X = 466, LIVE_FADER_TOP = 330, LIVE_FADER_H = 84;
constexpr int knob_y(int row) { return KNOB_TOP + row * KNOB_STEP; }
static_assert(STRIP_LEFT + STRIPS * STRIP_W <= MIX_X - CELL_HALF, "the strips sit left of MIX");
static_assert(CH_LEFT + CHANNELS * CH_STEP <= LIVE_MIX_X - 42, "the channels sit left of MIX");
// The last knob's cursor ends above the fader's, the fader's above PRE / POST's, its above MUTE.
static_assert(knob_y(knob_slot(KNOB_COUNT - 1)) + KNOB_STEP / 2 <= FADER_TOP - 5, "the knobs end above the fader");
static_assert(VALUE_Y + 13 <= SEND_Y - 3 && SEND_Y + SEND_H + 3 <= MUTE_Y && MUTE_Y + MUTE_H <= PANEL_Y + PANEL_H,
              "PRE / POST and MUTE fit");
// The table: twelve places, four across. The rack's places are as wide.
constexpr int CELL_X = PANEL_X, CELL_Y = 110, CELL_W = 120, CELL_H = 122, CELL_GAP = 6;
constexpr int PLACE_H = 112;
// The shelf: a row of tabs, then a row for each device.
constexpr int TAB_Y = PANEL_Y + 2, SHELF_Y = 136, SHELF_ROW = 37;
// The cables: a row for each output and each input.
constexpr int JACK_Y = 134, JACK_ROW = 43, OUT_X = 216, IN_X = 340;
// A synth's macro knobs stand on its step line; their screen has a row for each knob they move.
constexpr int MACRO_X = 244, MACRO_Y = 279, MACRO_W = 80, MACRO_H = 19, MACRO_STEP = 84;
constexpr int MTOP_Y = 112, MHEAD_Y = 160, MROW_Y = 184, MROW_H = 30;
constexpr int LEGEND_X = 422;   // the lanes' colours
// A synth with knob lanes moves up to make room for the AUTO row under SLIDE, and has the lane's length
// and lock beside CHORD.
struct SynthRows {
    int knobY, knobRowH, infoY, macroY, chordY, chordW, chordH, accentY, slideY, autoY, flagH, nameY;
};
constexpr SynthRows PLAIN_ROWS = {KNOB_Y, KNOB_ROW_H, SYNTH_INFO_Y, MACRO_Y, CHORD_Y, CHORD_W, CHORD_H,
                                  ACCENT_Y, SLIDE_Y, 0, FLAG_H, NAME_Y};
constexpr SynthRows LANE_ROWS  = {150, 66, 268, 265, 285, 252, 22, 311, 326, 341, 12, 355};
constexpr int LANE_X = 272, LANE_W = 144;
static_assert(CHORD_X + LANE_ROWS.chordW + 3 < LANE_X - 3 && LANE_X + LANE_W + 3 <= LEGEND_X, "the lane's box fits");
static_assert(LANE_ROWS.chordY + LANE_ROWS.chordH + 3 < LANE_ROWS.accentY &&
                  LANE_ROWS.autoY + LANE_ROWS.flagH + 2 <= LANE_ROWS.nameY && LANE_ROWS.nameY + 18 <= LED_Y + 4,
              "the three lanes fit");
static_assert(MACRO_X + MACRO_STEP + MACRO_W + 2 <= LEGEND_X, "the macro knobs end before the lanes' colours");
static_assert(MROW_Y + 9 * MROW_H <= PANEL_Y + PANEL_H, "eight knobs and ADD fit");
// The sequencers: parts, a line, their knobs, MINIKEY's keys or QUADKEY's lanes, then the steps.
constexpr int PART_Y = 134, PART_H = 24, PART_W = 120, PART_STEP = 126, SEQ_INFO_Y = 166;
constexpr int SEQ_KNOB_Y = 210, KEY_Y = 266, KEY_H = 36, KEY_W = 32, KEY_STEP = 33, WRITE_X = 416, WRITE_W = 90;
constexpr int KEY_INFO_Y = 308, PREVIEW_Y = 348, VEL_Y = 272, VEL_H = 60, GATE_Y = 340;
constexpr int step_x(int i) { return PANEL_X + i * 31 + i / 4; }
static_assert(PAT_X + (PATTERNS - 1) * PAT_STEP + PAT_W < LEN_X, "LENGTH sits right of the patterns");
static_assert(LEN_X + LEN_W < SWG_X && SWG_X + SWG_W < REC_X && REC_X + REC_W <= PANEL_X + PANEL_W, "then SWING and REC");
static_assert(REC_X + REC_W < CLK_X && CLK_X + CLK_W <= PANEL_X + PANEL_W, "and CLK");
static_assert(step_x(15) + STEP_W <= PANEL_X + PANEL_W, "sixteen steps fit");
static_assert(CELL_X + TABLE_COLUMNS * (CELL_W + CELL_GAP) - CELL_GAP <= PANEL_X + PANEL_W &&
                  CELL_Y + TABLE_PLACES / TABLE_COLUMNS * (PLACE_H + CELL_GAP) - CELL_GAP <= PANEL_Y + PANEL_H,
              "the table's places fit");
// The synths' tab is the longest: every kind but the two drum machines.
static_assert(SHELF_Y + (KIND_COUNT - 2) * SHELF_ROW <= PANEL_Y + PANEL_H, "the shelf's rows fit");
static_assert(JACK_Y + (INPUTS - 1) * JACK_ROW + 14 <= PANEL_Y + PANEL_H, "the jacks fit");

// A drum's name in words, and that of the sound its switch selects.
constexpr const char* LONG_NAMES[synth::drums::VOICES][2] = {
    {"BASS DRUM", nullptr}, {"SNARE DRUM", nullptr}, {"LOW TOM", "LOW CONGA"}, {"MID TOM", "MID CONGA"},
    {"HIGH TOM", "HIGH CONGA"}, {"RIM SHOT", "WOOD STICKS"}, {"HAND CLAP", "SHAKER"}, {"COWBELL", nullptr},
    {"CYMBAL", nullptr}, {"OPEN HAT", nullptr}, {"CLOSED HAT", nullptr}};

void centred(Canvas& c, const std::string& text, int cx, int y, Argb ink, TextSize size = TextSize::NORMAL) {
    c.text(text, cx - c.text_width(text, size) / 2, y, ink, size);
}

// A filled circle.
void disc(Canvas& c, int cx, int cy, int r, Argb ink) {
    for (int y = -r, x = 0; y <= r; ++y) {
        for (x = r; x > 0 && x * x + y * y > r * r + r / 2; --x) {}
        c.fill_rect(cx - x, cy + y, 2 * x + 1, 1, ink);
    }
}

// `text` in `size` when it is `width` wide or less, else small.
TextSize fits(Canvas& c, const std::string& text, int width) {
    return c.text_width(text) <= width ? TextSize::NORMAL : TextSize::SMALL;
}

void draw_title(Canvas& c, const DrawState& s) {
    const Theme&  t = s.theme;
    const Device& d = s.state.rig.device[s.state.device];
    const std::string name = c.cased(kind_def(d.kind).name);
    c.text(name, PANEL_X, TITLE_Y, t.textTitle);
    int x = PANEL_X + c.text_width(name) + 8;
    const int sound = d.kind == DeviceKind::CRATE ? d.pads[s.state.cursor().pad] : d.instrument;
    if (has_patches(d.kind)) {
        // The patch, in the place of the instrument's number: the synth's display.
        const synth::va::Engine& e = *engine_of(d.kind);
        const int n = d.instrument < 0 ? 0
                                       : songcore::va_preset(s.project.instruments[static_cast<size_t>(d.instrument)], e);
        constexpr int W = 170;
        c.stroke_rect(x, TITLE_Y - 3, W, 21, t.textParam, 2);
        // Its number and name.
        const bool picked = n >= 1 && n <= e.presetCount;
        centred(c, picked ? std::to_string(n) + " " + c.cased(e.presets[n - 1].name) : c.cased("PATCH --"), x + W / 2,
                TITLE_Y + 2, t.textValue, TextSize::SMALL);
        if (s.state.cursor().row == Row::PATCH) c.stroke_rect(x - 3, TITLE_Y - 3, W + 6, 21, t.rowCursor, 3);
        x += W + 8;
    } else if (sound >= 0) {
        const std::string inst = c.cased("INST ") + songcore::hex2(sound);
        c.text(inst, x, TITLE_Y, t.textParam);
        x += c.text_width(inst) + 8;
    }
    if (!is_drum(d.kind)) {
        // Its one track, or MUTE; SHARED when other tracks play the instrument and hear the knobs.
        const int  track = d.trackCount > 0 ? d.tracks[0] : -1;
        const bool mute  = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        const std::string at = track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1);
        c.text(at, x, TITLE_Y, mute ? t.meterHigh : t.textParam);
        x += c.text_width(at) + 8;
        if (d.instrument >= 0 && track >= 0 && (tracks_playing(s.project, d.instrument) & ~(1u << track))) {
            const std::string shared = c.cased("SHARED");
            c.text(shared, x, TITLE_Y, t.textTitle, fits(c, shared, RESET_X - 4 - x));
        }
    }
    // RESET, at the right of the title on every panel.
    centred(c, c.cased("RESET"), RESET_X + RESET_W / 2, TITLE_Y + 2, t.textValue, TextSize::SMALL);
    c.stroke_rect(RESET_X, TITLE_Y - 3, RESET_W, 21, t.textParam, 2);
    if (s.state.cursor().row == Row::RESET) c.stroke_rect(RESET_X - 3, TITLE_Y - 3, RESET_W + 6, 21, t.rowCursor, 3);
}

// The table's and the shelf's title: the name and how many tracks are taken.
void draw_table_title(Canvas& c, const DrawState& s, const char* name) {
    const Theme& t      = s.theme;
    const int    tracks = static_cast<int>(s.project.tracks.size());
    c.text(c.cased(name), PANEL_X, TITLE_Y, t.textTitle);
    c.text(c.cased("TRACKS ") + std::to_string(tracks - free_tracks(s.project, s.state.rig)) + "/" +
               std::to_string(tracks),
           270, TITLE_Y, t.textParam);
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

// The step of the panel's knob lane that plays, or -1.
int playing_lane_step(const DrawState& s, const Device& d, int pattern) {
    const int track = d.trackCount > 0 ? d.tracks[0] : -1;
    const int step  = playing_step(s, track, pattern);
    if (step < 0) return -1;
    const songcore::KnobLane* lane = lane_of(s.project, d, pattern);
    return lane ? songcore::lane_step(*lane, step, std::max(s.playheads[track].laneCount, 0)) : step;
}

// The step a take writes knobs on now: REC records the panel's synth while the song plays. Else -1.
int recorded_step(const DrawState& s) {
    const Recorder& r = s.state.rec;
    if (!r.armed || r.song || !s.state.has_lanes()) return -1;
    return playing_lane_step(s, s.state.rig.device[s.state.device], s.state.cursor().pattern);
}

// The eight patterns, the length, the swing and REC. A ">" marks the pattern playing; a blinking one, the queued.
// `cursor` is the place on this row the cursor is on, or -1.
void draw_patterns(Canvas& c, const DrawState& s, int length, int cursor) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    for (int i = 0; i < PATTERNS; ++i) {
        const int  x     = PAT_X + i * PAT_STEP;
        const bool shown = i == v.pattern;
        bool filled = false, playing = false, queued = false, fast = false;
        for (int k = 0; k < d.trackCount; ++k) {
            const int track = d.tracks[k];
            for (int at = 0; !filled && at < ALL_STEPS; ++at) {
                const songcore::PhraseStep* st = find_step(s.project, track, i, at);
                filled = st && songcore::step_has_note(*st) && device_plays(d, st->instrument);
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
        if (cursor == i)
            c.stroke_rect(x - 3, PAT_Y - 3, PAT_W + 6, PAT_H + 6, t.rowCursor, 3);
    }

    const bool lanes = s.state.has_lanes();
    const int  lenX = lanes ? LL_LEN_X : LEN_X, lenW = lanes ? LL_LEN_W : LEN_W, swgX = lanes ? LL_SWG_X : SWG_X,
              swgW = lanes ? LL_SWG_W : SWG_W, recX = lanes ? LL_REC_X : REC_X, recW = lanes ? LL_REC_W : REC_W,
              clkX = lanes ? LL_CLK_X : CLK_X, clkW = lanes ? LL_CLK_W : CLK_W;
    // A synth's row is narrower: its numbers and REC are small.
    const TextSize number  = lanes ? TextSize::SMALL : TextSize::NORMAL;
    const int      numberY = lanes ? 4 : 3;
    c.stroke_rect(lenX, PAT_Y, lenW, PAT_H, t.textParam, 2);
    c.text(c.cased("LEN"), lenX + 4, PAT_Y + 4, t.textParam, TextSize::SMALL);
    c.text(std::to_string(length), lenX + 40, PAT_Y + numberY, t.textValue, number);
    if (cursor == SLOT_LENGTH)
        c.stroke_rect(lenX - 3, PAT_Y - 3, lenW + 6, PAT_H + 6, t.rowCursor, 3);

    // SWING of this pattern; -- for a groove of the user's own.
    const int swing = device_swing(s.project, d, v.pattern);
    c.stroke_rect(swgX, PAT_Y, swgW, PAT_H, t.textParam, 2);
    c.text(c.cased("SWG"), swgX + 4, PAT_Y + 4, t.textParam, TextSize::SMALL);
    c.text(swing < 0 ? std::string("--") : std::to_string(SWING_PERCENT[swing]), swgX + 40, PAT_Y + numberY, t.textValue,
           number);
    if (cursor == SLOT_SWING)
        c.stroke_rect(swgX - 3, PAT_Y - 3, swgW + 6, PAT_H + 6, t.rowCursor, 3);

    // REC, lit while it is on; SONG where a take writes SONG's rows.
    const Recorder& r = s.state.rec;
    c.fill_rect(recX, PAT_Y, recW, PAT_H, r.armed ? t.meterHigh : t.background);
    c.stroke_rect(recX, PAT_Y, recW, PAT_H, r.armed ? t.meterHigh : t.textParam, 2);
    centred(c, c.cased(r.song ? (lanes ? "SNG" : "SONG") : "REC"), recX + recW / 2, PAT_Y + numberY,
            r.armed ? t.background : t.textValue, number);
    if (cursor == SLOT_REC)
        c.stroke_rect(recX - 3, PAT_Y - 3, recW + 6, PAT_H + 6, t.rowCursor, 3);

    // OVERDUB, lit while it is on.
    if (lanes) {
        c.fill_rect(LL_OVR_X, PAT_Y, LL_OVR_W, PAT_H, r.overdub ? t.rowSelection : t.background);
        c.stroke_rect(LL_OVR_X, PAT_Y, LL_OVR_W, PAT_H, t.textParam, 2);
        centred(c, c.cased("DUB"), LL_OVR_X + LL_OVR_W / 2, PAT_Y + 4, r.overdub ? t.background : t.textValue,
                TextSize::SMALL);
        if (cursor == SLOT_OVERDUB)
            c.stroke_rect(LL_OVR_X - 3, PAT_Y - 3, LL_OVR_W + 6, PAT_H + 6, t.rowCursor, 3);
    }

    // CLK, lit while the metronome is on.
    if (!s.state.has_click()) return;
    c.fill_rect(clkX, PAT_Y, clkW, PAT_H, s.click ? t.rowSelection : t.background);
    c.stroke_rect(clkX, PAT_Y, clkW, PAT_H, t.textParam, 2);
    centred(c, c.cased("CLK"), clkX + clkW / 2, PAT_Y + 4, s.click ? t.background : t.textValue, TextSize::SMALL);
    if (cursor == SLOT_CLICK)
        c.stroke_rect(clkX - 3, PAT_Y - 3, clkW + 6, PAT_H + 6, t.rowCursor, 3);
}

// One of the sixteen step buttons; `past` is a step after the pattern's end.
void draw_step(Canvas& c, const Theme& t, int i, int number, bool on, bool taken, bool past, bool cursor,
               bool playhead) {
    const int x = step_x(i);
    c.fill_rect(x + 9, LED_Y, 8, 8, playhead ? t.textValue : t.background);
    c.stroke_rect(x + 9, LED_Y, 8, 8, t.textEmpty);
    c.fill_rect(x, STEP_Y, STEP_W, STEP_H, on && !past ? t.rowSelection : t.background);
    c.stroke_rect(x, STEP_Y, STEP_W, STEP_H, past ? t.textEmpty : i % 4 == 0 ? t.textValue : t.textParam, 2);
    if (taken) centred(c, "/", x + STEP_W / 2, STEP_Y + 20, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, STEP_Y - 3, STEP_W + 6, STEP_H + 6, t.rowCursor, 3);
    centred(c, std::to_string(number), x + STEP_W / 2, NUMBER_Y,
            cursor ? t.textValue : past ? t.textEmpty : t.textParam, TextSize::SMALL);
}

// X2, X3: more than one SONG cell plays the phrase under the cursor, so an edit changes them all.
void draw_uses(Canvas& c, const DrawState& s, int track, int y, int x) {
    const DeviceView& v = s.state.cursor();
    if (track < 0) return;
    const int id   = step_phrase(s.project, track, v.pattern, v.at());
    const int uses = id < 0 ? 0 : phrase_uses(s.project, id);
    if (uses > 1) c.text(c.cased("X") + std::to_string(uses), x, y, s.theme.textTitle);
}

// One cell of the accent or the slide lane.
void draw_flag(Canvas& c, const Theme& t, int i, int y, bool on, Argb ink, bool past, bool cursor, int h = FLAG_H) {
    const int x = step_x(i) + 2;
    c.fill_rect(x, y, STEP_W - 4, h, on && !past ? ink : t.background);
    c.stroke_rect(x, y, STEP_W - 4, h, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, y - 3, STEP_W + 2, h + 6, t.rowCursor, 2);
}

void draw_knobs(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)] : fresh;

    const int count = knob_count(d.kind), perRow = knobs_per_row(count), w = KNOBS_W / perRow;
    // Where a name is wider than its place, every other knob has its value first and its name under that.
    bool crowded = false;
    for (int i = 0; i < count; ++i)
        crowded = crowded || c.text_width(c.cased(knob_at(ins, d.kind, i).name), TextSize::SMALL) > w;
    const bool       lanes = s.state.has_lanes();
    const SynthRows& at    = lanes ? LANE_ROWS : PLAIN_ROWS;
    // A step of the lane whose values the knobs show: the one being set, else while REC records, the one
    // that plays.
    const int  shown   = s.state.editing_lane() ? s.state.laneEdit : recorded_step(s);
    for (int i = 0; i < count; ++i) {
        const int  cx     = KNOBS_X + (i % perRow) * w + w / 2, cy = at.knobY + (i / perRow) * at.knobRowH;
        const bool cursor = (v.row == Row::KNOBS || s.state.editing_lane()) && v.knob == i;
        Knob k = knob_at(ins, d.kind, i);
        if (lanes && shown >= 0) k.value = lane_value(s.project, d, v.pattern, shown, i);
        const bool held = s.state.editing_lane() && lane_holds(s.project, d, v.pattern, shown, i);
        pt::ui::draw_knob(c, cx, cy, KNOB_R, static_cast<double>(std::max(k.value, 0)) / k.top,
                          k.value == k.def && k.def == 0x80, t);
        const bool low = crowded && i % 2;
        centred(c, c.cased(k.name), cx, cy + KNOB_R + (low ? 19 : 7), cursor ? t.textValue : t.textParam,
                TextSize::SMALL);
        const std::string value = k.field == Field::FILTER ? c.cased(pt::ui::filter_types()[static_cast<size_t>(k.value)])
                                  : k.value < 0            ? std::string("--")
                                                           : songcore::hex2(k.value);
        centred(c, value, cx, cy + KNOB_R + (low ? 6 : crowded ? 20 : 23), held ? t.textTitle : t.textValue,
                TextSize::SMALL);
        const int half = std::min(37, w / 2);
        if (cursor) c.stroke_rect(cx - half, cy - KNOB_R - 5, 2 * half, 2 * KNOB_R + 43, t.rowCursor, 3);
    }

    // A sampler and a SoundFont player are silent with no file.
    if (d.kind == DeviceKind::SAMPLER && !ins.sampleFilePath)
        centred(c, c.cased("NO SAMPLE: ADD IT ON INSTRUMENT"), CENTER_X, KNOB_Y + KNOB_ROW_H + 20,
                t.textTitle, TextSize::SMALL);
    if (d.kind == DeviceKind::SOUNDFONT && !ins.soundfontPath)
        centred(c, c.cased("NO SOUNDFONT: ADD IT ON INSTRUMENT"), CENTER_X, KNOB_Y + KNOB_ROW_H,
                t.textTitle, TextSize::SMALL);
}

// The panel's two macro knobs, on the step's line.
void draw_macros(Canvas& c, const DrawState& s, const Device& d, const DeviceView& v) {
    const Theme& t = s.theme;
    for (int i = 0; i < MACROS; ++i) {
        const Macro& m = d.macro[i];
        const int    x = MACRO_X + i * MACRO_STEP;
        const int    top = (s.state.has_lanes() ? LANE_ROWS : PLAIN_ROWS).macroY;
        c.stroke_rect(x, top, MACRO_W, MACRO_H, m.count > 0 ? t.textParam : t.textEmpty, 2);
        pt::ui::draw_knob(c, x + 12, top + MACRO_H / 2, 6, m.value / 255.0, false, t);
        c.text("M" + std::to_string(i + 1) + " " + (m.count > 0 ? songcore::hex2(m.value) : std::string("--")), x + 23,
               top + 6, m.count > 0 ? t.textValue : t.textParam, TextSize::SMALL);
        if (v.row == Row::MACRO && v.macro == i)
            c.stroke_rect(x - 2, top - 2, MACRO_W + 4, MACRO_H + 4, t.rowCursor, 3);
    }
}

// A macro knob's screen: the knob, then each knob it moves with FROM, TO and where it stands, then ADD.
void draw_macro(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const Macro&      m = d.macro[v.macro];
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)] : fresh;
    const int row = std::clamp(s.state.macroRow, 0, m.count + (m.count < MACRO_KNOBS_MOST ? 1 : 0));

    pt::ui::draw_knob(c, 32, MTOP_Y + 14, 15, m.value / 255.0, false, t);
    c.text("M" + std::to_string(v.macro + 1) + " " + (m.count > 0 ? songcore::hex2(m.value) : std::string("--")), 58,
           MTOP_Y + 7, t.textValue);
    if (row == 0) c.stroke_rect(PANEL_X, MTOP_Y - 4, 160, 36, t.rowCursor, 3);

    constexpr int COL[4] = {16, 190, 290, 390};
    const char*   heads[4] = {"KNOB", "FROM", "TO", "NOW"};
    for (int i = 0; i < 4; ++i) c.text(c.cased(heads[i]), COL[i], MHEAD_Y, t.textTitle, TextSize::SMALL);
    for (int i = 0; i < m.count; ++i) {
        const MacroTarget& target = m.target[i];
        const Knob         k      = knob_at(ins, d.kind, target.knob);
        const int          y      = MROW_Y + i * MROW_H;
        const std::string  cells[4] = {k.name, knob_words(k, target.from), knob_words(k, target.to),
                                       knob_words(k, k.value)};
        for (int col = 0; col < 4; ++col)
            c.text(c.cased(cells[col]), COL[col], y, col < 3 ? t.textValue : t.textParam);
        if (row == i + 1) c.stroke_rect(COL[s.state.macroCol] - 6, y - 5, s.state.macroCol == 0 ? 160 : 96, MROW_H,
                                        t.rowCursor, 3);
    }
    if (m.count < MACRO_KNOBS_MOST) {
        const int y = MROW_Y + m.count * MROW_H;
        c.text(c.cased("+ ADD A KNOB"), COL[0], y, t.textParam);
        if (row == m.count + 1) c.stroke_rect(COL[0] - 6, y - 5, 230, MROW_H, t.rowCursor, 3);
    }
}

// The chord of the step under the cursor, by name.
void draw_chord(Canvas& c, const DrawState& s, const Device& d, const DeviceView& v, int x, int y, int w,
                TextSize size, bool cursor, int h = CHORD_H) {
    const Theme& t     = s.theme;
    const songcore::PhraseStep* st =
        d.trackCount > 0 ? find_step(s.project, d.tracks[0], v.pattern, v.at()) : nullptr;
    const bool own   = st && songcore::step_has_note(*st) && st->instrument == d.instrument;
    const int  shape = own ? chord_of(*st) : CHORD_NONE;
    const std::string words = !own                  ? "CHORD ---"
                              : shape != CHORD_NONE ? std::string("CHORD ") + songcore::CHORDS[shape].name
                              : free_fx(*st) < 0    ? "CHORD: FX FULL"
                                                    : "CHORD NONE";
    c.stroke_rect(x, y, w, h, own ? t.textParam : t.textEmpty, 2);
    centred(c, c.cased(words), x + w / 2, y + (size == TextSize::SMALL ? 7 : h < CHORD_H ? 4 : 5), own ? t.textValue : t.textParam,
            size);
    if (cursor) c.stroke_rect(x - 3, y - 3, w + 6, h + 6, t.rowCursor, 3);
}

// Why a device has no CHORD.
std::string no_chord_words(const Device& d) {
    return std::string("NO CHORD: ") + kind_def(d.kind).name + " PLAYS ONE NOTE";
}

void draw_synth(Canvas& c, const DrawState& s) {
    const Theme&      t      = s.theme;
    const Device&     d      = s.state.rig.device[s.state.device];
    const DeviceView& v      = s.state.cursor();
    const int         track  = d.trackCount > 0 ? d.tracks[0] : -1;
    const int         length = pattern_length(s.project, d, v.pattern);
    const int         first  = v.page * BLOCK;
    const bool        acid   = d.kind == DeviceKind::ACID;
    const bool        lanes  = s.state.has_lanes();
    const SynthRows&  rows   = lanes ? LANE_ROWS : PLAIN_ROWS;
    draw_patterns(c, s, length, v.row == Row::PATTERN ? v.slot : -1);
    draw_knobs(c, s);

    // The line in the middle: what the cursor is on.
    std::string info;
    {
        const std::string step = c.cased("STEP ") + std::to_string(v.at() + 1);
        if (v.row == Row::ACCENT) info = c.cased("ACCENT, ") + step;
        else if (v.row == Row::SLIDE) info = c.cased("SLIDE, ") + step;
        else if (v.row == Row::LANE) info = c.cased("AUTO LENGTH");
        else if (v.row == Row::AUTO) {
            const int page = lane_page(s.project, d, v.pattern, v.page, v.lanePage, length);
            info = c.cased("AUTO, STEP ") + std::to_string(page * BLOCK + v.step + 1);
        }
        else info = step;
        if (s.state.editing_lane()) info = c.cased("EDIT STEP ") + std::to_string(s.state.laneEdit + 1) + c.cased(", B: DONE");
        // A transposed chain plays the stored note elsewhere.
        const int chain = track < 0 ? -1 : songcore::chain_at(s.project, track, v.pattern);
        if (chain >= 0) {
            const songcore::Chain& ch  = s.project.chains[static_cast<size_t>(chain)];
            const int              row = block_row(ch, v.page);
            if (row >= 0 && ch.transposeValues[static_cast<size_t>(row)] != 0) info += c.cased(" TSP");
        }
    }
    c.text(info, PANEL_X, rows.infoY, s.state.editing_lane() ? t.textTitle : t.textValue);
    if (v.row != Row::AUTO && v.row != Row::LANE)
        draw_uses(c, s, track, rows.infoY, PANEL_X + c.text_width(info) + 6);
    if (!s.state.editing_lane()) draw_macros(c, s, d, v);   // the line that says how to leave needs their room
    if (plays_chords(d.kind))
        draw_chord(c, s, d, v, CHORD_X, rows.chordY, rows.chordW, TextSize::NORMAL, v.row == Row::CHORD, rows.chordH);
    else
        c.text(c.cased(lanes ? std::string(kind_def(d.kind).name) + " PLAYS ONE NOTE" : no_chord_words(d)), PANEL_X,
               rows.chordY + (lanes ? 6 : -1), t.textParam, TextSize::SMALL);
    // The lanes' colours.
    if (acid) {
        c.fill_rect(LEGEND_X, rows.infoY, 10, 8, t.meterHigh);
        c.text(c.cased("ACCENT"), LEGEND_X + 14, rows.infoY - 1, t.textParam, TextSize::SMALL);
    }
    const int slideY = rows.infoY + (acid ? 12 : 0);
    c.fill_rect(LEGEND_X, slideY, 10, 8, t.textValue);
    c.text(c.cased("SLIDE"), LEGEND_X + 14, slideY - 1, t.textParam, TextSize::SMALL);

    // The lane's length and lock, and the colour of its row.
    const int lanePage = lanes ? lane_page(s.project, d, v.pattern, v.page, v.lanePage, length) : 0;
    const int laneEnd  = lanes ? lane_length(s.project, d, v.pattern, length) : 0;
    const int laneHead = lanes ? playing_lane_step(s, d, v.pattern) : -1;
    if (lanes) {
        const bool locked = lane_locked(s.project, d, v.pattern);
        c.stroke_rect(LANE_X, rows.chordY, LANE_W, rows.chordH, t.textParam, 2);
        centred(c, c.cased("AUTO " + std::to_string(laneEnd) + (locked ? " LOCK" : " FREE")), LANE_X + LANE_W / 2,
                rows.chordY + 6, t.textValue, TextSize::SMALL);
        if (v.row == Row::LANE) c.stroke_rect(LANE_X - 3, rows.chordY - 3, LANE_W + 6, rows.chordH + 6, t.rowCursor, 3);
        c.fill_rect(LEGEND_X, slideY + 12, 10, 8, t.textTitle);
        const std::string name = lanePage == 0 ? std::string("AUTO")
                                               : "AUTO " + std::to_string(lanePage * BLOCK + 1) + "-";
        c.text(c.cased(name), LEGEND_X + 14, slideY + 11, t.textParam, TextSize::SMALL);
    }

    const int head = playing_step(s, track, v.pattern);
    for (int i = 0; i < BLOCK; ++i) {
        const int  at   = first + i;
        const bool past = at >= length;
        const songcore::PhraseStep* st = track < 0 ? nullptr : find_step(s.project, track, v.pattern, at);
        const bool own = st && songcore::step_has_note(*st) && st->instrument == d.instrument;
        const bool off = st && songcore::note_is_off(st->note);
        if (acid)
            draw_flag(c, t, i, rows.accentY, own && st->volume >= ACCENT_FROM, t.meterHigh, past,
                      v.row == Row::ACCENT && v.step == i, rows.flagH);
        draw_flag(c, t, i, rows.slideY, own && has_slide(*st), t.textValue, past, v.row == Row::SLIDE && v.step == i,
                  rows.flagH);
        if (lanes) {
            const int  step   = lanePage * BLOCK + i;
            const bool beyond = step >= laneEnd;
            const bool holds  = lane_holds(s.project, d, v.pattern, step);
            const bool back   = lane_returns(s.project, d, v.pattern, step);
            const bool cursor = v.row == Row::AUTO && v.step == i;
            draw_flag(c, t, i, rows.autoY, holds && !back, t.textTitle, beyond, cursor, rows.flagH);
            const int x = step_x(i) + 2;
            // Half a box: the step only puts knobs back where the instrument has them.
            if (holds && back && !beyond) c.fill_rect(x, rows.autoY + rows.flagH / 2, STEP_W - 4, rows.flagH / 2, t.textTitle);
            if (step == laneHead) c.stroke_rect(x, rows.autoY, STEP_W - 4, rows.flagH, t.textValue, 3);
            if (s.state.editing_lane() && s.state.laneEdit == step)
                c.stroke_rect(x - 3, rows.autoY - 3, STEP_W + 2, rows.flagH + 6, t.textTitle, 3);
        }
        if (own || off) {
            std::string name = songcore::note_name(st->note);
            if (name.size() == 3 && name[1] == '-') name.erase(1, 1);   // "A-1" reads "A1"
            // A sharp is wider than its step: every other one stands a line lower.
            centred(c, name, step_x(i) + STEP_W / 2, rows.nameY + (name.size() > 2 && i % 2 ? (lanes ? 8 : 10) : 0),
                    past ? t.textEmpty : v.step == i ? t.textValue : t.textParam, TextSize::SMALL);
        }
        draw_step(c, t, i, at + 1, own, st && songcore::step_has_note(*st) && !own, past,
                  v.row == Row::STEPS && v.step == i, head == at);
    }
}

void draw_small_knob(Canvas& c, const Theme& t, int cx, int cy, double turn, bool centre);

// One place of BOOM's knob columns: a knob, or the switch to the drum's second sound.
void draw_boom_knob(Canvas& c, const Theme& t, const synth::drums::Patch& patch, int column, int place, int cx,
                    int y, bool cursor) {
    int                   k    = 0;
    const pt::ui::DrumKnob knob = boom_knob(column, place, k);
    if (knob == pt::ui::DrumKnob::NONE) return;
    const int   voice = column == 0 ? 0 : PAD_VOICE[column - 1];
    std::string name  = "LEV";   // short: a column is six letters wide; the line below has the word
    if (knob == pt::ui::DrumKnob::SWITCH) {
        const bool other = patch.other >> voice & 1;   // up: the second sound, named below
        c.stroke_rect(cx - 6, y, 12, 18, t.textParam, 2);
        c.fill_rect(cx - 4, other ? y + 2 : y + 10, 8, 6, other ? t.textTitle : t.textValue);
        name = synth::drums::DEFS[voice].other;
    } else {
        double turn = (column == 0 ? patch.accent : patch.level[voice]) / 255.0;
        if (knob == pt::ui::DrumKnob::TONE) {
            turn = patch.knob[voice][k] / static_cast<double>(synth::drums::STEPS - 1);
            const std::string full = synth::drums::DEFS[voice].knob[k];
            name = full == "TUNING" ? "TUN" : full == "DECAY" ? "DEC" : full == "SNAPPY" ? "SNP"
                   : full == "TONE" ? "TON" : full;
        }
        draw_small_knob(c, t, cx, y + MIX_KNOB_R, turn, /*centre=*/false);
    }
    centred(c, c.cased(name), cx, y + 2 * MIX_KNOB_R + 1, cursor ? t.textValue : t.textParam, TextSize::SMALL);
    if (cursor) c.stroke_rect(cx - BPAD_W / 2, y - 1, BPAD_W, BKNOB_H + 2, t.rowCursor, 2);
}

void draw_drums(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const int         voice = PAD_VOICE[v.pad];
    const int         column = boom_column(v);
    const synth::drums::Patch fresh;
    const synth::drums::Patch& patch =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)].drum : fresh;

    const int length = pattern_length(s.project, d, v.pattern);
    const int first  = v.page * BLOCK;   // the step on the left button
    draw_patterns(c, s, length, v.row == Row::PATTERN ? v.slot : -1);

    for (int i = 0; i < BOOM_COLUMNS; ++i) {
        const int  x   = BPAD_X + i * BPAD_STEP;
        const bool lit = i == column;
        for (int place = 0; place < BOOM_KNOBS; ++place)
            draw_boom_knob(c, t, patch, i, place, x + BPAD_W / 2, BKNOB_Y + place * BKNOB_H,
                           lit && v.row == Row::KNOBS && v.knob == place);
        c.fill_rect(x, BPAD_Y, BPAD_W, BPAD_H, lit ? t.rowSelection : t.background);
        c.stroke_rect(x, BPAD_Y, BPAD_W, BPAD_H, t.textParam, 2);
        if (lit && v.row == Row::PADS)
            c.stroke_rect(x - 3, BPAD_Y - 3, BPAD_W + 6, BPAD_H + 6, t.rowCursor, 3);
        centred(c, i == 0 ? "AC" : synth::drums::voice_name(patch, PAD_VOICE[i - 1]), x + BPAD_W / 2, BPAD_Y + 5,
                lit ? t.background : t.textValue);
    }

    // Under the pads, their track: MUTE while the track is muted.
    for (int left = 0; left < PADS;) {
        int last = left;   // the groups of one track are under one line
        while (last + 1 < PADS && drum_track(d, PAD_VOICE[last + 1]) == drum_track(d, PAD_VOICE[left])) ++last;
        const int x = BPAD_X + (left + 1) * BPAD_STEP, w = (last - left) * BPAD_STEP + BPAD_W;
        const int track = drum_track(d, PAD_VOICE[left]);
        const bool mute = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        c.fill_rect(x, BPAD_Y + BPAD_H + 4, w, 2, mute ? t.meterHigh : t.textParam);
        centred(c, track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1),
                x + w / 2, BPAD_Y + BPAD_H + 9, mute ? t.meterHigh : t.textParam, TextSize::SMALL);
        left = last + 1;
    }

    // The line in the middle: a message, else the drum and the knob or the step.
    std::string info;
    {
        const bool other = (patch.other >> voice & 1) && LONG_NAMES[voice][1];
        info = c.cased(v.ac ? "ACCENT" : LONG_NAMES[voice][other ? 1 : 0]);
        if (v.row == Row::STEPS) info += c.cased(", STEP ") + std::to_string(v.at() + 1);
        if (v.row == Row::KNOBS) {
            int k = 0;
            switch (boom_knob(column, v.knob, k)) {
                case pt::ui::DrumKnob::LEVEL:
                    info += c.cased(" LEVEL ") + songcore::hex2(v.ac ? patch.accent : patch.level[voice]);
                    break;
                case pt::ui::DrumKnob::TONE:
                    info += " " + c.cased(synth::drums::DEFS[voice].knob[k]) + " " +
                            std::to_string(patch.knob[voice][k] + 1) + c.cased(" OF 5");
                    break;
                case pt::ui::DrumKnob::SWITCH:
                    info = c.cased("SWITCH: ") + info;
                    break;
                case pt::ui::DrumKnob::NONE: break;
            }
        }
    }
    c.text(info, PANEL_X, BINFO_Y, t.textValue);
    if (!v.ac) draw_uses(c, s, drum_track(d, voice), BINFO_Y, 470);

    // The accent track and every drum's steps at once, the column's lane framed.
    bool taken[BLOCK]  = {};
    bool accent[BLOCK] = {};
    int  mask[BLOCK]   = {};
    for (int i = 0; i < BLOCK; ++i) {
        for (int track = 0; track < d.trackCount; ++track)
            if (const songcore::PhraseStep* st = find_step(s.project, d.tracks[track], v.pattern, first + i)) {
                mask[i] |= songcore::drum_step_mask(*st, d.instrument);
                accent[i] = accent[i] || songcore::drum_step_accent(*st, d.instrument);
            }
        const int track = drum_track(d, voice);
        if (const songcore::PhraseStep* st = track < 0 ? nullptr
                                                       : find_step(s.project, track, v.pattern, first + i))
            taken[i] = songcore::step_has_note(*st) && st->instrument != d.instrument;
    }
    for (int lane = 0; lane < BOOM_COLUMNS; ++lane) {   // AC on top
        const int y = BLANE_Y + lane * BLANE_H;
        for (int i = 0; i < BLOCK; ++i) {
            const bool on = lane == 0 ? accent[i] : mask[i] >> PAD_VOICE[lane - 1] & 1;
            c.fill_rect(step_x(i) + 3, y, 21, BLANE_H - 2,
                        !on                   ? t.background
                        : first + i >= length ? t.textEmpty
                        : lane == column      ? t.textValue
                        : lane == 0           ? t.textTitle
                                              : t.textParam);
        }
    }
    c.stroke_rect(PANEL_X, BLANE_Y + column * BLANE_H - 2, PANEL_W, BLANE_H + 2, t.rowCursor);

    const int head = playing_step(s, drum_track(d, voice), v.pattern);
    for (int i = 0; i < BLOCK; ++i)
        draw_step(c, t, i, first + i + 1, v.ac ? accent[i] : mask[i] >> voice & 1, !v.ac && taken[i],
                  first + i >= length, v.row == Row::STEPS && v.step == i, head == first + i);
}

// CRATE: eight pads, the pad's six knobs, a lane for each pad, the accents and the steps.
constexpr int CPAD_X = PANEL_X, CPAD_W = 58, CPAD_STEP = 62, CKNOB_Y = 206, CINFO_Y = 250;
constexpr int CLANE_Y = 272, CLANE_H = 10, CACCENT_Y = 354;
static_assert(CPAD_X + (CRATE_PADS - 1) * CPAD_STEP + CPAD_W <= PANEL_X + PANEL_W, "CRATE's pads fit");
static_assert(CLANE_Y + CRATE_PADS * CLANE_H <= CACCENT_Y && CACCENT_Y + FLAG_H <= LED_Y, "CRATE's lanes fit");

void draw_crate(Canvas& c, const DrawState& s) {
    const Theme&      t      = s.theme;
    const Device&     d      = s.state.rig.device[s.state.device];
    const DeviceView& v      = s.state.cursor();
    const int         length = pattern_length(s.project, d, v.pattern);
    const int         first  = v.page * BLOCK;
    const int         id     = d.pads[v.pad];
    const songcore::Instrument fresh;
    const songcore::Instrument& ins = id >= 0 ? s.project.instruments[static_cast<size_t>(id)] : fresh;
    draw_patterns(c, s, length, v.row == Row::PATTERN ? v.slot : -1);

    for (int i = 0; i < CRATE_PADS; ++i) {
        const int  x   = CPAD_X + i * CPAD_STEP;
        const bool lit = i == v.pad;
        c.fill_rect(x, PAD_Y, CPAD_W, PAD_H, lit ? t.rowSelection : t.background);
        c.stroke_rect(x, PAD_Y, CPAD_W, PAD_H, t.textParam, 2);
        if (lit && v.row == Row::PADS) c.stroke_rect(x - 3, PAD_Y - 3, CPAD_W + 6, PAD_H + 6, t.rowCursor, 3);
        const std::string label = c.cased(crate_label(s.project, d, i));
        centred(c, label, x + CPAD_W / 2, PAD_Y + 7, lit ? t.background : t.textValue, fits(c, label, CPAD_W - 4));
    }
    // Under each half, its track (one track: one line under all): MUTE while the track is muted.
    const bool one = crate_track(d, 0) == crate_track(d, CRATE_PER_TRACK);
    for (int half = 0; half < (one ? 1 : CRATE_PADS / CRATE_PER_TRACK); ++half) {
        const int  x     = CPAD_X + half * CRATE_PER_TRACK * CPAD_STEP;
        const int  w     = ((one ? CRATE_PADS : CRATE_PER_TRACK) - 1) * CPAD_STEP + CPAD_W;
        const int  track = crate_track(d, half * CRATE_PER_TRACK);
        const bool mute  = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        c.fill_rect(x, PAD_Y + PAD_H + 4, w, 2, mute ? t.meterHigh : t.textParam);
        centred(c, track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1),
                x + w / 2, PAD_Y + PAD_H + 9, mute ? t.meterHigh : t.textParam, TextSize::SMALL);
    }

    for (int i = 0; i < CRATE_KNOBS; ++i) {
        const CrateKnob knob   = static_cast<CrateKnob>(i);
        const int       cx     = KNOBS_X + i * (KNOBS_W / CRATE_KNOBS) + KNOBS_W / CRATE_KNOBS / 2;
        const bool      cursor = v.row == Row::KNOBS && v.knob == i;
        const int       value  = crate_value(ins, knob);
        std::string     words;
        if (knob == CrateKnob::SAMPLE || knob == CrateKnob::KIT) {
            c.stroke_rect(cx - 24, CKNOB_Y - 10, 48, 20, t.textParam, 2);
            // KIT's button shows the kit on the pads.
            const std::string kit = knob == CrateKnob::KIT ? crate_kit_name(s.project, d) : std::string();
            centred(c, knob != CrateKnob::KIT ? std::string("< >") : kit.empty() ? std::string("--") : c.cased(kit.substr(0, 4)),
                    cx, CKNOB_Y - 5, t.textValue, TextSize::SMALL);
        } else {
            const double turn = knob == CrateKnob::TUNE ? (value + CRATE_TUNE) / (2.0 * CRATE_TUNE) : value / 255.0;
            pt::ui::draw_knob(c, cx, CKNOB_Y, 13, turn, knob == CrateKnob::TUNE, t);
            words = knob != CrateKnob::TUNE ? songcore::hex2(value)
                                            : (value > 0 ? "+" : "") + std::to_string(value);
        }
        centred(c, c.cased(CRATE_KNOB_NAMES[i]), cx, CKNOB_Y + 18, cursor ? t.textValue : t.textParam,
                TextSize::SMALL);
        if (!words.empty()) centred(c, words, cx, CKNOB_Y + 30, t.textValue, TextSize::SMALL);
        if (cursor) c.stroke_rect(cx - 35, CKNOB_Y - 18, 70, 62, t.rowCursor, 3);
    }

    // The line in the middle: the pad, the step and the pad's file.
    std::string info;
    {
        info = c.cased("PAD ") + std::to_string(v.pad + 1);
        if (v.row == Row::STEPS || v.row == Row::ACCENT) info += c.cased(", STEP ") + std::to_string(v.at() + 1);
        std::string file = id >= 0 ? crate_file_name(ins) : std::string(CRATE_KIT[v.pad].file);
        if (id < 0) file = file.substr(file.find('/') + 1, file.find_last_of('.') - file.find('/') - 1);
        if (file.size() > 12) file.resize(12);
        info += " " + (file.empty() ? c.cased("NO SAMPLE") : c.cased(file));
    }
    c.text(info, PANEL_X, CINFO_Y, t.textValue);
    const int track = crate_track(d, v.pad);
    draw_uses(c, s, track, CINFO_Y, 474);

    int  mask[BLOCK]   = {};
    bool taken[BLOCK]  = {};
    bool accent[BLOCK] = {};
    for (int i = 0; i < BLOCK; ++i)
        for (int k = 0; k < d.trackCount; ++k) {
            const songcore::PhraseStep* st = find_step(s.project, d.tracks[k], v.pattern, first + i);
            if (!st) continue;
            const int pads = crate_pads_on(d, *st);
            mask[i] |= pads;
            if (pads >> v.pad & 1)
                accent[i] = (st->instrument == d.pads[v.pad] ? st->volume : more_volume(*st, d.pads[v.pad])) >= CRATE_ACCENT;
            if (d.tracks[k] == track && songcore::step_has_note(*st) && !pads) taken[i] = true;
        }
    for (int lane = 0; lane < CRATE_PADS; ++lane) {
        const int y = CLANE_Y + lane * CLANE_H;
        for (int i = 0; i < BLOCK; ++i)
            c.fill_rect(step_x(i) + 3, y, 21, CLANE_H - 3,
                        !(mask[i] >> lane & 1)  ? t.background
                        : first + i >= length   ? t.textEmpty
                        : lane == v.pad         ? t.textValue
                                                : t.textParam);
    }
    c.stroke_rect(PANEL_X, CLANE_Y + v.pad * CLANE_H - 2, PANEL_W, CLANE_H + 1, t.rowCursor);

    const int head = playing_step(s, track, v.pattern);
    for (int i = 0; i < BLOCK; ++i) {
        const bool past = first + i >= length;
        draw_flag(c, t, i, CACCENT_Y, accent[i], t.meterHigh, past, v.row == Row::ACCENT && v.step == i);
        draw_step(c, t, i, first + i + 1, mask[i] >> v.pad & 1, taken[i], past,
                  v.row == Row::STEPS && v.step == i, head == first + i);
    }
}

// What a strip is called: the drum group, the synth, else the start of its instrument's type.
std::string strip_name(const DrawState& s, int track, int instrument) {
    static const char* const GROUPS[] = {"BD", "SD", "HH"};
    static const char* const SHORT[KIND_COUNT] = {"",    "ACD", "MON", "PLY", "SCK", "FM",
                                                  "MCR", "SMP", "SF",  "MID", "CR"};
    for (int k = 0; k < s.state.rig.count; ++k) {
        const Device& d = s.state.rig.device[k];
        for (int i = 0; i < d.trackCount; ++i)
            if (d.tracks[i] == track)
                // A track taken for a second sound has no group of its own.
                return is_drum(d.kind) && i >= kind_def(d.kind).tracks
                           ? std::string(d.kind == DeviceKind::DRUM ? "DR+" : "CR+")
                       : d.kind == DeviceKind::DRUM ? std::string(GROUPS[i])
                       : d.kind == DeviceKind::CRATE ? "CR" + std::to_string(i + 1)
                                                     : std::string(SHORT[static_cast<int>(d.kind)]);
    }
    if (instrument < 0) return "---";
    return std::string(
               songcore::instrument_type_label(s.project.instruments[static_cast<size_t>(instrument)].instrumentType))
        .substr(0, 3);
}

// A fader with its meters beside it; `level` 0..255, `peaks` 1 or 2 of them.
void draw_fader(Canvas& c, const Theme& t, int cx, int top, int h, int level, const float* peaks, int meters,
                bool cursor) {
    const int slot = cx - 12;
    c.fill_rect(slot - 1, top, 4, h, t.textEmpty);
    const int cap = top + (h - 10) * (255 - std::clamp(level, 0, 255)) / 255;
    c.fill_rect(slot - 9, cap, 20, 10, t.textValue);
    c.fill_rect(slot - 9, cap + 4, 20, 2, t.background);
    for (int m = 0; m < meters; ++m) {
        const int x = cx + 2 + m * 10;
        c.stroke_rect(x, top, 9, h, t.textEmpty);
        const int lit = pt::ui::level_to_height_px(peaks ? peaks[m] : 0.0f, h - 2);
        for (int dy = 0; dy < lit; dy += 5)
            c.fill_rect(x + 2, top + h - 4 - dy, 5, 3, pt::ui::segment_color(dy, h - 2, t));
    }
    centred(c, songcore::hex2(level), cx, VALUE_Y, t.textValue, TextSize::SMALL);
    if (cursor) c.stroke_rect(cx - CELL_HALF, top - 5, 2 * CELL_HALF, VALUE_Y - top + 18, t.rowCursor, 3);
}

// A button that is lit or not.
void draw_button(Canvas& c, const Theme& t, int x, int y, int w, const std::string& word, bool lit, Argb on,
                 int h = 22) {
    c.fill_rect(x, y, w, h, lit ? on : t.background);
    c.stroke_rect(x, y, w, h, t.textParam, 2);
    centred(c, word, x + w / 2, y + (h - 10) / 2, lit ? t.background : t.textParam, TextSize::SMALL);
}

// A small knob: its turn 0..1, with a mark at the top for one whose middle does nothing.
void draw_small_knob(Canvas& c, const Theme& t, int cx, int cy, double turn, bool centre) {
    constexpr double PI = 3.14159265358979323846;
    disc(c, cx, cy, MIX_KNOB_R, t.textParam);
    disc(c, cx, cy, MIX_KNOB_R - 2, t.textValue);
    const double a = (-135.0 + 270.0 * std::clamp(turn, 0.0, 1.0)) * PI / 180.0;
    for (int d = 1; d < MIX_KNOB_R - 1; d += 2)
        c.fill_rect(cx + static_cast<int>(std::lround(std::sin(a) * d)) - 1,
                    cy - static_cast<int>(std::lround(std::cos(a) * d)) - 1, 3, 3, t.background);
    if (centre) c.fill_rect(cx - 1, cy - MIX_KNOB_R - 3, 2, 3, t.textParam);
}

// What stands on a knob's place: the knob and its value, or words where there is no knob.
struct Face {
    double      turn = -1.0;   // -1: no knob
    bool        centre = false;
    std::string text = "---";
    int         dim  = 0;   // the letters before the value: FILT's L or H
};

// The preset that keeps a channel's EQ knobs off, or -1. Read once a frame: it looks through the song.
int channel_eq_lock(const DrawState& s, const std::vector<int>& sounds) {
    return eq_locked(s.project, eq_refs(s.project, knob_sounds(s.project, sounds, StripKnob::HI)), s.eqCommands);
}

Face locked_face(Canvas& c, int slot) {
    Face f;
    f.text = c.cased("EQ") + songcore::hex2(slot);
    return f;
}

// An EQ band's gain, 0..240, in dB.
Face eq_face(int value) {
    const int gain = value - EQ_FLAT;
    const int db   = (gain + (gain < 0 ? -EQ_PER_DB / 2 : EQ_PER_DB / 2)) / EQ_PER_DB;
    Face      f;
    f.turn   = static_cast<double>(value) / EQ_TOP;
    f.centre = true;
    f.text   = (db > 0 ? "+" : "") + std::to_string(db);
    return f;
}

Face filter_face(Canvas& c, int knob) {
    Face f;
    f.turn   = knob / 255.0;
    f.centre = true;
    f.text   = knob == FILTER_MID ? c.cased("OFF")
                                  : c.cased(knob < FILTER_MID ? "L" : "H") + songcore::hex2(filter_cut_of(knob));
    f.dim    = knob == FILTER_MID ? 0 : 1;
    return f;
}

// A knob of 00..FF with its value.
Face plain_face(int value, bool centre) {
    Face f;
    f.turn   = std::clamp(value, 0, 255) / 255.0;
    f.centre = centre;
    f.text   = songcore::hex2(value);
    return f;
}

// The knob `k` of the channel's instruments, the first one's value. `locked`: channel_eq_lock's.
// `filter`: LIVE 4's knob, else -1.
Face knob_face(Canvas& c, const DrawState& s, const std::vector<int>& sounds, StripKnob k, int locked,
               int filter = -1) {
    const std::vector<int> ids = knob_sounds(s.project, sounds, k);
    Face                   f;
    if (ids.empty() && filter < 0) return f;
    if (is_eq_knob(k)) {
        return locked >= 0 ? locked_face(c, locked) : eq_face(eq_gain(s.project, ids.front(), eq_band_of(k)));
    } else if (k == StripKnob::FILTER) {
        return filter_face(c, filter >= 0 ? filter : filter_knob(s.project, s.state.rig, ids.front()));
    } else {
        const int value = *knob_cell(s.project.instruments[static_cast<size_t>(ids.front())], k);
        f.turn   = std::clamp(value, 0, 255) / 255.0;
        f.centre = k == StripKnob::PAN;
        f.text   = songcore::hex2(value);
    }
    return f;
}

// A knob's cell; `left` is its left edge, 62 wide.
void draw_cell(Canvas& c, const Theme& t, int left, int cy, const Face& f) {
    if (f.turn < 0) {
        centred(c, f.text, left + CELL_HALF, cy - 5, f.text == "---" ? t.textEmpty : t.textParam, TextSize::SMALL);
        return;
    }
    draw_small_knob(c, t, left + CELL_KNOB_DX, cy, f.turn, f.centre);
    // The letter is dim, so LA0 reads as L and A0.
    const std::string value = f.text.substr(static_cast<size_t>(f.dim));
    const int         x     = left + CELL_TEXT_DX;
    if (f.dim > 0) c.text(f.text.substr(0, static_cast<size_t>(f.dim)), x, cy - 5, t.textParam, TextSize::SMALL);
    c.text(value, x + c.text_width(f.text, TextSize::SMALL) - c.text_width(value, TextSize::SMALL), cy - 5,
           t.textValue, TextSize::SMALL);
}

void draw_cell_cursor(Canvas& c, const Theme& t, int left, int cy) {
    c.stroke_rect(left, cy - KNOB_STEP / 2, 2 * CELL_HALF, KNOB_STEP, t.rowCursor, 3);
}

// The name of a row of knobs, lit on the cursor's row.
void draw_knob_name(Canvas& c, const Theme& t, int slot, const char* name, bool cursor) {
    c.text(c.cased(name), PANEL_X, knob_y(slot) - 5, cursor ? t.textValue : t.textParam, TextSize::SMALL);
}

// The insert jack at the head of a strip, on the line under its name: the box in it, else `empty`.
void draw_jack_line(Canvas& c, const Theme& t, int cx, const songcore::Insert& box, const std::string& empty,
                    bool cursor) {
    const songcore::InsertType* type = songcore::insert_type(box.type);
    // A strip is four small letters wide: the longer names are cut as on a desk's scribble strip.
    const std::string name = !type ? std::string()
                             : std::string(type->name) == "LIMIT" ? "LIM"
                             : std::string(type->name) == "CRUSH" ? "CRSH"
                             : std::string(type->name) == "DRIVE" ? "DRV"
                                                                  : type->name;
    centred(c, type ? c.cased(name) : empty, cx, STRIP_NAME_Y + 19, type ? t.textValue : t.textParam,
            TextSize::SMALL);
    if (cursor) c.stroke_rect(cx - CELL_HALF, STRIP_NAME_Y + 16, 2 * CELL_HALF, 15, t.rowCursor, 2);
}

// The name of the jacks' row, beside the knobs' names.
void draw_jack_name(Canvas& c, const Theme& t, bool cursor) {
    c.text(c.cased("INS"), PANEL_X, STRIP_NAME_Y + 19, cursor ? t.textValue : t.textParam, TextSize::SMALL);
}

// A DRIVE knob in its cell; it is the channel's own, sound or none.
void draw_drive(Canvas& c, const Theme& t, int left, int drive, bool cursor) {
    Face f;
    f.turn = std::clamp(drive, 0, 255) / 255.0;
    f.text = songcore::hex2(drive);
    draw_cell(c, t, left, knob_y(1), f);
    if (cursor) draw_cell_cursor(c, t, left, knob_y(1));
}

// The strip of a return (`bus`) or of MIX (-1) in the column at `cx`; `here`: the cursor is on it.
void draw_bus_strip(Canvas& c, const DrawState& s, int bus, int cx, bool here) {
    const Theme&  t    = s.theme;
    const DeskRow row  = s.state.desk_row();
    const int     left = cx - CELL_HALF;
    songcore::Project& p = const_cast<songcore::Project&>(s.project);   // the accessors are read here only

    const int* slot   = strip_eq_ref(s.project, bus);
    const int  locked = eq_locked(s.project, EqRefs{slot}, s.eqCommands);
    const auto cell   = [&](DeskRow r, const Face& f) {
        const int cy = knob_y(knob_slot(static_cast<int>(r)));
        draw_cell(c, t, left, cy, f);
        if (here && row == r) draw_cell_cursor(c, t, left, cy);
    };
    for (const DeskRow r : {DeskRow::HI, DeskRow::MID, DeskRow::LOW})
        cell(r, locked >= 0 ? locked_face(c, locked)
                            : eq_face(eq_slot_gain(s.project, *slot, eq_band_of(desk_knob(r)))));
    if (bus >= 0) {
        for (const DeskRow r : {DeskRow::REV, DeskRow::DEL}) {
            const int send = strip_send(s.project, bus, r == DeskRow::REV ? songcore::BUS_REV : songcore::BUS_DEL);
            cell(r, send < 0 ? Face{} : plain_face(send, false));
        }
    }
    cell(DeskRow::PAN, plain_face(strip_pan(p, bus), true));
    cell(DeskRow::FILTER, filter_face(c, strip_filter(p, bus)));
    draw_drive(c, t, left, strip_drive(p, bus), here && row == DeskRow::DRIVE);
}

// MIX: one more strip, with no sends; its MUTE's place has TAPE.
void draw_mix_strip(Canvas& c, const DrawState& s) {
    const Theme&  t    = s.theme;
    const bool    here = is_mix_strip(s.state.strip);
    const DeskRow row  = s.state.desk_row();
    centred(c, c.cased("MIX"), MIX_X, STRIP_NAME_Y, here ? t.textValue : t.textTitle);
    draw_bus_strip(c, s, -1, MIX_X, here);
    draw_jack_line(c, t, MIX_X, insert_at(s.project, s.state.rig, STRIP_MIX), "---", here && row == DeskRow::INSERT);
    draw_fader(c, t, MIX_X, FADER_TOP, FADER_H, s.project.masterVolume, s.masterPeaks, 2,
               here && row == DeskRow::FADER);
    // The tape on the master output, where a mixer's recorder has its REC.
    draw_button(c, t, MIX_X - 23, MUTE_Y, 46, c.cased("TAPE"), s.tapeSeconds >= 0, t.meterHigh, MUTE_H);
    if (here && row == DeskRow::MUTE) c.stroke_rect(MIX_X - CELL_HALF, MUTE_Y - 3, 2 * CELL_HALF, MUTE_H + 6, t.rowCursor, 3);
}

// The page of the returns, for both mixers: REV, DEL, the boxes on the AUX, and MIX.
void draw_returns(Canvas& c, const DrawState& s) {
    const Theme&  t   = s.theme;
    const DeskRow row = s.state.desk_row();
    for (int k = 1; k < KNOB_COUNT; ++k)   // no TRIM
        draw_knob_name(c, t, knob_slot(k), KNOB_NAMES[k],
                       !is_mix_strip(s.state.strip) && static_cast<int>(row) == k);
    draw_knob_name(c, t, 1, "DRIV", row == DeskRow::DRIVE);
    draw_jack_name(c, t, row == DeskRow::INSERT);
    for (int i = 1; i < STRIPS; ++i)
        c.fill_rect(STRIP_LEFT + i * STRIP_W - 1, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);
    c.fill_rect(STRIP_LEFT + STRIPS * STRIP_W, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);

    int column = 0;
    for (int bus = 0; bus < songcore::BUS_COUNT; ++bus) {
        if (!songcore::bus_exists(s.project, bus)) continue;
        const int  cx   = STRIP_LEFT + column++ * STRIP_W + CELL_HALF;
        const bool here = strip_bus(s.state.strip) == bus;
        const int  aux  = bus - songcore::BUS_EXTRA_FIRST;
        // A strip is two large letters wide, or four small ones.
        const std::string name = strip_box_name(s.project, bus).substr(0, 4);
        centred(c, c.cased(name), cx, STRIP_NAME_Y, here ? t.textValue : t.textParam,
                name.size() > 2 ? TextSize::SMALL : TextSize::NORMAL);
        draw_jack_line(c, t, cx, insert_at(s.project, s.state.rig, STRIP_RETURN + bus),
                       c.cased(aux < 0 ? std::string("RET") : "AUX" + std::to_string(aux + 1)),
                       here && row == DeskRow::INSERT);
        draw_bus_strip(c, s, bus, cx, here);

        const float* peaks = aux < 0 ? (s.sendPeaks ? s.sendPeaks + bus * 2 : nullptr)
                                     : (s.busPeaks ? s.busPeaks + aux * 2 : nullptr);
        const float peak = peaks ? std::max(peaks[0], peaks[1]) : 0.0f;
        songcore::Project& p = const_cast<songcore::Project&>(s.project);
        draw_fader(c, t, cx, FADER_TOP, FADER_H, strip_fader(p, bus), &peak, 1, here && row == DeskRow::FADER);
        const bool post = s.project.fxSlots[static_cast<size_t>(bus)].sendPost;
        draw_button(c, t, cx - 23, SEND_Y, 46, c.cased(post ? "POST" : "PRE"), post, t.textValue, SEND_H);
        if (here && row == DeskRow::SEND) c.stroke_rect(cx - CELL_HALF, SEND_Y - 3, 2 * CELL_HALF, SEND_H + 6, t.rowCursor, 3);
        draw_button(c, t, cx - 23, MUTE_Y, 46, c.cased("MUTE"), *strip_mute(p, bus), t.meterHigh, MUTE_H);
        if (here && row == DeskRow::MUTE) c.stroke_rect(cx - CELL_HALF, MUTE_Y - 3, 2 * CELL_HALF, MUTE_H + 6, t.rowCursor, 3);
    }
    draw_mix_strip(c, s);
}

// The title's word for an EQ knob under the cursor: where its band is, as the knob's switch would show.
std::string eq_point_words(const songcore::Project& p, int slot, StripKnob k) {
    const int band  = eq_band_of(k);
    const int point = eq_point(band, eq_slot_freq(p, slot, band));
    return point < 0 ? std::string() : std::string(KNOB_NAMES[static_cast<int>(k)]) + " " + EQ_FREQ_NAMES[band][point];
}

// The same for a channel: its first sound's preset.
std::string channel_eq_words(const DrawState& s, const std::vector<int>& sounds, StripKnob k) {
    const songcore::Project& p   = s.project;
    const std::vector<int>   ids = knob_sounds(p, sounds, k);
    if (ids.empty() || eq_locked(p, eq_refs(p, ids), s.eqCommands) >= 0) return "";
    return eq_point_words(p, p.instruments[static_cast<size_t>(ids.front())].eqSlot, k);
}

void draw_desk(Canvas& c, const DrawState& s) {
    const Theme&  t   = s.theme;
    const DeskRow row = s.state.desk_row();

    for (int k = 0; k < KNOB_COUNT; ++k)
        draw_knob_name(c, t, knob_slot(k), KNOB_NAMES[k],
                       s.state.strip != STRIP_MIX && static_cast<int>(row) == k);
    draw_knob_name(c, t, 1, "DRIV", row == DeskRow::DRIVE);
    draw_jack_name(c, t, row == DeskRow::INSERT);
    for (int i = 1; i < STRIPS; ++i)
        c.fill_rect(STRIP_LEFT + i * STRIP_W - 1, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);
    c.fill_rect(STRIP_LEFT + STRIPS * STRIP_W, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);

    // A strip for each input, in order: the cables say which track it has.
    for (int i = 0; i < STRIPS; ++i) {
        const int  left  = STRIP_LEFT + i * STRIP_W;
        const int  cx    = left + CELL_HALF;
        const bool here  = i == s.state.strip;
        const int  track = s.state.rig.input[i];
        const std::vector<int> sounds = strip_sounds(s.project, s.state.rig, track);
        const std::string label = c.cased(strip_name(s, track, strip_instrument(s.project, s.state.rig, track)));
        centred(c, label, cx, STRIP_NAME_Y, here ? t.textValue : t.textParam, fits(c, label, STRIP_W - 8));
        draw_jack_line(c, t, cx, insert_at(s.project, s.state.rig, i), "T" + std::to_string(track + 1),
                       here && row == DeskRow::INSERT);
        const int locked = channel_eq_lock(s, sounds);
        for (int k = 0; k < KNOB_COUNT; ++k)
            draw_cell(c, t, left, knob_y(knob_slot(k)), knob_face(c, s, sounds, static_cast<StripKnob>(k), locked));
        if (here && static_cast<int>(row) < KNOB_COUNT)
            draw_cell_cursor(c, t, left, knob_y(knob_slot(static_cast<int>(row))));
        draw_drive(c, t, left, s.project.tracks[static_cast<size_t>(track)].drive, here && row == DeskRow::DRIVE);

        const float peak = s.trackPeaks ? std::max(s.trackPeaks[track * 2], s.trackPeaks[track * 2 + 1]) : 0.0f;
        draw_fader(c, t, cx, FADER_TOP, FADER_H, s.project.tracks[static_cast<size_t>(track)].volume, &peak, 1,
                   here && row == DeskRow::FADER);
        const bool post = songcore::track_send_post(s.project, track);
        draw_button(c, t, cx - 23, SEND_Y, 46, c.cased(post ? "POST" : "PRE"), post, t.textValue, SEND_H);
        if (here && row == DeskRow::SEND) c.stroke_rect(cx - CELL_HALF, SEND_Y - 3, 2 * CELL_HALF, SEND_H + 6, t.rowCursor, 3);
        const bool mute = s.project.tracks[static_cast<size_t>(track)].mute;
        draw_button(c, t, cx - 23, MUTE_Y, 46, c.cased("MUTE"), mute, t.meterHigh, MUTE_H);
        if (here && row == DeskRow::MUTE) c.stroke_rect(cx - CELL_HALF, MUTE_Y - 3, 2 * CELL_HALF, MUTE_H + 6, t.rowCursor, 3);
    }

    draw_mix_strip(c, s);
}

// ─── LIVE 4 ──────────────────────────────────────────────────────────────────────────────────────

// "T1-3", "T1 T2 T4", or "---".
std::string track_words(unsigned tracks) {
    std::string out;
    for (int t = 0; t < INPUTS; ++t) {
        if (!(tracks >> t & 1)) continue;
        int end = t;
        while (end + 1 < INPUTS && (tracks >> (end + 1) & 1)) ++end;
        out += (out.empty() ? "T" : " T") + std::to_string(t + 1);
        if (end > t + 1) {
            out += "-" + std::to_string(end + 1);
            t = end;
        }
    }
    return out.empty() ? std::string("---") : out;
}

// A short fader, on the table; `level` 0..255.
void draw_slide(Canvas& c, const Theme& t, int cx, int top, int h, int level) {
    c.fill_rect(cx - 2, top, 4, h, t.textEmpty);
    const int cap = top + (h - 10) * (255 - std::clamp(level, 0, 255)) / 255;
    c.fill_rect(cx - 11, cap, 22, 10, t.textValue);
    c.fill_rect(cx - 11, cap + 4, 22, 2, t.background);
}

void draw_live(Canvas& c, const DrawState& s) {
    const Theme& t   = s.theme;
    const Rig&   rig = s.state.rig;
    // LIVE 4's rows of knobs, top to bottom: no PAN.
    constexpr int ROWS = static_cast<int>(LiveRow::FILTER) + 1;
    static_assert(knob_y(knob_slot(ROWS - 1)) + KNOB_STEP / 2 <= LIVE_FADER_TOP - 5,
                  "the knobs end above the fader");
    for (int k = 0; k < ROWS; ++k)
        draw_knob_name(c, t, knob_slot(k), KNOB_NAMES[static_cast<int>(live_knob(static_cast<LiveRow>(k)))],
                       s.state.channel < CHANNELS && static_cast<int>(s.state.liveRow) == k);
    draw_knob_name(c, t, 1, "DRIV", s.state.channel < CHANNELS && s.state.liveRow == LiveRow::DRIVE);
    draw_jack_name(c, t, s.state.on_insert_row());
    for (int ch = 1; ch < CHANNELS; ++ch)
        c.fill_rect(CH_LEFT + ch * CH_STEP - 1, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);

    for (int ch = 0; ch < CHANNELS; ++ch) {
        const int      cx     = CH_LEFT + ch * CH_STEP + CH_STEP / 2;
        const bool     here   = ch == s.state.channel;
        const LiveRow  row    = s.state.liveRow;
        const unsigned tracks = channel_tracks(s.project, rig, ch);
        const std::vector<int> ids = channel_instruments(s.project, rig, ch);
        const std::string group = c.cased(CHANNEL_NAMES[ch]);
        centred(c, group, cx, STRIP_NAME_Y, here ? t.textValue : t.textTitle, fits(c, group, CH_STEP - 8));
        draw_jack_line(c, t, cx, rig.insert[ch], track_words(tracks), here && row == LiveRow::INSERT);

        const int locked = channel_eq_lock(s, ids);
        // FILT is the channel's own knob: turned, it shows even while no sound is there to take it.
        const bool filtered = rig.filter[ch] != FILTER_MID || !knob_sounds(s.project, ids, StripKnob::FILTER).empty();
        for (int k = 0; k < ROWS; ++k) {
            const StripKnob knob = live_knob(static_cast<LiveRow>(k));
            draw_cell(c, t, cx - CELL_HALF, knob_y(knob_slot(k)),
                      knob_face(c, s, ids, knob, locked,
                                knob == StripKnob::FILTER && filtered ? rig.filter[ch] : -1));
        }
        if (here && static_cast<int>(row) < ROWS)
            draw_cell_cursor(c, t, cx - CELL_HALF, knob_y(knob_slot(static_cast<int>(row))));
        draw_drive(c, t, cx - CELL_HALF, rig.drive[ch], here && row == LiveRow::DRIVE);

        float peak = 0.0f;
        for (int i = 0; s.trackPeaks && i < INPUTS; ++i)
            if (tracks >> i & 1) peak = std::max({peak, s.trackPeaks[i * 2], s.trackPeaks[i * 2 + 1]});
        draw_fader(c, t, cx, LIVE_FADER_TOP, LIVE_FADER_H, group_level(s.project, tracks), &peak, 1,
                   here && row == LiveRow::FADER);

        const GroupSend send = group_send(s.project, tracks);
        draw_button(c, t, cx - 36, SEND_Y, 72,
                    c.cased(send == GroupSend::PRE ? "PRE" : send == GroupSend::POST ? "POST" : "BOTH"),
                    send == GroupSend::POST, t.textValue, SEND_H);
        if (here && row == LiveRow::SEND) c.stroke_rect(cx - 39, SEND_Y - 3, 78, SEND_H + 6, t.rowCursor, 3);
        bool mute = tracks != 0;
        for (int i = 0; i < INPUTS; ++i)
            if (tracks >> i & 1) mute = mute && s.project.tracks[static_cast<size_t>(i)].mute;
        draw_button(c, t, cx - 36, MUTE_Y, 72, c.cased("MUTE"), mute, t.meterHigh, MUTE_H);
        if (here && row == LiveRow::MUTE) c.stroke_rect(cx - 39, MUTE_Y - 3, 78, MUTE_H + 6, t.rowCursor, 3);
    }

    const bool   here = s.state.channel == LIVE_MIX;
    const MixRow row  = s.state.mixRow;
    const int    x    = LIVE_MIX_X;
    const bool   dust = s.project.masterBusFx != 0;
    c.fill_rect(x - 42, PANEL_Y + 2, 2, PANEL_H - 4, t.textEmpty);
    centred(c, c.cased("MIX"), x, STRIP_NAME_Y, here ? t.textValue : t.textTitle);
    draw_jack_line(c, t, x, insert_at(s.project, rig, STRIP_MIX), "---", here && row == MixRow::INSERT);
    draw_button(c, t, x - 32, 148, 64, c.cased("OTT"), !dust, t.rowSelection);
    draw_button(c, t, x - 32, 172, 64, c.cased("DUST"), dust, t.rowSelection);
    if (here && row == MixRow::TYPE) c.stroke_rect(x - 35, 145, 70, 52, t.rowCursor, 3);
    const int depth = dust ? s.project.dustDepth : s.project.ottDepth;
    const struct { const char* name; int value; int y; MixRow row; } knobs[] = {
        {"DEPTH", depth, 214, MixRow::DEPTH},
        {"ECHO", s.project.delay.feedback, 256, MixRow::ECHO},
        {"DRIV", s.project.masterDrive, 298, MixRow::DRIVE}};
    static_assert(298 + 25 <= LIVE_FADER_TOP - 5, "the MIX knobs end above the fader");
    for (const auto& k : knobs) {
        draw_small_knob(c, t, x - 16, k.y, std::clamp(k.value, 0, 255) / 255.0, false);
        c.text(songcore::hex2(k.value), x - 4, k.y - 5, t.textValue, TextSize::SMALL);
        centred(c, c.cased(k.name), x, k.y + 13, t.textParam, TextSize::SMALL);
        if (here && row == k.row) c.stroke_rect(x - 36, k.y - 13, 72, 40, t.rowCursor, 3);
    }
    draw_fader(c, t, x, LIVE_FADER_TOP, LIVE_FADER_H, s.project.masterVolume, s.masterPeaks, 2,
               here && row == MixRow::FADER);
    draw_button(c, t, x - 36, MUTE_Y, 72, c.cased("TAPE"), s.tapeSeconds >= 0, t.meterHigh, MUTE_H);
    if (here && row == MixRow::TAPE) c.stroke_rect(x - 39, MUTE_Y - 3, 78, MUTE_H + 6, t.rowCursor, 3);
}

// The title's word for the cursor on an insert jack: the strip and what is in it.
std::string insert_words(Canvas& c, const DrawState& s) {
    const int                   at   = s.state.insert_here();
    const songcore::InsertType* type = songcore::insert_type(insert_at(s.project, s.state.rig, at).type);
    const std::string strip = at >= INSERT_LIVE || at < STRIPS || is_mix_strip(at)
                                  ? insert_strip_name(s.project, s.state.rig, at)
                                  : strip_box_name(s.project, strip_bus(at));
    return c.cased(strip + " INSERT: " + (type ? type->name : "---"));
}

// LIVE 4's title: a message, or SHARED while the channel's sound is also in another one.
void draw_live_title(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.text(c.cased("LIVE 4"), PANEL_X, TITLE_Y, t.textTitle);
    std::string note;
    if (s.state.on_insert_row()) note = insert_words(c, s);
    if (note.empty() && s.state.channel < CHANNELS) {
        const std::vector<int> mine = channel_instruments(s.project, s.state.rig, s.state.channel);
        for (int ch = 0; ch < CHANNELS; ++ch) {
            if (ch == s.state.channel) continue;
            for (const int id : channel_instruments(s.project, s.state.rig, ch))
                if (std::find(mine.begin(), mine.end(), id) != mine.end()) note = c.cased("SHARED");
        }
    }
    if (note.empty() && s.state.channel < CHANNELS && s.state.liveRow >= LiveRow::HI && s.state.liveRow <= LiveRow::LOW)
        note = c.cased(channel_eq_words(s, channel_instruments(s.project, s.state.rig, s.state.channel),
                                        live_knob(s.state.liveRow)));
    c.text(note, 140, TITLE_Y, t.textTitle);
}

// The desk's title: a message, or SHARED while the knob under the cursor moves more than its strip.
void draw_desk_title(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.text(c.cased(MIXER_NAMES[static_cast<int>(s.state.rig.mixer)]), PANEL_X, TITLE_Y, t.textTitle);
    std::string   note;
    const DeskRow row  = s.state.desk_row();
    if (row == DeskRow::INSERT) note = insert_words(c, s);
    if (note.empty() && row >= DeskRow::HI && row <= DeskRow::LOW && s.state.strip >= STRIPS) {
        const int* slot = strip_eq_ref(s.project, strip_bus(s.state.strip));
        if (eq_locked(s.project, EqRefs{slot}, s.eqCommands) < 0) note = c.cased(eq_point_words(s.project, *slot, desk_knob(row)));
    }
    if (note.empty() && static_cast<int>(s.state.desk_row()) < KNOB_COUNT) {
        const int mine = s.state.strip_track();
        const int id   = mine < 0 ? -1 : strip_instrument(s.project, s.state.rig, mine);
        for (int i = 0; id >= 0 && i < STRIPS; ++i)
            if (i != mine && strip_instrument(s.project, s.state.rig, i) == id) note = c.cased("SHARED");
        if (note.empty() && mine >= 0 && row >= DeskRow::HI && row <= DeskRow::LOW)
            note = c.cased(channel_eq_words(s, strip_sounds(s.project, s.state.rig, mine), desk_knob(row)));
    }
    c.text(note, 140, TITLE_Y, t.textTitle);
}

// ─── The table ───────────────────────────────────────────────────────────────────────────────────

// A device's face: a box with a screw in each corner.
void draw_face(Canvas& c, const Theme& t, int x, int y, int w, int h, bool cursor) {
    c.fill_rect(x, y, w, h, t.background);
    c.stroke_rect(x, y, w, h, t.textEmpty, 2);
    for (const int sx : {x + 5, x + w - 9})
        for (const int sy : {y + 5, y + h - 9}) c.fill_rect(sx, sy, 4, 4, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, y - 3, w + 6, h + 6, t.rowCursor, 3);
}

// Small knobs for the first five; the drum machine shows its pads.
void draw_cell_knobs(Canvas& c, const DrawState& s, const Device& d, int x, int y) {
    const Theme& t = s.theme;
    if (d.kind == DeviceKind::DRUM) {
        for (int i = 0; i < PADS; ++i)
            c.stroke_rect(x + 10 + (i % 6) * 17, y - 11 + (i / 6) * 13, 14, 9, t.textParam, 2);
        return;
    }
    if (d.kind == DeviceKind::CRATE) {
        for (int i = 0; i < CRATE_PADS; ++i)
            c.stroke_rect(x + 14 + (i % 4) * 25, y - 14 + (i / 4) * 16, 20, 13, t.textParam, 2);
        return;
    }
    const songcore::Instrument fresh;
    const songcore::Instrument& ins =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)] : fresh;
    const int count = std::min(knob_count(d.kind), 5);
    for (int i = 0; i < count; ++i) {
        const Knob k = knob_at(ins, d.kind, i);
        pt::ui::draw_knob(c, x + 14 + i * 23, y, 9, static_cast<double>(std::max(k.value, 0)) / k.top, false, t);
    }
}

// A few keys: the front of a sequencer.
void draw_keys_icon(Canvas& c, const Theme& t, int x, int y) {
    for (int i = 0; i < 8; ++i) c.stroke_rect(x + i * 12, y, 13, 22, t.textParam, 2);
    for (const int i : {1, 2, 4, 5, 6}) c.fill_rect(x + i * 12 - 4, y, 8, 13, t.textParam);
}

std::string cable_name(Canvas& c, const DrawState& s, int device) {
    return device < 0 ? std::string("---") : c.cased(kind_def(s.state.rig.device[device].kind).name);
}

// The steps of a device's page from `y`, lit where it plays.
void draw_cell_steps(Canvas& c, const DrawState& s, int index, int x, int y) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[index];
    const DeviceView& v = s.state.view[index];
    bool on[BLOCK] = {};
    int  head      = -1;
    for (int i = 0; i < d.trackCount; ++i) {
        for (int at = 0; at < BLOCK; ++at) {
            const songcore::PhraseStep* st = find_step(s.project, d.tracks[i], v.pattern, v.page * BLOCK + at);
            on[at] = on[at] || (st && songcore::step_has_note(*st) && device_plays(d, st->instrument));
        }
        head = std::max(head, playing_step(s, d.tracks[i], v.pattern));
    }
    for (int at = 0; at < BLOCK; ++at)
        c.fill_rect(x + 10 + at * 6 + at / 4 * 2, y, 5, 12,
                    head == v.page * BLOCK + at ? t.textPlayhead : on[at] ? t.textValue : t.textEmpty);
}

// A sequencer: its cables, its keys and the steps of the part last on screen.
void draw_cell_seq(Canvas& c, const DrawState& s, SeqKind kind, int x, int y, bool cursor) {
    const Theme& t   = s.theme;
    const Seq&   seq = s.state.rig.seq[static_cast<int>(kind)];
    const std::string name = c.cased(seq_def(kind).name);
    c.text(name, x + 10, y + 8, cursor ? t.textValue : t.textTitle, fits(c, name, CELL_W - 16));
    const int parts = seq_def(kind).parts;
    // MINIKEY has one cable and its keys; four cables take the keys' room.
    for (int part = 0; part < parts; ++part) {
        const std::string label = (parts > 1 ? std::to_string(part + 1) + " " : std::string("> ")) +
                                  cable_name(c, s, seq.part[part]);
        c.text(Canvas::clip_text(label, 9), x + 10, y + 29 + part * 12, t.textParam, TextSize::SMALL);
    }
    if (kind == SeqKind::MINIKEY) draw_keys_icon(c, t, x + 12, y + 50);
    if (kind == SeqKind::KNOB_ROW)
        for (int i = 0; i < 8; ++i) disc(c, x + 21 + i % 4 * 26, y + 49 + i / 4 * 20, 7, t.textParam);
    if (kind == SeqKind::ORBIT)
        for (int i = 0; i < 12; ++i) {   // a ring of dots
            const double a = i * 6.283185307179586 / 12;
            disc(c, x + CELL_W / 2 + static_cast<int>(std::lround(std::cos(a) * 24)),
                 y + 60 + static_cast<int>(std::lround(std::sin(a) * 15)), i % 3 ? 2 : 4, t.textParam);
        }
    const int device = seq.part[s.state.seqView[static_cast<int>(kind)].part];
    if (device >= 0) draw_cell_steps(c, s, device, x, y + 90);
}

void draw_cell_device(Canvas& c, const DrawState& s, int index, int x, int y, bool cursor) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[index];
    const std::string name = c.cased(kind_def(d.kind).name);
    c.text(name, x + 10, y + 8, cursor ? t.textValue : t.textTitle, fits(c, name, CELL_W - 16));

    unsigned tracks = 0;
    bool     mute   = d.trackCount > 0;
    for (int i = 0; i < d.trackCount; ++i) {
        tracks |= 1u << d.tracks[i];
        mute = mute && s.project.tracks[static_cast<size_t>(d.tracks[i])].mute;
    }
    c.text(track_words(tracks), x + 10, y + 30, t.textParam, TextSize::SMALL);
    if (mute) c.text(c.cased("MUTE"), x + CELL_W - 54, y + 30, t.meterHigh, TextSize::SMALL);
    draw_cell_knobs(c, s, d, x, y + 60);

    draw_cell_steps(c, s, index, x, y + 90);   // the first sixteen steps of its page
}

void draw_cell_mixer(Canvas& c, const DrawState& s, int x, int y, bool cursor) {
    const Theme& t = s.theme;
    c.text(c.cased(MIXER_NAMES[static_cast<int>(s.state.rig.mixer)]), x + 10, y + 8,
           cursor ? t.textValue : t.textTitle);
    c.text(c.cased("MIXER"), x + 10, y + 29, t.textParam, TextSize::SMALL);
    if (s.state.live()) {   // a knob and a fader for each channel
        for (int ch = 0; ch < CHANNELS; ++ch) {
            const int fx = x + 18 + ch * 27;
            pt::ui::draw_knob(c, fx + 4, y + 51, 9, s.state.rig.filter[ch] / 255.0, true, t);
            draw_slide(c, t, fx + 4, y + 65, 28, group_level(s.project, channel_tracks(s.project, s.state.rig, ch)));
        }
        return;
    }
    for (int i = 0; i < STRIPS; ++i) {
        const songcore::Track& track = s.project.tracks[static_cast<size_t>(s.state.rig.input[i])];
        const int fx = x + 10 + i * 13;
        c.fill_rect(fx + 3, y + 46, 2, 46, t.textEmpty);
        c.fill_rect(fx, y + 46 + 40 * (255 - std::clamp(track.volume, 0, 255)) / 255, 9, 6,
                    track.mute ? t.meterHigh : t.textValue);
    }
}

void draw_table(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    for (int cell = 0; cell < table_count(s.state.rig); ++cell) {
        const int  x      = CELL_X + (cell % TABLE_COLUMNS) * (CELL_W + CELL_GAP);
        const int  y      = CELL_Y + (cell / TABLE_COLUMNS) * (PLACE_H + CELL_GAP);
        const bool cursor = cell == s.state.cell;
        draw_face(c, t, x, y, CELL_W, PLACE_H, cursor);
        switch (table_item(s.state.rig, cell)) {
            case Item::DEVICE: draw_cell_device(c, s, cell, x, y, cursor); break;
            case Item::SEQ:    draw_cell_seq(c, s, table_seq(s.state.rig, cell), x, y, cursor); break;
            case Item::MIXER:  draw_cell_mixer(c, s, x, y, cursor); break;
            case Item::ADD:
                centred(c, "+", x + CELL_W / 2, y + 28, cursor ? t.textValue : t.textParam, TextSize::LARGE);
                centred(c, c.cased("ADD"), x + CELL_W / 2, y + 70, cursor ? t.textValue : t.textParam);
                break;
        }
    }
}

// ─── The shelf ───────────────────────────────────────────────────────────────────────────────────

// A row of the shelf: the name with what it is under it, and `takes` at the right.
void draw_shelf_row(Canvas& c, const Theme& t, int y, bool cursor, const std::string& name, const std::string& words,
                    const std::string& takes, Argb takesInk) {
    draw_face(c, t, PANEL_X, y, PANEL_W, SHELF_ROW - 5, cursor);
    c.text(name, 24, y + 3, cursor ? t.textValue : t.textTitle);
    c.text(words, 24, y + 20, t.textParam, TextSize::SMALL);
    c.text(takes, PANEL_X + PANEL_W - 14 - c.text_width(takes, TextSize::SMALL), y + 6, takesInk, TextSize::SMALL);
}

void draw_shelf(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    if (s.state.insertFor >= 0) {   // for an insert jack: the boxes that go in one
        for (int i = 0; i < songcore::INSERT_TYPE_LAST; ++i)
            draw_shelf_row(c, t, SHELF_Y + i * SHELF_ROW, i == std::min(s.state.item, songcore::INSERT_TYPE_LAST - 1),
                           c.cased(songcore::INSERT_TYPES[i].name), c.cased(INSERT_WORDS[i]), "", t.textParam);
        return;
    }
    // The tabs are as wide as their words.
    for (int i = 0, x = PANEL_X; i < SHELF_KINDS; ++i) {
        const std::string name = c.cased(SHELF_NAMES[i]);
        const int         w    = c.text_width(name) + 10;
        const bool        lit  = i == s.state.tab;
        c.fill_rect(x, TAB_Y, w, 22, lit ? t.rowSelection : t.background);
        c.stroke_rect(x, TAB_Y, w, 22, t.textParam, 2);
        centred(c, name, x + w / 2, TAB_Y + 4, lit ? t.background : t.textParam);
        x += w + 4;
    }
    DeviceKind list[KIND_COUNT];
    shelf_list(s.state.tab, s.midi, list);
    const int n    = shelf_count(s.state.tab, s.midi);
    const int free = free_tracks(s.project, s.state.rig);
    for (int i = 0; i < n; ++i) {
        const bool cursor = i == std::min(s.state.item, n - 1);
        const int  y      = SHELF_Y + i * SHELF_ROW;
        const bool seqs   = s.state.tab == SHELF_SEQS;
        if (s.state.tab == SHELF_BOXES) {
            const songcore::BusFxType* fx = songcore::bus_fx_type(BOX_TYPE[i]);
            const bool room = free_aux(s.project) >= 0 &&
                              songcore::bus_budget_used(s.project, s.busBudget) + songcore::bus_cost(BOX_TYPE[i]) <=
                                  s.busBudget;
            draw_shelf_row(c, t, y, cursor, c.cased(fx->name), c.cased(BOX_WORDS[i]),
                           c.cased(room ? "1 AUX" : free_aux(s.project) < 0 ? "NO AUX" : "NO CPU"),
                           room ? t.textValue : t.textEmpty);
            continue;
        }
        if (s.state.tab == SHELF_MIXERS) {
            const bool on = static_cast<int>(s.state.rig.mixer) == i;
            draw_shelf_row(c, t, y, cursor, c.cased(MIXER_NAMES[i]), c.cased(MIXER_WORDS[i]),
                           c.cased(on ? "ON TABLE" : "SWAP IN"), on ? t.textEmpty : t.textValue);
            continue;
        }
        // What it takes: tracks, or for a sequencer the cables of its parts.
        std::string takes;
        bool        open = true;
        if (seqs) {
            open  = !s.state.rig.seq[i].placed;
            takes = !open ? c.cased("ON TABLE")
                          : std::to_string(SEQS[i].parts) + c.cased(SEQS[i].parts == 1 ? " PART" : " PARTS");
        } else {
            const int tracks = kind_def(list[i]).tracks;
            open  = tracks <= free;
            takes = std::to_string(tracks) + c.cased(tracks == 1 ? " TRACK" : " TRACKS");
        }
        draw_shelf_row(c, t, y, cursor, c.cased(seqs ? SEQS[i].name : kind_def(list[i]).name),
                       c.cased(seqs ? SEQS[i].words : kind_def(list[i]).words), takes,
                       open ? t.textValue : t.textEmpty);
    }
}

// ─── The effect boxes ────────────────────────────────────────────────────────────────────────────

// The eight buses as the rack holds them: REV and DEL, then the six AUX.
void draw_rack(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    for (int bus = 0; bus < RACK_SLOTS; ++bus) {
        const int  x      = CELL_X + (bus % RACK_COLUMNS) * (CELL_W + CELL_GAP);
        const int  y      = CELL_Y + (bus / RACK_COLUMNS) * (CELL_H + CELL_GAP);
        const bool cursor = bus == s.state.rack;
        const bool there  = songcore::bus_exists(s.project, bus);
        draw_face(c, t, x, y, CELL_W, CELL_H, cursor);
        const std::string at = bus < songcore::BUS_EXTRA_FIRST
                                   ? std::string("FIXED")
                                   : "AUX " + std::to_string(bus - songcore::BUS_EXTRA_FIRST + 1);
        c.text(c.cased(at), x + 10, y + 34, t.textParam, TextSize::SMALL);
        if (!there) {
            centred(c, "+", x + CELL_W / 2, y + 54, cursor ? t.textValue : t.textEmpty, TextSize::LARGE);
            continue;
        }
        const std::string name = c.cased(box_name(s.project, bus));
        c.text(name, x + 10, y + 12, cursor ? t.textValue : t.textTitle, fits(c, name, CELL_W - 16));
        const int ret = box_value(s.project, bus, box_return(s.project, bus), s.eqCommands);
        pt::ui::draw_knob(c, x + CELL_W / 2, y + 68, 16, ret / 255.0, false, t);
        centred(c, c.cased("RET ") + songcore::hex2(ret), x + CELL_W / 2, y + 92, t.textParam, TextSize::SMALL);
        if (!songcore::bus_runs(s.project, bus, s.busBudget))
            centred(c, c.cased("NO CPU"), x + CELL_W / 2, y + 104, t.meterHigh, TextSize::SMALL);
    }
}

constexpr int BOX_KNOB_Y = 160, BOX_SEND_Y = 300, BOX_INFO_Y = 384;

void draw_box(Canvas& c, const DrawState& s) {
    const Theme& t     = s.theme;
    const int    bus   = s.state.rack;
    if (!songcore::bus_exists(s.project, bus)) return;
    const int    knobs = box_knobs(s.project, bus);
    const int    w     = KNOBS_W / knobs;
    for (int place = 0; place < knobs; ++place) {
        const int  i      = box_knob_at(s.project, bus, place);
        const int  cx     = KNOBS_X + place * w + w / 2;
        const bool cursor = s.state.boxRow == 0 && i == std::min(s.state.boxKnob, knobs - 1);
        const int  count  = box_knob_count(s.project, bus, i);
        const double turn = count > 1 ? box_value(s.project, bus, i, s.eqCommands) / static_cast<double>(count - 1) : 0.0;
        const bool eq     = box_eq_band(s.project, bus, i) >= 0;
        const int  locked = eq ? eq_locked(s.project, EqRefs{box_eq_ref(s.project, bus)}, s.eqCommands) : -1;
        if (box_is_defeat(s.project, bus, i))   // a button, lit while it is down
            draw_button(c, t, cx - 22, BOX_KNOB_Y - 10, 44, "", box_value(s.project, bus, i) != 0, t.rowSelection);
        else pt::ui::draw_knob(c, cx, BOX_KNOB_Y, 22, locked >= 0 ? 0.0 : turn, eq, t);
        centred(c, c.cased(box_knob_name(s.project, bus, i)), cx, BOX_KNOB_Y + 34, t.textParam, TextSize::SMALL);
        centred(c, locked >= 0 ? c.cased("EQ " + songcore::hex2(locked)) : c.cased(box_text(s.project, bus, i, s.eqCommands)), cx,
                BOX_KNOB_Y + 48, cursor ? t.textValue : t.textTitle);
        if (cursor) c.stroke_rect(cx - w / 2 + 2, BOX_KNOB_Y - 34, w - 4, 104, t.rowCursor, 3);
    }

    c.text(c.cased("SEND"), PANEL_X, BOX_SEND_Y - 52, t.textParam);
    c.fill_rect(PANEL_X, BOX_SEND_Y - 34, PANEL_W, 2, t.textEmpty);
    const int devices = s.state.rig.count;
    for (int i = 0; i < devices; ++i) {
        const Device& d      = s.state.rig.device[i];
        const int     cw     = KNOBS_W / std::max(devices, 4);
        const int     cx     = KNOBS_X + i * cw + cw / 2;
        const bool    cursor = s.state.boxRow == 1 && i == std::min(s.state.sendKnob, devices - 1);
        const int     send   = device_send(s.project, d, bus);
        pt::ui::draw_knob(c, cx, BOX_SEND_Y, 15, send < 0 ? 0.0 : send / 255.0, false, t);
        centred(c, Canvas::clip_text(c.cased(kind_def(d.kind).name), cw / 12), cx, BOX_SEND_Y + 26, t.textParam,
                TextSize::SMALL);
        centred(c, send < 0 ? std::string("--") : songcore::hex2(send), cx, BOX_SEND_Y + 40,
                cursor ? t.textValue : t.textTitle, TextSize::SMALL);
        if (cursor) c.stroke_rect(cx - cw / 2 + 2, BOX_SEND_Y - 24, cw - 4, 80, t.rowCursor, 3);
    }

    // The line under them: MVERB's program, else that the box does not run.
    std::string info;
    if (info.empty() && !songcore::bus_runs(s.project, bus, s.busBudget)) info = c.cased("NO CPU FOR BUS");
    const songcore::BusFxType* fx = box_fx(s.project, bus);
    if (info.empty() && s.state.boxRow == 0 && box_eq_band(s.project, bus, s.state.boxKnob) >= 0 &&
        eq_locked(s.project, EqRefs{box_eq_ref(s.project, bus)}, s.eqCommands) < 0) {
        const int band = box_eq_band(s.project, bus, s.state.boxKnob);
        info = c.cased("IN " + eq_point_words(s.project, *box_eq_ref(s.project, bus),
                                              band == 2 ? StripKnob::HI : band == 1 ? StripKnob::MID : StripKnob::LOW));
    }
    if (info.empty() && fx && fx->type == songcore::BUS_MVERB) {
        const songcore::BusFxCells& cells = s.project.fxSlots[static_cast<size_t>(bus)].fx;
        info = c.cased(songcore::bus_mverb_name(cells[0], cells[songcore::BUS_MVERB_PROG]));
        if (box_defeat(s.project, bus) >= 0 && cells[songcore::BUS_MVERB_DEFEAT]) info = c.cased("DEFEAT: NO REVERB");
    }
    c.text(info, PANEL_X, BOX_INFO_Y, t.textValue);
}

// The box's name and where it sits.
void draw_box_title(Canvas& c, const DrawState& s) {
    const Theme& t    = s.theme;
    const int    bus  = s.state.rack;
    const std::string name = c.cased(box_name(s.project, bus));
    c.text(name, PANEL_X, TITLE_Y, t.textTitle);
    if (bus >= songcore::BUS_EXTRA_FIRST)
        c.text(c.cased("AUX ") + std::to_string(bus - songcore::BUS_EXTRA_FIRST + 1),
               std::max(150, PANEL_X + c.text_width(name) + 12), TITLE_Y, t.textParam);
}

// ─── The box in an insert jack ───────────────────────────────────────────────────────────────────

void draw_insert(Canvas& c, const DrawState& s) {
    const Theme&                t    = s.theme;
    const int                   at   = s.state.insertAt;
    const songcore::InsertType* type = songcore::insert_type(insert_at(s.project, s.state.rig, at).type);
    if (!type) return;
    const int w = KNOBS_W / std::max(type->knobs, 4);
    for (int i = 0; i < type->knobs; ++i) {
        const int  cx     = KNOBS_X + (KNOBS_W - type->knobs * w) / 2 + i * w + w / 2;
        const bool cursor = i == std::min(s.state.insertKnob, type->knobs - 1);
        const int  count  = type->knob[i].count;
        const int  value  = insert_value(s.project, s.state.rig, at, i);
        pt::ui::draw_knob(c, cx, BOX_KNOB_Y, 22, value / static_cast<double>(count - 1), false, t);
        centred(c, c.cased(type->knob[i].label), cx, BOX_KNOB_Y + 34, t.textParam, TextSize::SMALL);
        centred(c, c.cased(insert_text(value, count)), cx, BOX_KNOB_Y + 48, cursor ? t.textValue : t.textTitle);
        if (cursor) c.stroke_rect(cx - w / 2 + 2, BOX_KNOB_Y - 34, w - 4, 104, t.rowCursor, 3);
    }
    centred(c, c.cased(INSERT_WORDS[insert_at(s.project, s.state.rig, at).type - 1]), KNOBS_X + KNOBS_W / 2,
            BOX_SEND_Y, t.textParam);
}

void draw_insert_title(Canvas& c, const DrawState& s) {
    const Theme&                t    = s.theme;
    const int                   at   = s.state.insertAt;
    const songcore::InsertType* type = songcore::insert_type(insert_at(s.project, s.state.rig, at).type);
    const std::string name = c.cased(type ? type->name : "INSERT");
    c.text(name, PANEL_X, TITLE_Y, t.textTitle);
    c.text(c.cased(insert_strip_name(s.project, s.state.rig, at) + " INSERT"),
           std::max(150, PANEL_X + c.text_width(name) + 12), TITLE_Y, t.textParam);
}

// ─── The cables ──────────────────────────────────────────────────────────────────────────────────

void draw_jack(Canvas& c, const Theme& t, int cx, int cy, bool plugged) {
    c.fill_rect(cx - 6, cy - 6, 12, 12, t.textParam);
    c.fill_rect(cx - 3, cy - 3, 6, 6, plugged ? t.textValue : t.background);
}

// A cable: it leaves and arrives level, and crosses between.
void draw_cable(Canvas& c, int x0, int y0, int x1, int y1, Argb ink) {
    constexpr int STEPS = 96;
    for (int i = 0; i <= STEPS; ++i) {
        const double at = static_cast<double>(i) / STEPS, ease = at * at * (3 - 2 * at);
        c.fill_rect(x0 + static_cast<int>((x1 - x0) * at) - 1, y0 + static_cast<int>((y1 - y0) * ease) - 1, 4, 4,
                    ink);
    }
}

constexpr int CABLE_HEAD_Y = PANEL_Y + 4;

// Left, a jack for each track that plays: its device, or the track alone. Right, the mixer's inputs.
// Left, a jack for each part of the sequencers. Right, the synths.
void draw_midi_cables(Canvas& c, const DrawState& s) {
    const Theme& t   = s.theme;
    const Rig&   rig = s.state.rig;
    PartRef      parts[SEQ_KINDS * MAX_PARTS];
    int          targets[MAX_DEVICES];
    const int    n = part_list(rig, parts), m = midi_targets(rig, targets);

    c.text(c.cased("SEQUENCER"), 14, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);
    c.text(c.cased("MIDI IN"), IN_X + 14, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);
    c.text(c.cased("< > AUDIO"), 224, CABLE_HEAD_Y, t.textParam, TextSize::SMALL);
    if (n == 0)
        centred(c, c.cased("NO SEQUENCER ON THE TABLE"), CENTER_X, 270, t.textTitle, TextSize::SMALL);

    const int held   = s.state.midiHeld;
    const int target = std::min(s.state.target, std::max(m - 1, 0));
    for (int i = 0; i < m; ++i) {
        const Device& d    = rig.device[targets[i]];
        const int     y    = JACK_Y + i * JACK_ROW;
        const bool    here = held >= 0 && i == target;
        draw_jack(c, t, IN_X, y, device_cabled(rig, targets[i]));
        c.text(c.cased(kind_def(d.kind).name), IN_X + 16, y - 7, here ? t.textValue : t.textParam);
        if (here) c.stroke_rect(IN_X - 14, y - 14, 180, 28, t.rowCursor, 3);
    }
    for (int i = 0; i < n; ++i) {
        const SeqKind kind   = parts[i].seq;
        const int     device = rig.seq[static_cast<int>(kind)].part[parts[i].part];
        const int     y      = JACK_Y + i * JACK_ROW;
        const bool    here   = i == s.state.plug;
        std::string   name   = c.cased(seq_def(kind).name);
        if (seq_def(kind).parts > 1) name += " " + std::to_string(parts[i].part + 1);
        c.text(name, 14, y - 7, here ? t.textValue : t.textParam);
        if (here && held < 0) c.stroke_rect(PANEL_X, y - 14, OUT_X - 4, 28, t.rowCursor, 3);
        int to = -1;
        for (int k = 0; k < m; ++k)
            if (targets[k] == device) to = k;
        if (i == held) to = m > 0 ? target : -1;   // the one in the hand runs to the cursor
        if (to >= 0)
            draw_cable(c, OUT_X, y, i == held ? IN_X - 30 : IN_X, JACK_Y + to * JACK_ROW,
                       i == held ? t.textValue : i % 2 ? t.textParam : t.textTitle);
        draw_jack(c, t, OUT_X, y, to >= 0);
    }
}

// What a drum machine's track is, after the machine's name.
const char* group_words(DeviceKind kind, int group) {
    static const char* const BOOM[]  = {" BD", " SD", " HH"};
    static const char* const CRATE[] = {" 1-4", " 5-8"};
    if (is_drum(kind) && group >= kind_def(kind).tracks) return " +";
    return kind == DeviceKind::DRUM ? BOOM[group] : kind == DeviceKind::CRATE ? CRATE[group] : "";
}

// LIVE 4's audio cables: each track into one of its four channels.
void draw_live_cables(Canvas& c, const DrawState& s) {
    const Theme& t   = s.theme;
    const Rig&   rig = s.state.rig;
    c.text(c.cased("< > MIDI"), 236, CABLE_HEAD_Y, t.textParam, TextSize::SMALL);
    c.text(c.cased("OUT"), OUT_X - 20, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);
    c.text(c.cased("LIVE 4 IN"), IN_X + 14, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);

    int       out[INPUTS];
    const int n      = cable_outputs(s.project, rig, out);
    const int cursor = std::min(s.state.jack, std::max(n - 1, 0));
    const auto channel_y = [](int ch) { return JACK_Y + ch * 2 * JACK_ROW + JACK_ROW / 2; };
    for (int ch = 0; ch < CHANNELS; ++ch) {
        const int  y    = channel_y(ch);
        const bool here = s.state.held >= 0 && s.state.target == ch;
        draw_jack(c, t, IN_X, y, channel_tracks(s.project, rig, ch) != 0);
        c.text(c.cased(CHANNEL_NAMES[ch]), IN_X + 16, y - 7, here ? t.textValue : t.textParam);
        if (here) c.stroke_rect(IN_X - 14, y - 14, 180, 28, t.rowCursor, 3);
    }
    for (int i = 0; i < n; ++i) {
        const int   track = out[i], y = JACK_Y + i * JACK_ROW;
        std::string name  = c.cased("TRACK ") + std::to_string(track + 1);
        const int   k     = track_device(rig, track);
        for (int g = 0; k >= 0 && g < rig.device[k].trackCount; ++g)
            if (rig.device[k].tracks[g] == track)
                name = c.cased(kind_def(rig.device[k].kind).name) +
                       c.cased(group_words(rig.device[k].kind, g));
        const bool here = i == cursor;
        const bool held = track == s.state.held;
        c.text(name, 14, y - 7, here ? t.textValue : t.textParam);
        c.text("T" + std::to_string(track + 1), OUT_X - 44, y - 5, t.textParam, TextSize::SMALL);
        if (here && s.state.held < 0) c.stroke_rect(PANEL_X, y - 14, OUT_X - 4, 28, t.rowCursor, 3);
        const int to = held ? s.state.target : channel_of(s.project, rig, track);
        if (to >= 0)
            draw_cable(c, OUT_X, y, held ? IN_X - 30 : IN_X, channel_y(to),
                       held ? t.textValue : to % 2 ? t.textParam : t.textTitle);
        draw_jack(c, t, OUT_X, y, to >= 0);
    }
}

void draw_cables(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    const Rig&   rig = s.state.rig;
    if (s.state.cablePage == 1) {
        draw_midi_cables(c, s);
        return;
    }
    if (s.state.live()) {
        draw_live_cables(c, s);
        return;
    }
    c.text(c.cased("< > MIDI"), 236, CABLE_HEAD_Y, t.textParam, TextSize::SMALL);

    c.text(c.cased("OUT"), OUT_X - 20, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);
    c.text(c.cased("DESK 8 IN"), IN_X + 14, CABLE_HEAD_Y, t.textTitle, TextSize::SMALL);

    // The outputs: the devices' tracks in table order, then tracks with steps and no device.
    int outputs[INPUTS];
    int rowOf[INPUTS];
    int n = 0;
    std::fill(rowOf, rowOf + INPUTS, -1);
    const auto add = [&](int track, const std::string& name) {
        if (track >= INPUTS || rowOf[track] >= 0) return;
        const int y = JACK_Y + n * JACK_ROW;
        c.text(name, 14, y - 7, t.textValue);
        c.text("T" + std::to_string(track + 1), OUT_X - 44, y - 5, t.textParam, TextSize::SMALL);
        rowOf[track] = n;
        outputs[n++] = track;
    };
    for (int k = 0; k < rig.count; ++k) {
        const Device& d = rig.device[k];
        for (int i = 0; i < d.trackCount; ++i)
            add(d.tracks[i], c.cased(kind_def(d.kind).name) + c.cased(group_words(d.kind, i)));
    }
    for (int track = 0; track < static_cast<int>(s.project.tracks.size()); ++track)
        if (!track_is_free(s.project, track)) add(track, c.cased("TRACK ") + std::to_string(track + 1));

    for (int in = 0; in < INPUTS; ++in) {
        const int  y     = JACK_Y + in * JACK_ROW;
        const int  track = rig.input[in];
        const bool held  = in == s.state.held;
        if (rowOf[track] >= 0) {
            const int from = JACK_Y + rowOf[track] * JACK_ROW;
            // The one in the hand runs to the cursor.
            const int to = held ? JACK_Y + s.state.jack * JACK_ROW : y;
            draw_cable(c, OUT_X, from, held ? IN_X - 30 : IN_X, to,
                       held ? t.textValue : track % 2 ? t.textParam : t.textTitle);
        }
        draw_jack(c, t, IN_X, y, rowOf[track] >= 0 && !held);
        const bool here = in == s.state.jack;
        c.text(c.cased("IN ") + std::to_string(in + 1), IN_X + 20, y - 7, here ? t.textValue : t.textParam);
        if (here) c.stroke_rect(IN_X - 14, y - 14, 180, 28, t.rowCursor, 3);
    }
    for (int i = 0; i < n; ++i) draw_jack(c, t, OUT_X, JACK_Y + i * JACK_ROW, true);
}

// ─── The sequencers ──────────────────────────────────────────────────────────────────────────────

std::string note_words(songcore::Note note) {
    std::string name = songcore::note_name(note);
    if (name.size() == 3 && name[1] == '-') name.erase(1, 1);   // "A-1" reads "A1"
    return name;
}

// A gate in words: parts of a step, whole steps, or HOLD.
std::string gate_words(Canvas& c, int gate) {
    if (gate == GATE_HOLD) return c.cased("HOLD");
    if (gate >= STEP_TICS && gate % STEP_TICS == 0) return std::to_string(gate / STEP_TICS) + c.cased(" ST");
    return std::to_string(gate) + "/12";
}

void draw_seq_title(Canvas& c, const DrawState& s) {
    const Theme&      t    = s.theme;
    const SeqKind     kind = static_cast<SeqKind>(s.state.seq);
    const int         part = s.state.seqView[s.state.seq].part;
    const int         device = s.state.rig.seq[s.state.seq].part[part];
    const std::string name = c.cased(seq_def(kind).name);
    c.text(name, PANEL_X, TITLE_Y, t.textTitle);
    std::string to = "> " + cable_name(c, s, device);
    if (device >= 0 && s.state.rig.device[device].trackCount > 0) {
        const int track = s.state.rig.device[device].tracks[0];
        const bool mute = s.project.tracks[static_cast<size_t>(track)].mute;
        to += " " + (mute ? c.cased("MUTE") : "T" + std::to_string(track + 1));
    }
    c.text(to, std::max(150, PANEL_X + c.text_width(name) + 16), TITLE_Y, t.textParam);
}

// One knob of a sequencer: a dial for a number, a box for a word.
void draw_seq_knob(Canvas& c, const Theme& t, int cx, const std::string& name, const std::string& value,
                   double turn, bool cursor) {
    if (turn >= 0) {
        pt::ui::draw_knob(c, cx, SEQ_KNOB_Y, KNOB_R, turn, false, t);
    } else {
        c.stroke_rect(cx - KNOB_R - 8, SEQ_KNOB_Y - 10, 2 * KNOB_R + 16, 20, t.textParam, 2);
    }
    centred(c, name, cx, SEQ_KNOB_Y + KNOB_R + 7, cursor ? t.textValue : t.textParam, TextSize::SMALL);
    centred(c, value, cx, turn >= 0 ? SEQ_KNOB_Y + KNOB_R + 21 : SEQ_KNOB_Y - 5, t.textValue, TextSize::SMALL);
    if (cursor) c.stroke_rect(cx - 37, SEQ_KNOB_Y - KNOB_R - 5, 74, 2 * KNOB_R + 41, t.rowCursor, 3);
}

// QUADKEY's knobs show the step under the cursor; its lanes, the velocity and the length of every note.
void draw_quadkey(Canvas& c, const DrawState& s, const Device& d, int length, bool knobs) {
    const Theme&      t     = s.theme;
    const DeviceView& v     = s.state.view[s.state.device];
    const SeqView&    sv    = s.state.seqView[s.state.seq];
    const int         track = d.tracks[0];
    const int         first = v.page * BLOCK;
    const songcore::PhraseStep* own = find_step(s.project, track, v.pattern, v.at());
    if (own && (!songcore::step_has_note(*own) || own->instrument != d.instrument)) own = nullptr;

    for (int i = 0; i < STEP_KNOBS; ++i) {
        std::string value = "--";
        double      turn  = 0;
        if (own) switch (static_cast<StepKnob>(i)) {
            case StepKnob::PITCH:
                value = note_words(own->note);
                turn  = songcore::note_to_midi(own->note) / 119.0;
                break;
            case StepKnob::GATE: {
                const int gate = gate_of(s.project, track, v.pattern, v.at(), length);
                value = gate_words(c, gate);
                turn  = gate == GATE_HOLD ? 1.0 : std::min(gate, 4 * STEP_TICS) / (4.0 * STEP_TICS + 1);
                break;
            }
            case StepKnob::VEL:
                value = songcore::hex2(own->volume);
                turn  = std::clamp(own->volume, 0, 0x7F) / 127.0;
                break;
            case StepKnob::SHIFT:
                value = std::to_string(shift_of(*own)) + "/12";
                turn  = std::min(shift_of(*own), 11) / 11.0;
                break;
            case StepKnob::CHANCE:
                value = std::to_string(chance_of(*own) * 100 / CHANCE_ALL) + "%";
                turn  = chance_of(*own) / static_cast<double>(CHANCE_ALL);
                break;
        }
        draw_seq_knob(c, t, 60 + i * 99, c.cased(STEP_KNOB_NAMES[i]), value, turn, knobs && sv.knob == i);
    }

    // The lanes: a bar as high as the velocity, and a line as long as the note.
    c.text(c.cased("VEL, GATE"), PANEL_X, VEL_Y - 8, t.textParam, TextSize::SMALL);
    for (int i = 0; i < BLOCK; ++i) {
        const int at = first + i;
        const songcore::PhraseStep* st = find_step(s.project, track, v.pattern, at);
        const bool note = st && songcore::step_has_note(*st) && st->instrument == d.instrument && at < length;
        c.fill_rect(step_x(i) + 6, VEL_Y + VEL_H, STEP_W - 12, 2, t.textEmpty);
        if (!note) continue;
        const int h = 4 + std::clamp(st->volume, 0, 0x7F) * (VEL_H - 8) / 0x7F;
        c.fill_rect(step_x(i) + 8, VEL_Y + VEL_H - h, STEP_W - 16, h, i == v.step ? t.textValue : t.textParam);
        int gate = gate_of(s.project, track, v.pattern, at, length);
        if (gate == GATE_HOLD) gate = (gate_steps(s.project, track, v.pattern, at, length) + 1) * STEP_TICS;
        const int end = at + gate / STEP_TICS, part = gate % STEP_TICS;
        const int last = std::min(end, first + BLOCK) - first;   // the step the line ends in
        const int x1 = end >= first + BLOCK ? step_x(15) + STEP_W : step_x(last) + STEP_W * part / STEP_TICS;
        c.fill_rect(step_x(i), GATE_Y + (i % 2) * 5, std::max(x1 - step_x(i), 2), 4, t.textValue);
    }
}

// MINIKEY's knobs, keys and, as an arpeggio, what WRITE puts on the page.
void draw_minikey(Canvas& c, const DrawState& s, const Device& d, int length, bool knobs, bool keys) {
    const Theme&      t     = s.theme;
    const DeviceView& v     = s.state.view[s.state.device];
    const SeqView&    sv    = s.state.seqView[s.state.seq];
    const bool        arp   = s.state.arp;
    const int         track = d.tracks[0];
    const songcore::ArpSettings& chord = s.state.chord;
    const songcore::PhraseStep* own = find_step(s.project, track, v.pattern, v.at());
    if (own && (!songcore::step_has_note(*own) || own->instrument != d.instrument)) own = nullptr;

    for (int i = 0; i < (arp ? MINI_KNOBS : MINI_SEQ_KNOBS); ++i) {
        std::string value;
        double      turn = -1;
        switch (static_cast<MiniKnob>(i)) {
            case MiniKnob::TYPE: value = c.cased(arp ? "ARP" : "SEQ"); break;
            case MiniKnob::GATE:
                if (arp) {
                    value = std::to_string(chord.smGate * 100 / 127) + "%";
                    turn  = chord.smGate / 127.0;
                } else {
                    const int gate = own ? gate_of(s.project, track, v.pattern, v.at(), length) : 0;
                    value = own ? gate_words(c, gate) : std::string("--");
                    turn  = !own ? 0.0 : gate == GATE_HOLD ? 1.0 : std::min(gate, 48) / 49.0;
                }
                break;
            case MiniKnob::MODE: {
                int at = 0;
                while (at < ARP_MODE_COUNT - 1 && ARP_MODE[at] != chord.smType) ++at;
                value = c.cased(ARP_MODE_NAMES[at]);
                break;
            }
            case MiniKnob::DIVIDE: value = c.cased(songcore::ARP_RATES[chord.smRate].name); break;
            case MiniKnob::SWING:
                value = std::to_string(chord.smSwing) + "%";
                turn  = (chord.smSwing - 20) / 60.0;
                break;
            case MiniKnob::OCT:
                value = std::to_string(chord.smOctaves);
                turn  = (chord.smOctaves - 1) / 5.0;
                break;
        }
        draw_seq_knob(c, t, 52 + i * 83, c.cased(MINI_KNOB_NAMES[i]), value, turn, knobs && sv.knob == i);
    }

    static constexpr const char* NAMES[PIANO_KEYS] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int base = (s.state.octave + 1) * 12;
    for (int i = 0; i < PIANO_KEYS; ++i) {
        const int  x     = PANEL_X + i * KEY_STEP;
        const bool black = std::string(NAMES[i]).size() > 1;
        const bool down  = arp && std::find(chord.notes.begin(), chord.notes.end(), base + i) != chord.notes.end();
        c.fill_rect(x, KEY_Y, KEY_W, KEY_H, down ? t.rowSelection : black ? t.textEmpty : t.background);
        c.stroke_rect(x, KEY_Y, KEY_W, KEY_H, t.textParam, 2);
        centred(c, c.cased(NAMES[i]), x + KEY_W / 2, KEY_Y + KEY_H - 18, down ? t.background : t.textValue);
        if (keys && sv.key == i) c.stroke_rect(x - 3, KEY_Y - 3, KEY_W + 6, KEY_H + 6, t.rowCursor, 3);
    }
    const std::string from = c.cased("KEYS FROM C") + std::to_string(s.state.octave);
    c.text(from, WRITE_X + WRITE_W - c.text_width(from, TextSize::SMALL), KEY_INFO_Y, t.textParam, TextSize::SMALL);
    if (!arp) return;

    c.stroke_rect(WRITE_X, KEY_Y, WRITE_W, KEY_H, t.textParam, 2);
    centred(c, c.cased("WRITE"), WRITE_X + WRITE_W / 2, KEY_Y + 11, t.textValue);
    if (keys && sv.key == KEY_WRITE) c.stroke_rect(WRITE_X - 3, KEY_Y - 3, WRITE_W + 6, KEY_H + 6, t.rowCursor, 3);

    std::string held = c.cased("CHORD");
    for (const int note : chord.notes)
        if (note >= 0) held += " " + note_words(songcore::note_from_midi(note));
    c.text(held, PANEL_X, KEY_INFO_Y, t.textValue, TextSize::SMALL);

    // What WRITE puts on the 16 steps.
    if (!songcore::arp_has_notes(chord)) return;
    const songcore::ArpResult r = mini_write(chord, 0, kind_def(d.kind).type, v.page);
    if (r.error) {
        c.text(c.cased(r.error), PANEL_X, PREVIEW_Y, t.textTitle, TextSize::SMALL);
        return;
    }
    c.text(c.cased("WRITE PUTS"), PANEL_X, PREVIEW_Y - 14, t.textParam, TextSize::SMALL);
    for (int i = 0; i < BLOCK && v.page * BLOCK + i < length; ++i)
        if (songcore::step_has_note(r.steps[static_cast<size_t>(i)]))
            centred(c, note_words(r.steps[static_cast<size_t>(i)].note), step_x(i) + STEP_W / 2, PREVIEW_Y,
                    t.textTitle, TextSize::SMALL);
}

// ORBIT: the three rings, one inside the other, and beside them each ring's drum and values.
constexpr int ORB_CX = 126, ORB_CY = 300, ORB_R = 108, ORB_GAP = 30;
constexpr int SIDE_X = 250, SIDE_Y = 170, SIDE_H = 92, SIDE_W = 150, SIDE_KNOB = 82;
static_assert(ORB_CY + ORB_R + 10 <= PANEL_Y + PANEL_H && SIDE_Y + ORBIT_LANES * SIDE_H <= PANEL_Y + PANEL_H,
              "the rings fit");

void draw_orbit(Canvas& c, const DrawState& s, const Device& d, int length) {
    const Theme&      t      = s.theme;
    const DeviceView& v      = s.state.view[s.state.device];
    const SeqView&    sv     = s.state.seqView[s.state.seq];
    const Seq&        seq    = s.state.rig.seq[s.state.seq];
    const bool        crate  = d.kind == DeviceKind::CRATE;
    const bool        lanes  = sv.row != SeqRow::PATTERN;
    const int         head   = playing_step(s, d.tracks[0], v.pattern);
    const Argb        ink[ORBIT_LANES] = {t.rowSelection, t.textValue, t.meterMid};
    const synth::drums::Patch fresh;
    const synth::drums::Patch& patch =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)].drum : fresh;

    static constexpr const char* HEADS[3] = {"PULSES", "ROTATE", "STEPS"};
    for (int i = 0; i < 3; ++i) centred(c, c.cased(HEADS[i]), SIDE_X + 26 + i * SIDE_KNOB, 154, t.textParam, TextSize::SMALL);

    for (int lane = 0; lane < ORBIT_LANES; ++lane) {
        const int  pad   = seq.voice[lane] % (crate ? CRATE_PADS : PADS);
        const int  voice = crate ? pad : PAD_VOICE[pad];
        const LaneSteps now = lane_steps(s.project, d, voice, v.pattern, length);
        Ring       ring;
        const bool made = ring_of(now, s.state.ring[v.pattern][lane], ring);
        const bool here = lanes && sv.key == lane;
        const std::string name = crate ? c.cased(crate_label(s.project, d, pad))
                                       : std::string(synth::drums::voice_name(patch, voice));

        // The ring: a big dot where the drum plays, a hollow one where another sound has the step.
        const int steps  = made ? ring.steps : std::min(ORBIT_STEPS, std::max(length, 1));
        const int radius = ORB_R - lane * ORB_GAP;
        for (int i = 0; i < steps; ++i) {
            const double a = i * 6.283185307179586 / steps - 1.5707963267948966;
            const int    x = ORB_CX + static_cast<int>(std::lround(std::cos(a) * radius));
            const int    y = ORB_CY + static_cast<int>(std::lround(std::sin(a) * radius));
            const bool   wanted = made && ring_on(ring, i);
            if (now.hit[i]) {
                disc(c, x, y, 10, ink[lane]);
            } else if (wanted && now.blocked[i]) {
                disc(c, x, y, 8, ink[lane]);
                disc(c, x, y, 5, t.background);
            } else {
                disc(c, x, y, 4, t.textEmpty);
            }
            if (head >= 0 && head % steps == i) disc(c, x, y, 3, t.textPlayhead);
        }
        if (here) centred(c, std::to_string(steps), ORB_CX, ORB_CY - 8, t.textValue);

        // Its drum and values.
        const int y = SIDE_Y + lane * SIDE_H;
        c.fill_rect(SIDE_X, y, SIDE_W, 26, here ? t.rowSelection : t.background);
        c.stroke_rect(SIDE_X, y, SIDE_W, 26, t.textParam, 2);
        centred(c, name, SIDE_X + SIDE_W / 2, y + 6, here ? t.background : t.textValue);
        c.fill_rect(SIDE_X + SIDE_W + 12, y + 7, 12, 12, ink[lane]);
        if (here && sv.knob == static_cast<int>(OrbitColumn::VOICE))
            c.stroke_rect(SIDE_X - 3, y - 3, SIDE_W + 6, 32, t.rowCursor, 3);
        const int values[3] = {ring.pulses, ring.rotate, ring.steps};
        const int tops[3]   = {ring.steps, std::max(ring.steps - 1, 1), ORBIT_STEPS};
        for (int i = 0; i < 3; ++i) {
            const int  cx     = SIDE_X + 26 + i * SIDE_KNOB;
            const bool cursor = here && sv.knob == i + 1;
            pt::ui::draw_knob(c, cx, y + 48, 14, made ? static_cast<double>(values[i]) / tops[i] : 0.0,
                              /*centre_mark=*/false, t);
            if (cursor) c.stroke_rect(cx - 19, y + 29, 38, 38, t.rowCursor, 3);
            centred(c, made ? std::to_string(values[i]) : std::string("--"), cx, y + 68,
                    cursor ? t.textValue : t.textParam, TextSize::SMALL);
        }
    }
    if (length > ORBIT_STEPS)
        c.text(c.cased("THE FIRST 16 OF " + std::to_string(length)), PANEL_X, SEQ_INFO_Y - 28, t.textParam,
               TextSize::SMALL);
}

// KNOB ROW: sixteen knobs in two rows, each over its step.
constexpr int KROW_X = 41, KROW_STEP = 62, KROW_Y = 172, KROW_H = 150, KROW_R = 22;
static_assert(KROW_Y + 2 * KROW_H - 24 <= PANEL_Y + PANEL_H, "the knobs fit");

// CHORD on a sequencer's line of words, or why there is none. A long message takes the whole line.
void draw_seq_chord(Canvas& c, const DrawState& s, const Device& d, const std::string& info, int line) {
    if (PANEL_X + c.text_width(info) > SEQ_CHORD_X - 8) return;
    const DeviceView& v = s.state.view[s.state.device];
    if (plays_chords(d.kind))
        draw_chord(c, s, d, v, SEQ_CHORD_X, line - 5, SEQ_CHORD_W, TextSize::SMALL,
                   s.state.seqView[s.state.seq].row == SeqRow::CHORD);
    else
        centred(c, c.cased(std::string(kind_def(d.kind).name) + ": NO CHORDS"), SEQ_CHORD_X + SEQ_CHORD_W / 2,
                line + 3, s.theme.textParam, TextSize::SMALL);
}

void draw_knob_row(Canvas& c, const DrawState& s, const Device& d, int length) {
    const Theme&      t     = s.theme;
    const DeviceView& v     = s.state.view[s.state.device];
    const SeqView&    sv    = s.state.seqView[s.state.seq];
    const int         track = d.tracks[0];
    const int         first = v.page * BLOCK;
    const int         head  = playing_step(s, track, v.pattern);

    const std::string info = c.cased("STEP ") + std::to_string(v.at() + 1);
    c.text(info, PANEL_X, SEQ_INFO_Y - 32, t.textValue);
    draw_uses(c, s, track, SEQ_INFO_Y - 32, SEQ_CHORD_X - 40);
    draw_seq_chord(c, s, d, info, SEQ_INFO_Y - 32);

    for (int i = 0; i < BLOCK; ++i) {
        const int  step = first + i;
        const int  cx   = KROW_X + (i % 8) * KROW_STEP, y = KROW_Y + (i / 8) * KROW_H;
        const bool past = step >= length;
        const songcore::PhraseStep* st = find_step(s.project, track, v.pattern, step);
        const bool note = st && songcore::step_has_note(*st);
        const bool own  = note && st->instrument == d.instrument;
        const int  kept = s.state.knobNote[v.pattern][step];
        const int  midi = own ? songcore::note_to_midi(st->note) : kept > 0 ? kept - 1 : kind_def(d.kind).note;

        pt::ui::draw_knob(c, cx, y + KROW_R + 4, KROW_R,
                          std::clamp((midi - LOW_NOTE) / static_cast<double>(HIGH_NOTE - LOW_NOTE), 0.0, 1.0),
                          /*centre_mark=*/false, t);
        // Another sound's note is its own, not the knob's.
        const std::string name = note_words(note && !own ? st->note : songcore::note_from_midi(midi));
        centred(c, name, cx, y + 58, past || !own ? t.textEmpty : t.textValue);
        c.fill_rect(cx - 28, y + 80, 56, 30, own && !past ? t.rowSelection : t.background);
        c.stroke_rect(cx - 28, y + 80, 56, 30, past ? t.textEmpty : t.textParam, 2);
        centred(c, std::to_string(step + 1), cx, y + 87,
                own && !past ? t.background : past || note ? t.textEmpty : t.textValue);
        c.fill_rect(cx - 5, y + 116, 10, 10, head == step ? t.textPlayhead : t.textEmpty);
        if (sv.row == SeqRow::STEPS && v.step == i) c.stroke_rect(cx - 31, y - 4, 62, 134, t.rowCursor, 3);
        else if (v.step == i) c.fill_rect(cx - 28, y + 130, 56, 3, t.textValue);
    }
}

void draw_seq(Canvas& c, const DrawState& s) {
    const Theme&   t      = s.theme;
    const SeqKind  kind   = static_cast<SeqKind>(s.state.seq);
    const Seq&     seq    = s.state.rig.seq[s.state.seq];
    const SeqView& sv     = s.state.seqView[s.state.seq];
    const int      device = seq.part[sv.part];

    for (int part = 0; seq_def(kind).parts > 1 && part < seq_def(kind).parts; ++part) {
        const int  x   = PANEL_X + part * PART_STEP;
        const bool lit = part == sv.part;
        c.fill_rect(x, PART_Y, PART_W, PART_H, lit ? t.rowSelection : t.background);
        c.stroke_rect(x, PART_Y, PART_W, PART_H, t.textParam, 2);
        const std::string label = std::to_string(part + 1) + " " + cable_name(c, s, seq.part[part]);
        const TextSize    size  = fits(c, label, PART_W - 6);
        centred(c, size == TextSize::SMALL ? Canvas::clip_text(label, 9) : label, x + PART_W / 2,
                PART_Y + (size == TextSize::SMALL ? 7 : 5), lit ? t.background : t.textValue, size);
        if (sv.row == SeqRow::PARTS && lit)
            c.stroke_rect(x - 3, PART_Y - 3, PART_W + 6, PART_H + 6, t.rowCursor, 3);
    }
    // A part with no cable has nothing to show. The device in `state` is the one it is cabled to.
    if (device < 0 || s.state.rig.device[device].trackCount == 0) {
        centred(c, c.cased("NO CABLE: PLUG ONE ON CABLES, MIDI"), CENTER_X, 270, t.textTitle, TextSize::SMALL);
        return;
    }
    const Device&     d      = s.state.rig.device[device];
    const DeviceView& v      = s.state.view[device];
    const int         track  = d.tracks[0];
    const int         length = pattern_length(s.project, d, v.pattern);
    const int         first  = v.page * BLOCK;
    draw_patterns(c, s, length, sv.row == SeqRow::PATTERN ? v.slot : -1);
    if (kind == SeqKind::ORBIT) {
        draw_orbit(c, s, d, length);
        return;
    }
    if (kind == SeqKind::KNOB_ROW) {
        draw_knob_row(c, s, d, length);
        return;
    }

    // The line under the parts: the step and how full its command columns are.
    std::string info = c.cased("STEP ") + std::to_string(v.at() + 1);
    const songcore::PhraseStep* at = find_step(s.project, track, v.pattern, v.at());
    {
        bool      transposed = false;
        const int chain = songcore::chain_at(s.project, track, v.pattern);
        if (chain >= 0) {
            const songcore::Chain& ch  = s.project.chains[static_cast<size_t>(chain)];
            const int              row = block_row(ch, v.page);
            transposed = row >= 0 && ch.transposeValues[static_cast<size_t>(row)] != 0;
        }
        const std::string fx = at ? std::to_string(fx_count(*at)) + "/3" : std::string();
        // A transposed step has its words first: the line ends before CHORD.
        if (transposed) info += c.cased(" TSP ") + fx;
        else if (at) info += c.cased(" FX ") + fx;
    }
    c.text(info, PANEL_X, SEQ_INFO_Y, t.textValue);
    draw_uses(c, s, track, SEQ_INFO_Y, SEQ_CHORD_X - 40);
    draw_seq_chord(c, s, d, info, SEQ_INFO_Y);

    if (kind == SeqKind::QUADKEY) draw_quadkey(c, s, d, length, sv.row == SeqRow::KNOBS);
    else draw_minikey(c, s, d, length, sv.row == SeqRow::KNOBS, sv.row == SeqRow::KEYS);

    const int head = playing_step(s, track, v.pattern);
    for (int i = 0; i < BLOCK; ++i) {
        const int  step = first + i;
        const bool past = step >= length;
        const songcore::PhraseStep* st = find_step(s.project, track, v.pattern, step);
        const bool own = st && songcore::step_has_note(*st) && st->instrument == d.instrument;
        const bool off = st && songcore::note_is_off(st->note);
        if (own || off)
            centred(c, note_words(st->note), step_x(i) + STEP_W / 2, NAME_Y,
                    past ? t.textEmpty : v.step == i ? t.textValue : t.textParam, TextSize::SMALL);
        draw_step(c, t, i, step + 1, own, st && songcore::step_has_note(*st) && !own, past,
                  sv.row == SeqRow::STEPS && v.step == i, head == step);
        // The step the knobs and keys write stays marked while the cursor is elsewhere.
        if (sv.row != SeqRow::STEPS && v.step == i)
            c.fill_rect(step_x(i), NUMBER_Y + 14, STEP_W, 3, t.textValue);
    }
}

}  // namespace

void draw(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    if (s.state.manual >= 0) {
        draw_manual(c, s.state.manual);
        return;
    }
    // A panel with no device behind it is the table.
    const Screen screen = s.state.screen == Screen::DEVICE && !s.state.panel() ? Screen::TABLE : s.state.screen;
    // The editor's place: the top panel and the right bar are the tracker's.
    Canvas::ClipScope clip(c, 0, pt::ui::EDITOR_Y, pt::ui::RIGHT_BAR_X - 2, pt::ui::DESIGN_H - pt::ui::EDITOR_Y);
    c.fill_rect(0, pt::ui::EDITOR_Y, pt::ui::RIGHT_BAR_X - 2, pt::ui::DESIGN_H - pt::ui::EDITOR_Y, t.background);
    switch (screen) {
        case Screen::TABLE:  draw_table_title(c, s, "TABLETOP"); break;
        case Screen::SHELF:  draw_table_title(c, s, s.state.insertFor >= 0 ? "INSERT" : "ADD DEVICE"); break;
        case Screen::DESK:
            if (s.state.live() && !on_returns_page(s.state.strip)) draw_live_title(c, s);
            else draw_desk_title(c, s);
            break;
        case Screen::CABLES:
            draw_table_title(c, s, s.state.cablePage == 1 ? "CABLES, MIDI" : "CABLES, AUDIO");
            break;
        case Screen::SEQ:    draw_seq_title(c, s); break;
        case Screen::DEVICE: draw_title(c, s); break;
        case Screen::MACRO:  draw_title(c, s); break;
        case Screen::RACK:   draw_table_title(c, s, "BOXES"); break;
        case Screen::BOX:    draw_box_title(c, s); break;
        case Screen::INSERT: draw_insert_title(c, s); break;
    }
    c.fill_rect(PANEL_X - 2, PANEL_Y, PANEL_W + 4, PANEL_H + 4, t.rowEvery4th);
    switch (screen) {
        case Screen::TABLE:  draw_table(c, s); break;
        case Screen::SHELF:  draw_shelf(c, s); break;
        case Screen::DESK:
            if (on_returns_page(s.state.strip)) draw_returns(c, s);
            else if (s.state.live()) draw_live(c, s);
            else draw_desk(c, s);
            break;
        case Screen::CABLES: draw_cables(c, s); break;
        case Screen::SEQ:    draw_seq(c, s); break;
        case Screen::RACK:   draw_rack(c, s); break;
        case Screen::BOX:    draw_box(c, s); break;
        case Screen::INSERT: draw_insert(c, s); break;
        case Screen::MACRO:  draw_macro(c, s); break;
        case Screen::DEVICE:
            if (s.state.rig.device[s.state.device].kind == DeviceKind::DRUM) draw_drums(c, s);
            else if (s.state.rig.device[s.state.device].kind == DeviceKind::CRATE) draw_crate(c, s);
            else draw_synth(c, s);
            break;
    }
}

}  // namespace pt::tabletop
