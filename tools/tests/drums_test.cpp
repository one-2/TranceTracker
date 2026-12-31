// drums_test <sounds dir> — BOOM, the drum machine: its recordings load, the panel's step edits, a saved
// file, and what a render of its phrase holds.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "songcore/drum_steps.h"
#include "songcore/project_io.h"

using songcore::InstrumentType;
using songcore::PhraseStep;
using songcore::Project;
namespace drums = synth::drums;

namespace {

std::string g_sounds;

// Phrase 00 on track 1, instrument 00 a BOOM, no steps yet.
Project blank() {
    Rig r;
    r.host.new_project();
    r.host.set_instrument_type(0, InstrumentType::BOOM, false);
    Project p = r.host.project();
    p.tracks[0].chainRefs    = {0};
    p.chains[0].phraseRefs[0] = 0;
    return p;
}

void hit(Project& p, int step, int mask, int volume = songcore::BOOM_PLAIN_VOLUME) {
    PhraseStep& s = p.phrases[0].steps[static_cast<size_t>(step)];
    CHECK(songcore::drum_step_set(s, 0, mask));
    s.volume = volume;
}

// The left channel of a render, -1..1.
std::vector<float> render(const Project& p) {
    Rig r;
    r.host.set_app_root(g_sounds);
    r.load(p);
    r.host.load_media("");   // as a project file opened by the app: the recordings load here
    const std::string wav = r.render(p);
    CHECK(wav.size() > 44 && wav[22] == 2 && wav[34] == 16);
    std::vector<float> out((wav.size() - 44) / 4);
    for (size_t i = 0; i < out.size(); ++i) {
        int16_t v;
        std::memcpy(&v, &wav[44 + i * 4], 2);
        out[i] = v / 32768.0f;
    }
    return out;
}

// Frames of step `i` at the project's tempo.
size_t at_step(const Project& p, double i) {
    return static_cast<size_t>(i * AudioEngine::SAMPLE_RATE * 60.0 / p.tempo / 4.0);
}

float peak(const std::vector<float>& x, size_t from, size_t to) {
    float m = 0;
    for (size_t i = from; i < std::min(to, x.size()); ++i) m = std::max(m, std::fabs(x[i]));
    return m;
}
float peak(const std::vector<float>& x) { return peak(x, 0, x.size()); }

float difference(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to) {
    float m = 0;
    for (size_t i = from; i < std::min({to, a.size(), b.size()}); ++i) m = std::max(m, std::fabs(a[i] - b[i]));
    return m;
}

void step_edits() {
    PhraseStep s;
    CHECK(songcore::drum_step_mask(s, 0) == 0);
    s.fx[0] = songcore::FxSlot{songcore::FX_HIT, 0x1B, false};
    CHECK(songcore::drum_step_mask(s, 0) == 0);   // HIT alone plays nothing: no note
    s = PhraseStep{};

    CHECK(songcore::drum_step_set(s, 0, 1 << drums::SD));
    CHECK(s.note.pitch == drums::SD && s.volume == songcore::BOOM_PLAIN_VOLUME);
    CHECK(songcore::drum_step_mask(s, 0) == 1 << drums::SD);
    CHECK(songcore::drum_step_taken(s, 1) && !songcore::drum_step_set(s, 1, 1));

    // Seven drums: the note and two in each of three effect columns.
    const int seven = 0x7F;
    CHECK(songcore::drum_step_set(s, 0, seven));
    CHECK(songcore::drum_step_mask(s, 0) == seven && s.note.pitch == drums::SD);
    // Every drum: those no column holds are kept on the step itself.
    const int all = (1 << drums::VOICES) - 1;
    CHECK(songcore::drum_step_set(s, 0, all));
    CHECK(songcore::drum_step_mask(s, 0) == all && s.note.pitch == drums::SD && s.hits != 0);
    CHECK(songcore::drum_step_set(s, 0, seven));
    CHECK(songcore::drum_step_mask(s, 0) == seven && s.hits == 0);

    // The note's drum removed: another takes the note.
    CHECK(songcore::drum_step_set(s, 0, seven & ~(1 << drums::SD)));
    CHECK(s.note.pitch == drums::BD);

    CHECK(songcore::drum_step_set(s, 0, 0));
    CHECK(!songcore::step_has_note(s) && songcore::drum_step_mask(s, 0) == 0);
    for (const songcore::FxSlot& f : s.fx) CHECK(f.type == songcore::FX_NONE);
}

// The accent track: V 7F on a step with drums, a bit of `hits` on one without (drum_steps.h).
void accent_edits() {
    PhraseStep s;
    CHECK(!songcore::drum_step_accent(s, 0));
    songcore::drum_step_set_accent(s, 0, true);
    CHECK(songcore::drum_step_accent(s, 0) && !songcore::step_has_note(s) && songcore::drum_step_mask(s, 0) == 0);
    CHECK(songcore::drum_step_set(s, 0, 1 << drums::SD));   // the drum comes later
    CHECK(s.volume == songcore::BOOM_ACCENT_VOLUME && s.hits == 0 && songcore::drum_step_accent(s, 0));
    CHECK(songcore::drum_step_set(s, 0, 0));   // and goes: the accent stays
    CHECK(songcore::drum_step_accent(s, 0) && !songcore::step_has_note(s));
    songcore::drum_step_set_accent(s, 0, false);
    CHECK(s.hits == 0);
    CHECK(songcore::drum_step_set(s, 0, 1 << drums::SD) && s.volume == songcore::BOOM_PLAIN_VOLUME);
}

// Every knob and switch of the machine changes what its drum sounds like, between two places.
void knobs_are_heard() {
    int checked = 0;
    for (int v = 0; v < drums::VOICES; ++v) {
        Project p = blank();
        hit(p, 0, 1 << v);
        const auto differs = [&](auto set) {
            Project one = p, two = p;
            set(one.instruments[0].drum, false);
            set(two.instruments[0].drum, true);
            const std::vector<float> a = render(one), b = render(two);
            const float by = difference(a, b, 0, a.size());
            if (by <= 0.01f) std::printf("%s: two places sound alike (%f)\n", drums::DEFS[v].name, by);
            CHECK(by > 0.01f);
            ++checked;
        };
        differs([&](drums::Patch& d, bool far) { d.level[v] = far ? 0xFF : 0x40; });
        for (int k = 0; k < 2; ++k)
            if (drums::DEFS[v].knob[k])
                differs([&](drums::Patch& d, bool far) { d.knob[v][k] = far ? drums::STEPS - 1 : 0; });
        if (drums::DEFS[v].other)   // and each place of the second sound's knob
            differs([&](drums::Patch& d, bool far) { d.other = static_cast<uint16_t>(far << v); });
        if (drums::DEFS[v].other && drums::DEFS[v].knob[0])
            differs([&](drums::Patch& d, bool far) {
                d.other = static_cast<uint16_t>(1u << v);
                d.knob[v][0] = far ? drums::STEPS - 1 : 0;
            });
        differs([&](drums::Patch& d, bool far) { d.accent = far ? 0xFF : 0x00; });   // ACCENT LEVEL
    }
    std::printf("drums_test: %d pairs of knob places differ\n", checked);

    // A waiting accent makes no sound, and changes none: an old song has no such bit and renders as before.
    Project p = blank();
    hit(p, 0, 1 << drums::BD);
    const std::vector<float> without = render(p);
    songcore::drum_step_set_accent(p.phrases[0].steps[4], 0, true);
    const std::vector<float> with = render(p);
    CHECK(with.size() == without.size() && difference(with, without, 0, with.size()) == 0.0f);
    // And it is saved.
    Rig r;
    r.load(p);
    CHECK(songcore::drum_step_accent(r.host.project().phrases[0].steps[4], 0));
}

void saved_file() {
    Project p = blank();
    CHECK(songcore::serialize_project(p).find("\"drum\"") == std::string::npos);   // the defaults are not written
    drums::Patch& d = p.instruments[0].drum;
    d.accent = 0x11;
    d.level[drums::CH] = 0x22;
    d.knob[drums::BD][0] = 4;
    d.knob[drums::BD][1] = 0;
    d.other = 1u << drums::LT;
    d.mute  = 1u << drums::CY;
    Rig r;
    r.load(p);
    CHECK(r.host.project().instruments[0].instrumentType == InstrumentType::BOOM);
    CHECK(r.host.project().instruments[0].drum == d);
}

void recordings() {
    Rig r;
    CHECK(r.engine->loadDrumBank(g_sounds + "/Samples/Factory/BOOM"));
    // Every knob position and switch names a file of the list.
    std::vector<bool> used(drums::FILES, false);
    drums::Patch p;
    for (int v = 0; v < drums::VOICES; ++v)
        for (int other = 0; other < 2; ++other)
            for (int a = 0; a < drums::STEPS; ++a)
                for (int b = 0; b < drums::STEPS; ++b) {
                    p.other = static_cast<uint16_t>(other << v);
                    p.knob[v][0] = static_cast<uint8_t>(a);
                    p.knob[v][1] = static_cast<uint8_t>(b);
                    const int i = drums::file_index(p, v);
                    CHECK(i >= 0 && i < drums::FILES);
                    used[static_cast<size_t>(i)] = true;
                }
    CHECK(std::count(used.begin(), used.end(), true) == drums::FILES);
}

void renders() {
    // Every drum is heard, and no two sound the same.
    std::vector<std::vector<float>> one;
    for (int v = 0; v < drums::VOICES; ++v) {
        Project p = blank();
        hit(p, 0, 1 << v);
        one.push_back(render(p));
        CHECK(peak(one.back()) > 0.01f);
        for (int w = 0; w < v; ++w)
            CHECK(difference(one[static_cast<size_t>(w)], one.back(), 0, one.back().size()) > 0.01f);
    }

    // HIT adds drums to the step: BD and CB together are not BD alone.
    Project p = blank();
    hit(p, 0, 1 << drums::BD | 1 << drums::CB);
    const std::vector<float> both = render(p);
    CHECK(difference(both, one[drums::BD], 0, both.size()) > 0.01f);

    // A muted drum is silent; a muted drum added by HIT leaves the other as it was.
    p.instruments[0].drum.mute = 1u << drums::CB;
    const std::vector<float> muted = render(p);
    CHECK(difference(muted, one[drums::BD], 0, muted.size()) < 0.001f);
    p.instruments[0].drum.mute = 1u << drums::CB | 1u << drums::BD;
    CHECK(peak(render(p)) == 0.0f);

    // An accented step is louder, and ACCENT 00 makes the two alike.
    Project plain = blank(), accented = blank();
    hit(plain, 0, 1 << drums::CB);
    hit(accented, 0, 1 << drums::CB, songcore::BOOM_ACCENT_VOLUME);
    const float ratio = peak(render(plain)) / peak(render(accented));
    CHECK(ratio > 0.5f && ratio < 0.75f);
    plain.instruments[0].drum.accent = accented.instruments[0].drum.accent = 0;
    CHECK(std::fabs(peak(render(plain)) / peak(render(accented)) - 1.0f) < 0.02f);

    // A long bass drum rings on under the track's next note, here a silent closed hat.
    Project ring = blank();
    ring.instruments[0].drum.knob[drums::BD][1] = 4;
    ring.instruments[0].drum.level[drums::CH] = 0;
    hit(ring, 0, 1 << drums::BD);
    const std::vector<float> alone = render(ring);
    hit(ring, 2, 1 << drums::CH);
    const std::vector<float> under = render(ring);
    const size_t from = at_step(ring, 2), to = at_step(ring, 4);
    CHECK(peak(alone, from, to) > 0.05f);
    CHECK(difference(alone, under, from, to) < 0.15f * peak(alone, from, to));

    // The closed hat stops the open one.
    Project hats = blank();
    hats.instruments[0].drum.knob[drums::OH][0] = 4;
    hats.instruments[0].drum.level[drums::CH] = 0;
    hit(hats, 0, 1 << drums::OH);
    const std::vector<float> open = render(hats);
    hit(hats, 1, 1 << drums::CH);
    const std::vector<float> closed = render(hats);
    const size_t a = at_step(hats, 1.25), b = at_step(hats, 3);
    CHECK(peak(open, a, b) > 0.01f);
    CHECK(peak(closed, a, b) < 0.1f * peak(open, a, b));
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    g_sounds = argv[1];
    step_edits();
    accent_edits();
    knobs_are_heard();
    saved_file();
    recordings();
    renders();
    std::printf("drums_test: ok\n");
    return 0;
}
