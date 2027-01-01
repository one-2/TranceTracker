// transport_test [out_dir] — START plays the song on from where it stopped (SETTINGS > PLAY FROM):
// the buttons, through the real mapper and dispatcher. With `out_dir`, PPM pictures of the row and
// its help.
#include <filesystem>
#include <memory>

#include "common.h"
#include "ui/button_mapper.h"
#include "ui/help_topic.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"

using namespace pt::ui;

static std::string g_dir;

// A song of four rows on two tracks; each row is a chain of two phrases.
struct App {
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    songcore::SongcoreHost       host{engine.get(), AudioEngine::SAMPLE_RATE};
    AppState                     s;
    StdFileSystem                fs{g_dir};
    std::unique_ptr<InputDispatcher> d;
    MapperState                  ms;
    ButtonMods                   held;
    uint64_t                     now = 100000;

    App() {
        host.new_project();
        s.project = &host.edit_project();
        s.caps    = PlatformCaps::android(true);
        d = std::make_unique<InputDispatcher>(s, host, fs);
        song();
    }

    songcore::Project& p() { return host.edit_project(); }

    void song() {
        p().tracks[0].chainRefs = {0, 0, 0, 0};
        p().tracks[1].chainRefs = {1, 1, 1, 1};
        p().chains[0].phraseRefs[0] = 0;
        p().chains[0].phraseRefs[1] = 0;
        p().chains[1].phraseRefs[0] = 1;   // one phrase a row: this track is at its own rows
    }

