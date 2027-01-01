// rest_test — DRIV skips a silent block once its filters are empty. The reference takes -0.0 as its
// silence, which is the same sum and never skipped. The tail must come out whole, the stage must come
// to rest, and the sound after it must be the same.
#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "effects/modules/desk-drive.h"
#include <memory>

#include "audio-engine.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

namespace {

constexpr int N = 256;

// A burst, 30 s of silence, a burst. `process` runs in place on both; returns the blocks that differ.
int differences(DeskDrive& skipping, DeskDrive& reference) {
    int differ = 0, tail = 0;
    const int silence = 30 * 48000 / N;
    for (int block = 0; block < 40 + silence + 40; ++block) {
        const bool quiet = block >= 40 && block < 40 + silence;
        float l[N], r[N], refL[N], refR[N];
        for (int i = 0; i < N; ++i) {
            const float x = 0.5f * std::sin(0.031f * static_cast<float>(block * N + i));
            l[i] = r[i] = quiet ? 0.0f : x;
            refL[i] = refR[i] = quiet ? -0.0f : x;
        }
        skipping.process(l, r, N);
        reference.process(refL, refR, N);
        bool same = true, sounds = false;
        for (int i = 0; i < N; ++i) {
            same = same && l[i] == refL[i] && r[i] == refR[i];
            sounds = sounds || l[i] != 0.0f;
        }
        differ += !same;
        tail += quiet && sounds;
        if (block == 40 + silence - 1) CHECK(skipping.left.empty() && skipping.right.empty());
    }
    CHECK(tail > 0);
    return differ;
}

}  // namespace

int main() {
    // A block of the engine arms flush-to-zero on this thread, as the app's audio thread has it.
    auto  engine = std::make_unique<AudioEngine>();
    float block[512];
    engine->processLiveBlock(block, 256, 2, 48000.0f);
    for (const int drive : {1, 0x60, 0xFF}) {
        DeskDrive a, b;
        for (DeskDrive* d : {&a, &b}) {
            d->reset(48000.0f);
            d->setDrive(drive);
        }
        CHECK(differences(a, b) == 0);
    }
    std::printf(failures ? "rest_test: %d FAILED\n" : "rest_test: all passed\n", failures);
    return failures != 0;
}
