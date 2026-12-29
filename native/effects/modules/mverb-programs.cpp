// The only file that includes the vendored programs: they define functions and tables, so a second
// includer would not link. native/CMakeLists.txt turns this file's warnings off.
//
// Driven as midiverb.c of https://github.com/thement/midiverb_emulator drives them: the LFOs of
// MidiVerb II programs 50..69 step after every eighth sample.

#include "mverb-programs.h"

#include <cassert>
#include <cstdint>
#include <cstring>

#define ARRAY_SIZE(x) (static_cast<int>(sizeof(x) / sizeof((x)[0])))

namespace mverb_vendor {
#include "../vendor/midiverb/lfo.h"
#include "../vendor/midiverb/decompiled-midifex.h"
#include "../vendor/midiverb/decompiled-midiverb.h"
#include "../vendor/midiverb/decompiled-midiverb2.h"

using Program = void (*)(int16_t, int16_t*, int16_t*, int16_t*, int, uint32_t, uint32_t);
}  // namespace mverb_vendor

namespace {
constexpr int DRAM_WORDS = 0x4000;
constexpr int UNIT_II    = 1;
}  // namespace

struct MverbMachine::State {
    int16_t                  dram[DRAM_WORDS] = {};
    mverb_vendor::Program    program  = nullptr;
    mverb_vendor::Lfo        lfo1{}, lfo2{};
    mverb_vendor::LfoPatch*  patch    = nullptr;
    uint32_t                 value1 = 0, value2 = 0;
    int                      ptr    = 0;
    unsigned                 count  = 0;
};

int MverbMachine::programs(int unit) { return unit == UNIT_II ? 100 : 64; }

MverbMachine::MverbMachine() : s_(new State) { select(UNIT_II, 0); }
MverbMachine::~MverbMachine() = default;

void MverbMachine::select(int unit, int index) {
    if (unit < 0 || unit >= UNITS) unit = UNIT_II;
    if (index < 0) index = 0;
    if (index >= programs(unit)) index = programs(unit) - 1;

    State& s = *s_;
    std::memset(s.dram, 0, sizeof s.dram);
    s.program = unit == 0 ? mverb_vendor::midiverb_effects[index]
              : unit == UNIT_II ? mverb_vendor::midiverb2_effects[index]
                                : mverb_vendor::midifex_effects[index];
    s.lfo1  = mverb_vendor::Lfo{};
    s.lfo2  = mverb_vendor::Lfo{};
    s.patch = nullptr;
    // MidiVerb II numbers its programs from 0, so the index is the number.
    if (unit == UNIT_II && !mverb_vendor::init_lfo_for_program(index, &s.lfo1, &s.lfo2, &s.patch))
        s.patch = nullptr;
    s.value1 = s.value2 = 0;
    s.ptr   = 0;
    s.count = 0;
}

void MverbMachine::tick(int16_t input, int16_t& left, int16_t& right) {
    State& s = *s_;
    s.program(input, &left, &right, s.dram, s.ptr, s.value1, s.value2);
    s.ptr = (s.ptr + 1) & (DRAM_WORDS - 1);   // the programs mask their addresses the same way
    if (s.patch && s.count % 8 == 0) {
        s.value1 = s.lfo1.update(&s.lfo1) | (static_cast<uint32_t>(s.patch->top1) << 16);
        s.value2 = s.lfo2.update(&s.lfo2) | (static_cast<uint32_t>(s.patch->top2) << 16);
    }
    ++s.count;
}
