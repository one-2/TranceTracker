// The send buses: what the control thread sets for buses 3..8 and the routing between all eight, and
// the audio thread's part — the buses in order, their feeds into each other, their returns.
#include "audio-engine.h"
#include "effects/primitives/finite.h"

namespace {
inline float peak_hold(float peak, float x) {
    x = fabsf(x);
    return x > peak ? x : peak;
}
// One level's ramp across the block (walkMixerRamps).
inline float ramp_at(float start, float end, int i, int numFrames) {
    return start + (end - start) * ((float)(i + 1) / (float)numFrames);
}
}  // namespace

// ─── Control thread ──────────────────────────────────────────────────────────────────────────────

void AudioEngine::setFxBus(int bus, int type, const songcore::BusCells& cells, float bpm) {
    const int k = bus - songcore::BUS_EXTRA_FIRST;
    if (k < 0 || k >= songcore::BUS_EXTRA_COUNT) return;
    if (type < songcore::BUS_REVERB || type > songcore::BUS_TYPE_LAST) type = songcore::BUS_EMPTY;

    const float sr = static_cast<float>(getSampleRate());
    std::unique_ptr<FxBus>& owned = fxOwned_[k];
    const bool rebuild = (owned ? owned->type : songcore::BUS_EMPTY) != type;
    std::unique_ptr<FxBus> built;
    if (rebuild && type != songcore::BUS_EMPTY) built = std::make_unique<FxBus>(type, sr);

    // Settings first, so the block that first sees a new bus finds them.
    if (FxBus* target = rebuild ? built.get() : owned.get()) {
        const songcore::ReverbCells& r = cells.reverb;
        if (target->reverb) target->reverb->dragonfly.prepare(r.algo, r.decay, r.size, r.damp, r.mod, sr);
        FxBus::Params p;
        p.cells = cells;
        p.bpm   = bpm;
        target->published.publish(p);
        fxReturnGain_[k].store(cells.wet / 255.0f, std::memory_order_relaxed);
    }

    if (rebuild) {
        fxBus_[k].store(built.get());        // seq_cst, as the wait below
        waitForAudioBlockBoundary();         // the old one is out of every block now
        owned = std::move(built);            // and is freed here
    }
}

void AudioEngine::setBusRouting(const songcore::BusMatrix& sends) {
    busSends_ = sends;
    publishBusRouting();
}

void AudioEngine::publishBusRouting() {
    songcore::BusMatrix m = busSends_;
    for (int i = 0; i < songcore::BUS_COUNT; ++i) m[i][i] = 0;
    m[songcore::BUS_DEL][songcore::BUS_REV] = static_cast<uint8_t>(busSettings.delayReverbSend);
    BusRouting r;
    r.order = songcore::bus_order(m);
    m[songcore::BUS_DEL][songcore::BUS_REV] = 0;   // mixed by delayToReverbSend
    r.level = m;
    routingPublisher_.publish(r);
}

const float* AudioEngine::busInput(int bus, int channel) const {
    if (bus == songcore::BUS_REV) return channel ? revSendBufR : revSendBufL;
    if (bus == songcore::BUS_DEL) return channel ? dlySendBufR : dlySendBufL;
    const int k = bus - songcore::BUS_EXTRA_FIRST;
    if (k < 0 || k >= songcore::BUS_EXTRA_COUNT || !blockBus_[k]) return nullptr;
    return channel ? blockBus_[k]->inR : blockBus_[k]->inL;
}

void AudioEngine::busInputs(int bus, float*& l, float*& r) {
    if (bus == songcore::BUS_REV)      { l = revSendBufL; r = revSendBufR; }
    else if (bus == songcore::BUS_DEL) { l = dlySendBufL; r = dlySendBufR; }
    else if (FxBus* dest = blockBus_[bus - songcore::BUS_EXTRA_FIRST]) { l = dest->inL; r = dest->inR; }
}

