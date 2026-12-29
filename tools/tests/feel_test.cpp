// feel_test — MIDI FEEL (songcore/midi_feel.h): queue order, chain hops, running status, the seed,
// off changes nothing, live and render agree, save and load, the patch moves.
#include <cmath>
#include <map>

#include "common.h"
#include "songcore/feel_measure.h"
#include "songcore/render.h"

using namespace songcore;

constexpr int SR = 44100;

struct Collect : IMidiConsumer {
    std::vector<Event> events;
    int64_t            start = 0;
    void consume(const Event& e) override { events.push_back(e); }
    void on_play(const std::string&, const std::string&, int64_t f, int, int) override { start = f; }
    void on_stop() override {}
};

// Tracks 0..2 play instruments 0..2 on the same ticks: steps 0 and 8 of one bar.
static Project three_tracks() {
    Project p = make_default_project();
    for (int t = 0; t < 3; ++t) {
        for (int s : {0, 8}) {
            PhraseStep& st = p.phrases[static_cast<size_t>(t)].steps[static_cast<size_t>(s)];
            st.note = Note::C4();
            st.instrument = t;
        }
        p.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        Track& track = p.tracks[static_cast<size_t>(t)];
        if (track.chainRefs.empty()) track.chainRefs.assign(1, -1);
        track.chainRefs[0] = t;
    }
    return p;
}

// A rig with no random part and no response time: what is left is the cable.
static Project rig(Project p, std::vector<int> instruments, int output = 0) {
    p.midiFeel.on     = true;
    p.midiFeel.jitter = 0;
    p.midiFeel.thru   = 0;
    for (int i : instruments) p.midiFeel.devices.push_back(FeelDevice{i, output, 0});
    return p;
}

static std::vector<Event> walk(const Project& p, int rows = 1) {
    Collect    c;
    MidiRouter router(&c);
    Sequencer  seq(router, p, SR);
    seq.scheduleSongRowRange(0, rows - 1);
    return c.events;
}

// Microseconds each note-on is late against the same walk with FEEL off, by (grid frame, track).
static std::map<std::pair<int64_t, int>, double> late_us(const Project& p, int rows = 1) {
    Project off = p;
    off.midiFeel.on = false;
    std::map<std::pair<int64_t, int>, std::vector<int64_t>> grid, got;
    std::map<int, std::vector<int64_t>> a, b;
    for (const Event& e : walk(off, rows)) if (e.type == EV_NOTE_ON) a[e.track].push_back(e.frame);
    for (const Event& e : walk(p, rows))   if (e.type == EV_NOTE_ON) b[e.track].push_back(e.frame);
    std::map<std::pair<int64_t, int>, double> out;
    for (auto& [track, frames] : a) {
        std::sort(frames.begin(), frames.end());
        std::sort(b[track].begin(), b[track].end());
        CHECK(b[track].size() == frames.size());
        for (size_t i = 0; i < frames.size(); ++i)
            out[{frames[i], track}] = static_cast<double>(b[track][i] - frames[i]) * 1e6 / SR;
    }
    return out;
}

static bool near(double us, double want) { return std::fabs(us - want) <= 1e6 / SR; }   // one frame

static void test_queue_order() {
    const auto first = late_us(rig(three_tracks(), {0, 1, 2}));
    CHECK(first.size() == 6);
    CHECK(near(first.at({0, 0}), 960));
    CHECK(near(first.at({0, 1}), 1920));
    CHECK(near(first.at({0, 2}), 2880));
    // The patch order, not the track order, is the send order.
    const auto turned = late_us(rig(three_tracks(), {2, 1, 0}));
    CHECK(near(turned.at({0, 2}), 960));
    CHECK(near(turned.at({0, 0}), 2880));
}

static void test_running_status() {
    // Two tracks on one instrument: the second note goes without its status byte.
    Project p = three_tracks();
    for (PhraseStep& st : p.phrases[1].steps) if (step_has_note(st)) st.instrument = 0;
    p = rig(p, {0, 2});
    const auto on = late_us(p);
    CHECK(near(on.at({0, 0}), 960));
    CHECK(near(on.at({0, 1}), 960 + 640));
    CHECK(near(on.at({0, 2}), 960 + 640 + 960));
    p.midiFeel.runningStatus = false;
    CHECK(near(late_us(p).at({0, 1}), 1920));
}

static void test_hops() {
    Project p = rig(three_tracks(), {0, 1, 2});
    p.midiFeel.thru = 1000;
    const auto chain = late_us(p);
    CHECK(near(chain.at({0, 0}), 960));
    CHECK(near(chain.at({0, 1}), 1920 + 1000));
    CHECK(near(chain.at({0, 2}), 2880 + 2000));
    p.midiFeel.parallel[0] = true;   // a THRU box: one hop each, the same one cable
    const auto box = late_us(p);
    CHECK(near(box.at({0, 0}), 960 + 1000));
    CHECK(near(box.at({0, 2}), 2880 + 1000));
    // An output each: no queue between them, no hop.
    for (int i = 0; i < 3; ++i) p.midiFeel.devices[static_cast<size_t>(i)].output = i;
    p.midiFeel.parallel = {};
    const auto own = late_us(p);
    for (int t = 0; t < 3; ++t) CHECK(near(own.at({0, t}), 960));
}

static void test_response_and_unpatched() {
    Project p = rig(three_tracks(), {0, 1});
    p.midiFeel.devices[1].response = 50;   // 5.0 ms
    const auto us = late_us(p);
    CHECK(near(us.at({0, 1}), 1920 + 5000));
    CHECK(us.at({0, 2}) == 0.0);           // not patched: on time
    p.instruments[0].instrumentType = InstrumentType::EXTERNAL;
    CHECK(late_us(p).at({0, 0}) == 0.0);   // real gear keeps its own time
}

