#include "tabletop/manual.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace pt::tabletop {

using pt::ui::Argb;
using pt::ui::Canvas;
using pt::ui::TextSize;
using T = pt::ui::HelpTopic;

namespace {

const ManualPage BOOK[PAGES] = {
    {"THE TABLE", "Your devices, cabled to a mixer.",
     {{T::SCREEN_TT_TABLE, "←/→/↑/↓", "pick a place"}, {T::SCREEN_TT_TABLE, "A", "open a device or the mixer"},
      {T::SCREEN_TT_TABLE, "START", "play, again stop"}, {T::SCREEN_TT_TABLE, "A+B", "take a device off"},
      {T::SCREEN_TT_TABLE, "R+←", "boxes"}, {T::SCREEN_TT_TABLE, "R+↓", "mixer"},
      {T::SCREEN_TT_TABLE, "R+→", "cables"}, {T::SCREEN_TT_TABLE, "R+↑", "back to PROJECT"}}},
    {"ADD A DEVICE", "Pick it here. It goes on the table.",
     {{T::SCREEN_TT_SHELF, "←/→", "pick a kind of device"}, {T::SCREEN_TT_SHELF, "↑/↓", "pick a device"},
      {T::SCREEN_TT_SHELF, "A", "put it on the table"}, {T::SCREEN_TT_SHELF, "B", "back to the table"},
      {T::SCREEN_TT_SHELF, "START", "play, again stop"}}},
    {"BOOM DRUM MACHINE", "Pick a drum, then set its steps.",
     {{T::TT_DRUM_PAD, "←/→", "pick a drum or AC"}, {T::TT_DRUM_STEP, "A", "hit on or off", "STEP"},
      {T::TT_DRUM_LEVEL, "A+←/→", "by 1", "KNOB"}, {T::TT_DRUM_STEP, "B+←/→", "next or last 16 steps"},
      {T::TT_DRUM_STEP, "B+↑/↓", "next or last pattern"}, {T::SCREEN_TT_DRUM, "R+←/→", "device"},
      {T::SCREEN_TT_DRUM, "R+START", "record on or off"}, {T::TT_DRUM_STEP, "L+A", "copy, SELECT+B wipe", "STEP"}}},
    {"CRATE SAMPLER", "Eight pads. A sample on each.",
     {{T::TT_CRATE_PAD, "←/→", "pick a pad"}, {T::TT_CRATE_PAD, "A", "play pad", "PAD"},
      {T::TT_CRATE_PAD, "↓", "go to its knobs"}, {T::TT_CRATE_STEP, "A", "hit on or off", "STEP"},
      {T::TT_CRATE_STEP, "B+↑/↓", "next or last pattern"}, {T::TT_CRATE_STEP, "R+←/→", "device"},
      {T::TT_CRATE_STEP, "R+↓", "mixer"}, {T::TT_CRATE_STEP, "L+A", "copy, SELECT+B wipe", "STEP"}}},
    {"SYNTH", "Knobs for the sound, steps for notes.",
     {{T::TT_KNOB, "←/→", "pick a knob"}, {T::TT_KNOB, "A+←/→", "by 1", "KNOB"},
      {T::TT_KNOB, "A+B", "reset to default", "KNOB"}, {T::TT_NOTE_STEP, "A", "note on or off", "STEP"},
      {T::TT_NOTE_STEP, "A+←/→", "1 semitone", "STEP"}, {T::TT_NOTE_STEP, "A+↑/↓", "1 octave", "STEP"},
      {T::SCREEN_TT_SYNTH, "R+←/→", "device"}, {T::TT_NOTE_STEP, "L+A", "copy, SELECT+B wipe", "STEP"}}},
    {"KNOB AUTOMATION", "Synth knobs that move by themselves.",
     {{T::TT_REC, "A", "record on or off", "REC"}, {T::TT_OVERDUB, "A", "overdub on or off"},
      {T::TT_AUTO, "A", "set this step", "AUTO"}, {T::TT_AUTO, "A+B", "clear this step", "AUTO"},
      {T::TT_AUTO_EDIT, "A+←/→", "by 1", "IN A STEP"}, {T::TT_AUTO_EDIT, "B", "done", "IN A STEP"},
      {T::TT_LANE_LEN, "A", "lock on or off", "AUTO"}, {T::TT_LANE_LEN, "A+←/→", "1 step less or more", "AUTO"}}},
    {"QUADKEY SEQUENCER", "Four parts, each cabled to a synth.",
     {{T::SCREEN_TT_QUADKEY, "R+←/→", "next or last part"}, {T::TT_SEQ_STEP, "A", "note on or off", "STEP"},
      {T::TT_SEQ_STEP, "A+←/→", "1 semitone", "STEP"}, {T::TT_SEQ_STEP, "↑/↓", "pick a row"},
      {T::TT_SEQ_KNOB, "←/→", "pick a knob"}, {T::TT_SEQ_KNOB, "A+←/→", "by 1", "KNOB"},
      {T::SCREEN_TT_QUADKEY, "B+↑/↓", "next or last pattern"}, {T::TT_SEQ_STEP, "L+A", "copy, SELECT+B wipe", "STEP"}}},
    {"MINIKEY", "Keys for one synth.",
     {{T::TT_MINI_KEY, "←/→", "pick a key"}, {T::TT_MINI_KEY, "A", "note on this step, go on", "KEY"},
      {T::TT_MINI_KEY, "A+↑/↓", "octave up or down", "KEY"}, {T::TT_MINI_TYPE, "A", "switch SEQ or ARP", "TYPE"},
      {T::TT_MINI_KEY, "↑/↓", "pick a row"}, {T::TT_MINI_KEY, "B+←/→", "next or last 16 steps"},
      {T::SCREEN_TT_MINIKEY, "R+↓", "mixer"}, {T::TT_SEQ_STEP, "L+A", "copy, SELECT+B wipe", "STEP"}}},
    {"ORBIT", "Three rings for three drums.",
     {{T::TT_ORBIT_KNOB, "←/→", "pick drum or knob"}, {T::TT_ORBIT_KNOB, "↑/↓", "pick a ring"},
      {T::TT_ORBIT_KNOB, "A+←/→", "1 less or more"}, {T::TT_ORBIT_KNOB, "A+↑/↓", "4 more or less"},
      {T::TT_ORBIT_KNOB, "A+B", "reset to default"}, {T::TT_ORBIT_KNOB, "B+↑/↓", "next or last pattern"},
      {T::SCREEN_TT_ORBIT, "START", "play, again stop"},
      {T::TT_ORBIT_KNOB, "L+A", "copy, SELECT+B wipe", "RING"}}},
    {"KNOB ROW", "A knob for each step.",
     {{T::TT_KNOBROW_STEP, "←/→", "pick a step"}, {T::TT_KNOBROW_STEP, "A", "step on or off"},
      {T::TT_KNOBROW_STEP, "A+←/→", "1 semitone"}, {T::TT_KNOBROW_STEP, "A+↑/↓", "1 octave"},
      {T::TT_KNOBROW_STEP, "A+START", "play note"}, {T::TT_KNOBROW_STEP, "↑/↓", "pick a row"},
      {T::SCREEN_TT_KNOBROW, "B+↑/↓", "next or last pattern"}, {T::TT_KNOBROW_STEP, "L+A", "copy, SELECT+B wipe"}}},
    {"DESK 8 MIXER", "A strip for each track, and MIX.",
     {{T::SCREEN_TT_DESK, "←/→", "pick a track"}, {T::SCREEN_TT_DESK, "↑/↓", "pick a row"},
      {T::SCREEN_TT_DESK, "A+←/→", "a little"}, {T::SCREEN_TT_DESK, "A+↑/↓", "more"},
      {T::SCREEN_TT_DESK, "R+B", "mute"}, {T::SCREEN_TT_DESK, "R+A", "solo track"},
      {T::SCREEN_TT_DESK, "L+R", "unmute all"}, {T::SCREEN_TT_DESK, "R+↑", "go back"}}},
    {"LIVE 4 MIXER", "Four groups of tracks, for playing.",
     {{T::SCREEN_TT_LIVE, "←/→", "pick a group"}, {T::SCREEN_TT_LIVE, "↑/↓", "pick a row"},
      {T::SCREEN_TT_LIVE, "A+←/→", "a little"}, {T::SCREEN_TT_LIVE, "A+↑/↓", "more"},
      {T::TT_LIVE_FILTER, "A+B", "back to OFF", "FILT"}, {T::SCREEN_TT_LIVE, "R+B", "mute"},
      {T::SCREEN_TT_LIVE, "R+A", "solo group"}, {T::SCREEN_TT_LIVE, "R+↑", "go back"}}},
    {"CABLES", "Plug each track into the mixer.",
     {{T::SCREEN_TT_CABLES, "↑/↓", "pick an input"}, {T::SCREEN_TT_CABLES, "A", "take up this cable"},
      {T::SCREEN_TT_CABLES, "A+B", "back to its own input"}, {T::SCREEN_TT_CABLES, "←/→", "MIDI cables"},
      {T::SCREEN_TT_CABLES, "R+↓", "mixer"}, {T::SCREEN_TT_CABLES, "B", "back to the table"},
      {T::SCREEN_TT_CABLES, "R+↑", "open PROJECT"}}},
    {"EFFECT BOXES", "Devices send into them.",
     {{T::SCREEN_TT_RACK, "←/→/↑/↓", "pick a box"}, {T::SCREEN_TT_RACK, "A", "open a box, or add one"},
      {T::SCREEN_TT_RACK, "A+B", "take a box off, it asks"}, {T::SCREEN_TT_BOX, "←/→", "pick a knob", "IN A BOX"},
      {T::SCREEN_TT_BOX, "A+←/→", "by 1", "IN A BOX"}, {T::SCREEN_TT_BOX, "↑/↓", "knobs or sends"},
      {T::SCREEN_TT_BOX, "R+←/→", "next or last box"}, {T::SCREEN_TT_BOX, "R+↑", "back to boxes"}}},
};

// ─── Print ───────────────────────────────────────────────────────────────────────────────────────
// Fixed inks, whatever the theme: cream paper, black, and one red.

constexpr Argb PAPER = 0xFFEFE8D8, INK = 0xFF1D1B18, RED = 0xFFC4391D, GREY = 0xFF8C8578;

void centred(Canvas& c, const std::string& text, int cx, int y, Argb ink = INK, TextSize size = TextSize::SMALL) {
    c.text(text, cx - c.text_width(text, size) / 2, y, ink, size);
}

void disc(Canvas& c, int cx, int cy, int r, Argb ink) {
    for (int y = -r; y <= r; ++y) {
        const int x = static_cast<int>(std::sqrt(static_cast<double>(r * r + r - y * y)));
        c.fill_rect(cx - x, cy + y, 2 * x + 1, 1, ink);
    }
}

void line(Canvas& c, int x0, int y0, int x1, int y1, Argb ink) {
    const int n = std::max({std::abs(x1 - x0), std::abs(y1 - y0), 1});
    for (int i = 0; i <= n; ++i) c.fill_rect(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, 2, 2, ink);
}

// A knob: a ring and its pointer, `turn` 0..1.
void knob(Canvas& c, int cx, int cy, int r, double turn) {
    disc(c, cx, cy, r, INK);
    disc(c, cx, cy, r - 2, PAPER);
    const double a = (-135.0 + 270.0 * turn) * 3.14159265358979 / 180.0;
    line(c, cx, cy, cx + static_cast<int>(std::lround(std::sin(a) * (r - 2))),
         cy - static_cast<int>(std::lround(std::cos(a) * (r - 2))), INK);
}

void key(Canvas& c, int x, int y, int w, int h, const std::string& word, bool lit = false) {
    c.fill_rect(x, y, w, h, lit ? RED : PAPER);
    c.stroke_rect(x, y, w, h, INK, 2);
    if (!word.empty()) centred(c, word, x + w / 2, y + (h - 10) / 2, lit ? PAPER : INK);
}

// Sixteen step buttons, in fours; bit n of `lit` lights step n.
void steps(Canvas& c, int x, int y, unsigned lit, int h = 26) {
    for (int i = 0; i < 16; ++i) key(c, x + i * 33 + i / 4 * 8, y, 27, h, "", lit >> i & 1);
}

void fader(Canvas& c, int cx, int top, int h, int cap) {
    c.fill_rect(cx - 1, top, 3, h, GREY);
    c.fill_rect(cx - 10, top + cap, 21, 9, INK);
}

void box(Canvas& c, int x, int y, int w, int h, const std::string& name) {
    c.stroke_rect(x, y, w, h, INK, 2);
    for (const int sx : {x + 4, x + w - 7})
        for (const int sy : {y + 4, y + h - 7}) c.fill_rect(sx, sy, 3, 3, GREY);
    centred(c, name, x + w / 2, y + 7);
}

// ─── The pictures of the controls ────────────────────────────────────────────────────────────────

// The cross, the arms of `arrows` in red.
void dpad(Canvas& c, int x, int y, const std::string& arrows) {
    const auto has = [&](const char* a) { return arrows.find(a) != std::string::npos; };
    c.fill_rect(x + 8, y, 8, 24, INK);
    c.fill_rect(x, y + 8, 24, 8, INK);
    if (has("↑")) c.fill_rect(x + 9, y + 1, 6, 8, RED);
    if (has("↓")) c.fill_rect(x + 9, y + 15, 6, 8, RED);
    if (has("←")) c.fill_rect(x + 1, y + 9, 8, 6, RED);
    if (has("→")) c.fill_rect(x + 15, y + 9, 8, 6, RED);
}

// One button at (x, y); the width it took.
int button(Canvas& c, int x, int y, const std::string& name) {
    if (name == "A" || name == "B") {
        disc(c, x + 12, y + 12, 12, INK);
        centred(c, name, x + 13, y + 7, PAPER);
        return 25;
    }
    if (name == "L" || name == "R") {
        key(c, x, y + 3, 26, 18, name);
        return 26;
    }
    if (name == "START" || name == "SELECT") {
        const int w = c.text_width(name, TextSize::SMALL) + 8;
        key(c, x, y + 3, w, 18, name);
        return w;
    }
    dpad(c, x, y, name);
    return 24;
}

// "A+←/→": the buttons held together, left to right. The width they took.
int chord(Canvas& c, int x, int y, const std::string& spec) {
    const int left = x;
    for (size_t from = 0;;) {
        const size_t plus = spec.find('+', from);
        x += button(c, x, y, spec.substr(from, plus - from));
        if (plus == std::string::npos) return x - left;
        centred(c, "+", x + 7, y + 7, GREY);
        x += 14;
        from = plus + 1;
    }
}

// `text` in at most two lines of `most` letters, broken between words.
void two_lines(Canvas& c, const std::string& text, int x, int y, int most) {
    if (static_cast<int>(text.size()) <= most) {
        c.text(text, x, y + 7, INK, TextSize::SMALL);
        return;
    }
    const size_t cut = text.rfind(' ', static_cast<size_t>(most));
    c.text(text.substr(0, cut), x, y, INK, TextSize::SMALL);
    c.text(text.substr(cut + 1), x, y + 14, INK, TextSize::SMALL);
}

// ─── The figures: 608 x 164 from (16, 96) ────────────────────────────────────────────────────────

void figure(Canvas& c, Page page) {
    switch (page) {
        case Page::TABLE: {
            const char* names[4] = {"BOOM", "ACID", "MONO", "+ ADD"};
            for (int i = 0; i < 4; ++i) box(c, 32 + i * 148, 104, 132, 70, names[i]);
            for (int i = 0; i < 12; ++i) key(c, 46 + i % 6 * 18, 132 + i / 6 * 16, 14, 11, "");
            for (int i = 0; i < 6; ++i) knob(c, 205 + i % 3 * 40 + i / 3 * 148, 150, 12, 0.2 + 0.25 * (i % 3));
            box(c, 180, 200, 280, 54, "");
            for (int i = 0; i < 8; ++i) fader(c, 204 + i * 25, 208, 38, 6 + i % 3 * 8);
            centred(c, "MIX", 430, 230);
            for (int i = 0; i < 3; ++i) {   // the cables
                line(c, 98 + i * 148, 174, 98 + i * 148, 188, RED);
                line(c, 98 + i * 148, 188, 204 + i * 25, 200, RED);
            }
            centred(c, "DESK 8", 540, 222, INK);
            break;
        }
        case Page::SHELF: {
            const char* tabs[5] = {"DRUMS", "SYNTHS", "SEQS", "MIXERS", "BOXES"};
            for (int i = 0; i < 5; ++i) key(c, 36 + i * 114, 104, 102, 24, tabs[i], i == 1);
            const char* rows[4] = {"ACID", "MONO", "POLY", "SUCKER"};
            for (int i = 0; i < 4; ++i) key(c, 36, 138 + i * 30, 330, 24, rows[i], i == 0);
            box(c, 454, 160, 140, 70, "TABLE");
            line(c, 374, 150, 446, 188, RED);
            line(c, 446, 188, 432, 188, RED);
            line(c, 446, 188, 442, 174, RED);
            break;
        }
        case Page::BOOM: {
            const char* drums[9] = {"AC", "BD", "SD", "CP", "CH", "OH", "CY", "LT", "CB"};
            for (int i = 0; i < 9; ++i) {
                const int cx = 56 + i * 66;
                knob(c, cx, 115, 14, 0.7);
                if (i > 0 && i < 7) knob(c, cx, 149, 11, 0.4);
                key(c, cx - 26, 170, 52, 24, drums[i], i == 1);
            }
            steps(c, 34, 206, 0x1111);
            centred(c, "STEPS OF THE PICKED DRUM", 320, 244, GREY);
            break;
        }
        case Page::CRATE: {
            const char* pads[8] = {"KICK", "SNR", "CLAP", "SNAP", "CHH", "OHH", "CYM", "TOM"};
            for (int i = 0; i < 8; ++i) key(c, 34 + i * 73, 104, 62, 46, pads[i], i == 0);
            const char* knobs[7] = {"TUNE", "START", "END", "REV", "DEL", "SAMPLE", "KIT"};
            for (int i = 0; i < 7; ++i) {
                knob(c, 70 + i * 83, 175, 13, 0.5);
                centred(c, knobs[i], 70 + i * 83, 194);
            }
            steps(c, 34, 218, 0x4545);
            break;
        }
        case Page::SYNTH: {
            const char* knobs[6] = {"WAVE", "CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT"};
            for (int i = 0; i < 6; ++i) {
                knob(c, 70 + i * 100, 122, 20, 0.2 + 0.12 * i);
                centred(c, knobs[i], 70 + i * 100, 147);
            }
            for (int i = 0; i < 16; ++i) {
                key(c, 34 + i * 33 + i / 4 * 8, 170, 27, 11, "", 0x4081u >> i & 1);
                key(c, 34 + i * 33 + i / 4 * 8, 188, 27, 11, "", 0x0904u >> i & 1);
            }
            steps(c, 34, 208, 0x6DAD);
            centred(c, "ACCENT, SLIDE, NOTES", 320, 244, GREY);
            break;
        }
        case Page::AUTOMATION: {
            key(c, 34, 104, 96, 26, "REC", true);
            key(c, 138, 104, 96, 26, "DUB", true);
            key(c, 420, 104, 180, 26, "AUTO 12 FREE");
            for (int i = 0; i < 6; ++i) knob(c, 70 + i * 100, 158, 18, 0.2 + 0.12 * i);
            for (int i = 0; i < 16; ++i) key(c, 34 + i * 33 + i / 4 * 8, 188, 27, 11, "", 0x0411u >> i & 1);
            steps(c, 34, 208, 0x6DAD);
            centred(c, "AUTO BOXES, THEN THE NOTES", 320, 244, GREY);
            break;
        }
        case Page::QUADKEY: {
            const char* parts[4] = {"1 ACID", "2 MONO", "3 POLY", "4 ---"};
            for (int i = 0; i < 4; ++i) key(c, 36 + i * 146, 104, 132, 24, parts[i], i == 0);
            const char* knobs[5] = {"PITCH", "GATE", "VEL", "SHIFT", "CHANCE"};
            for (int i = 0; i < 5; ++i) {
                knob(c, 90 + i * 115, 162, 18, 0.3 + 0.1 * i);
                centred(c, knobs[i], 90 + i * 115, 186);
            }
            steps(c, 34, 214, 0x5A49);
            break;
        }
        case Page::MINIKEY: {
            knob(c, 70, 130, 20, 0.25);
            centred(c, "TYPE", 70, 156);
            knob(c, 140, 130, 20, 0.6);
            centred(c, "GATE", 140, 156);
            for (int i = 0; i < 8; ++i) key(c, 210 + i * 46, 104, 44, 92, "", i == 2);
            for (const int i : {1, 2, 4, 5, 6}) c.fill_rect(196 + i * 46, 104, 28, 54, INK);
            steps(c, 34, 214, 0x0505);
            break;
        }
        case Page::ORBIT: {
            const unsigned hits[3] = {0x1111, 0x4444, 0x9249};
            for (int ring = 0; ring < 3; ++ring)
                for (int i = 0; i < 16; ++i) {
                    const double a = i * 6.283185307179586 / 16 - 1.5707963267948966;
                    const int    r = 76 - ring * 22;
                    disc(c, 200 + static_cast<int>(std::lround(std::cos(a) * r)),
                         178 + static_cast<int>(std::lround(std::sin(a) * r)), hits[ring] >> i & 1 ? 7 : 3,
                         hits[ring] >> i & 1 ? (ring == 1 ? INK : RED) : GREY);
                }
            const char* knobs[3] = {"PULSES", "ROTATE", "STEPS"};
            for (int i = 0; i < 3; ++i) {
                knob(c, 380 + i * 90, 170, 22, 0.25 + 0.3 * i);
                centred(c, knobs[i], 380 + i * 90, 200);
            }
            break;
        }
        case Page::KNOB_ROW:
            for (int i = 0; i < 16; ++i) {
                const int cx = 56 + i % 8 * 76, y = 100 + i / 8 * 82;
                knob(c, cx, y + 18, 17, (i * 7 % 11) / 10.0);
                key(c, cx - 22, y + 42, 44, 24, std::to_string(i + 1), 0x6DADu >> i & 1);
            }
            break;
        case Page::DESK: {
            const char* rows[4] = {"TRIM", "EQ", "SEND", "PAN"};
            for (int r = 0; r < 4; ++r) c.text(rows[r], 24, 118 + r * 22, INK, TextSize::SMALL);
            for (int i = 0; i < 9; ++i) {
                const int cx = 110 + i * 56 + (i == 8 ? 20 : 0);
                centred(c, i == 8 ? std::string("MIX") : "T" + std::to_string(i + 1), cx, 100);
                for (int r = 0; r < 4; ++r)
                    if (i < 8 || r == 1 || r == 3) knob(c, cx, 122 + r * 22, 9, 0.5);
                fader(c, cx, 206, 34, 4 + i * 5 % 20);
                if (i < 8) key(c, cx - 14, 245, 28, 13, "", i == 3);
            }
            c.text("FADER", 24, 214, INK, TextSize::SMALL);
            c.text("MUTE", 24, 246, INK, TextSize::SMALL);
            break;
        }
        case Page::LIVE: {
            const char* rows[3] = {"TRIM", "EQ", "FILT"};
            for (int r = 0; r < 3; ++r) c.text(rows[r], 24, 124 + r * 28, INK, TextSize::SMALL);
            for (int i = 0; i < 5; ++i) {
                const int cx = 140 + i * 104 + (i == 4 ? 20 : 0);
                centred(c, i == 4 ? "MIX" : CHANNEL_NAMES[i], cx, 100);
                for (int r = 0; r < 3 && i < 4; ++r) knob(c, cx, 128 + r * 28, 12, r == 2 ? 0.5 : 0.65);
                if (i == 4) knob(c, cx, 156, 18, 0.3);
                fader(c, cx, 206, 50, 8 + i * 7 % 24);
            }
            c.text("FADER", 24, 224, INK, TextSize::SMALL);
            break;
        }
        case Page::CABLES:
            for (int i = 0; i < 6; ++i) {
                const int y = 100 + i * 27;
                key(c, 90, y, 100, 21, "T" + std::to_string(i + 1));
                key(c, 450, y, 100, 21, "IN " + std::to_string(i + 1));
                disc(c, 204, y + 10, 6, INK);
                disc(c, 436, y + 10, 6, INK);
            }
            for (const int i : {0, 1, 4, 5}) line(c, 204, 110 + i * 27, 436, 110 + i * 27, RED);
            line(c, 204, 164, 436, 191, RED);
            line(c, 204, 191, 436, 164, RED);
            break;
        case Page::BOXES: {
            const char* names[8] = {"REV", "DEL", "AUX 1", "AUX 2", "AUX 3", "AUX 4", "AUX 5", "AUX 6"};
            for (int i = 0; i < 8; ++i) {
                const int x = 34 + i % 4 * 146, y = 100 + i / 4 * 68;
                box(c, x, y, 134, 58, names[i]);
                if (i < 2) knob(c, x + 67, y + 38, 13, 0.6);
                else centred(c, "+", x + 67, y + 28, GREY, TextSize::NORMAL);
            }
            const char* devices[3] = {"BOOM", "ACID", "MONO"};
            for (int i = 0; i < 3; ++i) {
                centred(c, devices[i], 140 + i * 180, 246);
                knob(c, 190 + i * 180, 249, 10, 0.3);
            }
            break;
        }
        case Page::COUNT: break;
    }
}

}  // namespace

