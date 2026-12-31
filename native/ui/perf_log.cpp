#include "ui/perf_log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "tabletop/rig.h"
#include "ui/app_state.h"
#include "vendor/nlohmann/json.hpp"

namespace pt::ui {

namespace {

double one_place(double v) { return std::round(v * 10.0) / 10.0; }

std::string utc_text(long long unixTime) {
    const std::time_t t = static_cast<std::time_t>(unixTime);
    char buf[32] = "";
    // Not reentrant, and only the loop's thread calls it.
    if (const std::tm* tm = std::gmtime(&t)) std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", tm);
    return buf;
}

// A counter that restarts with the stream: a lower reading is a new count.
long long grown(long long now, long long before) { return now >= before ? now - before : now; }

}  // namespace

// ─── A window ────────────────────────────────────────────────────────────────────────────────────

void PerfWindow::add_load(const uint32_t* from, int worstTenths) {
    for (int i = 0; i < PERF_LOAD_BINS; ++i) bins[static_cast<size_t>(i)] += from[i];
    worst = std::max(worst, worstTenths);
}

void PerfWindow::add_frame(float ms) {
    if (frameMs.size() < 4000) frameMs.push_back(ms);
}

void PerfWindow::reset() {
    std::fill(bins.begin(), bins.end(), 0u);
    frameMs.clear();
    worst = voices = 0;
}

uint32_t PerfWindow::blocks() const {
    uint32_t n = 0;
    for (const uint32_t b : bins) n += b;
    return n;
}

double PerfWindow::load_median() const {
    const uint32_t n = blocks();
    uint32_t seen = 0;
    for (int i = 0; n > 0 && i < PERF_LOAD_BINS; ++i) {
        seen += bins[static_cast<size_t>(i)];
        if (seen * 2ull >= n) return i / 10.0;
    }
    return 0.0;
}

double PerfWindow::frame_median() const {
    if (frameMs.empty()) return 0.0;
    std::vector<float> v = frameMs;
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>((v.size() - 1) / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

double PerfWindow::frame_worst() const {
    return frameMs.empty() ? 0.0 : *std::max_element(frameMs.begin(), frameMs.end());
}

// ─── A record ────────────────────────────────────────────────────────────────────────────────────

std::string perf_clean(const std::string& text) {
    std::string out;
    for (const char c : text) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == ' ' || c == '.' || c == '_' || c == '(' || c == ')' || c == '+' || c == '-';
        if (ok && out.size() < 40) out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? "unknown" : out;
}

std::string perf_record_json(const PerfRecord& r) {
    nlohmann::ordered_json j;
    j["v"]        = 1;
    j["time"]     = utc_text(r.unixTime);
    j["build"]    = perf_clean(r.build);
    j["platform"] = perf_clean(r.platform);
    j["device"]   = perf_clean(r.device);
    j["cpus"]     = r.cpus;
    j["rate"]     = r.rate;
    j["frames"]   = r.frames;
    j["blocks"]   = r.blocks;
    j["load_median"] = r.blocks ? nlohmann::ordered_json(one_place(r.loadMedian)) : nullptr;
    j["load_worst"]  = r.blocks ? nlohmann::ordered_json(one_place(r.loadWorst)) : nullptr;
    j["late"]     = r.late;
    j["xruns"]    = r.xruns >= 0 ? nlohmann::ordered_json(r.xruns) : nullptr;
    j["voices"]   = r.voices;
    j["buses"]    = r.buses;
    j["drawn"]    = r.drawn;
    j["frame_median_ms"] = r.drawn ? nlohmann::ordered_json(one_place(r.frameMedian)) : nullptr;
    j["frame_worst_ms"]  = r.drawn ? nlohmann::ordered_json(one_place(r.frameWorst)) : nullptr;
    j["screen"]   = perf_clean(r.screen);
    auto table = nlohmann::ordered_json::object();
    for (const auto& [kind, n] : r.tabletop) table[perf_clean(kind)] = n;
    j["tabletop"] = table;
    return j.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

std::string perf_screen_name(const AppState& s) {
    if (s.tabletop.open) return "TABLETOP";
    return screen_label(s.currentScreen);
}

std::vector<std::pair<std::string, int>> perf_tabletop_counts(const AppState& s) {
    namespace tt = pt::tabletop;
    int n[tt::KIND_COUNT] = {};
    if (s.tabletop.open) {
        for (int i = 0; i < s.tabletop.rig.count; ++i) ++n[static_cast<int>(s.tabletop.rig.device[i].kind)];
    } else if (s.project && s.project->tabletop.present) {
        // ⚠️ `type` is text from the file: only its match in KINDS is counted, never the text itself.
        for (const songcore::TableDevice& d : s.project->tabletop.devices)
            for (int k = 0; k < tt::KIND_COUNT; ++k)
                if (d.type == tt::stored_name(static_cast<tt::DeviceKind>(k))) {
                    ++n[k];
                    break;
                }
    }
    std::vector<std::pair<std::string, int>> out;
    for (int k = 0; k < tt::KIND_COUNT; ++k)
        if (n[k] > 0) out.emplace_back(tt::KINDS[k].name, n[k]);
    return out;
}

int perf_bus_count(const AppState& s) {
    int n = 0;
    for (int bus = 0; s.project && bus < songcore::BUS_COUNT; ++bus)
        if (bus != songcore::BUS_REV && bus != songcore::BUS_DEL && songcore::bus_exists(*s.project, bus)) ++n;
    return n;
}

// ─── The log ─────────────────────────────────────────────────────────────────────────────────────

void PerfLog::open(const std::string& path) {
    path_ = path;
    lines_.clear();
    bytes_ = unwritten_ = 0;
    first_ = 0;
    if (path_.empty()) return;
    std::FILE* f = std::fopen(path_.c_str(), "rb");
    if (!f) return;
    std::string line;
    bool        damaged = false, over = false;
    for (int c; (c = std::fgetc(f)) != EOF;) {
        if (c != '\n') {
            if (line.size() < PERF_LINE_MAX) line.push_back(static_cast<char>(c));
            else over = true;
            continue;
        }
        // A line cut by a kill, or anything that is not a record, is dropped.
        if (!over && line.size() > 1 && line.front() == '{' && line.back() == '}') {
            lines_.push_back(line);
            bytes_ += line.size() + 1;
        } else {
            damaged = true;
        }
        line.clear();
        over = false;
        damaged = trim() || damaged;
    }
    std::fclose(f);
    if (damaged || !line.empty()) rewrite();
}

// Down to three quarters, so a full file is not rewritten at every record.
bool PerfLog::trim() {
    if (bytes_ <= PERF_LOG_MAX) return false;
    while (!lines_.empty() && bytes_ > PERF_LOG_MAX / 4 * 3) {
        bytes_ -= lines_.front().size() + 1;
        lines_.pop_front();
        ++first_;
    }
    unwritten_ = std::min(unwritten_, lines_.size());
    return true;
}

void PerfLog::add(const std::string& line) {
    if (line.size() >= PERF_LINE_MAX || line.find('\n') != std::string::npos) return;
    lines_.push_back(line);
    bytes_ += line.size() + 1;
    ++unwritten_;
    if (trim()) rewrite();
}

void PerfLog::flush() {
    if (path_.empty() || unwritten_ == 0) return;
    std::FILE* f = std::fopen(path_.c_str(), "ab");
    if (!f) return;
    for (size_t i = lines_.size() - unwritten_; i < lines_.size(); ++i)
        std::fprintf(f, "%s\n", lines_[i].c_str());
    std::fclose(f);
    unwritten_ = 0;
}

void PerfLog::rewrite() {
    unwritten_ = 0;
    if (path_.empty()) return;
    if (lines_.empty()) {
        std::remove(path_.c_str());
        return;
    }
    // Through a second file, so a kill leaves the old one whole.
    const std::string next = path_ + ".new";
    std::FILE* f = std::fopen(next.c_str(), "wb");
    if (!f) return;
    for (const std::string& line : lines_) std::fprintf(f, "%s\n", line.c_str());
    if (std::fclose(f) != 0) return;
#ifdef _WIN32
    std::remove(path_.c_str());   // rename does not replace there
#endif
    std::rename(next.c_str(), path_.c_str());
}

void PerfLog::clear() {
    first_ += lines_.size();
    lines_.clear();
    bytes_ = 0;
    rewrite();
}

std::string PerfLog::batch(uint64_t& end) const {
    std::string body;
    end = first_;
    for (const std::string& line : lines_) {
        if (body.size() + line.size() + 1 > PERF_BATCH_MAX) break;
        body += line;
        body += '\n';
        ++end;
    }
    return body;
}

void PerfLog::sent(uint64_t end) {
    bool any = false;
    while (first_ < end && !lines_.empty()) {
        bytes_ -= lines_.front().size() + 1;
        lines_.pop_front();
        ++first_;
        any = true;
    }
    unwritten_ = std::min(unwritten_, lines_.size());
    if (any) rewrite();
}

// ─── The monitor ─────────────────────────────────────────────────────────────────────────────────

PerfMonitor::PerfMonitor(PerfInfo info) : info_(std::move(info)) {}

void PerfMonitor::add_load(const uint32_t* bins, int worstTenths) {
    view_.add_load(bins, worstTenths);
    record_.add_load(bins, worstTenths);
}

void PerfMonitor::add_frame(float ms) {
    view_.add_frame(ms);
    record_.add_frame(ms);
}

bool PerfMonitor::tick(const PerfNow& now, const AppState& state) {
    if (!started_) {
        started_ = true;
        viewAt_ = recordAt_ = flushAt_ = now.ms;
        sendAt_ = now.ms + PERF_FIRST_SEND_MS;
        viewLate_ = recordLate_ = now.late;
        viewXruns_ = recordXruns_ = now.xruns;
    }

    if (!opened_ || now.logOn != logOn_) {
        logOn_ = now.logOn;
        if (!opened_) log_.open(info_.path);
        opened_ = true;
        if (logOn_) {
            record_.reset();
            recordAt_ = now.ms;
            recordLate_ = now.late;
            recordXruns_ = now.xruns;
        } else {
            // Off: nothing stays on the device, a file from an earlier session included.
            log_.clear();
        }
    }

    view_.voices   = std::max(view_.voices, now.voices);
    record_.voices = std::max(record_.voices, now.voices);

    bool changed = false;
    if (now.ms - viewAt_ >= PERF_VIEW_MS) {
        char a[64], b[64];
        const long long xr = now.xruns < 0 ? -1 : grown(now.xruns, std::max(viewXruns_, 0ll));
        std::snprintf(a, sizeof(a), "LOAD %.0f/%.0f%% LATE %lld%s%s", view_.load_median(), view_.load_worst(),
                      grown(now.late, viewLate_), xr < 0 ? "" : " XRUN ",
                      xr < 0 ? "" : std::to_string(xr).c_str());
        std::snprintf(b, sizeof(b), "VOICE %d BUS %d DRAW %.1f/%.1fMS", view_.voices, perf_bus_count(state),
                      view_.frame_median(), view_.frame_worst());
        changed = viewLine_[0] != a || viewLine_[1] != b;
        viewLine_[0] = a;
        viewLine_[1] = b;
        view_.reset();
        viewAt_    = now.ms;
        viewLate_  = now.late;
        viewXruns_ = now.xruns;
    }

    if (logOn_ && now.ms - recordAt_ >= PERF_RECORD_MS) {
        if (!now.idle) {
            PerfRecord r;
            r.unixTime = now.unixTime;
            r.build    = info_.build;
            r.platform = info_.platform;
            r.device   = info_.device;
            r.cpus     = info_.cpus;
            r.rate     = now.rate;
            r.frames   = now.frames;
            r.blocks   = record_.blocks();
            r.loadMedian = record_.load_median();
            r.loadWorst  = record_.load_worst();
            r.late     = grown(now.late, recordLate_);
            r.xruns    = now.xruns < 0 ? -1 : grown(now.xruns, std::max(recordXruns_, 0ll));
            r.voices   = record_.voices;
            r.buses    = perf_bus_count(state);
            r.drawn    = record_.frameMs.size();
            r.frameMedian = record_.frame_median();
            r.frameWorst  = record_.frame_worst();
            r.screen   = perf_screen_name(state);
            r.tabletop = perf_tabletop_counts(state);
            log_.add(perf_record_json(r));
        }
        record_.reset();
        recordAt_    = now.ms;
        recordLate_  = now.late;
        recordXruns_ = now.xruns;
    }

    if (logOn_ && now.ms - flushAt_ >= info_.flushMs) {
        log_.flush();
        flushAt_ = now.ms;
    }

    send(now.ms);
    return changed;
}

void PerfMonitor::send(uint64_t ms) {
    if (inFlight_) {
        const int r = info_.sender->result();
        if (r == 0) return;
        inFlight_ = false;
        const bool full = flightSize_ + PERF_LINE_MAX > PERF_BATCH_MAX;
        if (r > 0) log_.sent(flightEnd_);   // after OFF, a no-op
        sendAt_ = ms + (r > 0 && full ? PERF_BACKLOG_MS : PERF_SEND_MS);
        return;
    }
    if (!logOn_ || !info_.sender || info_.url.empty() || ms < sendAt_) return;
    if (log_.empty()) return;
    std::string url = info_.url;
    while (!url.empty() && url.back() == '/') url.pop_back();
    const std::string body = log_.batch(flightEnd_);
    flightSize_ = body.size();
    inFlight_   = true;
    info_.sender->post(url + "/perf", body);
}

}  // namespace pt::ui
