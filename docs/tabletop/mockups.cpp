// Draws the mock-up screens of docs/TABLETOP.md with the tracker's own canvas, fonts and themes.
// Run docs/tabletop/make.py. It is a drawing program only: no app code, no engine, no song.
//
//   mockups OUTDIR      writes the screens as PPM files and prints the frame rects and draw times
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "ui/canvas.h"
#include "ui/theme.h"
#include "ui/touch_layout.h"

namespace ui = pt::ui;
using ui::Argb;
using ui::TextSize;

namespace {

ui::Theme T = ui::theme_default();   // BLUE, what a first launch shows

// ─── primitives the canvas does not have ────────────────────────────────────────────────────────

void rect(ui::Canvas& c, int x, int y, int w, int h, Argb col) { c.fill_rect(x, y, w, h, col); }
void frame(ui::Canvas& c, int x, int y, int w, int h, Argb col, int th = 2) { c.stroke_rect(x, y, w, h, col, th); }

void disc(ui::Canvas& c, int cx, int cy, int r, Argb col) {
    for (int dy = -r; dy <= r; ++dy) {
        const int dx = static_cast<int>(std::sqrt(static_cast<double>(r * r - dy * dy)) + 0.5);
        c.fill_rect(cx - dx, cy + dy, 2 * dx + 1, 1, col);
    }
}

void line(ui::Canvas& c, int x0, int y0, int x1, int y1, Argb col, int th = 2) {
    const int n = std::max({std::abs(x1 - x0), std::abs(y1 - y0), 1});
    for (int i = 0; i <= n; ++i)
        c.fill_rect(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, th, th, col);
}

// A hanging cable: a quadratic curve that sags below its two plugs.
void cable(ui::Canvas& c, int x0, int y0, int x1, int y1, Argb col, int sag) {
    const int mx = (x0 + x1) / 2, my = std::max(y0, y1) + sag;
    int px = x0, py = y0;
    for (int i = 1; i <= 40; ++i) {
        const double t = i / 40.0, u = 1 - t;
        const int x = static_cast<int>(u * u * x0 + 2 * u * t * mx + t * t * x1);
        const int y = static_cast<int>(u * u * y0 + 2 * u * t * my + t * t * y1);
        line(c, px, py, x, y, col, 3);
        px = x;
        py = y;
    }
    disc(c, x0, y0, 5, col);
    disc(c, x1, y1, 5, col);
}

// ─── text ───────────────────────────────────────────────────────────────────────────────────────

void txt(ui::Canvas& c, const std::string& s, int x, int y, Argb col, TextSize z = TextSize::NORMAL) {
    c.text(s, x, y, col, z);
}
void mid(ui::Canvas& c, const std::string& s, int cx, int y, Argb col, TextSize z = TextSize::NORMAL) {
    c.text(s, cx - c.text_width(s, z) / 2, y, col, z);
}
const TextSize SM = TextSize::SMALL;

std::string hex(int v) {
    static const char* H = "0123456789ABCDEF";
    return std::string{H[(v >> 4) & 15], H[v & 15]};
}

// ─── front-panel parts ──────────────────────────────────────────────────────────────────────────

void screw(ui::Canvas& c, int cx, int cy) {
    disc(c, cx, cy, 3, T.textEmpty);
    line(c, cx - 2, cy + 1, cx + 2, cy - 2, T.background, 1);
}

void panel(ui::Canvas& c, int x, int y, int w, int h) {
    rect(c, x, y, w, h, T.rowEvery4th);
    frame(c, x, y, w, h, T.textEmpty, 2);
    screw(c, x + 8, y + 8);
    screw(c, x + w - 9, y + 8);
    screw(c, x + 8, y + h - 9);
    screw(c, x + w - 9, y + h - 9);
}

// `value` 0..255 over 300 degrees, the gap at the bottom.
void knob(ui::Canvas& c, int cx, int cy, int r, int value, const std::string& name, bool cur,
          bool number = true) {
    if (cur) disc(c, cx, cy, r + 4, T.rowCursor);
    disc(c, cx, cy, r, T.textParam);
    disc(c, cx, cy, r - 3, T.background);
    const double a = (-240.0 + 300.0 * value / 255.0) * 3.14159265 / 180.0;
    line(c, cx, cy, cx + static_cast<int>(std::cos(a) * (r - 4)), cy + static_cast<int>(std::sin(a) * (r - 4)),
         T.textValue, 3);
    if (!name.empty()) mid(c, name, cx, cy + r + 6, cur ? T.textValue : T.textParam, SM);
    if (number) mid(c, hex(value), cx, cy + r + 20, T.textValue, SM);
}

void led(ui::Canvas& c, int x, int y, bool on, Argb col) {
    rect(c, x, y, 8, 8, on ? col : T.background);
    frame(c, x, y, 8, 8, T.textEmpty, 1);
}

// A square push button with a word on it.
void key(ui::Canvas& c, int x, int y, int w, int h, const std::string& s, bool lit, bool cur,
         TextSize z = TextSize::NORMAL) {
    rect(c, x, y, w, h, lit ? T.rowSelection : T.background);
    frame(c, x, y, w, h, T.textParam, 2);
    if (cur) frame(c, x - 3, y - 3, w + 6, h + 6, T.rowCursor, 3);
    const int ty = y + (h - (z == SM ? 10 : 15)) / 2;
    mid(c, s, x + w / 2, ty, lit ? T.background : T.textValue, z);
}

void jack(ui::Canvas& c, int cx, int cy, bool cur) {
    if (cur) disc(c, cx, cy, 13, T.rowCursor);
    disc(c, cx, cy, 9, T.textParam);
    disc(c, cx, cy, 5, T.background);
}

void meter(ui::Canvas& c, int x, int y, int w, int h, int level) {   // level 0..100
    rect(c, x, y, w, h, T.meterBackground);
    for (int i = 0; i < level * h / 100; i += 4) {
        const int pct = i * 100 / h;
        rect(c, x, y + h - 3 - i, w, 3, pct > 80 ? T.meterHigh : pct > 60 ? T.meterMid : T.meterLow);
    }
    frame(c, x, y, w, h, T.meterBorder, 1);
}

void fader(ui::Canvas& c, int x, int y, int h, int value, bool cur) {
    rect(c, x + 9, y, 4, h, T.background);
    const int cy = y + h - 8 - value * (h - 16) / 255;
    for (int i = 0; i <= 4; ++i) rect(c, x, y + 4 + i * (h - 8) / 4, 6, 1, T.textEmpty);
    rect(c, x, cy - 7, 22, 14, cur ? T.rowCursor : T.textValue);
    rect(c, x, cy - 1, 22, 2, T.background);
}

// ─── the frame every tabletop screen has ────────────────────────────────────────────────────────

void header(ui::Canvas& c, const std::string& title) {
    c.clear(T.background);
    txt(c, title, 10, 7, T.textTitle);
    txt(c, ">", 340, 7, T.textPlayhead);
    txt(c, "138", 362, 7, T.textValue);
    txt(c, "BPM", 420, 11, T.textParam, SM);
    txt(c, "TRACKS", 484, 11, T.textParam, SM);
    txt(c, "7/8", 580, 7, T.textValue);
    rect(c, 0, 29, 640, 2, T.textEmpty);
}

// Two lines of hints, written as the SELECT help is.
void footer(ui::Canvas& c, const std::string& a, const std::string& b) {
    rect(c, 0, 432, 640, 2, T.textEmpty);
    txt(c, a, 10, 439, T.textValue);
    txt(c, b, 10, 460, T.textParam);
}

// Sixteen step buttons in four groups.
void steps16(ui::Canvas& c, int y, int h, const char* on, int play, int cur) {
    for (int i = 0; i < 16; ++i) {
        const int x = 20 + i * 37 + (i / 4) * 5;
        led(c, x + 13, y - 13, i == play, T.textValue);
        rect(c, x, y, 33, h, on[i] == 'x' ? T.rowSelection : T.background);
        frame(c, x, y, 33, h, i % 4 == 0 ? T.textValue : T.textParam, 2);
        if (i == cur) frame(c, x - 3, y - 3, 39, h + 6, T.rowCursor, 3);
        mid(c, std::to_string(i + 1), x + 17, y + h + 6, T.textParam, SM);
    }
}

void pattern_row(ui::Canvas& c, int y, int count, int now, int queued) {
    txt(c, "PATTERN", 20, y + 5, T.textParam, SM);
    const int w = count > 8 ? 29 : 40, step = count > 8 ? 32 : 46;
    for (int i = 0; i < count; ++i) {
        key(c, 116 + i * step, y, w, 20, std::to_string(i + 1), i == now, false, SM);
        if (i == queued) frame(c, 116 + i * step - 2, y - 2, w + 4, 24, T.textPlayhead, 2);
    }
}

// ─── the screens ────────────────────────────────────────────────────────────────────────────────

void tile(ui::Canvas& c, int x, int y, int w, int h, const std::string& name, const std::string& tracks,
          bool cur) {
    panel(c, x, y, w, h);
    if (cur) frame(c, x - 3, y - 3, w + 6, h + 6, T.rowCursor, 3);
    txt(c, name, x + 18, y + 8, T.textTitle);
    txt(c, tracks, x + w - 18 - c.text_width(tracks, SM), y + 12, T.textParam, SM);
}

void s_table(ui::Canvas& c) {
    header(c, "TABLETOP");
    const int W = 196, H = 112;
    const int X[3] = {10, 222, 434}, Y[3] = {42, 176, 310};

    tile(c, X[0], Y[0], W, H, "THUMP", "T1-3", true);
    for (int i = 0; i < 8; ++i) knob(c, X[0] + 25 + i * 21, Y[0] + 48, 8, 40 + i * 27, "", false, false);
    for (int i = 0; i < 16; ++i) rect(c, X[0] + 12 + i * 11, Y[0] + 78, 9, 20, i % 4 == 0 ? T.rowSelection : T.background);

    tile(c, X[1], Y[0], W, H, "ACID", "T4", false);
    for (int i = 0; i < 5; ++i) knob(c, X[1] + 28 + i * 35, Y[0] + 50, 13, 30 + i * 50, "", false, false);
    for (int i = 0; i < 16; ++i) rect(c, X[1] + 12 + i * 11, Y[0] + 78, 9, 20, (i % 3) == 0 ? T.rowSelection : T.background);

    tile(c, X[2], Y[0], W, H, "MONO", "T5", false);
    for (int i = 0; i < 5; ++i) knob(c, X[2] + 28 + i * 35, Y[0] + 50, 13, 220 - i * 40, "", false, false);
    for (int i = 0; i < 16; ++i) rect(c, X[2] + 12 + i * 11, Y[0] + 78, 9, 20, (i % 4) == 2 ? T.rowSelection : T.background);

    tile(c, X[0], Y[1], W, H, "POLY", "T6", false);
    for (int i = 0; i < 6; ++i) fader(c, X[0] + 16 + i * 30, Y[1] + 36, 62, 60 + i * 35, false);

    tile(c, X[1], Y[1], W, H, "CHOPPER", "T7", false);
    for (int i = 0; i < 150; ++i) {
        const int a = 4 + (i * 37 % 23) * ((i % 38) < 12 ? 2 : 1) / 2;
        rect(c, X[1] + 22 + i, Y[1] + 66 - a, 1, a * 2, T.vizWave);
    }
    for (int i = 0; i < 9; ++i) rect(c, X[1] + 22 + i * 19, Y[1] + 36, 1, 62, T.textParam);

    tile(c, X[2], Y[1], W, H, "COMP", "BUS 3", false);
    knob(c, X[2] + 55, Y[1] + 62, 18, 150, "", false, false);
    knob(c, X[2] + 135, Y[1] + 62, 18, 90, "", false, false);

    tile(c, X[0], Y[2], 302, H, "QUADKEY", "4 PARTS", false);
    for (int i = 0; i < 24; ++i) rect(c, X[0] + 14 + i * 12, Y[2] + 62, 11, 40, T.textValue);
    for (int i = 0; i < 23; ++i)
        if (i % 7 != 2 && i % 7 != 6) rect(c, X[0] + 21 + i * 12, Y[2] + 62, 8, 24, T.background);
    for (int i = 0; i < 16; ++i) led(c, X[0] + 16 + i * 17, Y[2] + 42, i == 4, T.textValue);

    tile(c, 328, Y[2], 302, H, "DESK 8", "8 IN", false);
    for (int i = 0; i < 8; ++i) {
        meter(c, 344 + i * 34, Y[2] + 38, 7, 62, i == 7 ? 0 : 35 + (i * 29) % 50);
        fader(c, 353 + i * 34 - 1, Y[2] + 38, 62, i == 7 ? 0 : 170 + (i % 3) * 30, false);
    }

    // Cables: MIDI from the sequencer, audio into the desk.
    cable(c, 168, 312, 150, 152, T.vizWave, 4);
    cable(c, 190, 312, 232, 152, T.vizWave, 4);
    cable(c, 400, 286, 470, 312, T.meterMid, 14);
    cable(c, 622, 152, 540, 312, T.meterMid, 8);
    footer(c, "PRESS A: OPEN. PRESS B: CLOSE", "HOLD R, PRESS B: MUTE IT");
}

void s_shelf(ui::Canvas& c) {
    header(c, "ADD DEVICE");
    const char* cats[] = {"MIXERS", "DRUMS", "SEQS", "SYNTHS", "BOXES"};
    for (int i = 0; i < 5; ++i) key(c, 12 + i * 125, 42, 116, 28, cats[i], i == 1, false);

    const char* names[] = {"THUMP", "CRATE", "CHOPPER"};
    const char* kind[] = {"DRUM SYNTH", "PAD SAMPLER", "BREAK SLICER"};
    const char* cost[] = {"USES 3 TRACKS", "USES 2 TRACKS", "USES 1 TRACK"};
    for (int i = 0; i < 3; ++i) {
        const int y = 86 + i * 112;
        panel(c, 12, y, 616, 100);
        if (i == 2) frame(c, 9, y - 3, 622, 106, T.rowCursor, 3);
        txt(c, names[i], 32, y + 16, T.textTitle);
        txt(c, kind[i], 32, y + 42, T.textValue);
        txt(c, cost[i], 32, y + 70, T.textParam, SM);
    }
    for (int i = 0; i < 8; ++i) knob(c, 345 + i * 34, 116, 12, 30 + i * 30, "", false, false);
    for (int i = 0; i < 16; ++i) rect(c, 334 + i * 17, 148, 14, 24, i % 4 == 0 ? T.rowSelection : T.background);
    for (int i = 0; i < 8; ++i) key(c, 340 + (i % 4) * 68, 208 + (i / 4) * 38, 56, 32, std::to_string(i + 1), false, false);
    for (int i = 0; i < 260; ++i) {
        const int a = 5 + (i * 37 % 23) * ((i % 65) < 18 ? 3 : 1) / 2;
        rect(c, 340 + i, 362 - a, 1, a * 2, T.vizWave);
    }
    for (int i = 0; i < 9; ++i) rect(c, 340 + i * 32, 320, 2, 84, T.textValue);
    footer(c, "PRESS A: PUT ON TABLE", "HOLD R, PRESS LEFT OR RIGHT: KIND");
}

void s_cables(ui::Canvas& c) {
    header(c, "CABLES");
    panel(c, 10, 40, 150, 384);
    txt(c, "QUADKEY", 24, 52, T.textTitle);
    const char* parts[] = {"PART 1", "PART 2", "PART 3", "PART 4"};
    for (int i = 0; i < 4; ++i) {
        txt(c, parts[i], 24, 92 + i * 58, T.textParam, SM);
        jack(c, 134, 96 + i * 58, false);
    }
    txt(c, "KEYS IN", 24, 328, T.textParam, SM);
    jack(c, 134, 332, false);
    txt(c, "MIDI OUT", 24, 380, T.textParam, SM);
    jack(c, 134, 384, false);

    panel(c, 200, 40, 230, 384);
    txt(c, "DEVICES", 254, 52, T.textTitle);
    const char* dev[] = {"THUMP", "ACID", "MONO", "POLY", "CHOPPER"};
    for (int i = 0; i < 5; ++i) {
        const int y = 90 + i * 62;
        rect(c, 212, y - 14, 206, 46, T.background);
        jack(c, 228, y + 9, false);
        mid(c, dev[i], 315, y + 2, T.textValue);
        jack(c, 402, y + 9, false);
        txt(c, "MIDI", 217, y - 11, T.textParam, SM);
        txt(c, "OUT", 383, y - 11, T.textParam, SM);
    }

    panel(c, 470, 40, 160, 384);
    txt(c, "DESK 8", 500, 52, T.textTitle);
    for (int i = 0; i < 8; ++i) {
        txt(c, "IN " + std::to_string(i + 1), 510, 84 + i * 34, T.textParam, SM);
        jack(c, 490, 88 + i * 34, i == 6);
    }
    txt(c, "AUX 3", 510, 388, T.textParam, SM);
    jack(c, 490, 392, false);

    cable(c, 134, 96, 228, 99, T.vizWave, 16);
    cable(c, 134, 154, 228, 161, T.vizWave, 16);
    cable(c, 134, 212, 228, 223, T.vizWave, 16);
    cable(c, 134, 270, 228, 285, T.vizWave, 16);
    for (int i = 0; i < 4; ++i) cable(c, 402, 99 + i * 62, 490, 88 + i * 34 + (i > 0 ? 68 : 0), T.meterMid, 10);
    cable(c, 402, 99, 490, 122, T.meterMid, 10);     // THUMP plays 3 tracks: inputs 1 to 3
    cable(c, 402, 99, 490, 156, T.meterMid, 10);
    cable(c, 402, 347, 456, 292, T.rowCursor, 40);   // in the hand
    footer(c, "PRESS A: PLUG IN CABLE", "HOLD A, PRESS B: PULL IT OUT");
}

void s_drum(ui::Canvas& c) {
    header(c, "THUMP");
    panel(c, 8, 36, 624, 392);
    pattern_row(c, 46, 8, 0, 1);

    const char* v[] = {"KICK", "SNAR", "CLAP", "RIM", "CHH", "OHH", "CRSH", "TOM"};
    for (int i = 0; i < 8; ++i) key(c, 20 + i * 76, 76, 68, 30, v[i], i == 4, i == 4, SM);
    const int gx[] = {20, 96, 324}, gw[] = {68, 220, 296};
    const char* gn[] = {"T1", "T2", "T3"};
    for (int i = 0; i < 3; ++i) {
        rect(c, gx[i], 112, gw[i], 2, T.textParam);
        mid(c, gn[i], gx[i] + gw[i] / 2, 117, T.textParam, SM);
    }

    const char* k[] = {"PITCH", "TIMB", "COLR", "DECAY", "LEVEL", "REV", "DEL"};
    const int val[] = {128, 192, 192, 28, 255, 0, 64};
    for (int i = 0; i < 7; ++i) knob(c, 58 + i * 87, 156, 20, val[i], k[i], i == 3);

    // Every voice's steps at once.
    // Voices of one group (one track) never share a step.
    const char* lane[] = {"x...x...x...x...", "....x.......x...", "..............x.", "...x......x.....",
                          "..x.x.x.x.x.x...", "..............x.", "x...............", ".............x.x"};
    for (int r = 0; r < 8; ++r)
        for (int i = 0; i < 16; ++i) {
            const int x = 20 + i * 37 + (i / 4) * 5;
            rect(c, x + 4, 222 + r * 12, 25, 8,
                 lane[r][i] == 'x' ? (r == 4 ? T.textValue : T.textParam) : T.background);
        }
    frame(c, 16, 222 + 4 * 12 - 3, 608, 14, T.rowCursor, 1);
    steps16(c, 338, 56, lane[4], 6, 9);
    footer(c, "PRESS A: STEP ON OR OFF", "HOLD B, PRESS UP: NEXT PATTERN");
}

void s_quad(ui::Canvas& c) {
    header(c, "QUADKEY");
    panel(c, 8, 36, 624, 392);
    const char* parts[] = {"1 THUMP", "2 ACID", "3 MONO", "4 POLY"};
    for (int i = 0; i < 4; ++i) key(c, 20 + i * 152, 46, 140, 28, parts[i], i == 1, false);
    pattern_row(c, 84, 16, 0, -1);
    const char* n[] = {"A-1", "---", "A-2", "C-2", "A-1", "---", "E-2", "A-1",
                       "---", "A-2", "G-1", "---", "A-1", "C-2", "---", "D-2"};
    for (int i = 0; i < 16; ++i) {
        const int x = 22 + (i % 8) * 75, y = 122 + (i / 8) * 68;
        const bool on = n[i][0] != '-';
        rect(c, x, y, 70, 56, on ? T.background : T.rowEvery4th);
        frame(c, x, y, 70, 56, i % 4 == 0 ? T.textValue : T.textParam, 2);
        if (i == 6) frame(c, x - 3, y - 3, 76, 62, T.rowCursor, 3);
        txt(c, std::to_string(i + 1), x + 5, y + 5, T.textParam, SM);
        led(c, x + 56, y + 6, i == 3, T.textValue);
        mid(c, n[i], x + 35, y + 24, on ? T.textValue : T.textEmpty);
        if (on) rect(c, x + 6, y + 46, (i % 3 + 1) * 19, 4, T.rowSelection);
    }
    const char* k[] = {"PITCH", "GATE", "VEL", "SHIFT", "CHANCE", "LENGTH"};
    const int val[] = {128, 190, 127, 0, 255, 255};
    for (int i = 0; i < 6; ++i) knob(c, 66 + i * 101, 290, 24, val[i], k[i], i == 1, false);
    const char* shown[] = {"E-2", "0C", "7F", "00", "FF", "10"};
    for (int i = 0; i < 6; ++i) mid(c, shown[i], 66 + i * 101, 336, T.textValue);
    txt(c, "STEP 7", 20, 372, T.textValue);
    txt(c, "FX 1/3", 160, 372, T.textParam);
    key(c, 300, 366, 100, 28, "NOTE", true, false);
    key(c, 408, 366, 100, 28, "ARP", false, false);
    key(c, 516, 366, 100, 28, "REC", false, false);
    footer(c, "HOLD A, PRESS LEFT OR RIGHT: NOTE", "PRESS L AND START: PLAY THE ROW");
}

void s_mini(ui::Canvas& c) {
    header(c, "MINIKEY");
    panel(c, 8, 36, 624, 392);
    pattern_row(c, 46, 8, 2, -1);
    key(c, 20, 80, 72, 28, "SEQ", false, false);
    key(c, 96, 80, 72, 28, "ARP", true, false);
    const char* modes[] = {"UP", "DOWN", "INC", "EXC", "RAND", "ORDER"};
    for (int i = 0; i < 6; ++i) key(c, 190 + i * 72, 80, 66, 28, modes[i], i == 0, i == 0, SM);
    const char* k[] = {"DIVIDE", "GATE", "SWING", "OCTAVE"};
    const int val[] = {85, 128, 40, 64};
    for (int i = 0; i < 4; ++i) knob(c, 80 + i * 120, 150, 22, val[i], k[i], false, false);
    key(c, 530, 138, 80, 32, "HOLD", true, false);
    for (int i = 0; i < 21; ++i) {
        const bool held = i == 7 || i == 9 || i == 11;
        rect(c, 20 + i * 29, 204, 27, 100, held ? T.rowSelection : T.textValue);
    }
    for (int i = 0; i < 20; ++i)
        if (i % 7 != 2 && i % 7 != 6) rect(c, 37 + i * 29, 204, 20, 60, T.background);
    steps16(c, 338, 56, "x.x.xx.xx.x.xx.x", 9, -1);
    footer(c, "PRESS A: ARP GOES UP", "HOLD R, PRESS RIGHT: NEXT DEVICE");
}

void s_orbit(ui::Canvas& c) {
    header(c, "ORBIT");
    panel(c, 8, 36, 624, 392);
    const int cx = 215, cy = 232;
    const int radius[] = {166, 128, 90};
    const int pulses[] = {4, 7, 3};
    const Argb col[] = {T.rowSelection, T.textValue, T.meterMid};
    for (int r = 0; r < 3; ++r)
        for (int i = 0; i < 16; ++i) {
            const double a = (i / 16.0) * 6.2831853 - 1.5707963;
            const int x = cx + static_cast<int>(std::cos(a) * radius[r]);
            const int y = cy + static_cast<int>(std::sin(a) * radius[r]);
            const bool on = (i * pulses[r]) % 16 < pulses[r];
            disc(c, x, y, on ? 11 : 5, on ? col[r] : T.textEmpty);
            if (i == 5) disc(c, x, y, 3, T.background);
        }
    mid(c, "16", cx, cy - 8, T.textValue);
    const char* lane[] = {"KICK", "CHH", "CLAP"};
    for (int r = 0; r < 3; ++r) {
        const int y = 56 + r * 112;
        key(c, 420, y, 100, 28, lane[r], r == 1, false);
        rect(c, 530, y + 8, 12, 12, col[r]);
        knob(c, 440, y + 60, 16, pulses[r] * 16, "PULSES", r == 1, false);
        knob(c, 520, y + 60, 16, r * 32, "ROTATE", false, false);
        knob(c, 595, y + 60, 16, 255, "STEPS", false, false);
    }
    footer(c, "HOLD A, PRESS UP: MORE PULSES", "STEPS GO INTO SONG");
}

void s_knobrow(ui::Canvas& c) {
    header(c, "KNOB ROW");
    panel(c, 8, 36, 624, 392);
    pattern_row(c, 46, 8, 0, -1);
    const char* n[] = {"A-1", "A-2", "C-2", "A-1", "E-2", "G-1", "A-1", "D-2",
                       "A-1", "A-2", "C-3", "A-1", "E-2", "G-2", "A-1", "D-2"};
    const int v[] = {60, 160, 90, 60, 120, 40, 60, 105, 60, 160, 200, 60, 120, 180, 60, 105};
    for (int i = 0; i < 16; ++i) {
        const int x = 52 + (i % 8) * 76, y = 108 + (i / 8) * 154;
        knob(c, x, y, 26, v[i], "", i == 2, false);
        mid(c, n[i], x, y + 36, T.textValue);
        const bool gate = i % 5 != 3;
        key(c, x - 28, y + 62, 56, 30, std::to_string(i + 1), gate, false, SM);
        led(c, x - 4, y + 98, i == 4, T.textValue);
    }
    footer(c, "HOLD A, PRESS LEFT: LOWER NOTE", "PRESS A ON A NUMBER: STEP ON OR OFF");
}

void s_synth(ui::Canvas& c) {
    header(c, "ACID");
    panel(c, 8, 36, 624, 392);
    key(c, 20, 46, 40, 28, "<", false, false);
    mid(c, "SQUELCH", 160, 53, T.textValue);
    key(c, 260, 46, 40, 28, ">", false, false);
    txt(c, "INST 04", 330, 53, T.textParam);
    txt(c, "DESK IN 4", 470, 53, T.textParam);
    const char* k[] = {"WAVE", "CUTOFF", "RESO", "ENVMOD", "DECAY", "ACCENT", "SLIDE", "TUNE", "DIST"};
    const int val[] = {0x00, 0x48, 0xE8, 0xC0, 0x60, 0xC0, 0x4D, 0x80, 0x20};
    for (int i = 0; i < 5; ++i) knob(c, 68 + i * 126, 104, 22, val[i], k[i], i == 1);
    for (int i = 5; i < 9; ++i) knob(c, 131 + (i - 5) * 126, 182, 22, val[i], k[i], false);
    const char* n[] = {"A1", "", "A2", "C2", "A1", "", "E2", "A1", "", "A2", "G1", "", "A1", "C2", "", "D2"};
    rect(c, 20, 262, 12, 6, T.meterHigh);
    txt(c, "ACCENT", 38, 260, T.textParam, SM);
    rect(c, 150, 262, 12, 6, T.textValue);
    txt(c, "SLIDE", 168, 260, T.textParam, SM);
    for (int i = 0; i < 16; ++i) mid(c, n[i], 37 + i * 37 + (i / 4) * 5, 296, T.textValue, SM);
    steps16(c, 338, 56, "x.xxx.xx.xx.xx.x", 2, -1);
    for (int i = 0; i < 16; ++i) {
        const int x = 24 + i * 37 + (i / 4) * 5;
        if (i == 6 || i == 12) rect(c, x, 342, 25, 6, T.meterHigh);
        if (i == 3 || i == 9) rect(c, x, 384, 25, 6, T.textValue);
    }
    footer(c, "HOLD A, PRESS RIGHT: TURN UP", "HOLD R, PRESS RIGHT: NEXT DEVICE");
}

void s_desk(ui::Canvas& c) {
    header(c, "DESK 8");
    panel(c, 8, 36, 624, 392);
    const char* name[] = {"KCK", "SNR", "HAT", "ACD", "MON", "PLY", "CHP", "---"};
    const int rev[] = {0, 70, 30, 40, 0, 110, 20, 0}, del[] = {0, 0, 64, 90, 0, 40, 0, 0};
    const int pan[] = {128, 128, 150, 110, 128, 128, 140, 128}, vol[] = {255, 220, 190, 200, 230, 170, 180, 0};
    txt(c, "REV", 14, 76, T.textParam, SM);
    txt(c, "DEL", 14, 130, T.textParam, SM);
    txt(c, "PAN", 14, 184, T.textParam, SM);
    for (int i = 0; i < 8; ++i) {
        const int x = 82 + i * 60;
        mid(c, name[i], x, 46, T.textTitle);
        knob(c, x, 82, 17, rev[i], "", i == 3, false);
        knob(c, x, 136, 17, del[i], "", false, false);
        knob(c, x, 190, 17, pan[i], "", false, false);
        key(c, x - 22, 218, 44, 22, "MUTE", i == 2, false, SM);
        fader(c, x - 20, 250, 150, vol[i], false);
        meter(c, x + 8, 250, 10, 150, (i == 7 || i == 2) ? 0 : 30 + (i * 31) % 60);
        mid(c, hex(vol[i]), x, 408, T.textValue, SM);
    }
    rect(c, 551, 44, 2, 376, T.textEmpty);
    mid(c, "MIX", 590, 46, T.textTitle);
    fader(c, 562, 250, 150, 230, false);
    meter(c, 592, 250, 10, 150, 72);
    meter(c, 606, 250, 10, 150, 68);
    mid(c, hex(230), 590, 408, T.textValue, SM);
    footer(c, "HOLD A, PRESS UP: TURN UP FAST", "HOLD R, PRESS B: MUTE");
}

void s_live4(ui::Canvas& c) {
    header(c, "LIVE 4");
    panel(c, 8, 36, 624, 392);
    const char* name[] = {"DRUMS", "ACID", "SYNTHS", "CHOP"};
    const char* tr[] = {"T1-3", "T4", "T5-6", "T7"};
    const int flt[] = {128, 70, 160, 128};
    for (int i = 0; i < 4; ++i) {
        const int x = 72 + i * 130;
        mid(c, name[i], x, 48, T.textTitle);
        mid(c, tr[i], x, 70, T.textParam, SM);
        knob(c, x, 130, 40, flt[i], "FILTER", i == 1, false);
        knob(c, x - 26, 222, 18, 40 + i * 40, "REV", false, false);
        meter(c, x + 18, 200, 12, 64, 40 + (i * 23) % 50);
        fader(c, x - 11, 282, 84, 220 - i * 10, false);
        key(c, x - 45, 382, 90, 30, "MUTE", i == 3, false);
    }
    rect(c, 530, 44, 2, 376, T.textEmpty);
    mid(c, "MIX", 582, 48, T.textTitle);
    key(c, 550, 78, 64, 24, "OTT", true, false, SM);
    key(c, 550, 108, 64, 24, "DUST", false, false, SM);
    knob(c, 582, 188, 22, 96, "DEPTH", false, false);
    knob(c, 582, 264, 22, 128, "ECHO", false, false);
    fader(c, 571, 312, 96, 230, false);
    footer(c, "FILTER: LEFT CUTS HIGHS", "RIGHT CUTS LOWS. MIDDLE IS OFF");
}

// ─── the phone ──────────────────────────────────────────────────────────────────────────────────

void write_ppm(const std::string& path, int w, int h, const std::vector<uint32_t>& px) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << w << " " << h << "\n255\n";
    for (const uint32_t p : px) {
        const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
        f.write(rgb, 3);
    }
}

