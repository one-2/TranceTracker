#include "tabletop/draw.h"

#include "songcore/drum_steps.h"
#include "ui/helpers.h"
#include "ui/modules/help_panel.h"

namespace pt::tabletop {

using pt::ui::Argb;
using pt::ui::Canvas;
using pt::ui::TextSize;
using pt::ui::Theme;

namespace {

constexpr int PANEL_X = 8, PANEL_Y = 36, PANEL_W = 624, PANEL_H = 392;
constexpr int HINT_Y  = PANEL_Y + PANEL_H + 4;
constexpr int PAD_Y = 72, PAD_H = 28, PAD_W = 52, PAD_X = 14, PAD_STEP = 56;
constexpr int INFO_Y = 140;
constexpr int LANE_Y = 222, LANE_H = 9;
constexpr int LED_Y = 325, STEP_Y = 338, STEP_H = 56, STEP_W = 33, NUMBER_Y = STEP_Y + STEP_H + 8;
constexpr int step_x(int i) { return 20 + i * 37 + (i / 4) * 5; }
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

// One of the sixteen step buttons.
void draw_step(Canvas& c, const Theme& t, int i, bool on, bool taken, bool cursor, bool playhead) {
    const int x = step_x(i);
    c.fill_rect(x + 13, LED_Y, 8, 8, playhead ? t.textValue : t.background);
    c.stroke_rect(x + 13, LED_Y, 8, 8, t.textEmpty);
    c.fill_rect(x, STEP_Y, STEP_W, STEP_H, on ? t.rowSelection : t.background);
    c.stroke_rect(x, STEP_Y, STEP_W, STEP_H, i % 4 == 0 ? t.textValue : t.textParam, 2);
    if (taken) centred(c, "/", x + STEP_W / 2, STEP_Y + 20, t.textEmpty);
    if (cursor) c.stroke_rect(x - 3, STEP_Y - 3, STEP_W + 6, STEP_H + 6, t.rowCursor, 3);
    centred(c, std::to_string(i + 1), x + STEP_W / 2, NUMBER_Y, cursor ? t.textValue : t.textParam,
            TextSize::SMALL);
}

void draw_drums(Canvas& c, const DrawState& s) {
    const Theme&      t = s.theme;
    const Device&     d = s.state.rig.device[s.state.device];
    const DeviceView& v = s.state.cursor();
    const int         voice = PAD_VOICE[v.pad];
    const synth::drums::Patch fresh;
    const synth::drums::Patch& patch =
        d.instrument >= 0 ? s.project.instruments[static_cast<size_t>(d.instrument)].drum : fresh;

    c.text(c.cased("PATTERN ") + std::to_string(v.pattern + 1), 20, 46, t.textValue);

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
    for (int group = 0, first = 0; group < 3; ++group) {
        int last = first;
        while (last + 1 < PADS && drum_group(PAD_VOICE[last + 1]) == group) ++last;
        const int x = PAD_X + first * PAD_STEP, w = (last - first) * PAD_STEP + PAD_W;
        const int track = drum_track(d, PAD_VOICE[first]);
        const bool mute = track >= 0 && s.project.tracks[static_cast<size_t>(track)].mute;
        c.fill_rect(x, PAD_Y + PAD_H + 5, w, 2, mute ? t.meterHigh : t.textParam);
        centred(c, track < 0 ? std::string("---") : mute ? c.cased("MUTE") : "T" + std::to_string(track + 1),
                x + w / 2, PAD_Y + PAD_H + 11, mute ? t.meterHigh : t.textParam, TextSize::SMALL);
        first = last + 1;
    }

    // The line in the middle: a message, else the drum and the step.
    std::string info = s.status;
    if (info.empty()) {
        const bool other = (patch.other >> voice & 1) && LONG_NAMES[voice][1];
        info = c.cased(LONG_NAMES[voice][other ? 1 : 0]);
        if (v.row == Row::STEPS) info += c.cased(", STEP ") + std::to_string(v.step + 1);
    }
    c.text(info, 20, INFO_Y, s.status.empty() ? t.textValue : t.textTitle);

    // Every drum's steps at once, the pad's lane framed.
    bool taken[BLOCK] = {};
    int  mask[BLOCK]  = {};
    for (int i = 0; i < BLOCK; ++i) {
        for (int track = 0; track < d.trackCount; ++track)
            if (const songcore::PhraseStep* st = find_step(s.project, d.tracks[track], v.pattern, i))
                mask[i] |= songcore::drum_step_mask(*st, d.instrument);
        const int track = drum_track(d, voice);
        if (const songcore::PhraseStep* st = track < 0 ? nullptr : find_step(s.project, track, v.pattern, i))
            taken[i] = songcore::step_has_note(*st) && st->instrument != d.instrument;
    }
    for (int lane = 0; lane < PADS; ++lane) {
        const int y = LANE_Y + lane * LANE_H;
        for (int i = 0; i < BLOCK; ++i)
            c.fill_rect(step_x(i) + 4, y, 25, LANE_H - 2,
                        mask[i] >> PAD_VOICE[lane] & 1 ? (lane == v.pad ? t.textValue : t.textParam) : t.background);
    }
    c.stroke_rect(16, LANE_Y + v.pad * LANE_H - 2, 610, LANE_H + 2, t.rowCursor);

    const int head = playing_step(s, drum_track(d, voice), v.pattern);
    for (int i = 0; i < BLOCK; ++i)
        draw_step(c, t, i, mask[i] >> voice & 1, taken[i], v.row == Row::STEPS && v.step == i, head == i);
}

}  // namespace

void draw(Canvas& c, const DrawState& s) {
    const Theme& t = s.theme;
    c.fill_rect(0, 0, pt::ui::DESIGN_W, pt::ui::DESIGN_H, t.background);
    draw_title(c, s);
    c.fill_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, t.rowEvery4th);
    c.stroke_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, t.textEmpty, 2);
    draw_drums(c, s);
    draw_hints(c, s);
}

}  // namespace pt::tabletop
