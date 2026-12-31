// sounds_test <sounds dir> — the factory sounds reach the user's folders (shell/factory-sounds.h) without
// writing over a file, the LOAD browser lists them, and a new SoundFont instrument can load the SoundFont.
#include "common.h"

#include <filesystem>

#include "factory-sounds.h"
#include "ui/button_mapper.h"
#include "ui/input_dispatcher.h"
#include "ui/modules/file_browser.h"
#include "ui/std_filesystem.h"

namespace fs = std::filesystem;
using namespace pt::ui;

namespace {

// Android with no folder chosen: every folder answers the same place.
struct NoFolder final : StdFileSystem {
    using StdFileSystem::StdFileSystem;
    std::string samples_directory() override    { return "pt://roots"; }
    std::string soundfonts_directory() override { return "pt://roots"; }
};

bool lists(FileSystem& files, const std::string& folder, const std::vector<std::string>& extensions,
           const std::string& name) {
    FileBrowserState browser;
    browser.fileExtensions = extensions;
    navigate_to_folder(browser, files, folder);
    for (const BrowserItem& item : browser.items)
        if (item.displayName == name) return true;
    return false;
}

// The INSTRUMENT screen with the cursor on TYPE, driven by the buttons.
struct Screen {
    Rig             rig;
    AppState        s;
    StdFileSystem&  files;
    std::unique_ptr<InputDispatcher> d;
    MapperState     ms;
    ButtonMods      held;
    uint64_t        now = 100000;

