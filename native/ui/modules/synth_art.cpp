#include "ui/modules/synth_art.h"

namespace pt::ui {

namespace {

// Rects in art pixels, and the parts the four machines share.
struct Art {
    Canvas&      c;
    int          x, y;
    const Theme& t;

    void rect(int ax, int ay, int w, int h, Argb color) const {
        c.fill_rect(x + ax * SYNTH_ART_PX, y + ay * SYNTH_ART_PX, w * SYNTH_ART_PX, h * SYNTH_ART_PX,
                    color);
    }

    // A case: filled, outlined, the four corner pixels left out.
    void body(int ax, int ay, int w, int h) const {
        rect(ax + 1, ay + 1, w - 2, h - 2, t.rowEvery4th);
        rect(ax + 1, ay, w - 2, 1, t.textParam);
        rect(ax + 1, ay + h - 1, w - 2, 1, t.textParam);
        rect(ax, ay + 1, 1, h - 2, t.textParam);
        rect(ax + w - 1, ay + 1, 1, h - 2, t.textParam);
    }

    // A round knob, 7 x 7. `turn` 0..7 is the pointer, clockwise from the top.
    void knob(int ax, int ay, int turn) const {
        rect(ax + 2, ay, 3, 7, t.textValue);
        rect(ax + 1, ay + 1, 5, 5, t.textValue);
        rect(ax, ay + 2, 7, 3, t.textValue);
        static constexpr int DX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
        static constexpr int DY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
        const int d = turn & 7;
        rect(ax + 3, ay + 3, 1, 1, t.background);
        for (int i = 1; i <= 2; ++i) rect(ax + 3 + DX[d] * i, ay + 3 + DY[d] * i, 1, 1, t.background);
    }

    // A slider in a slot `h` high; `pos` 0 (top) .. h - 2.
    void slider(int ax, int ay, int h, int pos) const {
        rect(ax + 1, ay, 1, h, t.textEmpty);
        rect(ax, ay + pos, 3, 2, t.textValue);
    }

    // `n` white keys, 3 wide with their gap, and the black keys between them. Bit i of `down`
    // presses white key i.
    void keys(int ax, int ay, int n, int h, unsigned long long down) const {
        rect(ax - 1, ay - 1, n * 3 + 1, h + 2, t.background);
        for (int i = 0; i < n; ++i) {
            const bool pressed = (down >> i) & 1u;
            rect(ax + i * 3, ay, 2, h, pressed ? t.rowCursor : t.textValue);
        }
        for (int i = 0; i + 1 < n; ++i) {
            const int step = i % 7;   // from C: no black key after E and B
            if (step == 2 || step == 6) continue;
            rect(ax + i * 3 + 1, ay, 2, h * 3 / 5, t.background);
        }
    }

