#include "mp3/lame-encoder.h"

#include <lame.h>

#include <algorithm>

namespace ptmp3 {

namespace {

class LameEncoder : public songcore::Mp3Encoder {
  public:
    ~LameEncoder() override { if (lame_) lame_close(lame_); }

    bool begin(int sampleRate, int kbps) override {
        lame_ = lame_init();
        if (!lame_) return false;
        lame_set_in_samplerate(lame_, sampleRate);
        lame_set_num_channels(lame_, 2);
        lame_set_mode(lame_, JOINT_STEREO);
        lame_set_VBR(lame_, vbr_off);
        lame_set_brate(lame_, kbps);
        lame_set_quality(lame_, 5);   // lame.h: "good quality, fast"; a handheld converts this too
        // ⚠️ No Info tag: LAME fills it by rewriting the file's first frame, and the job only appends.
        lame_set_bWriteVbrTag(lame_, 0);
        lame_set_write_id3tag_automatic(lame_, 0);
        return lame_init_params(lame_) >= 0;
    }

    bool encode(const int16_t* stereo, int frames, std::vector<uint8_t>& out) override {
        // lame.h: 1.25 × frames + 7200 bytes always hold the result. LAME takes a non-const buffer and
        // only reads it.
        const size_t at = out.size();
        out.resize(at + static_cast<size_t>(frames) * 5 / 4 + 7200);
        const int n = lame_encode_buffer_interleaved(lame_, const_cast<int16_t*>(stereo), frames,
                                                     out.data() + at, static_cast<int>(out.size() - at));
        out.resize(at + static_cast<size_t>(std::max(n, 0)));
        return n >= 0;
    }

    bool end(std::vector<uint8_t>& out) override {
        const size_t at = out.size();
        out.resize(at + 7200);
        const int n = lame_encode_flush(lame_, out.data() + at, 7200);
        out.resize(at + static_cast<size_t>(std::max(n, 0)));
        return n >= 0;
    }

  private:
    lame_global_flags* lame_ = nullptr;
};

}  // namespace

std::unique_ptr<songcore::Mp3Encoder> make_lame_encoder() { return std::make_unique<LameEncoder>(); }

}  // namespace ptmp3
