// The audio device: SDL on desktop and handhelds (`SdlAudioEngine`), Oboe on Android
// (`OboeAudioEngine`). Lifecycle calls only — the callback goes straight to processLiveBlock.
// ⚠️ `SDL_INIT_AUDIO` is SdlAudioEngine's own, so on Android SDL audio never fights Oboe.
// ⚠️ Both implementations must guarantee the callback has finished when a pause returns.

#ifndef POCKETTRACKER_AUDIO_BACKEND_H
#define POCKETTRACKER_AUDIO_BACKEND_H

#include <string>

class AudioBackend {
  public:
    virtual ~AudioBackend() = default;

    // False if the platform cannot give stereo float32.
    virtual bool openStream() = 0;
    virtual void closeStream() = 0;

    // `AudioEngine::onResumeRequested`.
    virtual void resumeStream() = 0;

    // Around an offline render, so the UI thread is the engine's only driver.
    virtual void setPaused(bool paused) = 0;

    // The negotiated rate.
    virtual int sampleRate() const = 0;

    // Frames from the callback to the ear. ⚠️ `measured` false = a FLOOR (our buffer only; the driver
    // can add as much again) — only Oboe with a timestamp measures. 0 before open; kept after close.
    struct OutputLatency {
        int  frames   = 0;
        bool measured = false;
    };
    virtual OutputLatency outputLatency() const = 0;

    // SETTINGS > BUFFER. `bufferSettable` false: the app cannot set the size (ASIO), and there is no
    // row. `setBufferFrames` is read by the next open; 0 = AUTO, the backend's own choice. An open
    // that cannot take the size returns false. `bufferFrames`: what the device granted.
    virtual bool bufferSettable() const { return false; }
    virtual void setBufferFrames(int /*frames*/) {}
    virtual int  bufferFrames() const { return 0; }

    // Did the platform take the device away? ⚠️ False = nothing to report, not "fine": only Oboe on
    // AAudio says.
    virtual bool deviceLost() const { return false; }

    // Underruns the device has counted since the stream opened; -1 = it does not say.
    virtual int underruns() const { return -1; }

    // An external output playing in place of the built-in one (a USB card on a handheld); empty = the
    // built-in or system output.
    virtual std::string outputName() const { return {}; }
};

#endif  // POCKETTRACKER_AUDIO_BACKEND_H