const ManualPage& manual_page(int page) { return BOOK[std::clamp(page, 0, PAGES - 1)]; }

Page page_of(const State& s) {
    switch (s.screen) {
        case Screen::TABLE:  return Page::TABLE;
        case Screen::SHELF:  return Page::SHELF;
        case Screen::DESK:
        case Screen::INSERT: return s.live() ? Page::LIVE : Page::DESK;
        case Screen::CABLES: return Page::CABLES;
        case Screen::RACK:
        case Screen::BOX:    return Page::BOXES;
        case Screen::SEQ:
            switch (static_cast<SeqKind>(s.seq)) {
                case SeqKind::QUADKEY:  return Page::QUADKEY;
                case SeqKind::MINIKEY:  return Page::MINIKEY;
                case SeqKind::ORBIT:    return Page::ORBIT;
                case SeqKind::KNOB_ROW: return Page::KNOB_ROW;
            }
            break;
        case Screen::DEVICE:
            if (s.has_lanes() && (s.cursor().row == Row::AUTO || s.cursor().row == Row::LANE)) return Page::AUTOMATION;
            break;
        case Screen::MACRO: break;
    }
    if (s.device >= s.rig.count) return Page::TABLE;
    const DeviceKind kind = s.rig.device[s.device].kind;
    return kind == DeviceKind::DRUM ? Page::BOOM : kind == DeviceKind::CRATE ? Page::CRATE : Page::SYNTH;
}

