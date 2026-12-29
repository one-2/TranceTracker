// HOOVER: not built yet. A silent stand-in, so that the tracker and the tests link.
#include "../va-voice.h"

#include <algorithm>

namespace synth::va {
namespace {

class Silent final : public Voice {
public:
    void prepare(float) override {}
    void reset() override {}
    void set(int, uint8_t) override {}
    void noteOn(float, int, bool) override {}
    void noteOff() override {}
    void render(float* out, int frames, float) override { std::fill(out, out + frames, 0.0f); }
    bool finished() const override { return true; }
};

}  // namespace

const Engine& hoover_engine() {
    static const Engine e{"HOOVER", nullptr, 0, nullptr, 0,
                          []() -> std::unique_ptr<Voice> { return std::make_unique<Silent>(); }};
    return e;
}

}  // namespace synth::va
