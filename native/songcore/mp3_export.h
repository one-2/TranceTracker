#pragma once

// A take or a render as an MP3 below 10 MB: the bit rate that fits its length, and the job that
// converts it a piece at a time on the UI's thread. The encoder itself is the host's (Mp3Encoder).

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../common/byte_source.h"

namespace songcore {

inline constexpr int64_t MP3_LIMIT_BYTES = 10000000;   // the file stays BELOW this

// MPEG-1 Layer III, kbit/s.
inline constexpr int MP3_RATES[] = {320, 256, 224, 192, 160, 128, 112, 96, 80, 64, 56, 48, 40, 32};

// The most a CBR file of `seconds` takes: an encoder adds its delay and pads the last frame.
inline int64_t mp3_bytes_bound(double seconds, int kbps) {
    return static_cast<int64_t>((seconds + 0.2) * kbps * 125.0) + 4096;
}

// The highest rate whose file stays below the limit; 0: the take is too long for any (over 41 minutes).
inline int mp3_kbps_for(double seconds) {
    for (const int kbps : MP3_RATES)
        if (mp3_bytes_bound(seconds, kbps) < MP3_LIMIT_BYTES) return kbps;
    return 0;
}

// A constant-bit-rate encoder. Interleaved 16-bit stereo in, MP3 bytes out (appended).
struct Mp3Encoder {
    virtual ~Mp3Encoder() = default;
    virtual bool begin(int sampleRate, int kbps) = 0;
    virtual bool encode(const int16_t* stereo, int frames, std::vector<uint8_t>& out) = 0;
    virtual bool end(std::vector<uint8_t>& out) = 0;
};

// The WAVs this app writes: the plain 44-byte header, 16-bit stereo. False for anything else.
struct WavInfo {
    int     sampleRate = 0;
    int64_t frames     = 0;
    double  seconds() const { return sampleRate > 0 ? static_cast<double>(frames) / sampleRate : 0.0; }
};

inline bool read_wav_info(std::FILE* f, WavInfo& info) {
    uint8_t h[44];
    if (std::fread(h, 1, sizeof(h), f) != sizeof(h)) return false;
    const auto u16 = [&h](int at) { return static_cast<uint32_t>(h[at] | (h[at + 1] << 8)); };
    const auto u32 = [&u16](int at) { return u16(at) | (u16(at + 2) << 16); };
    if (std::memcmp(h, "RIFF", 4) != 0 || std::memcmp(h + 8, "WAVEfmt ", 8) != 0 ||
        std::memcmp(h + 36, "data", 4) != 0 || u16(20) != 1 || u16(22) != 2 || u16(34) != 16)
        return false;
    info.sampleRate = static_cast<int>(u32(24));
    info.frames     = u32(40) / 4;
    return info.sampleRate > 0;
}

inline bool wav_info(const std::string& path, WavInfo& info) {
    const PtFile f(pt_fopen(path.c_str(), "rb"));
    return f && read_wav_info(f.get(), info);
}

// "x/y.wav" → "x/y.mp3".
inline std::string mp3_path_for(const std::string& wav) {
    const size_t dot = wav.find_last_of('.');
    return wav.substr(0, dot) + ".mp3";
}

// One WAV to one MP3. `step` does a slice and returns; the file appears, whole, only when it succeeds.
class Mp3Job {
  public:
    enum class State { RUNNING, DONE, TOO_LONG, FAILED };

    Mp3Job(const std::string& wav, std::unique_ptr<Mp3Encoder> encoder)
        : path_(mp3_path_for(wav)), tmp_(path_ + ".tmp"), encoder_(std::move(encoder)) {
        in_.reset(pt_fopen(wav.c_str(), "rb"));
        if (!in_ || !encoder_ || !read_wav_info(in_.get(), info_)) { state_ = State::FAILED; return; }
        kbps_ = mp3_kbps_for(info_.seconds());
        if (kbps_ == 0) { state_ = State::TOO_LONG; return; }
        if (!encoder_->begin(info_.sampleRate, kbps_)) { state_ = State::FAILED; return; }
        out_.reset(pt_fopen(tmp_.c_str(), "wb"));
        if (!out_) state_ = State::FAILED;
    }
    ~Mp3Job() { if (state_ == State::RUNNING) discard(); }
    Mp3Job(const Mp3Job&) = delete;
    Mp3Job& operator=(const Mp3Job&) = delete;

    State step(int maxFrames = 8192) {
        if (state_ != State::RUNNING) return state_;
        const int want = static_cast<int>(std::min<int64_t>(maxFrames, info_.frames - done_));
        mp3_.clear();
        if (want > 0) {
            raw_.resize(static_cast<size_t>(want) * 4);
            pcm_.resize(static_cast<size_t>(want) * 2);
            if (std::fread(raw_.data(), 1, raw_.size(), in_.get()) != raw_.size()) return fail();
            for (size_t i = 0; i < pcm_.size(); ++i)
                pcm_[i] = static_cast<int16_t>(raw_[i * 2] | (raw_[i * 2 + 1] << 8));
            if (!encoder_->encode(pcm_.data(), want, mp3_) || !write()) return fail();
            done_ += want;
            if (done_ < info_.frames) return state_;
            mp3_.clear();
        }
        if (!encoder_->end(mp3_) || !write()) return fail();
        // ⚠️ fclose is a write: a full disk can show only here.
        if (std::fclose(out_.release()) != 0 || bytes_ >= MP3_LIMIT_BYTES ||
            pt_rename(tmp_.c_str(), path_.c_str()) != 0)
            return fail();
        return state_ = State::DONE;
    }

    State state() const { return state_; }
    float progress() const { return info_.frames > 0 ? static_cast<float>(done_) / info_.frames : 0.0f; }
    int     kbps() const { return kbps_; }
    int64_t bytes() const { return bytes_; }
    const std::string& path() const { return path_; }

  private:
    bool write() {
        bytes_ += static_cast<int64_t>(mp3_.size());
        return mp3_.empty() || std::fwrite(mp3_.data(), 1, mp3_.size(), out_.get()) == mp3_.size();
    }
    void discard() {
        out_.reset();
        pt_remove(tmp_.c_str());
    }
    State fail() {
        discard();
        return state_ = State::FAILED;
    }

    std::string path_, tmp_;
    std::unique_ptr<Mp3Encoder> encoder_;
    PtFile               in_, out_;
    WavInfo              info_;
    State                state_ = State::RUNNING;
    int                  kbps_  = 0;
    int64_t              done_ = 0, bytes_ = 0;
    std::vector<uint8_t> raw_, mp3_;
    std::vector<int16_t> pcm_;
};

}  // namespace songcore
