#pragma once

// The tape's end of the master output: the audio thread copies each live block into a ring, and a
// consumer (songcore/tape.h) writes it to a file. The audio side takes no lock, allocates nothing and
// writes no file. A full ring (a disk too slow) drops the newest frames and counts them.

#include <atomic>
#include <cstdint>
#include <memory>

#include "songcore/spsc_ring.h"
#include "songcore/wav_writer.h"   // float_to_int16: the tape holds the samples a render would

class MasterTap {
  public:
    // Stereo int16 frames, left in the low half. 2 MB: 10.9 s at 48 kHz.
    using Ring = songcore::SpscRing<uint32_t, 1 << 19>;

    // ── the consumer's thread ──
    void start() {
        if (!ring_) ring_ = std::make_unique<Ring>();   // once; kept until the engine goes
        ring_->clear();
        on_.store(true, std::memory_order_release);
    }
    void stop() { on_.store(false, std::memory_order_release); }
    bool on() const { return on_.load(std::memory_order_acquire); }
    Ring* ring() { return ring_.get(); }

    // ── the audio thread ──
    void push(const float* out, int frames, int channels) {
        if (!on_.load(std::memory_order_acquire)) return;
        ring_->push_each(frames, [out, channels](int i) {
            const float    l = out[i * channels], r = channels > 1 ? out[i * channels + 1] : l;
            const uint16_t a = static_cast<uint16_t>(songcore::float_to_int16(l));
            const uint16_t b = static_cast<uint16_t>(songcore::float_to_int16(r));
            return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 16);
        });
    }

  private:
    std::unique_ptr<Ring> ring_;
    std::atomic<bool>     on_{false};
};
