#include "ui/modules/synth_art.h"

#include <algorithm>

#include "synths/va/va-voice.h"

namespace pt::ui {

namespace {

// Rects in art pixels, the parts the four machines share, and what they show.
struct Art {
    Canvas&        c;
    int            x, y;
    const Theme&   t;
    int            engine;
    const uint8_t* values;
    uint64_t       keys;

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

    bool down(int key) const { return (keys >> key) & 1u; }

    // Parameter `i` in `steps` positions: 0 at 00, steps - 1 at its highest value.
    int step(int i, int steps) const {
        const synth::va::Engine& e = synth::va::engine(engine);
        const int top = i < e.paramCount ? e.params[i].top : 0xFF;
        return (std::min<int>(values[i], top) * (steps - 1) + top / 2) / top;
    }

    // A round knob, 7 x 7, showing parameter `i`: 13 pointer positions, from bottom left round to
    // bottom right.
    void knob(int ax, int ay, int i) const {
        rect(ax + 2, ay, 3, 7, t.textValue);
        rect(ax + 1, ay + 1, 5, 5, t.textValue);
        rect(ax, ay + 2, 7, 3, t.textValue);
        static constexpr int DX[13] = {-2, -2, -2, -2, -2, -1, 0, 1, 2, 2, 2, 2, 2};
        static constexpr int DY[13] = {2, 1, 0, -1, -2, -2, -2, -2, -2, -1, 0, 1, 2};
        const int d = step(i, 13);
        rect(ax + 3, ay + 3, 1, 1, t.background);
        rect(ax + 3 + DX[d] / 2, ay + 3 + DY[d] / 2, 1, 1, t.background);
        rect(ax + 3 + DX[d], ay + 3 + DY[d], 1, 1, t.background);
    }

    // An upright slider in a slot `h` high, its cap `pos` of 0..top up from the bottom.
    void slider(int ax, int ay, int h, int pos, int top) const {
        rect(ax + 1, ay, 1, h, t.textEmpty);
        rect(ax, ay + (h - 2) - (pos * (h - 2) + top / 2) / top, 3, 2, t.textValue);
    }

    // The slider of a whole parameter, and of a switch nibble with positions 0..top.
    void param_slider(int ax, int ay, int h, int i) const { slider(ax, ay, h, step(i, h - 1), h - 2); }
    void nibble_slider(int ax, int ay, int h, int nibble, int top) const {
        slider(ax, ay, h, std::min(nibble, top), top);
    }

    void led(int ax, int ay, bool lit) const { rect(ax, ay, 2, 2, lit ? t.rowCursor : t.textEmpty); }

    // A switch with `n` positions in a row, the chosen one lit.
    void selector(int ax, int ay, int n, int pos) const {
        for (int i = 0; i < n; ++i) led(ax + i * 3, ay, i == pos);
    }

