#pragma once

// BOOM, the drum machine: a TR-808 played from recordings of one (Samples/Factory/BOOM, CC0;
// docs/DRUMS.md). Eleven voices sound at once. Each has the knobs of the machine; a knob that changes
// the sound has the five positions the recordings were made at. It depends on nothing else in native/.

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace synth::drums {

// The machine's eleven instrument channels. A note's semitone picks one (C = BD … A# = CH).
enum Voice { BD, SD, LT, MT, HT, RS, CP, CB, CY, OH, CH, VOICES };
constexpr int STEPS = 5;   // positions of a recorded knob, 0..4

// A voice's sound, and the second one its switch selects (null: no switch).
struct VoiceDef {
    const char* name;
    const char* other;
    const char* knob[2];   // the knobs beside LEVEL that pick a recording; null: none
};
inline constexpr VoiceDef DEFS[VOICES] = {
    {"BD", nullptr, {"TONE", "DECAY"}},   {"SD", nullptr, {"TONE", "SNAPPY"}},
    {"LT", "LC", {"TUNING", nullptr}},    {"MT", "MC", {"TUNING", nullptr}},
    {"HT", "HC", {"TUNING", nullptr}},    {"RS", "CL", {nullptr, nullptr}},
    {"CP", "MA", {nullptr, nullptr}},     {"CB", nullptr, {nullptr, nullptr}},
    {"CY", nullptr, {"TONE", "DECAY"}},   {"OH", nullptr, {"DECAY", nullptr}},
    {"CH", nullptr, {nullptr, nullptr}},
};

struct Patch {
    uint8_t  accent = 0x80;   // how far a step below full velocity is turned down
    uint8_t  level[VOICES];
    uint8_t  knob[VOICES][2];
    uint16_t other = 0;       // bit v: voice v plays its other sound
    uint16_t mute  = 0;       // bit v

    Patch() {
        for (int v = 0; v < VOICES; ++v) {
            level[v] = 0xC0;
            knob[v][0] = knob[v][1] = STEPS / 2;
        }
    }
    bool operator==(const Patch& o) const {
        for (int v = 0; v < VOICES; ++v)
            if (level[v] != o.level[v] || knob[v][0] != o.knob[v][0] || knob[v][1] != o.knob[v][1]) return false;
        return accent == o.accent && other == o.other && mute == o.mute;
    }
    bool operator!=(const Patch& o) const { return !(*this == o); }
};

inline const char* voice_name(const Patch& p, int v) {
    return (p.other >> v & 1) && DEFS[v].other ? DEFS[v].other : DEFS[v].name;
}

// The gain of a hit at `velocity2` (the step's velocity squared, 0..1): ACCENT 00 ignores it.
inline float accent_gain(const Patch& p, float velocity2) {
    const float v = velocity2 < 0.0f ? 0.0f : (velocity2 > 1.0f ? 1.0f : velocity2);
    return 1.0f - (p.accent / 255.0f) * (1.0f - v);
}

// ─── The recordings ──────────────────────────────────────────────────────────────────────────────
// One flat list of files, in the order of GROUPS: a voice's sound and how many knobs pick its file.
struct Group {
    const char* prefix;
    int         voice;
    bool        other;
    int         knobs;
};
inline constexpr Group GROUPS[] = {
    {"BD", BD, false, 2}, {"SD", SD, false, 2}, {"LT", LT, false, 1}, {"LC", LT, true, 1},
    {"MT", MT, false, 1}, {"MC", MT, true, 1},  {"HT", HT, false, 1}, {"HC", HT, true, 1},
    {"RS", RS, false, 0}, {"CL", RS, true, 0},  {"CP", CP, false, 0}, {"MA", CP, true, 0},
    {"CB", CB, false, 0}, {"CY", CY, false, 2}, {"OH", OH, false, 1}, {"CH", CH, false, 0},
};
constexpr int group_files(int knobs) { return knobs == 2 ? STEPS * STEPS : knobs == 1 ? STEPS : 1; }
constexpr int file_count() {
    int n = 0;
    for (const Group& g : GROUPS) n += group_files(g.knobs);
    return n;
}
constexpr int FILES = file_count();   // 116

// The file a hit of voice `v` plays.
inline int file_index(const Patch& p, int v) {
    const bool other = (p.other >> v & 1) && DEFS[v].other;
    int first = 0;
    for (const Group& g : GROUPS) {
        if (g.voice == v && g.other == other) {
            const int a = p.knob[v][0] < STEPS ? p.knob[v][0] : STEPS - 1;
            const int b = p.knob[v][1] < STEPS ? p.knob[v][1] : STEPS - 1;
            return first + (g.knobs == 2 ? a * STEPS + b : g.knobs == 1 ? a : 0);
        }
        first += group_files(g.knobs);
    }
    return 0;
}

// "BD5075.WAV": the recordings' own names, the knob marks 0, 2.5, 5, 7.5 and 10.
inline std::string file_name(int index) {
    static constexpr const char* MARK[STEPS] = {"00", "25", "50", "75", "10"};
    for (const Group& g : GROUPS) {
        const int n = group_files(g.knobs);
        if (index >= 0 && index < n) {
            std::string name = g.prefix;
            if (g.knobs == 2) name += std::string(MARK[index / STEPS]) + MARK[index % STEPS];
            else if (g.knobs == 1) name += MARK[index];
            return name + ".WAV";
        }
        index -= n;
    }
    return "";
}

// The recordings in memory: mono 16-bit, about 13 MB.
struct Bank {
    std::vector<int16_t> pcm[FILES];
    int rate = 44100;
};

// One recording. False unless it is a mono 16-bit PCM WAV, which all of these are.
inline bool read_wav(FILE* f, std::vector<int16_t>& out, int& rate) {
    uint8_t h[12], c[8];
    auto u32 = [](const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; };
    if (std::fread(h, 1, 12, f) != 12 || std::string((char*)h, 4) != "RIFF" || std::string((char*)h + 8, 4) != "WAVE")
        return false;
    bool mono16 = false;
    while (std::fread(c, 1, 8, f) == 8) {
        const std::string id((char*)c, 4);
        uint32_t size = u32(c + 4);
        if (size > (1u << 22)) return false;   // none is near 4 MB
        if (id == "fmt " && size >= 16) {
            uint8_t m[16];
            if (std::fread(m, 1, 16, f) != 16) return false;
            mono16 = m[0] == 1 && m[1] == 0 && m[2] == 1 && m[14] == 16;
            rate = static_cast<int>(u32(m + 4));
            std::fseek(f, static_cast<long>(size - 16 + (size & 1)), SEEK_CUR);
        } else if (id == "data") {
            if (!mono16 || rate <= 0) return false;
            std::vector<uint8_t> raw(size);
            const size_t got = std::fread(raw.data(), 1, size, f) / 2;
            out.resize(got);
            for (size_t i = 0; i < got; ++i) out[i] = static_cast<int16_t>(raw[2 * i] | raw[2 * i + 1] << 8);
            return got > 0;
        } else {
            std::fseek(f, static_cast<long>(size + (size & 1)), SEEK_CUR);
        }
    }
    return false;
}

// ─── The sounding machine ────────────────────────────────────────────────────────────────────────
// What one track's drums are doing: per voice the hit that sounds and, briefly, the one it cut off.
constexpr int RAMP = 96;   // frames a cut-off hit takes to leave, about 2 ms

struct Head {
    int    file = -1;     // -1: silent
    double at   = 0.0;    // frames into the recording
    float  gain = 1.0f;
    int    out  = 0;      // > 0: frames left of a fade-out
    int    in   = 0;      // > 0: frames left of a fade-in, of `inLen`
    int    inLen = 0;
};

struct State {
    Head head[VOICES];
    Head cut[VOICES];
    float level[VOICES] = {};   // the knob as last mixed, so a turn or a mute ramps
    // A worn machine (unit-condition.h): each drum's own speed and level.
    float speed[VOICES] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    float loss[VOICES]  = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    static_assert(VOICES == 11, "a speed and a loss a drum");

    void reset() { *this = State{}; }

    void choke(int v) {
        if (head[v].file < 0) return;
        cut[v] = head[v];
        cut[v].out = RAMP;
        head[v].file = -1;
    }

    void trigger(const Patch& p, int v, float gain) {
        if (v < 0 || v >= VOICES) return;
        choke(v);
        if (v == CH) choke(OH);   // one circuit on the machine: the closed hat stops the open one
        head[v] = Head{file_index(p, v), 0.0, gain};
        level[v] = (p.mute >> v & 1) ? 0.0f : p.level[v] / 255.0f;
    }

    bool finished() const {
        for (int v = 0; v < VOICES; ++v)
            if (head[v].file >= 0 || cut[v].file >= 0) return false;
        return true;
    }

    // Moves every hit on as `frames` output frames would, without mixing them.
    void skip(const Bank& bank, int frames, double step) {
        for (int v = 0; v < VOICES; ++v)
            for (Head* h : {&head[v], &cut[v]}) {
                if (h->file < 0) continue;
                h->at += frames * (step * speed[v]);
                if (h->out > 0 && (h->out -= frames) <= 0) h->file = -1;
                if (h->file >= 0 && h->at >= bank.pcm[h->file].size()) h->file = -1;
            }
    }

    // What rings goes on in the track's next note, which fades in as this one fades out over `frames`.
    void fade_in(int frames) {
        for (int v = 0; v < VOICES; ++v)
            for (Head* h : {&head[v], &cut[v]}) h->in = h->inLen = frames;
    }

    // `n` frames written over `out`, about within ±1. `step` = the bank's rate / the output's.
    void render(const Bank& bank, const Patch& p, float* out, int n, double step) {
        for (int i = 0; i < n; ++i) out[i] = 0.0f;
        for (int v = 0; v < VOICES; ++v) {
            const float to = (p.mute >> v & 1) ? 0.0f : p.level[v] / 255.0f;
            const float by = n > 0 ? (to - level[v]) / n : 0.0f;
            const double at = step * speed[v];
            for (Head* h : {&head[v], &cut[v]}) {
                if (h->file < 0) continue;
                const std::vector<int16_t>& s = bank.pcm[h->file];
                const int size = static_cast<int>(s.size());
                const auto read = [&](int k) { return k >= 0 && k < size ? static_cast<float>(s[k]) : 0.0f; };
                float lv = level[v];
                for (int i = 0; i < n; ++i) {
                    const int k = static_cast<int>(h->at);
                    if (k >= size) { h->file = -1; break; }
                    // Four-point Hermite: the hats' top survives the step to 48 kHz.
                    const float t = static_cast<float>(h->at - k);
                    const float a = read(k - 1), b = read(k), c = read(k + 1), d = read(k + 2);
                    const float x = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
                    lv += by;
                    float g = h->gain * loss[v] * lv / 32768.0f;
                    if (h->out > 0) g *= static_cast<float>(h->out) / RAMP;
                    if (h->in > 0) g *= 1.0f - static_cast<float>(h->in--) / h->inLen;
                    out[i] += x * g;
                    h->at += at;
                    if (h->out > 0 && --h->out == 0) { h->file = -1; break; }
                }
            }
            level[v] = to;
        }
    }
};

}  // namespace synth::drums
