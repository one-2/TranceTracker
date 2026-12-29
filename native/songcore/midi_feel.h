#ifndef POCKETTRACKER_SONGCORE_MIDI_FEEL_H
#define POCKETTRACKER_SONGCORE_MIDI_FEEL_H

// MIDI FEEL: how late each note of a hardware rig sounds. docs/MIDI-FEEL.md has the model and where
// its numbers come from.
//
// The sequencer walks one track at a time, so the notes of one tick do not arrive together. The line
// holds the events and lets them go once every track has passed their frame, when the send order of
// a tick is known. ⚠️ The sequencer's own frames never move: a delay is added to the event alone, so
// nothing adds up over bars.
// Runs on the thread that walks the sequencer, never the audio thread.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "model.h"

namespace songcore {

// DIN MIDI: 31250 baud, 10 bits a byte.
constexpr double MIDI_BYTE_US = 320.0;

// What the delays of one device came to, for the patch screen.
struct FeelStat {
    int    n     = 0;
    double sumMs = 0.0, minMs = 0.0, maxMs = 0.0;

    double mean() const   { return n > 0 ? sumMs / n : 0.0; }
    double spread() const { return maxMs - minMs; }
    void add(double ms) {
        if (n == 0 || ms < minMs) minMs = ms;
        if (n == 0 || ms > maxMs) maxMs = ms;
        sumMs += ms;
        ++n;
    }
};
using FeelStats = std::array<FeelStat, FEEL_DEVICES>;   // in the order of MidiFeel::devices

// Which device plays `instrument`, or -1. An EXTERNAL instrument is real gear with its own timing.
inline int feel_device_of(const Project& p, int instrument) {
    if (instrument < 0 || instrument >= static_cast<int>(p.instruments.size())) return -1;
    if (p.instruments[static_cast<size_t>(instrument)].instrumentType == InstrumentType::EXTERNAL) return -1;
    const std::vector<FeelDevice>& devs = p.midiFeel.devices;
    for (size_t i = 0; i < devs.size() && i < FEEL_DEVICES; ++i)
        if (devs[i].instrument == instrument) return static_cast<int>(i);
    return -1;
}

// The THRU hops in front of a device: its place down a daisy chain, or the one hop of a THRU box.
inline int feel_hops(const MidiFeel& f, int device) {
    const int out = f.devices[static_cast<size_t>(device)].output;
    if (f.parallel[static_cast<size_t>(out)]) return 1;
    int hops = 0;
    for (int i = 0; i < device; ++i)
        if (f.devices[static_cast<size_t>(i)].output == out) ++hops;
    return hops;
}

// 0 up to 1, from the seed and the note alone: the same note in the same place draws the same.
inline double feel_random(int seed, int64_t frame, int track, int instrument, int note) {
    uint64_t z = static_cast<uint64_t>(frame) * 0x9E3779B97F4A7C15ULL ^
                 (static_cast<uint64_t>(seed & 0xFF) << 40) ^ (static_cast<uint64_t>(track & 0xFF) << 24) ^
                 (static_cast<uint64_t>(instrument & 0xFF) << 16) ^ static_cast<uint64_t>(note & 0xFF);
    // splitmix64
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
}

class FeelLine {
  public:
    static constexpr int64_t ALL = std::numeric_limits<int64_t>::max();

    // A take begins on `frame`. Time, and so the random draws, count from here.
    void start(int64_t frame) {
        held_.clear();
        start_ = frame;
        idle();
    }
    void hold(const Event& ev) { held_.push_back(ev); }
    bool empty() const { return held_.empty(); }

    // A LIVE launch walks `track` again from `frame`.
    void drop(int track, int64_t frame) {
        held_.erase(std::remove_if(held_.begin(), held_.end(), [&](const Event& e) {
                        return e.track == track && e.frame >= frame;
                    }), held_.end());
        if (track >= 0 && track < TRACKS) lastOut_[track] = std::min(lastOut_[track], frame);
    }

    // Delays of notes written before `until` are counted into `stats`; null stops the count.
    void count(FeelStats* stats, int64_t until) { stats_ = stats; statsUntil_ = until; }