    // Three octaves standing up, C at the bottom: 21 white keys down the right side, the black keys
    // reaching in from the panel's side. A key is dim at rest and bright when down.
    void keyboard() const {
        rect(30, 0, 14, 63, t.background);
        rect(31, 0, 12, 63, t.textEmpty);   // the lines between white keys, lighter than a black key
        static constexpr int SEMITONE[7] = {0, 2, 4, 5, 7, 9, 11};
        for (int w = 0; w < 21; ++w) {
            const int key = w / 7 * 12 + SEMITONE[w % 7];
            rect(31, 61 - w * 3, 12, 2, down(key) ? t.textValue : t.textParam);
        }
        for (int w = 0; w < 21; ++w) {
            if (w % 7 == 2 || w % 7 == 6) continue;   // no black key after E and B
            const int key = w / 7 * 12 + SEMITONE[w % 7] + 1;
            rect(31, 60 - w * 3, 7, 2, down(key) ? t.textValue : t.background);
        }
    }
};

// The bass box. A wave switch over two columns of knobs, and the 13 step buttons down the right side,
// an octave and its top C.
void acid(const Art& a) {
    enum { WAVE, CUTOFF, RESO, ENVMOD, DECAY, ACCENT, SLIDE, TUNE, DIST };
    a.body(0, 0, 44, 63);
    a.rect(21, 2, 1, 59, a.t.textTitle);

    a.rect(3, 5, 17, 1, a.t.textEmpty);   // WAVE, saw at the left, square at the right
    a.rect(3 + a.step(WAVE, 15), 4, 3, 3, a.t.textValue);

    static constexpr int KNOBS[8] = {CUTOFF, RESO, ENVMOD, DECAY, ACCENT, SLIDE, TUNE, DIST};
    for (int i = 0; i < 8; ++i) a.knob(3 + i % 2 * 9, 12 + i / 2 * 12, KNOBS[i]);

    static constexpr int WHITE[8]    = {0, 2, 4, 5, 7, 9, 11, 12};
    static constexpr int BLACK[5]    = {1, 3, 6, 8, 10};
    static constexpr int BLACK_AT[5] = {0, 1, 3, 4, 5};   // above which white button
    for (int i = 0; i < 8; ++i) {
        const bool lit = a.down(WHITE[i]);
        a.led(32, 59 - i * 8, lit);
        a.rect(35, 57 - i * 8, 7, 6, lit ? a.t.textValue : a.t.textParam);
    }
    for (int i = 0; i < 5; ++i) {
        const bool lit = a.down(BLACK[i]);
        const int  top = 53 - BLACK_AT[i] * 8;
        a.led(23, top + 1, lit);
        a.rect(26, top, 5, 5, lit ? a.t.textValue : a.t.textEmpty);
    }
}

// The polysynth: the switches on top, three rows of sliders under them, end cheeks.
void poly(const Art& a) {
    enum { SWITCH, PWM, SUB, NOISE, CUTOFF, RESO, ENV, LFOVCF, KYBD, ATK, DEC, SUS, REL, RATE, DELAY, LFODCO };
    a.keyboard();
    a.body(0, 0, 30, 63);
    a.rect(1, 1, 28, 2, a.t.textParam);
    a.rect(1, 60, 28, 2, a.t.textParam);

    // SWITCH: the HPF slider, the pulse and saw buttons, what moves the pulse width, the VCA gate.
    const int high = a.values[SWITCH] >> 4, low = a.values[SWITCH] & 15, wave = low & 7;
    a.nibble_slider(3, 4, 7, high, 3);
    a.led(9, 6, wave >= 1 && wave <= 6);            // pulse
    a.led(13, 6, wave % 2 == 0 && wave <= 6);       // saw
    a.led(18, 6, wave == 3 || wave == 4);           // PWM by the LFO
    a.led(22, 6, wave == 5 || wave == 6);           // PWM by the envelope
    a.led(26, 6, (low & 8) != 0);                   // VCA gate

    for (int i = PWM; i <= LFODCO; ++i)
        a.param_slider(3 + (i - PWM) % 5 * 5, 12 + (i - PWM) / 5 * 16, 14, i);
    a.rect(2, 27, 26, 1, a.t.textTitle);
    a.rect(2, 43, 26, 1, a.t.textTitle);
}

// The keytar: three rows of sliders, the switches, and the hand grip under them with the glide knob.
void mono(const Art& a) {
    enum { OSC, PW, SUB, NOISE, CUTOFF, RESO, ENV, KYBD, MOD, LFO, ATTACK, DECAY, SUSTN, RELSE, PORTA, SW };
    a.keyboard();
    a.body(0, 0, 30, 49);
    a.rect(2, 1, 26, 1, a.t.textTitle);

    // OSC is two sliders, saw and pulse, as on the machine's mixer.
    a.nibble_slider(3, 3, 11, a.values[OSC] >> 4, 15);
    a.nibble_slider(8, 3, 11, a.values[OSC] & 15, 15);
    static constexpr int SLIDERS[13] = {PW, SUB, NOISE, CUTOFF, RESO, ENV, KYBD, MOD,
                                        LFO, ATTACK, DECAY, SUSTN, RELSE};
    for (int i = 0; i < 13; ++i) a.param_slider(3 + (i + 2) % 5 * 5, 3 + (i + 2) / 5 * 15, 11, SLIDERS[i]);
    a.rect(2, 16, 26, 1, a.t.textEmpty);
    a.rect(2, 31, 26, 1, a.t.textEmpty);

    // SW: the LFO's wave, the envelope's trigger, the VCA on the gate.
    const int trigger = std::min(a.values[SW] & 15, 5);
    a.selector(3, 45, 4, std::min(a.values[SW] >> 4, 3));
    a.selector(16, 45, 3, trigger % 3);
    a.led(26, 45, trigger >= 3);

    a.body(6, 48, 20, 15);
    a.knob(9, 52, PORTA);
    for (int i = 0; i < 4; ++i) a.rect(19, 52 + i * 2, 4, 1, a.t.textEmpty);   // the bender wheel
}

// The slim polysynth: the display draws the envelope, two rows of sliders, and the big dial is the
// cutoff.
void dial(const Art& a) {
    enum { WAVE, SUB, HPF_NOISE, PW, PWM, CUTOFF, RESO, DEPTH, LFO, T1, L1, T2, L2, T3, L3, T4 };
    a.keyboard();
    a.body(0, 0, 30, 63);
    a.rect(2, 1, 26, 1, a.t.textTitle);

    // T1 L1 T2 L2 T3 L3, then the sustain and T4 down to nothing.
    a.body(1, 3, 28, 13);
    a.rect(2, 4, 26, 11, a.t.background);
    int ex = 3, ey = 13;   // the pen
    const auto to = [&](int width, int level) {
        const int from = ey;
        for (int i = 1; i <= width; ++i) {
            const int next = from + (level - from) * i / width;
            a.rect(ex, std::min(ey, next), 1, std::max(ey, next) - std::min(ey, next) + 1, a.t.vizWave);
            ey = next;
            ++ex;
        }
    };
    const auto time  = [&](int i) { return 1 + a.step(i, 5); };
    const auto level = [&](int i) { return 13 - a.step(i, 9); };
    to(time(T1), level(L1));
    to(time(T2), level(L2));
    to(time(T3), level(L3));
    to(5, level(L3));
    to(time(T4), 13);

    // The switches that are one hex digit each.
    const int wave = a.values[WAVE], sub = std::min(a.values[SUB] >> 4, 11), noise = a.values[HPF_NOISE];
    a.led(3, 17, (wave >> 6 & 1) != 0);   // the pitch envelope inverted
    a.led(11, 17, sub >= 6);              // VCA on the gate
    a.nibble_slider(3, 20, 12, wave >> 4 & 3, 3);    // pulse
    a.nibble_slider(7, 20, 12, wave & 15, 5);        // saw
    a.nibble_slider(11, 20, 12, sub % 6, 5);         // sub wave
    a.nibble_slider(15, 20, 12, a.values[SUB] & 15, 3);   // sub level
    a.nibble_slider(19, 20, 12, noise >> 4, 3);      // noise
    a.nibble_slider(23, 20, 12, noise & 15, 3);      // HPF

    a.param_slider(2, 34, 12, PW);
    a.param_slider(6, 34, 12, PWM);
    a.param_slider(10, 34, 12, RESO);
    a.nibble_slider(14, 34, 12, a.values[DEPTH] >> 4, 15);   // filter envelope depth
    a.nibble_slider(18, 34, 12, a.values[DEPTH] & 15, 15);   // pitch envelope depth
    a.nibble_slider(22, 34, 12, a.values[LFO] >> 4, 15);     // LFO rate
    a.nibble_slider(26, 34, 12, a.values[LFO] & 15, 15);     // LFO pitch depth

    // The bender lever, in a cross-shaped slot.
    a.rect(2, 54, 9, 1, a.t.textEmpty);
    a.rect(6, 50, 1, 9, a.t.textEmpty);
    a.rect(5, 53, 3, 3, a.t.textValue);

    // CUTOFF: a ring with a finger dent, 13 positions from bottom left round to bottom right.
    a.rect(18, 48, 5, 13, a.t.textValue);
    a.rect(16, 50, 9, 9, a.t.textValue);
    a.rect(14, 52, 13, 5, a.t.textValue);
    a.rect(17, 49, 7, 11, a.t.textValue);
    a.rect(15, 51, 11, 7, a.t.textValue);
    static constexpr int DX[13] = {-3, -4, -4, -4, -3, -2, 0, 2, 3, 4, 4, 4, 3};
    static constexpr int DY[13] = {3, 2, 0, -2, -3, -4, -4, -4, -3, -2, 0, 2, 3};
    const int d = a.step(CUTOFF, 13);
    a.rect(19 + DX[d], 53 + DY[d], 3, 3, a.t.background);
}

}  // namespace

void draw_synth_art(Canvas& c, int x, int y, int engine, const uint8_t* values, uint64_t keys,
                    const Theme& t) {
    const Art a{c, x, y, t, engine, values, keys};
    switch (engine) {
        case 0: acid(a); break;
        case 1: poly(a); break;
        case 2: mono(a); break;
        case 3: dial(a); break;
        default: break;
    }
}

}  // namespace pt::ui