    void led(int ax, int ay, bool lit) const { rect(ax, ay, 2, 2, lit ? t.rowCursor : t.textEmpty); }
};

constexpr unsigned long long key_bit(int i) { return 1ull << i; }

// The bass box: a row of six knobs over an octave of step buttons. Playing, the pattern walks the
// buttons and the filter knobs turn.
void acid(const Art& a, int frame) {
    const bool playing = frame > 0;
    const int  step    = playing ? frame - 1 : 0;

    a.body(4, 3, 82, 43);
    static constexpr int REST[6] = {0, 6, 1, 7, 2, 1};
    for (int i = 0; i < 6; ++i) {
        int turn = REST[i];
        if (playing && (i == 1 || i == 2)) {          // cutoff and resonance, up and back
            static constexpr int SWEEP[8] = {6, 7, 0, 1, 2, 1, 0, 7};
            turn = SWEEP[(step + (i == 2 ? 2 : 0)) % 8];
        }
        a.knob(10 + i * 12, 7, turn);
    }
    a.rect(8, 17, 74, 1, a.t.textTitle);
    a.knob(9, 21, 1);    // tempo
    a.knob(74, 21, 7);   // volume
    a.rect(20, 23, 6, 3, a.t.textEmpty);              // the wave switch
    a.rect(20, 23, 3, 3, a.t.textValue);
    for (int i = 0; i < 4; ++i) a.rect(31 + i * 10, 22, 7, 4, a.t.textEmpty);

    // The buttons: eight below, five above, set as an octave. 0..12 = the semitone.
    static constexpr int  WHITE[8]  = {0, 2, 4, 5, 7, 9, 11, 12};
    static constexpr int  BLACK[5]  = {1, 3, 6, 8, 10};
    static constexpr int  BLACK_X[5] = {15, 24, 42, 51, 60};
    static constexpr int  LINE[8]   = {0, 0, 12, 3, 0, 10, 7, 1};
    const int             note      = playing ? LINE[step] : -1;
    for (int i = 0; i < 8; ++i) {
        a.led(13 + i * 9, 36, note == WHITE[i]);
        a.rect(11 + i * 9, 39, 7, 5, note == WHITE[i] ? a.t.rowCursor : a.t.textValue);
    }
    for (int i = 0; i < 5; ++i) {
        a.led(BLACK_X[i] + 2, 28, note == BLACK[i]);
        a.rect(BLACK_X[i], 31, 7, 4, note == BLACK[i] ? a.t.rowCursor : a.t.textParam);
    }
}

// The polysynth: a long panel of sliders over five octaves, with end cheeks. Playing, chords change
// and the sliders move.
void poly(const Art& a, int frame) {
    const bool playing = frame > 0;
    const int  step    = playing ? frame - 1 : 0;

    a.body(1, 6, 88, 38);
    a.rect(2, 7, 4, 36, a.t.textParam);
    a.rect(84, 7, 4, 36, a.t.textParam);
    a.rect(6, 8, 78, 1, a.t.textTitle);

    static constexpr int REST[13] = {6, 4, 2, 7, 1, 3, 5, 2, 6, 3, 1, 4, 5};
    for (int i = 0; i < 13; ++i) {
        int pos = REST[i];
        if (playing && (i == 5 || i == 6)) pos = (i == 5) ? (step < 4 ? step * 2 : (7 - step) * 2)
                                                          : (step % 4) + 3;
        // Groups with a gap between them.
        const int gx = 8 + i * 5 + (i >= 3 ? 3 : 0) + (i >= 8 ? 3 : 0);
        a.slider(gx, 11, 10, pos);
    }
    a.rect(6, 23, 78, 1, a.t.textTitle);
    for (int i = 0; i < 8; ++i) a.rect(10 + i * 5, 25, 3, 2, a.t.textValue);
    a.led(58, 25, playing && step % 4 < 2);           // the chorus lamps
    a.led(63, 25, playing);

    static constexpr unsigned long long CHORD[4] = {
        key_bit(3) | key_bit(7) | key_bit(12),  key_bit(5) | key_bit(8) | key_bit(12),
        key_bit(9) | key_bit(14) | key_bit(17), key_bit(8) | key_bit(12) | key_bit(15)};
    a.keys(7, 29, 26, 13, playing ? CHORD[step / 2] : 0);
}

// The monosynth: a short keyboard with the hand grip at its left end. Playing, one key at a time and
// the LFO lamp blinks.
void mono(const Art& a, int frame) {
    const bool playing = frame > 0;
    const int  step    = playing ? frame - 1 : 0;

    // The grip: a stick out of the side, with a button and a bender wheel.
    a.rect(10, 24, 5, 6, a.t.textParam);
    a.body(1, 12, 11, 33);
    a.rect(4, 15, 5, 3, playing && step % 2 == 0 ? a.t.rowCursor : a.t.textEmpty);
    a.body(3, 22, 7, 12);
    const int bend = playing ? (step < 4 ? step : 7 - step) : 2;
    for (int i = 0; i < 3; ++i) a.rect(4, 24 + bend + i * 2, 5, 1, a.t.textValue);
    for (int i = 0; i < 3; ++i) a.rect(3, 36 + i * 3, 7, 1, a.t.textEmpty);

    a.body(14, 7, 75, 37);
    a.rect(16, 9, 71, 1, a.t.textTitle);
    static constexpr int REST[11] = {5, 2, 6, 1, 4, 7, 2, 5, 3, 1, 6};
    for (int i = 0; i < 11; ++i) {
        int pos = REST[i];
        if (playing && (i == 5 || i == 6)) pos = (i == 5) ? (step < 4 ? 7 - step * 2 : step * 2 - 7)
                                                          : (step % 4) + 2;
        a.slider(18 + i * 6 + (i >= 5 ? 3 : 0), 12, 10, pos);
    }
    a.rect(16, 24, 71, 1, a.t.textParam);
    a.led(18, 26, playing && step % 4 < 2);           // the LFO lamp
    a.knob(17, 30, playing ? step : 6);               // the tune knob
    a.rect(17, 39, 3, 3, a.t.textValue);
    a.rect(22, 39, 3, 3, a.t.textValue);

    static constexpr int LINE[8] = {2, 9, 4, 11, 2, 14, 7, 12};
    a.keys(28, 27, 20, 15, playing ? key_bit(LINE[step]) : 0);
}

// The slim polysynth: a display, a few buttons and one big dial. Playing, the dial turns, the
// display's wave runs and the chord steps.
void dial(const Art& a, int frame) {
    const bool playing = frame > 0;
    const int  step    = playing ? frame - 1 : 0;

    a.body(1, 8, 88, 35);
    a.rect(3, 10, 84, 1, a.t.textTitle);

    // The bender lever, in a cross-shaped slot. It rocks while it plays.
    a.rect(5, 18, 11, 1, a.t.textEmpty);
    a.rect(10, 14, 1, 9, a.t.textEmpty);
    a.rect(9 + (playing ? (step < 4 ? step : 7 - step) - 1 : 0), 17, 3, 3, a.t.textValue);

    // The display: a saw, sliding left while it plays; flat at rest.
    a.body(20, 13, 30, 11);
    a.rect(21, 14, 28, 9, a.t.background);
    for (int i = 0; i < 26; ++i) {
        const int h = playing ? 6 - ((i + step) % 8) * 6 / 7 : 3;
        a.rect(22 + i, 15 + h, 1, 1, a.t.vizWave);
        if (playing && (i + step) % 8 == 7) a.rect(22 + i, 15, 1, 7, a.t.vizWave);
    }

    for (int row = 0; row < 2; ++row)
        for (int i = 0; i < 4; ++i)
            a.rect(53 + i * 5, 14 + row * 5, 4, 3, row == 0 && playing && i == step / 2
                                                       ? a.t.rowCursor
                                                       : a.t.textParam);

    // The dial: a ring with a finger dent that goes round.
    a.rect(77, 12, 5, 13, a.t.textValue);
    a.rect(75, 14, 9, 9, a.t.textValue);
    a.rect(73, 16, 13, 5, a.t.textValue);
    a.rect(76, 13, 7, 11, a.t.textValue);
    a.rect(74, 15, 11, 7, a.t.textValue);
    a.rect(77, 16, 5, 5, a.t.textParam);
    static constexpr int DX[8] = {0, 3, 4, 3, 0, -3, -4, -3};
    static constexpr int DY[8] = {-4, -3, 0, 3, 4, 3, 0, -3};
    a.rect(78 + DX[step], 17 + DY[step], 3, 3, a.t.background);

    static constexpr unsigned long long CHORD[4] = {
        key_bit(4) | key_bit(8) | key_bit(11),   key_bit(4) | key_bit(9) | key_bit(13),
        key_bit(12) | key_bit(16) | key_bit(19), key_bit(11) | key_bit(15) | key_bit(18)};
    a.keys(5, 28, 27, 13, playing ? CHORD[step / 2] : 0);
}

}  // namespace

void draw_synth_art(Canvas& c, int x, int y, int engine, int frame, const Theme& t) {
    const Art a{c, x, y, t};
    const int f = (frame < 0 || frame > SYNTH_ART_FRAMES) ? 0 : frame;
    switch (engine) {
        case 0: acid(a, f); break;
        case 1: poly(a, f); break;
        case 2: mono(a, f); break;
        case 3: dial(a, f); break;
        default: break;
    }
}

}  // namespace pt::ui