void AudioEngine::setFxBusMute(int bus, bool muted) {
    const int k = bus - songcore::BUS_EXTRA_FIRST;
    if (k < 0 || k >= songcore::BUS_EXTRA_COUNT) return;
    fxMuted_[k].store(muted, std::memory_order_relaxed);
}

void AudioEngine::setInstrumentBusSends(int instrId,
                                        const std::array<int, songcore::BUS_EXTRA_COUNT>& hex) {
    if (instrId < 0 || instrId >= 256) return;
    for (int k = 0; k < songcore::BUS_EXTRA_COUNT; ++k)
        instrumentParams.edit(instrId).busSend[k] = hex[static_cast<size_t>(k)] / 255.0f;
    instrumentParams.publish(instrId);
}

void AudioEngine::getFxBusPeaks(float* outBuffer) {
    std::lock_guard<std::mutex> lock(peakMutex);
    for (int k = 0; k < songcore::BUS_EXTRA_COUNT; ++k) {
        outBuffer[k * 2]     = fxPeakL_[k];
        outBuffer[k * 2 + 1] = fxPeakR_[k];
    }
}

void AudioEngine::setInsert(int slot, const songcore::Insert& box) {
    if (slot < 0 || slot >= INSERT_SLOTS) return;
    const int type = songcore::insert_type(box.type) ? box.type : songcore::INSERT_NONE;
    std::unique_ptr<InsertBox>& owned = insertOwned_[slot];
    const bool rebuild = (owned ? owned->type : songcore::INSERT_NONE) != type;
    std::unique_ptr<InsertBox> built;
    if (rebuild && type != songcore::INSERT_NONE)
        built = std::make_unique<InsertBox>(type, static_cast<float>(getSampleRate()));
    if (InsertBox* target = rebuild ? built.get() : owned.get()) target->published.publish(box.fx);
    if (rebuild) {
        insert_[slot].store(built.get());    // seq_cst, as the wait below
        waitForAudioBlockBoundary();         // the old one is out of every block now
        owned = std::move(built);            // and is freed here
    }
}

// In place; nothing in the jack: the samples are not touched.
void AudioEngine::runInsert(int slot, float* l, float* r, int n) {
    InsertBox* const box = blockInsert_[slot];
    if (!box) return;
    copy_finite(l, l, n);   // a box keeps state: nothing broken goes in
    copy_finite(r, r, n);
    box->process(l, r, n);
}

// ─── Audio thread ────────────────────────────────────────────────────────────────────────────────

// Which buses this block has, and the routing. Neither allocates nor waits.
void AudioEngine::syncFxBuses() {
    for (int k = 0; k < songcore::BUS_EXTRA_COUNT; ++k) blockBus_[k] = fxBus_[k].load();
    routingPublisher_.read(routing_, routingSeen_);
    for (int i = 0; i < INSERT_SLOTS; ++i) {
        blockInsert_[i] = insert_[i].load();
        if (blockInsert_[i]) blockInsert_[i]->take();
    }
}

// The cells in the order applyBusSettings applies the reverb's and the delay's.
void AudioEngine::applyFxBusParams() {
    for (FxBus* bus : blockBus_) {
        if (!bus || !bus->published.read(bus->live, bus->seen)) continue;
        const songcore::BusCells& c = bus->live.cells;
        if (bus->reverb) {
            bus->reverb->setParams(c.reverb.decay, c.reverb.damp, c.reverb.size);
            bus->reverb->setAlgo(c.reverb.algo);
            bus->reverb->setCharacter(c.reverb.pre, c.reverb.width, c.reverb.mod);
            applyEqPresetToModule(bus->reverb->inputEq, c.inputEq);
        } else if (bus->delay) {
            if (c.delay.sync) bus->delay->setTimeSync(c.delay.time, bus->live.bpm);
            else              bus->delay->setTimeFree(c.delay.time);
            bus->delay->feedback = c.delay.feedback / 255.0f;
            bus->delay->setCharacter(c.delay.pong, c.delay.tone, c.delay.wobble);
            applyEqPresetToModule(bus->delay->inputEq, c.inputEq);
        } else {
            bus->fx->setParams(c.fx);
        }
    }
}

