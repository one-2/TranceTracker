// SETTINGS > BUFFER: the open with the chosen size, and what the row says about the device.

#ifndef POCKETTRACKER_AUDIO_BUFFER_H
#define POCKETTRACKER_AUDIO_BUFFER_H

#include <string>

#include "audio-backend.h"

namespace ptshell {

enum class BufferOpen { OK, REFUSED, FAILED };

// Opens the device at `frames` (0 = AUTO). A size it will not take: AUTO plays and `frames` becomes 0.
// FAILED leaves `frames` alone: with no device at all nothing was refused.
inline BufferOpen open_with_buffer(AudioBackend& audio, int& frames) {
    audio.setBufferFrames(frames);
    if (audio.openStream()) return BufferOpen::OK;
    if (frames == 0 || !audio.bufferSettable()) return BufferOpen::FAILED;
    audio.closeStream();
    audio.setBufferFrames(0);
    if (!audio.openStream()) return BufferOpen::FAILED;
    frames = 0;
    return BufferOpen::REFUSED;
}

// `outputLatency` in ms, after the frames granted where they are not the `chosen` ones ("512 11 MS" under
// AUTO, "46 MS" when 2048 was granted as asked). Empty before an open.
inline std::string buffer_text(const AudioBackend& audio, int chosen) {
    const int rate   = audio.sampleRate();
    const int frames = audio.bufferFrames();
    if (rate <= 0 || frames <= 0) return {};
    const int ms = (audio.outputLatency().frames * 1000 + rate / 2) / rate;
    return (frames == chosen ? std::string() : std::to_string(frames) + " ") + std::to_string(ms) + " MS";
}

}  // namespace ptshell

#endif  // POCKETTRACKER_AUDIO_BUFFER_H