// The Pixel 8 Pro at half size: the frame and the ten button rects come from ui/touch_layout.h, with
// the values the DARK skin passes. The casing and the button art are stand-ins.
void s_phone(const std::string& path, const ui::Canvas& screen) {
    namespace tl = ui::touch_layout;
    const tl::Portrait2Skin s = tl::portrait2_skin(1344, 2992, 1.0f, 9.0f, 3.0f);
    const int W = 672, H = 1496;
    std::vector<uint32_t> px(static_cast<size_t>(W) * H, 0xFF56606C);
    auto put = [&](int x, int y, uint32_t v) {
        if (x >= 0 && x < W && y >= 0 && y < H) px[static_cast<size_t>(y) * W + x] = v;
    };
    auto fill = [&](int x, int y, int w, int h, uint32_t v) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) put(x + i, y + j, v);
    };
    fill(s.innerBezel.x / 2, s.innerBezel.y / 2, s.innerBezel.w / 2, s.innerBezel.h / 2, T.background);
    const int fx = s.frame.x / 2, fy = s.frame.y / 2, scale = s.frame.w / 640;   // drawn at scale/2
    for (int y = 0; y < s.frame.h / 2; ++y)
        for (int x = 0; x < s.frame.w / 2; ++x)
            put(fx + x, fy + y, screen.pixels()[(y * 2 / scale) * 640 + (x * 2 / scale)]);

    const tl::BoxRects b = tl::portrait2_rects(s.buttons.w, s.buttons.h);
    ui::Canvas label;
    for (int i = 0; i < b.count; ++i) {
        const tl::ButtonRect& r = b.r[i];
        const int x = (s.buttons.x + r.x) / 2, y = (s.buttons.y + r.y) / 2, w = r.w / 2, h = r.h / 2;
        fill(x + 2, y + 2, w - 4, h - 4, 0xFF2B3038);
        const char* names[] = {"UP", "DOWN", "LEFT", "RIGHT", "A", "B", "L", "R", "SELECT", "START"};
        const std::string word = names[static_cast<int>(r.button)];
        label.clear(0);
        label.text(word, 0, 0, 0xFFFFFFFF);
        const int tw = label.text_width(word);
        for (int ty = 0; ty < 24; ++ty)
            for (int tx = 0; tx < tw; ++tx)
                if (label.pixels()[ty * 640 + tx] == 0xFFFFFFFF) put(x + (w - tw) / 2 + tx, y + h / 2 - 8 + ty, 0xFFFFFFFF);
    }
    write_ppm(path, W, H, px);
}

