#pragma once

// The FACTORY folders: the ready-made FM patches (native/presets/fm/), carried inside the app and shown as
// read-only folders at the top of `<FM>/6OP`, `4OP` and `2OP`.
// A path there is `factory:FM/6OP/…` — the same on every device, so a song finds its patch on any of them.
// The demo song is here too, as `factory:DEMO.ptp`: PROJECT's LOAD shows it when it cannot list the
// installed file (Android with no folder chosen, or a folder that lists empty).

#include <string>
#include <vector>

#include "ui/filesystem.h"

namespace pt::ui {

inline constexpr const char* FACTORY_FOLDER_NAME = "FACTORY";
inline constexpr const char* DEMO_FILE_NAME      = "DEMO.ptp";

// A FACTORY path as the user sees it: `<FM>/6OP/FACTORY/…`. Any other path as it is.
std::string factory_shown_path(FileSystem& fs, const std::string& path);

// The user's files with the FACTORY folders among them; every write into those is refused.
class FactoryFileSystem final : public FileSystem {
  public:
    explicit FactoryFileSystem(FileSystem& inner) : fs_(inner) {}

    // The demo the app carries, and the file the shell installed it as ("" = none).
    void set_demo(std::string song, std::string installed) {
        demo_          = std::move(song);
        demoInstalled_ = std::move(installed);
    }
    // The folder PROJECT's LOAD starts in ("" = another browser). Its listing gets the app's demo, unless
    // the installed file is in it.
    void show_demo_in(std::string folder) { demoFolder_ = std::move(folder); }

    std::string projects_directory() override    { return fs_.projects_directory(); }
    std::string samples_directory() override     { return fs_.samples_directory(); }
    std::string renders_directory() override     { return fs_.renders_directory(); }
    std::string resampled_directory() override   { return fs_.resampled_directory(); }
    std::string instruments_directory() override { return fs_.instruments_directory(); }
    std::string soundfonts_directory() override  { return fs_.soundfonts_directory(); }
    std::string themes_directory() override      { return fs_.themes_directory(); }
    std::string scales_directory() override      { return fs_.scales_directory(); }
    std::string grooves_directory() override     { return fs_.grooves_directory(); }
    std::string reverbs_directory() override     { return fs_.reverbs_directory(); }
    std::string delays_directory() override      { return fs_.delays_directory(); }
    std::string songs_directory() override       { return fs_.songs_directory(); }
    std::string fm_directory() override          { return fs_.fm_directory(); }

    std::string template_project_path() override { return fs_.template_project_path(); }
    std::string settings_path() override         { return fs_.settings_path(); }
    std::string config_path() override           { return fs_.config_path(); }
    std::string autosave_file_path() override    { return fs_.autosave_file_path(); }

    bool read_file(const std::string& path, std::string& out) override;
    std::vector<FileInfo> list_files(const std::string& directory) override;
    bool file_exists(const std::string& path) override;
    bool is_directory(const std::string& path) override;
    std::string parent_path(const std::string& path) override;

    // ⚠️ These have a default in the base: one left out here would silently do nothing.
    void forget_listing(const std::string& directory) override { fs_.forget_listing(directory); }
    bool activate(const std::string& path) override            { return fs_.activate(path); }
    bool set_home_directory(const std::string& path) override  { return fs_.set_home_directory(path); }
    bool revoke_access(const std::string& path) override       { return fs_.revoke_access(path); }

    bool write_file(const std::string& path, const std::string& content) override {
        return !is_factory_path(path) && fs_.write_file(path, content);
    }
    bool write_bytes(const std::string& path, const void* data, size_t len) override {
        return !is_factory_path(path) && fs_.write_bytes(path, data, len);
    }
    bool delete_path(const std::string& path) override {
        return !is_factory_path(path) && fs_.delete_path(path);
    }
    bool rename_file(const std::string& path, const std::string& new_base_name) override {
        return !is_factory_path(path) && fs_.rename_file(path, new_base_name);
    }
    std::string create_folder(const std::string& parent, const std::string& folder_name) override {
        return is_factory_path(parent) ? std::string() : fs_.create_folder(parent, folder_name);
    }
    std::string make_app_folder(const std::string& sub) override { return fs_.make_app_folder(sub); }
    bool move_file(const std::string& from, const std::string& to) override {
        return !is_factory_path(from) && !is_factory_path(to) && fs_.move_file(from, to);
    }
    bool copy_file(const std::string& from, const std::string& to) override {
        return !is_factory_path(from) && !is_factory_path(to) && fs_.copy_file(from, to);
    }

  private:
    FileSystem& fs_;
    std::string demo_, demoInstalled_, demoFolder_;
};

}  // namespace pt::ui
