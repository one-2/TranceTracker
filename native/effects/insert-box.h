#pragma once

// One box in an insert jack, at run time: an effect the engine already has, in place on a strip's
// stereo signal. Built and freed on the control thread; the audio thread only runs one.

#include <algorithm>
#include <cstdint>
#include <memory>

#include "../songcore/insert_fx.h"
#include "../songcore/seqlock.h"
#include "modules/bus-comp.h"
#include "modules/crush-module.h"
#include "modules/drive-module.h"
#include "modules/dust-chain.h"
#include "modules/limiter-module.h"
#include "modules/ott-module.h"

struct InsertBox {
    static constexpr int BLOCK = 256;   // the engine's sub-block

    int type = songcore::INSERT_NONE;
    std::unique_ptr<BusComp>           comp;
    std::unique_ptr<LimiterModule>     limiter;
    std::unique_ptr<BitcrushModule>    crush;
    std::unique_ptr<DriveModule>       dist;
    std::unique_ptr<OttModule>         ott;
    std::unique_ptr<skdust::DustChain> dust;

    SeqPublisher<songcore::BusFxCells> published;   // control → audio
    songcore::BusFxCells live{};                    // the audio thread's copy
    uint32_t seen = 0;

    InsertBox(int boxType, float sampleRate) : type(boxType) {
        switch (type) {
            case songcore::INSERT_COMP:  comp    = std::make_unique<BusComp>(); break;
            case songcore::INSERT_LIMIT: limiter = std::make_unique<LimiterModule>(); break;
            case songcore::INSERT_CRUSH: crush   = std::make_unique<BitcrushModule>(); break;
            case songcore::INSERT_DIST:  dist    = std::make_unique<DriveModule>(); break;
            case songcore::INSERT_OTT:   ott     = std::make_unique<OttModule>(); break;
            default:                     dust    = std::make_unique<skdust::DustChain>(); break;
        }
        reset(sampleRate);
    }

    // Silent and fresh; the published knobs apply again at the next block. Never while the audio
    // thread runs this box.
    void reset(float sampleRate) {
        if (comp)    comp->reset(sampleRate);
        if (limiter) limiter->reset();
        if (crush)   crush->reset();
        if (dist)    dist->reset();
        if (ott) {
            ott->reset(sampleRate);
            ott->resetForRender(0.0f);
        }
        if (dust) {   // made anew: DustChain::reset keeps its drift's random state, and a render must repeat
            dust = std::make_unique<skdust::DustChain>();
            dust->prepare(sampleRate, 2);
            dust->reset();
        }
        seen = 0;
    }

    // Audio thread: the knobs that came since the last block.
    void take() {
        if (!published.read(live, seen)) return;
        const auto unit = [this](int i) { return live[static_cast<size_t>(i)] / 255.0f; };
        if (comp)    comp->setParams(live);
        if (limiter) limiter->setPreGain(1.0f + unit(0) * 3.0f);   // as the master limiter's
        if (crush)   crush->setParams(live[0], live[1]);
        if (dist)    dist->setDrive(live[0]);
        if (ott)     ott->setDepth(unit(0));
        if (dust)    dust->setDustAmount(unit(0));
    }

    // In place, up to BLOCK frames.
    void process(float* l, float* r, int n) {
        if (comp) {
            float inL[BLOCK], inR[BLOCK];
            std::copy(l, l + n, inL);
            std::copy(r, r + n, inR);
            comp->process(inL, inR, l, r, n);
        } else if (crush) {
            for (int i = 0; i < n; ++i) crush->processStereo(l[i], r[i]);
        } else if (dist) {
            for (int i = 0; i < n; ++i) dist->processStereo(l[i], r[i]);
        } else if (!ott || ott->audible()) {
            float both[BLOCK * 2];
            for (int i = 0; i < n; ++i) {
                both[i * 2]     = l[i];
                both[i * 2 + 1] = r[i];
            }
            if (limiter)  limiter->process(both, n, 2);
            else if (ott) ott->process(both, n, 2);
            else          dust->process(both, n, 2);
            for (int i = 0; i < n; ++i) {
                l[i] = both[i * 2];
                r[i] = both[i * 2 + 1];
            }
        }
    }
};