    // Hands every held event written before `before` to `out`, late by its delay.
    template <typename Out>
    void release(int64_t before, const Project& project, int sampleRate, Out&& out) {
        const auto split = std::stable_partition(held_.begin(), held_.end(),
                                                 [&](const Event& e) { return e.frame < before; });
        if (split == held_.begin()) return;
        batch_.assign(held_.begin(), split);
        held_.erase(held_.begin(), split);

        // By frame; on one frame the notes first, in the order the rig sends them: socket by socket,
        // down each cable.
        const auto rank = [&](const Event& e) {
            if (e.type != EV_NOTE_ON) return 1000;
            const int d = feel_device_of(project, e.instrument);
            return d < 0 ? 999 : project.midiFeel.devices[static_cast<size_t>(d)].output * 100 + d;
        };
        std::stable_sort(batch_.begin(), batch_.end(), [&](const Event& a, const Event& b) {
            if (a.frame != b.frame) return a.frame < b.frame;
            const int ra = rank(a), rb = rank(b);
            return ra != rb ? ra < rb : a.track < b.track;
        });

        for (Event& ev : batch_) {
            // A LIVE launch went back in time: what the cables were sending is gone.
            if (ev.frame < lastFrame_) idle_cables();
            lastFrame_ = ev.frame;
            if (ev.track < TRACKS) {
                const int t = ev.track;
                if (ev.type == EV_NOTE_ON) delay_[t] = note_delay(ev, project, sampleRate);
                // A track's events keep their order: a note-off does not pass the note after it.
                const int64_t at = std::max(ev.frame + delay_[t], lastOut_[t]);
                lastOut_[t] = at;
                ev.frame = at;
            }
            out(ev);
        }
    }

  private:
    static constexpr int TRACKS = TRACK_PREVIEW + 1;

    void idle_cables() {
        for (int i = 0; i < FEEL_OUTPUTS; ++i) { busyUs_[i] = 0.0; lastDevice_[i] = -1; }
    }
    void idle() {
        idle_cables();
        for (int i = 0; i < TRACKS; ++i) { delay_[i] = 0; lastOut_[i] = 0; }
        lastFrame_ = std::numeric_limits<int64_t>::min();
    }

    // Frames this note is late by. A chord with no strum of its own gets the one the cable gives it.
    int64_t note_delay(Event& ev, const Project& project, int sampleRate) {
        const int d = feel_device_of(project, ev.instrument);
        if (d < 0) return 0;
        const MidiFeel&   f   = project.midiFeel;
        const FeelDevice& dev = f.devices[static_cast<size_t>(d)];
        const int         out = dev.output;
        NoteOnPayload&    n   = ev.noteOn;

        const double usPerFrame = 1000000.0 / sampleRate;
        const double writtenUs  = static_cast<double>(ev.frame - start_) * usPerFrame;

        // A note-on is 3 bytes. Running status drops the first where the message before it on this
        // cable went to the same channel; each device has its own channel.
        const int    notes = n.chordCount > 1 ? n.chordCount : 1;
        const int    first = f.runningStatus && lastDevice_[out] == d ? 2 : 3;
        const int    each  = f.runningStatus ? 2 : 3;
        const double sent  = std::max(writtenUs, busyUs_[out]);
        busyUs_[out]     = sent + (first + (notes - 1) * each) * MIDI_BYTE_US;
        lastDevice_[out] = d;

        if (notes > 1 && n.strumStep == 0) {
            n.strumStep = static_cast<uint32_t>(std::llround(each * MIDI_BYTE_US / usPerFrame));
            for (int i = 0; i < notes && i < 4; ++i) n.strumOrder[i] = static_cast<uint8_t>(i);
        }

        const double random = feel_random(f.seed, ev.frame - start_, ev.track, ev.instrument, n.note);
        const double us = (sent - writtenUs) + first * MIDI_BYTE_US + feel_hops(f, d) * f.thru +
                          dev.response * 100.0 + random * f.jitter * 100.0;
        if (stats_ != nullptr && ev.frame < statsUntil_) (*stats_)[static_cast<size_t>(d)].add(us / 1000.0);
        return std::llround(us / usPerFrame);
    }

    std::vector<Event> held_, batch_;
    int64_t start_     = 0;
    int64_t lastFrame_ = std::numeric_limits<int64_t>::min();
    double  busyUs_[FEEL_OUTPUTS]     = {};            // when each cable is free, from `start_`
    int     lastDevice_[FEEL_OUTPUTS] = {-1, -1, -1, -1};
    int64_t delay_[TRACKS]   = {};                     // of the track's last note
    int64_t lastOut_[TRACKS] = {};
    FeelStats* stats_      = nullptr;
    int64_t    statsUntil_ = 0;
};

}  // namespace songcore

#endif  // POCKETTRACKER_SONGCORE_MIDI_FEEL_H