    void event(Button b, bool down) {
        bool* f = b == Button::SELECT ? &held.select : b == Button::L_SHIFT ? &held.l : nullptr;
        if (f) *f = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    void start() { event(Button::START, true); event(Button::START, false); }
    void select_start() {
        event(Button::SELECT, true);
        start();
        event(Button::SELECT, false);
    }

    // Audio until `track` is on this row, chain row and step, half a step in.
    void run_to(int track, int songRow, int chainRow, int step) {
        float out[512];
        for (int i = 0; i < 20000; ++i) {
            host.poll();
            const songcore::PlaybackPosition at = host.playheads(track);
            if (at.songRow == songRow && at.chainRow == chainRow && at.phraseStep == step) {
                for (int b = 0; b < 8; ++b) engine->processLiveBlock(out, 256, 2, AudioEngine::SAMPLE_RATE);
                CHECK(host.playheads(track).phraseStep == step);
                return;
            }
            engine->processLiveBlock(out, 256, 2, AudioEngine::SAMPLE_RATE);
        }
        CHECK(!"the place was never reached");
    }

    // Where `track` starts to play.
    songcore::PlaybackPosition first(int track) {
        float out[512];
        host.poll();
        engine->processLiveBlock(out, 256, 2, AudioEngine::SAMPLE_RATE);
        return host.playheads(track);
    }
};

static void expect_at(App& a, int track, int songRow, int chainRow, int step) {
    const songcore::PlaybackPosition at = a.first(track);
    if (at.songRow != songRow || at.chainRow != chainRow || at.phraseStep != step)
        std::fprintf(stderr, "track %d at %d/%d/%d, want %d/%d/%d\n", track, at.songRow, at.chainRow,
                     at.phraseStep, songRow, chainRow, step);
    CHECK(at.songRow == songRow && at.chainRow == chainRow && at.phraseStep == step);
}

// Row 2, second phrase, step 5 on track 1. Track 2 has one phrase a row, so it is on another row.
static void stop_mid_song(App& a, int& row2) {
    a.start();
    CHECK(a.host.playing_song());
    a.run_to(0, 2, 1, 5);
    row2 = a.host.playheads(1).songRow;
    a.start();
    CHECK(!a.host.is_playing());
}

static void resume() {
    App a;
    CHECK(a.s.settings.resumePlay);   // the default
    int row2 = -1;
    stop_mid_song(a, row2);
    a.start();
    CHECK(a.host.playing_song());
    expect_at(a, 0, 2, 1, 5);
    expect_at(a, 1, row2, 0, 5);
    // …and it goes on: the next phrase of row 3, then a second stop resumes there.
    a.run_to(0, 3, 0, 2);
    a.start();
    a.start();
    expect_at(a, 0, 3, 0, 2);
    a.start();
    // The screens with no song cursor resume too.
    a.s.currentScreen = ScreenType::MIXER;
    a.start();
    expect_at(a, 0, 3, 0, 2);
}

static void cursor_moved() {
    App a;
    int row2 = -1;
    stop_mid_song(a, row2);
    a.s.songCursor.row = 1;
    a.start();
    expect_at(a, 0, 1, 0, 0);
    expect_at(a, 1, 1, 0, 0);
    a.start();
    // Moved during playback, before the stop: not a choice made after it.
    App b;
    b.start();
    b.s.songCursor.row = 3;
    b.run_to(0, 1, 0, 7);
    b.start();
    b.start();
    expect_at(b, 0, 1, 0, 7);
}

static void from_00() {
    App a;
    int row2 = -1;
    stop_mid_song(a, row2);
    a.select_start();
    expect_at(a, 0, 0, 0, 0);
    a.run_to(0, 1, 0, 3);
    a.select_start();   // while it plays
    expect_at(a, 0, 0, 0, 0);
    // LIVE launches by hand: nothing.
    a.start();
    a.host.set_live_mode(true);
    a.select_start();
    CHECK(!a.host.is_playing());
}

static void other_loops_and_songs() {
    App a;
    int row2 = -1;
    stop_mid_song(a, row2);
    // A phrase loop in between leaves the song's place alone.
    a.s.currentScreen = ScreenType::PHRASE;
    a.start();
    CHECK(a.host.is_playing() && !a.host.playing_song());
    a.start();
    a.s.currentScreen = ScreenType::SONG;
    a.start();
    expect_at(a, 0, 2, 1, 5);
    a.start();

    // A new song starts at its start, even one with the same rows.
    a.host.new_project();
    a.song();
    a.start();
    expect_at(a, 0, 0, 0, 0);
    a.start();

    // A loaded one too.
    App b;
    stop_mid_song(b, row2);
    const std::string path = g_dir + "/song.ptp";
    const std::string blob = songcore::serialize_project(b.p());
    CHECK(b.fs.write_file(path, blob));
    CHECK(b.host.load_project_file(path, g_dir));
    b.start();
    expect_at(b, 0, 0, 0, 0);
}

static void edits() {
    {   // The chain row is gone: the chain's next one, or its first, from the top of the phrase.
        App a;
        int row2 = -1;
        stop_mid_song(a, row2);
        a.p().chains[0].phraseRefs[1] = -1;
        a.start();
        expect_at(a, 0, 2, 0, 0);
    }
    {   // One track's cell is gone: the others go on.
        App a;
        int row2 = -1;
        stop_mid_song(a, row2);
        a.p().tracks[0].chainRefs = {0};
        a.start();
        expect_at(a, 1, row2, 0, 5);
    }
    {   // The whole place is gone: as from the cursor.
        App a;
        a.start();
        a.run_to(0, 2, 0, 4);
        a.start();
        a.p().tracks[0].chainRefs = {0};
        a.p().tracks[1].chainRefs = {};   // one phrase a row, it had come round to row 1
        a.start();
        expect_at(a, 0, 0, 0, 0);
    }
}

static void off() {
    App a;
    a.s.settings.resumePlay = false;
    int row2 = -1;
    stop_mid_song(a, row2);
    a.start();
    expect_at(a, 0, 0, 0, 0);
    a.start();
    a.s.songCursor.row = 2;
    a.start();
    expect_at(a, 0, 2, 0, 0);
}

static void settings_row(const char* out) {
    App a;
    a.s.currentScreen  = ScreenType::SETTINGS;
    a.s.settingsCursor = {static_cast<int>(SettingsRow::PLAY_FROM), 1};
    CHECK(help_topic(a.s) == HelpTopic::SET_PLAY_FROM);
    const auto press = [&](Button b) {
        a.held.a = true;
        a.event(Button::A, true);
        a.event(b, true);
        a.event(b, false);
        a.held.a = false;
        a.event(Button::A, false);
    };
    press(Button::DPAD_RIGHT);
    CHECK(!a.s.settings.resumePlay);
    CHECK(save_settings(a.fs, a.s.settings, a.s.theme));
    SettingsValues read;
    Theme          theme;
    CHECK(load_settings(a.fs, read, theme) && !read.resumePlay);
    press(Button::DPAD_RIGHT);
    CHECK(a.s.settings.resumePlay);

    if (!out) return;
    TrackerLayout       layout;
    Canvas              canvas;
    const auto          shot = [&](const std::string& name) {
        canvas.begin_frame(0);
        layout.draw(canvas, a.s);
        std::ofstream f(std::string(out) + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << DESIGN_W << " " << DESIGN_H << "\n255\n";
        const auto* px = canvas.pixels();
        for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
            const char rgb[3] = {static_cast<char>(px[i] >> 16), static_cast<char>(px[i] >> 8),
                                 static_cast<char>(px[i])};
            f.write(rgb, 3);
        }
    };
    shot("settings-play-from");
    a.s.helpFull = true;
    shot("help-play-from");
    a.s.currentScreen = ScreenType::SONG;
    shot("help-song-cell");
}

int main(int argc, char** argv) {
    g_dir = (std::filesystem::temp_directory_path() / "pt_transport_test").string();
    std::filesystem::remove_all(g_dir);
    std::filesystem::create_directories(g_dir);
    resume();
    cursor_moved();
    from_00();
    other_loops_and_songs();
    edits();
    off();
    settings_row(argc > 1 ? argv[1] : nullptr);
    std::filesystem::remove_all(g_dir);
    std::puts("transport_test: ok");
    return 0;
}