void draw_manual(Canvas& c, int page) {
    const ManualPage& p = manual_page(page);
    c.fill_rect(0, 0, pt::ui::DESIGN_W, pt::ui::DESIGN_H, PAPER);
    c.fill_rect(16, 8, 608, 3, INK);
    c.text("TRANCETRACKER  OWNER MANUAL", 16, 18, GREY, TextSize::SMALL);
    const std::string number = std::to_string(page + 1) + "/" + std::to_string(PAGES);
    c.text(number, 624 - c.text_width(number, TextSize::SMALL), 18, GREY, TextSize::SMALL);
    c.fill_rect(16, 36, 42, 26, RED);
    centred(c, std::to_string(page + 1), 37, 40, PAPER, TextSize::NORMAL);
    c.text(p.title, 68, 40, INK);
    c.fill_rect(16, 68, 608, 2, INK);
    c.text(p.words, 16, 75, INK, TextSize::SMALL);

    figure(c, static_cast<Page>(page));

    // The controls, in two columns.
    c.fill_rect(16, 266, 608, 2, INK);
    for (int i = 0; i < PAGE_CONTROLS; ++i) {
        const ManualControl& k = p.controls[i];
        if (!k.chord) break;
        const int x = 16 + i % 2 * 308, y = 276 + i / 2 * 42;
        // A wide chord pushes its words along.
        const int at = std::max(94, chord(c, x, y, k.chord) + 8);
        two_lines(c, (k.on ? std::string(k.on) + ": " : std::string()) + k.words, x + at, y + 1,
                  (296 - at) / c.char_step(TextSize::SMALL));
        c.fill_rect(x, y + 33, 296, 1, GREY);
    }

    // The manual's own.
    c.fill_rect(16, 446, 608, 2, INK);
    chord(c, 16, 452, "←/→");
    c.text("turn page", 48, 459, INK, TextSize::SMALL);
    chord(c, 250, 452, "START");
    c.text("play", 326, 459, INK, TextSize::SMALL);
    chord(c, 500, 452, "B");
    c.text("close", 534, 459, INK, TextSize::SMALL);
}

}  // namespace pt::tabletop
