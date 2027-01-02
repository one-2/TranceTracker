#pragma once

// The performance log and the load view's numbers (docs/perf-log.md). No window, no audio device, no
// socket: the shell feeds it numbers and hands it a sender.
// ⚠️ Nothing personal goes into a record: every string in it is from a fixed set in this code, or is
// the build commit, the platform and the device model. Never take a string from a song or a path.

#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace pt::ui {

struct AppState;

inline constexpr int    PERF_LOAD_BINS    = 2001;          // a callback's load, 0.1 % a bin; the last is 200 % and up
inline constexpr size_t PERF_LOG_MAX      = 512 * 1024;    // the records kept on the device
inline constexpr size_t PERF_BATCH_MAX    = 256 * 1024;    // one POST body
inline constexpr size_t PERF_LINE_MAX     = 1024;
inline constexpr uint64_t PERF_RECORD_MS  = 30 * 1000;     // a record covers this long
inline constexpr uint64_t PERF_VIEW_MS    = 1000;          // …and the load view this long
inline constexpr uint64_t PERF_SEND_MS    = 5 * 60 * 1000;
inline constexpr uint64_t PERF_FIRST_SEND_MS = 60 * 1000;  // a short session still sends
inline constexpr uint64_t PERF_BACKLOG_MS = 10 * 1000;     // a full batch went: the next one soon

// What one stretch of time saw: the audio callbacks' loads and the frames drawn.
struct PerfWindow {
    std::vector<uint32_t> bins = std::vector<uint32_t>(PERF_LOAD_BINS, 0);
    int                   worst  = 0;    // tenths of a percent
    std::vector<float>    frameMs;
    int                   voices = 0;    // the most at once

    void add_load(const uint32_t* from, int worstTenths);
    void add_frame(float ms);
    void reset();

    uint32_t blocks() const;
    double   load_median() const;        // percent; 0 with no block
    double   load_worst() const { return worst / 10.0; }
    double   frame_median() const;       // ms; 0 with no frame
    double   frame_worst() const;
};

struct PerfRecord {
    long long   unixTime = 0;
    std::string build, platform, device;
    int         cpus = 0, rate = 0, frames = 0;
    uint32_t    blocks = 0;
    double      loadMedian = 0, loadWorst = 0;
    long long   late = 0;
    long long   xruns = -1;              // -1: the platform does not say
    int         voices = 0, buses = 0;
    size_t      drawn = 0;
    double      frameMedian = 0, frameWorst = 0;
    std::string screen;
    std::vector<std::pair<std::string, int>> tabletop;   // kind, how many
};

// One line of JSON, no newline.
std::string perf_record_json(const PerfRecord& r);
// Only letters, digits, space and . _ ( ) + - are kept, 40 at most; "unknown" if nothing is left.
std::string perf_clean(const std::string& text);

// The screen on show and the optional send buses in use.
std::string perf_screen_name(const AppState& s);
int perf_bus_count(const AppState& s);

// The records on the device: the oldest go first when the file is full.
class PerfLog {
public:
    // "" = in memory only. Reads what an earlier session left.
    void open(const std::string& path);
    void add(const std::string& line);
    // Writes what `add` has not written yet.
    void flush();
    // Forgets every record, and the file.
    void clear();

    bool   empty() const { return lines_.empty(); }
    size_t size() const { return bytes_; }
    size_t count() const { return lines_.size(); }

    // The oldest lines, newline ended, `PERF_BATCH_MAX` at most; `end` is what `sent` takes.
    std::string batch(uint64_t& end) const;
    // The server has them: delete up to `end`.
    void sent(uint64_t end);

private:
    bool trim();
    void rewrite();

    std::string             path_;
    std::deque<std::string> lines_;
    size_t                  bytes_    = 0;   // newlines included
    uint64_t                first_    = 0;   // the number of lines_.front()
    size_t                  unwritten_ = 0;  // the last n lines are not in the file
};

// One HTTP POST at a time, off the caller's thread. A platform has one, or none.
class PerfSender {
public:
    virtual ~PerfSender() = default;
    virtual void post(const std::string& url, const std::string& body) = 0;
    // Of the last post: 0 still going, 1 the server answered 2xx, -1 failed.
    virtual int result() = 0;
};

struct PerfInfo {
    std::string build = "unknown", platform = "unknown", device = "unknown";
    int         cpus = 0;
    std::string url;                 // the server's base address; "" = nothing is sent
    std::string path;                // the log file; "" = in memory only
    uint64_t    flushMs = 0;         // how often the file is written; 0 = at every record
    PerfSender* sender = nullptr;    // borrowed
    // TABLETOP's devices by kind, for a record (tabletop/perf_counts.h); null: a record lists none.
    std::vector<std::pair<std::string, int>> (*tabletopCounts)(const AppState&) = nullptr;
};

// What the shell reads off the engine and the app at one tick.
struct PerfNow {
    uint64_t  ms = 0;                // a clock that never goes back
    long long unixTime = 0;
    bool      logOn = true;
    bool      idle = false;          // off the screen and silent: no record
    int       rate = 0, frames = 0;
    long long late = 0;              // since launch
    long long xruns = -1;            // since the stream opened; -1 unknown
    int       voices = 0;
};

class PerfMonitor {
public:
    explicit PerfMonitor(PerfInfo info);

    void add_load(const uint32_t* bins, int worstTenths);
    void add_frame(float ms);
    // `state` is read only when a record is due. True when the load view's numbers changed.
    bool tick(const PerfNow& now, const AppState& state);
    // The app is leaving or going off the screen.
    void flush() { if (logOn_) log_.flush(); }

    // The load view's two lines, from the last second.
    const std::string& view_line(int i) const { return viewLine_[i]; }
    const PerfLog&     log() const { return log_; }

private:
    void send(uint64_t ms);

    PerfInfo   info_;
    PerfLog    log_;
    PerfWindow view_, record_;
    bool       started_ = false, logOn_ = false, opened_ = false;
    uint64_t   viewAt_ = 0, recordAt_ = 0, sendAt_ = 0, flushAt_ = 0;
    long long  viewLate_ = 0, recordLate_ = 0, recordXruns_ = -1, viewXruns_ = -1;
    bool       inFlight_ = false;
    uint64_t   flightEnd_ = 0;
    size_t     flightSize_ = 0;
    std::string viewLine_[2];
};

}  // namespace pt::ui