// A strip's FILTER knob, as a channel's: the instrument filter's low-pass or high-pass, no resonance.
void AudioEngine::stripFilter(int strip, float* l, float* r, int numFrames, float sampleRate) {
    FilterModule& f    = stripFilter_[strip];
    const int     knob = stripFilterKnob_[strip].load(std::memory_order_relaxed);
    if (knob == 0 && !f.enabled() && !f.typeFade.moving()) {
        f.fresh = false;   // sound has passed: the next turn fades in
        return;
    }
    const int type = knob == 0 ? songcore::FILTER_OFF : knob < 0 ? songcore::FILTER_LP : songcore::FILTER_HP;
    // On its way out the filter stays open, at the end of the range it came from.
    const int was  = f.enabled() ? f.type : f.prevType;
    const int cut  = knob == 0 ? (was == songcore::FILTER_LP ? 0xFF : 0)
                               : songcore::filter_knob_cut(knob + songcore::KNOB_MID);
    f.snapshotCoeffs();
    f.setParams(type, cut, 0, 128, sampleRate);
    for (int i = 0; i < numFrames; i++) {
        f.setInterpolatedCoeffs((float)(i + 1) / (float)numFrames);
        f.processStereo(l[i], r[i]);
    }
}

// A return strip's EQ and FILTER, in place. Neither on: the samples are not touched.
void AudioEngine::stripTone(int bus, float* l, float* r, int numFrames, float sampleRate) {
    EqModule& eq   = stripEq_[bus];
    const int slot = stripEqSlot_[bus].load(std::memory_order_relaxed) - 1;
    if (slot >= 0 || eq.active()) {
        applyEqPresetToModule(eq, slot);   // the same bands again change nothing
        for (int i = 0; i < numFrames; i++) eq.processStereo(l[i], r[i]);
    } else {
        eq.fresh = false;
    }
    stripFilter(bus, l, r, numFrames, sampleRate);
}

