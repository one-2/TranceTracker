#pragma once

// The MidiVerb, Midifex and MidiVerb II programs (../vendor/midiverb/) behind one machine: a unit, a
// program, its delay memory and its LFOs. One tick is one sample at the unit's own rate.

#include <cstdint>
#include <memory>

class MverbMachine {
public:
    static constexpr double RATE  = 23437.5;
    static constexpr int    UNITS = 3;   // I, II, FEX

    static int programs(int unit);

    MverbMachine();   // allocates; nothing else here does
    ~MverbMachine();

    // Loads a program and empties the memory and the LFOs. `index` counts from the unit's first.
    void select(int unit, int index);
    // 13 bits in, 13 bits stereo out (the programs' own range).
    void tick(int16_t input, int16_t& left, int16_t& right);

private:
    struct State;
    std::unique_ptr<State> s_;
};
