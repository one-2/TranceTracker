// perf_test [screenshot dir] — the performance log and LOAD VIEW (docs/perf-log.md): the record's
// format, that nothing personal gets into it, the size bound, batch and delete, the setting, and the
// desktop's sender against a server on 127.0.0.1. With a directory, it also writes the screens as PPMs.
#include "common.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <set>
#include <thread>

#include "perf-http.h"
#include "tabletop/perf_counts.h"
#include "ui/input_dispatcher.h"
#include "ui/layout.h"
#include "ui/perf_log.h"
#include "ui/settings_store.h"
#include "ui/std_filesystem.h"
#include "vendor/nlohmann/json.hpp"

using namespace pt::ui;
using nlohmann::json;

namespace {

std::string shots;

void shot(const AppState& state, const std::string& name) {
    if (shots.empty()) return;
    TrackerLayout layout;
    auto c = std::make_unique<Canvas>();
    layout.draw(*c, state);
    std::ofstream f(shots + "/" + name + ".ppm", std::ios::binary);
    f << "P6 " << DESIGN_W << " " << DESIGN_H << " 255\n";
    for (int i = 0; i < DESIGN_W * DESIGN_H; ++i) {
        const uint32_t p = c->pixels()[i];
        f.put(static_cast<char>(p >> 16)).put(static_cast<char>(p >> 8)).put(static_cast<char>(p));
    }
}

struct FakeSender : PerfSender {
    std::vector<std::pair<std::string, std::string>> posts;
    int answer = 0;
    void post(const std::string& url, const std::string& body) override { posts.emplace_back(url, body); }
    int  result() override { return answer; }
};

std::vector<std::string> split(const std::string& text) {
    std::vector<std::string> out;
    for (size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1)
        out.push_back(text.substr(at, end - at));
    return out;
}

std::string line_of(int n, size_t length = 400) {
    std::string s = "{\"n\":" + std::to_string(n) + ",\"pad\":\"";
    return s + std::string(length - s.size() - 2, 'x') + "\"}";
}

const std::set<std::string> FIELDS = {
    "v",     "time",     "build",  "platform", "device",          "cpus",           "rate",   "frames",
    "blocks", "load_median", "load_worst", "late", "xruns",       "voices",         "buses",  "drawn",
    "frame_median_ms", "frame_worst_ms", "screen", "tabletop"};

void test_window() {
    PerfWindow            w;
    std::vector<uint32_t> bins(PERF_LOAD_BINS, 0);
    CHECK(w.load_median() == 0.0 && w.blocks() == 0);
    bins[100] = 3;    // 10.0 %
    bins[200] = 1;
    bins[900] = 1;
    w.add_load(bins.data(), 900);
    CHECK(w.blocks() == 5 && w.load_median() == 10.0 && w.load_worst() == 90.0);
    for (const float ms : {4.0f, 1.0f, 2.0f}) w.add_frame(ms);
    CHECK(w.frame_median() == 2.0 && w.frame_worst() == 4.0);
    w.reset();
    CHECK(w.blocks() == 0 && w.frame_worst() == 0.0);
}

void test_record() {
    PerfRecord r;
    r.unixTime = 0;
    r.build    = "abc1234";
    r.platform = "linux";
    r.device   = "Pixel 8 Pro";
    r.cpus = 9, r.rate = 48000, r.frames = 192, r.blocks = 10, r.loadMedian = 12.34, r.loadWorst = 40;
    r.voices = 3, r.drawn = 2, r.frameMedian = 1.5, r.frameWorst = 2.25;
    r.screen   = "PHRASE";
    r.tabletop = {{"BOOM", 1}, {"ACID", 2}};
    const std::string line = perf_record_json(r);
    CHECK(line.find('\n') == std::string::npos && line.size() < PERF_LINE_MAX);
    const json j = json::parse(line);
    std::set<std::string> keys;
    for (const auto& [k, v] : j.items()) keys.insert(k);
    CHECK(keys == FIELDS);
    CHECK(j["time"] == "1970-01-01T00:00:00Z" && j["load_median"] == 12.3 && j["xruns"].is_null());
    CHECK(j["tabletop"]["ACID"] == 2 && j["device"] == "Pixel 8 Pro");

    r.blocks = 0;
    r.drawn  = 0;
    const json empty = json::parse(perf_record_json(r));
    CHECK(empty["load_median"].is_null() && empty["frame_worst_ms"].is_null());

    // A string keeps no path, address or mail: the marks they need are dropped.
    r.device = "/home/ann@host:8080\"\n" + std::string(200, 'a');
    const std::string cleaned = json::parse(perf_record_json(r))["device"];
    CHECK(cleaned.find_first_of("/@:\"\n\\") == std::string::npos && cleaned.size() <= 40);
    CHECK(perf_clean("\xff\xfe") == "unknown");
}

// A song full of names: none of them reaches a record.
void test_nothing_personal() {
    Rig               rig;
    auto              state = std::make_unique<AppState>();
    songcore::Project& p    = rig.host.edit_project();
    state->project          = &p;
    p.name                  = "SECRETSONG";
    for (auto& i : p.instruments) i.name = "SECRETNAME";
    p.instruments[0].sampleFilePath = "/home/SECRETUSER/SECRETFOLDER/SECRETFILE.wav";
    state->statusMessage        = "SECRETSTATUS";
    state->currentScreen        = ScreenType::PHRASE;
    p.tabletop.present          = true;
    for (const char* type : {"SECRETTYPE", "ACID", "ACID", "CRATE", "BOOM"}) {
        songcore::TableDevice d;
        d.type = type;
        p.tabletop.devices.push_back(d);
    }
    p.fxSlots[songcore::BUS_EXTRA_FIRST].type = songcore::BUS_REVERB;

    PerfInfo info;
    info.build = "abc", info.platform = "linux", info.device = "board";
    info.tabletopCounts = pt::tabletop::perf_counts;
    PerfMonitor m(info);
    PerfNow     now;
    now.rate = 44100;
    m.tick(now, *state);
    now.ms = PERF_RECORD_MS;
    m.tick(now, *state);
    CHECK(m.log().count() == 1);
    uint64_t          end  = 0;
    const std::string body = m.log().batch(end);
    CHECK(body.find("SECRET") == std::string::npos && body.find('/') == std::string::npos);
    const json j = json::parse(split(body)[0]);
    CHECK(j["screen"] == "PHRASE" && j["buses"] == 1);
    CHECK(j["tabletop"] == json({{"BOOM", 1}, {"ACID", 2}, {"CRATE", 1}}));
    std::set<std::string> keys;
    for (const auto& [k, v] : j.items()) keys.insert(k);
    CHECK(keys == FIELDS);

    // The open popup's table is the one counted, and names the screen.
    state->tabletop.open                = true;
    state->tabletop.rig.count           = 1;
    state->tabletop.rig.device[0].kind  = pt::tabletop::DeviceKind::MONO;
    CHECK(perf_screen_name(*state) == "TABLETOP");
    CHECK(pt::tabletop::perf_counts(*state) == (std::vector<std::pair<std::string, int>>{{"MONO", 1}}));

    // With no callback a record lists no device.
    info.tabletopCounts = nullptr;
    PerfMonitor none(info);
    now.ms = 0;
    none.tick(now, *state);
    now.ms = PERF_RECORD_MS;
    none.tick(now, *state);
    CHECK(json::parse(split(none.log().batch(end))[0])["tabletop"] == json::object());
}

void test_bound() {
    const std::string path = "perf_test_bound.jsonl";
    std::remove(path.c_str());
    PerfLog log;
    log.open(path);
    for (int i = 0; i < 5000; ++i) {
        log.add(line_of(i));
        CHECK(log.size() <= PERF_LOG_MAX);
        if (i % 7 == 0) log.flush();
    }
    log.flush();
    CHECK(std::filesystem::file_size(path) <= PERF_LOG_MAX);
    CHECK(std::filesystem::file_size(path) == log.size());
    // The newest stay.
    uint64_t end = 0;
    PerfLog  again;
    again.open(path);
    CHECK(again.count() == log.count());
    CHECK(read_file(path).find(line_of(4999)) != std::string::npos);
    CHECK(read_file(path).find(line_of(0)) == std::string::npos);
    CHECK(again.batch(end).size() <= PERF_BATCH_MAX);
    CHECK(again.batch(end).size() > PERF_BATCH_MAX - 500);
    log.add(std::string(PERF_LINE_MAX, 'x'));   // too long to be a record
    CHECK(log.count() == again.count());

    // A file that is too big, cut short or not ours is cleaned on reading.
    {
        std::ofstream f(path, std::ios::binary);
        f << "junk\n" << std::string(5000, '{') << "\n" << line_of(1) << "\n{\"cut";
    }
    again.open(path);
    CHECK(again.count() == 1 && read_file(path) == line_of(1) + "\n");
    std::remove(path.c_str());
}

void test_batch_and_delete() {
    const std::string path = "perf_test_batch.jsonl";
    std::remove(path.c_str());
    PerfLog log;
    log.open(path);
    for (int i = 0; i < 800; ++i) log.add(line_of(i));   // over one batch
    uint64_t          end  = 0;
    const std::string body = log.batch(end);
    const size_t      sent = split(body).size();
    CHECK(body.size() <= PERF_BATCH_MAX && sent < 800 && body.back() == '\n');
    CHECK(log.count() == 800);   // nothing goes until the server says so
    log.add(line_of(800));
    log.sent(end);
    CHECK(log.count() == 801 - sent);
    CHECK(split(log.batch(end))[0] == line_of(static_cast<int>(sent)));
    CHECK(std::filesystem::file_size(path) == log.size());
    PerfLog again;
    again.open(path);
    CHECK(again.count() == log.count());

    // The bound trimmed the batch's lines while it was on its way: only what is left of it goes.
    log.batch(end);
    for (int i = 0; i < 2000; ++i) log.add(line_of(10000 + i));
    const size_t before = log.count();
    log.sent(end);
    CHECK(log.count() == before);
    std::remove(path.c_str());
}

void run_to(PerfMonitor& m, PerfNow& now, const AppState& state, uint64_t ms) {
    while (now.ms < ms) {
        now.ms += 250;
        m.tick(now, state);
    }
}

void test_schedule_and_setting() {
    const std::string path = "perf_test_monitor.jsonl";
    std::remove(path.c_str());
    Rig  rig;
    auto state     = std::make_unique<AppState>();
    state->project = &rig.host.edit_project();
    CHECK(state->settings.perfLog && !state->settings.loadView);   // the defaults

    FakeSender sender;
    PerfInfo   info;
    info.url = "http://10.0.0.1:1/base/", info.path = path, info.sender = &sender;
    PerfMonitor m(info);
    PerfNow     now;
    m.tick(now, *state);   // the clock starts here
    run_to(m, now, *state, PERF_FIRST_SEND_MS - 250);
    CHECK(sender.posts.empty() && m.log().count() == 1);
    run_to(m, now, *state, PERF_FIRST_SEND_MS);
    CHECK(sender.posts.size() == 1 && sender.posts[0].first == "http://10.0.0.1:1/base/perf");
    CHECK(split(sender.posts[0].second).size() == 2);

    // Failed: kept, and sent again five minutes on.
    sender.answer = -1;
    run_to(m, now, *state, PERF_FIRST_SEND_MS + 250);
    CHECK(m.log().count() == 2);
    sender.answer = 0;
    run_to(m, now, *state, PERF_FIRST_SEND_MS + PERF_SEND_MS);
    CHECK(sender.posts.size() == 1);
    run_to(m, now, *state, PERF_FIRST_SEND_MS + PERF_SEND_MS + 250);
    CHECK(sender.posts.size() == 2);

    // Answered 2xx: what was sent is deleted, on the device too.
    const size_t sent = split(sender.posts[1].second).size();
    const size_t held = m.log().count();
    sender.answer     = 1;
    run_to(m, now, *state, now.ms + 250);
    CHECK(m.log().count() <= held - sent + 1);
    CHECK(read_file(path).find(split(sender.posts[1].second)[0]) == std::string::npos);

    // Off the screen and silent: no record.
    sender.answer = 0;
    const size_t n = m.log().count();
    now.idle = true;
    run_to(m, now, *state, now.ms + 2 * PERF_RECORD_MS);
    CHECK(m.log().count() == n);
    now.idle = false;

    // Off: nothing kept, nothing recorded, nothing sent.
    run_to(m, now, *state, now.ms + 2 * PERF_RECORD_MS);
    CHECK(!m.log().empty());
    now.logOn          = false;
    const size_t posts = sender.posts.size();
    sender.answer      = 1;
    run_to(m, now, *state, now.ms + 3 * PERF_SEND_MS);
    CHECK(m.log().empty() && !std::filesystem::exists(path));
    CHECK(sender.posts.size() == posts);
    CHECK(!m.view_line(0).empty());   // LOAD VIEW works without the log

    now.logOn = true;
    run_to(m, now, *state, now.ms + PERF_RECORD_MS + 250);
    CHECK(m.log().count() >= 1 || sender.posts.size() > posts);

    // Off at the start: an earlier session's records go.
    {
        std::ofstream f(path);
        f << line_of(1) << "\n";
    }
    PerfMonitor off(info);
    PerfNow     o;
    o.logOn = false;
    off.tick(o, *state);
    CHECK(!std::filesystem::exists(path));

    // No address: the records stay.
    info.url.clear();
    FakeSender silent;
    info.sender = &silent;
    PerfMonitor quiet(info);
    PerfNow     q;
    quiet.tick(q, *state);
    run_to(quiet, q, *state, 3 * PERF_SEND_MS);
    CHECK(silent.posts.empty() && quiet.log().count() > 10);
    std::remove(path.c_str());
}

void test_engine() {
    Rig rig;
    std::vector<uint32_t> bins(AudioEngine::LOAD_BINS, 7);
    int   worst = -1;
    float out[512 * 2];
    for (int i = 0; i < 20; ++i) rig.engine->processLiveBlock(out, 512, 2, 44100.0f);
    rig.engine->takeLoads(bins.data(), worst);
    uint32_t n = 0;
    for (const uint32_t b : bins) n += b;
    CHECK(n == 20 && worst >= 0 && rig.engine->getActiveVoices() == 0);
    rig.engine->takeLoads(bins.data(), worst);
    for (const uint32_t b : bins) CHECK(b == 0);
    CHECK(worst == 0);
}

// The setting and the view, by the buttons.
void test_buttons() {
    std::filesystem::remove_all("perf_test_home");
    StdFileSystem files("perf_test_home");
    Rig  rig;
    auto state     = std::make_unique<AppState>();
    state->project = &rig.host.edit_project();
    state->caps    = PlatformCaps::sdl(false);
    InputDispatcher dispatch(*state, rig.host, files);

    state->currentScreen         = ScreenType::SETTINGS;
    state->settingsCursor.row    = static_cast<int>(SettingsRow::PERF_LOG);
    state->settingsCursor.column = 1;
    shot(*state, "settings-perf-log");
    state->helpFull = true;
    shot(*state, "help-perf-log");
    state->helpFull = false;
    dispatch.on_a_left();
    CHECK(!state->settings.perfLog);
    dispatch.on_dpad_down();
    CHECK(state->settingsCursor.row == static_cast<int>(SettingsRow::LOAD_VIEW));
    dispatch.on_a_right();
    CHECK(state->settings.loadView);
    state->helpFull = true;
    shot(*state, "help-load-view");
    state->helpFull = false;

    CHECK(save_settings(files, state->settings, state->theme));
    SettingsValues loaded;
    Theme          theme = theme_classic();
    CHECK(load_settings(files, loaded, theme));
    CHECK(!loaded.perfLog && loaded.loadView);

    state->loadViewLines[0] = "LOAD 12/100% LATE 999 XRUN 999";
    state->loadViewLines[1] = "VOICE 16 BUS 6 DRAW 12.3/45.6MS";
    CHECK(state->loadViewLines[1].size() <= 36);   // the panel's width in characters
    for (const auto screen : {ScreenType::PHRASE, ScreenType::MIXER, ScreenType::SONG}) {
        state->currentScreen = screen;
        shot(*state, std::string("load-view-") + screen_label(screen));
    }
}

// The desktop's sender, over TCP on this machine only.
void test_http() {
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(server >= 0);
    sockaddr_in a{};
    a.sin_family      = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len     = sizeof(a);
    CHECK(bind(server, reinterpret_cast<sockaddr*>(&a), len) == 0 && listen(server, 4) == 0);
    CHECK(getsockname(server, reinterpret_cast<sockaddr*>(&a), &len) == 0);
    const std::string url = "http://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + "/perf";

    std::string body;
    for (int i = 0; i < 600; ++i) body += line_of(i) + "\n";

    const auto exchange = [&](const char* answer) {
        std::string request;
        std::thread serve([&] {
            const int fd = accept(server, nullptr, nullptr);
            char      buf[4096];
            for (;;) {
                const size_t head = request.find("\r\n\r\n");
                if (head != std::string::npos && request.size() - head - 4 >= body.size()) break;
                const ssize_t n = recv(fd, buf, sizeof(buf), 0);
                if (n <= 0) break;
                request.append(buf, static_cast<size_t>(n));
            }
            send(fd, answer, std::strlen(answer), 0);
            close(fd);
        });
        ptshell::HttpPerfSender sender;
        sender.post(url, body);
        int r;
        while ((r = sender.result()) == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        serve.join();
        CHECK(request.compare(0, 20, "POST /perf HTTP/1.1\r") == 0);
        CHECK(request.find("Content-Length: " + std::to_string(body.size())) != std::string::npos);
        CHECK(request.substr(request.find("\r\n\r\n") + 4) == body);
        return r;
    };
    CHECK(exchange("HTTP/1.1 204 No Content\r\n\r\n") == 1);
    CHECK(exchange("HTTP/1.1 500 Oops\r\n\r\n") == -1);
    CHECK(exchange("") == -1);
    close(server);

    ptshell::HttpPerfSender refused, tls;
    refused.post(url, "x\n");   // nothing listens now
    tls.post("https://127.0.0.1/perf", "x\n");
    while (refused.result() == 0 || tls.result() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(refused.result() == -1 && tls.result() == -1);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) shots = argv[1];
    test_window();
    test_record();
    test_nothing_personal();
    test_bound();
    test_batch_and_delete();
    test_schedule_and_setting();
    test_engine();
    test_buttons();
    test_http();
    std::filesystem::remove_all("perf_test_home");
    std::printf("perf_test ok\n");
}