static void test_seed() {
    Project p = rig(three_tracks(), {0, 1, 2});
    p.midiFeel.jitter = 100;   // 10 ms
    const auto a = late_us(p);
    CHECK(a == late_us(p));
    for (const auto& [key, us] : a) {
        CHECK(us >= 960 - 23);                    // a note only comes late
        CHECK(us <= 960 * 3 + 10000 + 23);
    }
    p.midiFeel.seed = 1;
    CHECK(a != late_us(p));
}

static void test_no_drift() {
    Project p = rig(three_tracks(), {0, 1, 2});
    for (int t = 0; t < 3; ++t)
        for (int r = 1; r < 16; ++r) p.chains[static_cast<size_t>(t)].phraseRefs[static_cast<size_t>(r)] = t;
    const auto us = late_us(p);
    CHECK(us.size() == 3 * 2 * 16);
    for (const auto& [key, late] : us) CHECK(late <= 2880 + 23);
}

static void test_chord_and_note_off() {
    Project p = three_tracks();
    p.phrases[0].steps[0].fx[0] = FxSlot{FX_CHD, 0x01};
    p.phrases[1].steps[1].note = Note::OFF();
    p = rig(p, {0, 1});
    int     chordNotes = 0;
    int64_t noteAt = -1, offAt = -1;
    for (const Event& e : walk(p)) {
        if (e.type == EV_NOTE_ON && e.track == 0 && e.noteOn.chordCount > 1) {
            chordNotes = e.noteOn.chordCount;
            CHECK(e.noteOn.strumStep == static_cast<uint32_t>(std::llround(640e-6 * SR)));
            CHECK(e.noteOn.strumOrder[1] == 1);
        }
        if (e.type == EV_NOTE_ON && e.track == 1 && noteAt < 0) noteAt = e.frame;
        if (e.type == EV_NOTE_OFF && e.track == 1) offAt = e.frame;
    }
    CHECK(chordNotes > 1);
    // The note-off is as late as the note it ends, so the note keeps its length.
    CHECK(offAt - noteAt == frames_per_step(p.tempo, SR));
}

// The live walk, a little at a time, lands every event where the render does.
static void test_live_equals_render() {
    Project p = rig(three_tracks(), {0, 1, 2});
    p.midiFeel.jitter = 30;
    const std::vector<Event> render = walk(p);

    Collect    c;
    MidiRouter router(&c);
    Sequencer  seq(router, p, SR);
    seq.set_clock(5000);
    seq.playSong(0);
    const int64_t bar = frames_per_step(p.tempo, SR) * 16;
    for (int64_t now = 5000; now < 5000 + bar; now += 400) {
        seq.set_clock(now);
        seq.updatePlaybackBuffer(20);
    }
    std::vector<std::pair<int64_t, int>> a, b;
    for (const Event& e : render) if (e.type == EV_NOTE_ON && e.frame < bar) a.push_back({e.frame, e.track});
    for (const Event& e : c.events)
        if (e.type == EV_NOTE_ON && e.frame - c.start < bar) b.push_back({e.frame - c.start, e.track});
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    CHECK(a.size() == 6 && a == b);
}

static void test_measure() {
    Project p = rig(three_tracks(), {0, 1, 2});
    const FeelStats s = measure_feel(p, SR, 0);
    CHECK(s[0].n == 2 && s[1].n == 2 && s[2].n == 2);   // one bar of song
    CHECK(std::fabs(s[2].mean() - 2.88) < 0.001 && s[2].spread() < 0.001);
    CHECK(s[3].n == 0);
    p.midiFeel.on = false;
    CHECK(measure_feel(p, SR, 0)[0].n == 0);
}

static void test_save_load() {
    const Project plain = three_tracks();
    CHECK(serialize_project(plain).find("midiFeel") == std::string::npos);

    Project p = rig(three_tracks(), {2, 0});
    p.midiFeel.seed = 0x7E;
    p.midiFeel.thru = 1234;
    p.midiFeel.jitter = 7;
    p.midiFeel.runningStatus = false;
    p.midiFeel.parallel[1] = true;
    p.midiFeel.devices[1].output = 1;
    p.midiFeel.devices[1].response = 44;
    const Project back = parse_project(json::parse(serialize_project(p)));
    CHECK(back.midiFeel == p.midiFeel);
}

// Through the engine: with FEEL off the bytes are those of a song that has no rig; with it on the
// render repeats to the byte, and another seed gives another file.
static void test_render() {
    Rig     r;
    Project p = three_tracks();
    auto routing = std::make_unique<Routing>();   // FM: a voice that needs no sample
    for (int i = 0; i < 3; ++i)
        set_instrument_type(static_cast<AudioEngine*>(nullptr), p, i, InstrumentType::FM, false, *routing);
    const std::string plain = r.render(p);
    CHECK(audible(plain));

    Project off = rig(p, {0, 1, 2});
    off.midiFeel.jitter = 100;
    off.midiFeel.on = false;
    CHECK(r.render(off) == plain);

    Project on = off;
    on.midiFeel.on = true;
    const std::string felt = r.render(on);
    CHECK(audible(felt) && felt != plain);
    CHECK(r.render(on) == felt);
    on.midiFeel.seed = 9;
    CHECK(r.render(on) != felt);
}

int main() {
    test_queue_order();
    test_running_status();
    test_hops();
    test_response_and_unpatched();
    test_seed();
    test_no_drift();
    test_chord_and_note_off();
    test_live_equals_render();
    test_measure();
    test_save_load();
    test_render();
    std::puts("feel_test: OK");
    return 0;
}
