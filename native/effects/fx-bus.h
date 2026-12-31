#pragma once

// One optional send bus (3..8): its module, buffers and settings. Built and freed on the control
// thread; the audio thread only runs one (engine-buses.cpp).

#include <cstdint>
#include <cstring>
#include <memory>

#include "../songcore/send_cells.h"
#include "modules/bus-filter.h"
#include "modules/bus-comp.h"
#include "modules/bus-chorus.h"
#include "modules/bus-flanger.h"
#include "modules/bus-preamp.h"
#include "modules/bus-mverb.h"
#include "modules/bus-bbd.h"
#include "../songcore/seqlock.h"
#include "send-chain.h"

struct FxBus {
    static constexpr int BLOCK = 256;   // the engine's sub-block

    struct Params {
        songcore::BusCells cells;
        float              bpm = 120.0f;
    };

    int type = songcore::BUS_EMPTY;
    std::unique_ptr<ReverbModule> reverb;
    std::unique_ptr<DelayModule>  delay;
    std::unique_ptr<BusFx>        fx;       // any type after DELAY

    SeqPublisher<Params> published;   // control → audio
    Params   live{};                  // the audio thread's copy
    uint32_t seen = 0;

    float inL[BLOCK] = {}, inR[BLOCK] = {};
    float wetL[BLOCK] = {}, wetR[BLOCK] = {};

    FxBus(int busType, float sampleRate) : type(busType) {
        switch (type) {
            case songcore::BUS_REVERB: reverb = std::make_unique<ReverbModule>(); break;
            case songcore::BUS_DELAY:  delay  = std::make_unique<DelayModule>();  break;
            case songcore::BUS_FILTER: fx     = std::make_unique<BusFilter>(); break;
            case songcore::BUS_COMP: fx     = std::make_unique<BusComp>(); break;
            case songcore::BUS_CHORUS: fx     = std::make_unique<BusChorus>(); break;
            case songcore::BUS_FLANGER: fx     = std::make_unique<BusFlanger>(); break;
            case songcore::BUS_PREAMP: fx = std::make_unique<BusPreamp>(); break;
            case songcore::BUS_BBD: fx = std::make_unique<BusBbd>(); break;
            default:                   fx     = std::make_unique<BusMverb>();    break;
        }
        reset(sampleRate);
    }

    // Back to factory defaults, and the published settings apply again at the next block. Never
    // while the audio thread runs this bus.
    void reset(float sampleRate) {
        if (reverb) reverb->reset(sampleRate);
        if (delay)  delay->reset(sampleRate);
        if (fx)     fx->reset(sampleRate);
        seen = 0;
    }

    void process(int numFrames) {
        if (reverb)     reverb->process(inL, inR, wetL, wetR, numFrames);
        else if (delay) delay->process(inL, inR, wetL, wetR, numFrames);
        else            fx->process(inL, inR, wetL, wetR, numFrames);
    }
};