// Every bus in the routing's order, each feeding those that have not run yet. The tap is the module's
// output, above the return's WET and mute.
void AudioEngine::processBuses(const BlockMix& b) {
    const int numFrames = b.numFrames;
    for (FxBus* bus : blockBus_) {
        if (!bus) continue;
        copy_finite(bus->inL, bus->inL, numFrames);
        copy_finite(bus->inR, bus->inR, numFrames);
    }

    bool ran[songcore::BUS_COUNT] = {};
    for (const uint8_t at : routing_.order) {
        float* wetL = nullptr;
        float* wetR = nullptr;
        if (at == songcore::BUS_DEL) {
            delaySend.process(dlySendBufL, dlySendBufR, dlyWetL, dlyWetR, numFrames);
            deskBus[at].process(dlyWetL, dlyWetR, numFrames);
            wetL = dlyWetL; wetR = dlyWetR;
        } else if (at == songcore::BUS_REV) {
            reverbSend.process(revSendBufL, revSendBufR, revWetL, revWetR, numFrames);
            wetL = revWetL; wetR = revWetR;
        } else if (FxBus* bus = blockBus_[at - songcore::BUS_EXTRA_FIRST]) {
            bus->process(numFrames);
            wetL = bus->wetL; wetR = bus->wetR;
        }
        ran[at] = true;
        if (!wetL) continue;
        if (at != songcore::BUS_DEL) deskBus[at].process(wetL, wetR, numFrames);   // the send's DRIVE, above its feeds and its WET
        runInsert(insertBus(at), wetL, wetR, numFrames);
        stripTone(at, wetL, wetR, numFrames, b.sampleRate);

        // The return's fader and gate, for a POST send and for PAN.
        const int    k = at - songcore::BUS_EXTRA_FIRST;
        const float* panFrom = b.panCutStart[at];
        const float* panTo   = b.panCutEnd[at];
        const bool   panned  = panFrom[0] != 0.0f || panTo[0] != 0.0f || panFrom[1] != 0.0f || panTo[1] != 0.0f;
        const float* sendL = wetL;
        const float* sendR = wetR;
        if (b.busPostStart[at] != 0.0f || b.busPostEnd[at] != 0.0f) {
            const bool  rev = at == songcore::BUS_REV, del = at == songcore::BUS_DEL;
            const float retFrom  = rev ? b.revReturnStart : del ? b.dlyReturnStart : b.fxReturnStart[k];
            const float retTo    = rev ? b.revReturnEnd : del ? b.dlyReturnEnd : b.fxReturnEnd[k];
            const float gateFrom = rev ? b.revGateStart : del ? b.dlyGateStart : b.fxGateStart[k];
            const float gateTo   = rev ? b.revGateEnd : del ? b.dlyGateEnd : b.fxGateEnd[k];
            for (int i = 0; i < numFrames; i++) {
                const float fader = ramp_at(retFrom, retTo, i, numFrames) * ramp_at(gateFrom, gateTo, i, numFrames);
                const float post  = ramp_at(b.busPostStart[at], b.busPostEnd[at], i, numFrames);
                stripPostL_[i] = wetL[i] * (1.0f + post * (fader * (1.0f - ramp_at(panFrom[0], panTo[0], i, numFrames)) - 1.0f));
                stripPostR_[i] = wetR[i] * (1.0f + post * (fader * (1.0f - ramp_at(panFrom[1], panTo[1], i, numFrames)) - 1.0f));
            }
            sendL = stripPostL_;
            sendR = stripPostR_;
        }
        if (at == songcore::BUS_DEL && (b.dlyToRevStart > 0.0f || b.dlyToRevEnd > 0.0f)) {
            for (int i = 0; i < numFrames; i++) {
                const float feed = ramp_at(b.dlyToRevStart, b.dlyToRevEnd, i, numFrames);
                revSendBufL[i] += sendL[i] * feed;
                revSendBufR[i] += sendR[i] * feed;
            }
        }

        for (int to = 0; to < songcore::BUS_COUNT; ++to) {
            const float start = b.busSendStart[at][to], end = b.busSendEnd[at][to];
            if (ran[to] || (start <= 0.0f && end <= 0.0f)) continue;
            float* inL = nullptr;
            float* inR = nullptr;
            busInputs(to, inL, inR);
            if (!inL) continue;
            for (int i = 0; i < numFrames; i++) {
                const float level = ramp_at(start, end, i, numFrames);
                inL[i] += sendL[i] * level;
                inR[i] += sendR[i] * level;
            }
        }

        // Below every send, above the fader and the mute, which scale both sides alike.
        for (int i = 0; panned && i < numFrames; i++) {
            wetL[i] *= 1.0f - ramp_at(panFrom[0], panTo[0], i, numFrames);
            wetR[i] *= 1.0f - ramp_at(panFrom[1], panTo[1], i, numFrames);
        }
    }
}

void AudioEngine::mixFxReturns(const BlockMix& b) {
    float* const output       = b.output;
    const int    numFrames    = b.numFrames;
    const int    channelCount = b.channelCount;
    for (int k = 0; k < songcore::BUS_EXTRA_COUNT; ++k) {
        const FxBus* bus = blockBus_[k];
        if (!bus) continue;
        // Stem modes 11..16 are buses 3..8.
        const bool heard = stemsMode == 0 || stemsMode == 11 + k;
        for (int i = 0; i < numFrames; i++) {
            const float g = ramp_at(b.fxReturnStart[k], b.fxReturnEnd[k], i, numFrames) *
                            ramp_at(b.fxGateStart[k], b.fxGateEnd[k], i, numFrames);
            const float l = bus->wetL[i] * g, r = bus->wetR[i] * g;
            if (heard) {
                output[i * channelCount]     += l;
                output[i * channelCount + 1] += r;
            }
            frameFxPeakL_[k] = peak_hold(frameFxPeakL_[k], l);
            frameFxPeakR_[k] = peak_hold(frameFxPeakR_[k], r);
        }
    }
}
