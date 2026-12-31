#pragma once

#include "effects/glide.h"   // every fade length
#include "songcore/effect_codes.h"

#define LOG_TAG "NativeAudio"

// Logging: Android's log on Android, stderr elsewhere.
#ifdef __ANDROID__
#  include <android/log.h>
#  define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#  define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#else
#  include <cstdio>
#  include <cstdlib>

// Off Android LOGD is opt-in (POCKETTRACKER_LOG set and not "0") — there is no logcat to filter it.
// LOGE always prints. Read once before main: getenv is not real-time safe.
namespace ptlog {
inline const bool debug_enabled = [] {
    const char* v = std::getenv("POCKETTRACKER_LOG");
    return v != nullptr && v[0] != '\0' && !(v[0] == '0' && v[1] == '\0');
}();
}  // namespace ptlog

#  define LOGD(...)                                            \
      do {                                                     \
          if (::ptlog::debug_enabled) {                        \
              fprintf(stderr, "[D/" LOG_TAG "] ");             \
              fprintf(stderr, __VA_ARGS__);                    \
              fputc('\n', stderr);                             \
          }                                                    \
      } while (0)
#  define LOGE(...) do { fprintf(stderr, "[E/" LOG_TAG "] "); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
#endif

// LOGT: per-note / per-row tracing for hot paths; set to 1 when debugging.
#define AUDIO_TRACE 0
#if AUDIO_TRACE
#  define LOGT(...) LOGD(__VA_ARGS__)
#else
#  define LOGT(...)
#endif

// Sampler and synth voices: one for each of the 8 tracks, and one that only the audition lane (8) uses.
// Without it A+START is silent while all 8 tracks hold a note, as synth notes do.
const int TRACK_VOICES = 8;
// TABLETOP (AudioEngine::setTableVoices): after the audition's slot, more for the tracks' notes, so no
// device takes the tail of another's, then samplers only for the notes on their own lanes (pads). The
// synth engines keep a state for the first SYNTH_VOICES slots.
const int SYNTH_VOICES = TRACK_VOICES + 1 + TRACK_VOICES;
const int LANE_VOICES  = 128;   // eight 8-pad machines, every pad with a tail
const int MAX_VOICES   = SYNTH_VOICES + LANE_VOICES;

// The most a random roll may push a table command to — songcore's effect_value_max, pinned in
// engine_consumer.h.
inline constexpr int tableFxCeiling(int fxType) {
    return (fxType == songcore::FX_EQN || fxType == songcore::FX_EQM || fxType == songcore::FX_INS) ? 127 : 255;
}

// ─── The loop modes, the engine's own numbers (the file stores names) ────────────────────────────
// ⚠️ OSCILLATOR walks like FORWARD with a retuned rate: ask `isForwardLoopMode`, never
// `== LOOP_MODE_FORWARD`, or an oscillator plays once and stops.
const int LOOP_MODE_OFF        = 0;
const int LOOP_MODE_FORWARD    = 1;
const int LOOP_MODE_PINGPONG   = 2;
const int LOOP_MODE_OSCILLATOR = 3;

inline constexpr bool isForwardLoopMode(int mode) {
    return mode == LOOP_MODE_FORWARD || mode == LOOP_MODE_OSCILLATOR;
}