void print_rects(int w, int h) {
    namespace tl = ui::touch_layout;
    const tl::Portrait2Skin s = tl::portrait2_skin(w, h, 1.0f, 9.0f, 3.0f);
    std::printf("phone %dx%d: inner bezel %dx%d, integer frame %dx%d, 4:3 fit %dx%d, buttons %dx%d\n", w, h,
                s.innerBezel.w, s.innerBezel.h, s.frame.w, s.frame.h,
                std::min(s.innerBezel.w, s.innerBezel.h * 4 / 3), std::min(s.innerBezel.h, s.innerBezel.w * 3 / 4),
                s.buttons.w, s.buttons.h);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string out = argv[1];

    struct Shot {
        const char* name;
        void (*draw)(ui::Canvas&);
        ui::Theme theme;
    };
    const ui::Theme blue = ui::theme_default();
    const Shot shots[] = {
        {"01-table", s_table, blue},       {"02-shelf", s_shelf, blue},
        {"03-cables", s_cables, blue},     {"04-drum", s_drum, blue},
        {"05-quadkey", s_quad, blue},      {"06-minikey", s_mini, blue},
        {"07-orbit", s_orbit, blue},       {"08-knobrow", s_knobrow, blue},
        {"09-synth", s_synth, blue},       {"10-desk", s_desk, blue},
        {"11-live4", s_live4, blue},       {"12-drum-phosphor", s_drum, ui::theme_phosphor()},
        {"13-desk-amber", s_desk, ui::theme_amber()},
    };

    ui::Canvas c;
    for (const Shot& s : shots) {
        T = s.theme;
        s.draw(c);
        write_ppm(out + "/" + s.name + ".ppm", 640, 480,
                  std::vector<uint32_t>(c.pixels(), c.pixels() + 640 * 480));
    }

    T = blue;
    s_drum(c);
    s_phone(out + "/14-phone.ppm", c);
    print_rects(1344, 2992);
    print_rects(1008, 2244);

    // What one full redraw of each screen costs on this machine.
    for (const Shot& s : shots) {
        T = s.theme;
        std::vector<double> ms;
        for (int i = 0; i < 520; ++i) {
            const auto a = std::chrono::steady_clock::now();
            s.draw(c);
            const auto b = std::chrono::steady_clock::now();
            if (i >= 20) ms.push_back(std::chrono::duration<double, std::milli>(b - a).count());
        }
        std::sort(ms.begin(), ms.end());
        std::printf("draw %-18s n=%zu median %.3f ms p99 %.3f ms max %.3f ms\n", s.name, ms.size(),
                    ms[ms.size() / 2], ms[ms.size() * 99 / 100], ms.back());
    }
    return 0;
}
