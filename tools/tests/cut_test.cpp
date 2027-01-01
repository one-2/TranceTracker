// cut_test — no new note cuts a sounding one without its fade (#143). All 8 tracks hold long-release
// notes and start new ones, in the tracker view and on a TABLETOP song. A track alone has free voices,
// so its old notes fade; the 8 together must render as the sum of the 8 alone.
// Run it in an empty or build directory: it writes cut_test.wav, bus_test.wav there.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "common.h"

using namespace songcore;

namespace {

constexpr int RATE = 44100, CYCLE = 200;   // a sine of 220.5 Hz

void write_sine() {
    std::string pcm;
    const auto put = [](std::string& s, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) s += static_cast<char>(v >> (8 * i) & 0xFF);
    };
    for (int i = 0; i < CYCLE * 1000; ++i)
        put(pcm, static_cast<uint16_t>(std::lround(12000.0 * std::sin(6.283185307179586 * (i % CYCLE) / CYCLE))), 2);
    std::string wav = "RIFF";
    put(wav, static_cast<uint32_t>(36 + pcm.size()), 4);
    wav += "WAVEfmt ";
    for (const auto& [v, bytes] : {std::pair<int, int>{16, 4}, {1, 2}, {1, 2}, {RATE, 4}, {RATE * 2, 4}, {2, 2}, {16, 2}})
        put(wav, static_cast<uint32_t>(v), bytes);
    wav += "data";
    put(wav, static_cast<uint32_t>(pcm.size()), 4);
    std::ofstream("cut_test.wav", std::ios::binary) << wav << pcm;
}

// Every track: a note every 4 rows, each with a long release. With `off`, an OFF two rows before the
// next note, so the note cut short is one in its release.
Project song(InstrumentType type, bool table, bool off) {
    Project p = make_default_project();
    p.tempo            = 120;
    p.tabletop.present = table;

    Instrument& ins    = p.instruments[0];
    ins.instrumentType = type;
    if (type == InstrumentType::SAMPLER) {
        ins.sampleFilePath = "cut_test.wav";
        ins.loopMode       = "fwd";
    }
    ins.reverbSend = ins.delaySend = 0;
    for (int& send : ins.fxSends) send = 0;
    ModSlot& env = ins.modSlots[0];
    env.type    = ModType::ADSR;
    env.dest    = ModDest::VOLUME;
    env.sustain = 0xFF;
    env.release = 0xC0;

    for (int t = 0; t < 8; ++t) {
        p.tracks[static_cast<size_t>(t)].volume    = 0x30;
        p.tracks[static_cast<size_t>(t)].chainRefs = {t};
        p.chains[static_cast<size_t>(t)].phraseRefs[0] = t;
        auto& steps = p.phrases[static_cast<size_t>(t)].steps;
        for (int row = 0; row < 16; row += 4) {
            steps[static_cast<size_t>(row)].note       = Note{(t * 2 + row / 4) % 12, 3};
            steps[static_cast<size_t>(row)].instrument = 0;
            if (off) steps[static_cast<size_t>(row + 2)].note = Note::OFF();
        }
    }
    return p;
}

// The render, both channels, as 16-bit values.
std::vector<int> render(const Project& p) {
    Rig r;
    r.load(p);
    r.host.load_media("");
    const std::string wav = r.render(p);
    CHECK(wav.size() > 44 && wav[34] == 16);
    std::vector<int> out((wav.size() - 44) / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        int16_t v;
        std::memcpy(&v, &wav[44 + i * 2], 2);
        out[i] = v;
    }
    return out;
}

// The master limiter's curve is always in the path and has no memory: taken off each track's render, the
// tracks are summed as they went in (onestep_test).
double curve(double x) { return x * (27.0 + x * x) / (27.0 + 9.0 * x * x); }
double uncurve(double y) {
    double lo = -1.0, hi = 1.0;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (curve(mid) < y ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

// True when the 8 together are the sum of the 8 alone.
bool whole(const char* name, const Project& p) {
    const std::vector<int> all = render(p);
    std::vector<double> sum(all.size(), 0.0);
    for (int k = 0; k < 8; ++k) {
        Project alone = p;
        for (int t = 0; t < 8; ++t)
            if (t != k) alone.tracks[static_cast<size_t>(t)].chainRefs.clear();
        const std::vector<int> one = render(alone);
        int loud = 0;
        for (size_t i = 0; i < one.size(); ++i) {
            loud = std::max(loud, std::abs(one[i]));
            if (i < sum.size()) sum[i] += uncurve(one[i] / 32767.0);
        }
        CHECK(loud > 100);
    }
    int    peak = 0, places = 0;
    double largest = 0;
    long   last = -1000000;
    const int tolerance = 9;   // each file is cut to 16 bits on its own
    for (size_t i = 0; i < all.size(); ++i) {
        peak = std::max(peak, std::abs(all[i]));
        const double d = std::abs(all[i] - 32767.0 * curve(sum[i]));
        largest = std::max(largest, d);
        if (d > tolerance) {
            const long frame = static_cast<long>(i / 2);
            if (frame - last > 1000) ++places;
            last = frame;
        }
    }
    CHECK(peak > 1000 && peak < 32000);
    std::printf("%-36s %2d places differ, largest %7.2f of 32767 (tolerance %d, peak %d)\n", name, places,
                largest, tolerance, peak);
    return places == 0;
}

}  // namespace

int main() {
    write_sine();
    const std::pair<InstrumentType, const char*> types[] = {{InstrumentType::SAMPLER, "sampler"},
                                                           {InstrumentType::FM, "fm"},
                                                           {InstrumentType::MACRO, "macro"},
                                                           {InstrumentType::POLY, "poly"}};
    bool ok = true;
    for (const bool table : {false, true})
        for (const auto& [type, type_name] : types)
            for (const bool off : {false, true}) {
                const std::string name = std::string(table ? "TABLETOP" : "tracker") + ", " + type_name +
                                         (off ? ", OFF then note" : ", note over note");
                ok = whole(name.c_str(), song(type, table, off)) && ok;
            }
    std::remove("cut_test.wav");
    CHECK(ok);
    std::puts("ok: cut");
    return 0;
}
