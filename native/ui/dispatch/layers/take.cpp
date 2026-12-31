// The tape (PROJECT → EXPORT → TAPE, and TAPE on TABLETOP's mixer) and the popup after a take or a
// render: WAV, or an MP3 below 10 MB.

#include "ui/dispatch/dispatch_common.h"

#include "ui/project_actions.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace pt::ui {

namespace {

std::string file_name(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return path.substr(slash == std::string::npos ? 0 : slash + 1);
}

}  // namespace

void InputDispatcher::toggle_tape() {
    if (tape_.on()) {
        finish_tape("");
        return;
    }
    AudioEngine* engine = host_.engine();
    if (!engine || s_.isRendering) return;

    std::string name = songcore::safe_project_name(host_.project().name);
    const std::string path = unique_render_path(fs_, fs_.renders_directory(), name + "_TAPE");
    if (!tape_.start(engine->masterTap(), path, engine->getSampleRate())) {
        set_status(s_, "TAPE FAILED", false);
        return;
    }
    s_.tapeOn      = true;
    s_.tapeSeconds = 0;
    set_status(s_, "TAPE ON", true);
}

void InputDispatcher::finish_tape(const std::string& why) {
    if (!tape_.on()) return;
    const songcore::TapeRecorder::Take take = tape_.stop();
    s_.tapeOn = false;
    if (!take.ok) {
        set_status(s_, take.diskFull ? "DISK FULL: NO FILE" : take.frames > 0 ? "TAPE FAILED" : "NOTHING RECORDED",
                   false);
        return;
    }
    const std::string note = take.diskFull  ? "DISK FULL: CUT SHORT"
                             : take.dropped ? "DISK TOO SLOW: GAPS"
                                            : why;
    set_status(s_, "TAPE OFF", true);
    open_take({take.path}, /*recorded=*/true, note);
}

void InputDispatcher::poll_tape() {
    if (tape_.on()) {
        AudioEngine* engine = host_.engine();
        const int    rate   = engine ? engine->getSampleRate() : 0;
        if (tape_.poll(rate))
            finish_tape(rate != 0 && tape_.frames() >= songcore::TAPE_MAX_FRAMES ? "FILE FULL" : "OUTPUT CHANGED");
        else
            s_.tapeSeconds = tape_.seconds();
    }
    convert_take();
}

void InputDispatcher::open_take(std::vector<std::string> files, bool recorded, const std::string& note) {
    TakeDialogState& d = s_.take;
    d          = TakeDialogState{};
    d.isOpen   = true;
    d.recorded = recorded;
    d.files    = std::move(files);
    d.note     = note;
    mp3Job_.reset();

    // Several files (stems): the sizes added up, and the rate of the longest.
    int  kbps    = 320;
    bool tooLong = false;
    for (const std::string& path : d.files) {
        songcore::WavInfo info;
        if (!songcore::wav_info(path, info)) { kbps = 0; continue; }
        d.wavBytes += 44 + info.frames * 4;
        const int mine = songcore::mp3_kbps_for(info.seconds());
        tooLong = tooLong || mine == 0;
        kbps    = std::min(kbps, mine);
    }
    if (!makeMp3Encoder) d.noMp3 = "NOT IN THIS BUILD";
    else if (tooLong) d.noMp3 = "TOO LONG FOR 10 MB";
    else if (kbps == 0) d.noMp3 = "CANNOT READ";
    else d.kbps = kbps;
}

GestureResult InputDispatcher::take_layer(Gesture g) {
    TakeDialogState& d = s_.take;
    switch (g) {
        case Gesture::DPAD_UP:
        case Gesture::DPAD_DOWN: {
            if (d.converting) break;
            const int by = g == Gesture::DPAD_UP ? -1 : 1;
            for (int r = d.cursorRow + by; r >= 0 && r < static_cast<int>(TakeRow::COUNT); r += by)
                if (take_row_works(d, static_cast<TakeRow>(r))) {
                    d.cursorRow = r;
                    break;
                }
            break;
        }
        case Gesture::A:
        case Gesture::A_A: take_choose(); break;
        case Gesture::B:
            if (d.converting) {   // the WAV stays
                mp3Job_.reset();
                d.converting = false;
                d.result     = "MP3 STOPPED";
            } else {
                d.isOpen = false;
            }
            break;
        case Gesture::STOP_PREVIEW: return GestureResult::PASS;
        default: break;
    }
    return GestureResult::TAKEN;
}

void InputDispatcher::take_choose() {
    TakeDialogState& d   = s_.take;
    const TakeRow    row = static_cast<TakeRow>(d.cursorRow);
    if (d.converting || !take_row_works(d, row)) return;
    switch (row) {
        case TakeRow::WAV: hand_over_take(); break;
        case TakeRow::MP3:
            d.converting = true;
            d.progress   = 0.0f;
            d.result.clear();
            mp3Done_.clear();
            mp3Bytes_ = 0;
            break;
        case TakeRow::CLOSE: d.isOpen = false; break;
        case TakeRow::COUNT: break;
    }
}

// A phone shares the files and a browser downloads them; elsewhere they are where they are.
void InputDispatcher::hand_over_take() {
    s_.take.isOpen = false;
    if (shareFiles) {
        shareFiles(s_.take.files);
    } else if (!s_.take.files.empty()) {
        set_status(s_, "SAVED: " + file_name(s_.take.files[0]), true);
    }
}

// A few ms of encoding, once a frame: the audio has its own thread (in a browser, its turn).
void InputDispatcher::convert_take() {
    TakeDialogState& d = s_.take;
    if (!d.converting) return;

    using Clock      = std::chrono::steady_clock;
    const auto until = Clock::now() + std::chrono::milliseconds(8);
    do {
        const size_t at = mp3Done_.size();
        if (!mp3Job_) mp3Job_ = std::make_unique<songcore::Mp3Job>(d.files[at], makeMp3Encoder());
        const songcore::Mp3Job::State state = mp3Job_->step();
        d.progress = (static_cast<float>(at) + mp3Job_->progress()) / static_cast<float>(d.files.size());
        if (state == songcore::Mp3Job::State::RUNNING) continue;

        if (state != songcore::Mp3Job::State::DONE) {
            mp3Job_.reset();
            d.converting = false;
            d.result     = "MP3 FAILED, WAV KEPT";
            return;
        }
        mp3Done_.push_back(mp3Job_->path());
        mp3Bytes_ += mp3Job_->bytes();
        mp3Job_.reset();
        if (mp3Done_.size() < d.files.size()) continue;

        d.converting = false;
        d.files      = mp3Done_;
        d.cursorRow  = static_cast<int>(TakeRow::CLOSE);
        char size[48];
        std::snprintf(size, sizeof(size), "MP3 SAVED, %.1f MB", static_cast<double>(mp3Bytes_) / 1000000.0);
        d.result = size;
        if (shareFiles) hand_over_take();
        return;
    } while (Clock::now() < until);
}

}  // namespace pt::ui