    explicit Screen(StdFileSystem& f) : files(f) {
        rig.host.new_project();
        s.project       = &rig.host.edit_project();
        s.currentScreen = ScreenType::INSTRUMENT;
        d = std::make_unique<InputDispatcher>(s, rig.host, files);
    }
    void event(Button b, bool down) {
        if (b == Button::A) held.a = down;
        now += 20;
        d->set_now(static_cast<long long>(now));
        handle_button(ButtonEvent{b, down ? ButtonAction::PRESSED : ButtonAction::RELEASED, held}, *d, ms, now);
    }
    // A + a direction: the next or the previous TYPE.
    void type(Button direction) {
        now += 1000;
        event(Button::A, true);
        event(direction, true);
        event(direction, false);
        event(Button::A, false);
    }
    songcore::Instrument& ins() { return rig.host.edit_project().instruments[0]; }
};

// A new SOUNDFONT instrument starts with the factory SoundFont; without the file it stays empty.
void new_soundfont_instrument(StdFileSystem& files) {
    using Type = songcore::InstrumentType;
    const std::string factory = files.soundfonts_directory() + "/Factory.sf2";

    Screen a(files);
    a.type(Button::DPAD_RIGHT);
    CHECK(a.ins().instrumentType == Type::SOUNDFONT);
    CHECK(a.ins().soundfontPath == factory && a.ins().sfBank == 0 && a.ins().sfPreset == 0);
    CHECK(a.ins().name == "Factory");
    a.rig.host.push_params();
    a.rig.host.edit_project().tracks[0].chainRefs = {0};
    a.rig.host.edit_project().chains[0].phraseRefs[0] = 0;
    a.rig.host.edit_project().phrases[0].steps[0].note = songcore::Note{0, 4};
    CHECK(a.rig.host.render_song_to_wav("sounds_new.wav", songcore::RenderOptions{}).ok);
    CHECK(audible(read_file("sounds_new.wav")));
    std::remove("sounds_new.wav");

    // Walking the TYPE list goes on past it, with no dialog, and leaves nothing behind.
    a.type(Button::DPAD_RIGHT);
    CHECK(!a.s.confirm.is_open() && a.ins().instrumentType != Type::SOUNDFONT);
    CHECK(!a.ins().soundfontPath.has_value() && a.ins().name != "Factory");
    a.type(Button::DPAD_LEFT);
    CHECK(a.ins().soundfontPath == factory);
    // A chosen patch is a setting: TYPE asks first.
    a.ins().sfPreset = 46;
    a.type(Button::DPAD_RIGHT);
    CHECK(a.s.confirm.is_open() && a.ins().instrumentType == Type::SOUNDFONT && a.ins().sfPreset == 46);

    // A song that has a SOUNDFONT instrument without a file is written back as it was.
    songcore::Project old = songcore::make_default_project();
    old.instruments[0].instrumentType = Type::SOUNDFONT;
    Screen b(files);
    b.rig.load(old);
    b.s.project = &b.rig.host.edit_project();
    const std::string before = songcore::serialize_project(b.rig.host.project());
    CHECK(b.rig.host.load_media(files.parent_path(files.samples_directory())).failed == 0);
    CHECK(!b.ins().soundfontPath.has_value());
    CHECK(songcore::serialize_project(b.rig.host.project()) == before);

    CHECK(files.rename_file(factory, "Away"));
    Screen c(files);
    c.type(Button::DPAD_RIGHT);
    CHECK(c.ins().instrumentType == Type::SOUNDFONT && !c.ins().soundfontPath.has_value());
    CHECK(files.rename_file(files.soundfonts_directory() + "/Away.sf2", "Factory"));
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string source = argv[1];
    const auto read = [&source](const std::string& path, std::string& bytes) {
        if (!fs::is_regular_file(source + "/" + path)) return false;
        bytes = read_file(source + "/" + path);
        return true;
    };

    fs::remove_all("sounds_test_home");
    StdFileSystem files("sounds_test_home");

    // A file of the user's own where a factory sound goes.
    const std::string mine = "sounds_test_home/Samples/Factory/Kicks/bd_haus.flac";
    CHECK(files.write_file(mine, "mine"));

    std::string list;
    CHECK(read("SOURCES.tsv", list));
    int listed = 0;
    for (size_t at = 0, end = 0; at < list.size(); at = end + 1) {
        end = list.find('\n', at);
        if (list[at] != '#') ++listed;
    }

    CHECK(ptshell::install_factory_sounds(files, read) == listed - 1);
    CHECK(read_file(mine) == "mine");
    CHECK(read_file("sounds_test_home/Soundfonts/Factory.sf2") == read_file(source + "/Soundfonts/Factory.sf2"));

    // Once: a sound the user deletes stays deleted, until the list's copy is gone.
    const std::string deleted = "sounds_test_home/Samples/Factory/Kicks/bd_klub.flac";
    CHECK(files.delete_path(deleted));
    CHECK(ptshell::install_factory_sounds(files, read) == 0);
    CHECK(!files.file_exists(deleted));
    CHECK(files.delete_path(std::string("sounds_test_home/") + ptshell::FACTORY_STAMP));
    CHECK(ptshell::install_factory_sounds(files, read) == 1);
    CHECK(files.file_exists(deleted));

    // An app update changes the list: its new file is copied, a deleted one stays deleted. A file that
    // fails to copy is tried again, and nothing else with it.
    CHECK(files.delete_path(deleted));
    const std::string added  = "sounds_test_home/Samples/Factory/Kicks/added.wav";
    const std::string broken = "sounds_test_home/Samples/Factory/Kicks/later.wav";
    const std::string newer  = list + "Samples/Factory/Kicks/added.wav\t-\nSamples/Factory/Kicks/later.wav\t-\n";
    bool cardFull = true;
    const auto update = [&](const std::string& path, std::string& bytes) {
        if (path == "SOURCES.tsv") { bytes = newer; return true; }
        if (path == "Samples/Factory/Kicks/added.wav") { bytes = "new"; return true; }
        if (path == "Samples/Factory/Kicks/later.wav") { bytes = "later"; return !cardFull; }
        return read(path, bytes);
    };
    CHECK(ptshell::install_factory_sounds(files, update) == 1);
    CHECK(files.file_exists(added) && !files.file_exists(broken) && !files.file_exists(deleted));
    CHECK(files.delete_path(added));
    cardFull = false;
    CHECK(ptshell::install_factory_sounds(files, update) == 1);
    CHECK(files.file_exists(broken) && !files.file_exists(added) && !files.file_exists(deleted));
    CHECK(ptshell::install_factory_sounds(files, update) == 0);
    // Without the copy of the list, everything comes back.
    CHECK(files.delete_path(std::string("sounds_test_home/") + ptshell::FACTORY_STAMP));
    CHECK(ptshell::install_factory_sounds(files, update) == 2);
    CHECK(files.file_exists(added) && files.file_exists(deleted));

    // No folder, or a package without sounds: nothing happens.
    NoFolder none("sounds_test_none");
    CHECK(ptshell::install_factory_sounds(none, read) == 0);
    CHECK(ptshell::install_factory_sounds(files, [](const std::string&, std::string&) { return false; }) == 0);

    // LOAD: INSTRUMENT opens these two folders with these extensions.
    CHECK(lists(files, files.samples_directory(), sample_extensions(), "[Factory]"));
    CHECK(lists(files, files.samples_directory() + "/Factory/Kicks", sample_extensions(), "bd_klub"));
    CHECK(lists(files, files.soundfonts_directory(), soundfont_extensions(), "Factory"));

    // The SoundFont loads, and every one of its presets sounds.
    for (int preset : {0, 46, 48, 60, 73}) {
        Rig rig;
        songcore::Project p = songcore::make_default_project();
        songcore::Instrument& ins = p.instruments[0];
        ins.instrumentType = songcore::InstrumentType::SOUNDFONT;
        ins.soundfontPath  = "Soundfonts/Factory.sf2";
        ins.sfPreset       = preset;
        p.tracks[0].chainRefs = {0};
        p.chains[0].phraseRefs[0] = 0;
        p.phrases[0].steps[0].note = songcore::Note{0, 4};
        rig.host.set_app_root("sounds_test_home");
        CHECK(rig.host.push_project(songcore::serialize_project(p)));
        CHECK(rig.host.load_media("sounds_test_home").failed == 0);
        rig.host.push_params();
        CHECK(rig.host.render_song_to_wav("sounds_test.wav", songcore::RenderOptions{}).ok);
        CHECK(audible(read_file("sounds_test.wav")));
    }

    new_soundfont_instrument(files);

    std::remove("sounds_test.wav");
    fs::remove_all("sounds_test_home");
    std::printf("sounds_test: ok (%d files)\n", listed);
    return 0;
}
