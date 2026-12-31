#pragma once

// The tape recorder: what comes out of the master output goes into a WAV while you play. The audio
// thread only fills MasterTap's ring; this side writes the file — on a thread of its own, or from
// `poll` where there is none (the web build, and the tests).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#ifndef __EMSCRIPTEN__
#include <chrono>
#include <thread>
#endif

#include "../master-tap.h"
#include "wav_writer.h"

namespace songcore {

// A WAV's sizes are 32 bits: the tape stops short of 2 GB (over 3 hours).
inline constexpr int64_t TAPE_MAX_FRAMES = (static_cast<int64_t>(INT32_MAX) - 44) / 4 - MasterTap::Ring::CAPACITY;

class TapeRecorder {
  public:
    struct Take {
        bool        ok        = false;   // there is a file
        std::string path;
        int64_t     frames    = 0;
        bool        diskFull  = false;   // a write failed: the file holds what went in before it
        bool        dropped   = false;   // the disk was too slow: there are gaps
    };

    explicit TapeRecorder(bool threaded = true) : threaded_(threaded) {}
    ~TapeRecorder() { stop(); }
    TapeRecorder(const TapeRecorder&) = delete;
    TapeRecorder& operator=(const TapeRecorder&) = delete;

    bool on() const { return writer_ != nullptr; }

    bool start(MasterTap& tap, const std::string& path, int sampleRate) {
        if (on()) return false;
        auto writer = std::make_unique<WavStreamWriter>(path, sampleRate, 2, /*keepPartial=*/true);
        if (!writer->is_open()) return false;
        writer_ = std::move(writer);
        tap_    = &tap;
        path_   = path;
        rate_   = sampleRate;
        frames_.store(0);
        failed_.store(false);
        tap.start();
        droppedBefore_ = tap.ring()->dropped();
#ifndef __EMSCRIPTEN__
        if (threaded_) {
            quit_.store(false);
            thread_ = std::thread([this] {
                while (!quit_.load()) {
                    drain();
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            });
        }
#endif
        return true;
    }

    // Once a frame: writes where there is no thread. True when the take has to end by itself — the disk
    // is full, the file is at its largest, or the device changed its rate.
    bool poll(int sampleRate) {
        if (!on()) return false;
        if (!has_thread()) drain();
        return failed_.load() || frames_.load() >= TAPE_MAX_FRAMES || sampleRate != rate_;
    }

    int64_t frames() const { return frames_.load(); }
    int     seconds() const { return rate_ > 0 ? static_cast<int>(frames() / rate_) : 0; }

    Take stop() {
        Take take;
        if (!on()) return take;
        tap_->stop();
#ifndef __EMSCRIPTEN__
        if (thread_.joinable()) {
            quit_.store(true);
            thread_.join();
        }
#endif
        drain();   // what the ring still holds
        take.path     = path_;
        take.diskFull = writer_->failed();
        take.dropped  = tap_->ring()->dropped() != droppedBefore_;
        take.frames   = writer_->frames();
        // ⚠️ An empty take leaves no file: the writer's destructor removes its temp.
        take.ok       = take.frames > 0 && writer_->finish();
        writer_.reset();
        return take;
    }

  private:
    bool has_thread() const {
#ifndef __EMSCRIPTEN__
        return thread_.joinable();
#else
        return false;
#endif
    }

    // The ring into the file.
    void drain() {
        constexpr int CHUNK = 8192;
        buf_.resize(CHUNK * 2);
        for (;;) {
            const int n = tap_->ring()->pop_each(CHUNK, [this](int i, uint32_t v) {
                buf_[static_cast<size_t>(i) * 2]     = static_cast<int16_t>(v & 0xFFFF);
                buf_[static_cast<size_t>(i) * 2 + 1] = static_cast<int16_t>(v >> 16);
            });
            if (n == 0) return;
            writer_->append_int16(buf_.data(), n);
            frames_.store(writer_->frames());
            if (writer_->failed()) {
                failed_.store(true);
                tap_->stop();
                return;
            }
        }
    }

    const bool                       threaded_;
    std::unique_ptr<WavStreamWriter> writer_;
    MasterTap*                       tap_ = nullptr;
    std::string                      path_;
    int                              rate_          = 0;
    uint64_t                         droppedBefore_ = 0;
    std::vector<int16_t>             buf_;
    std::atomic<int64_t>             frames_{0};
    std::atomic<bool>                failed_{false};
#ifndef __EMSCRIPTEN__
    std::atomic<bool> quit_{false};
    std::thread       thread_;
#endif
};

}  // namespace songcore
