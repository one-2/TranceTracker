// The system's media control (Android's notification, the browser's Media Session) and the transport.
// The control is there while a song plays, and only then.

#ifndef POCKETTRACKER_MEDIA_TRANSPORT_H
#define POCKETTRACKER_MEDIA_TRANSPORT_H

#include <functional>

namespace ptshell {

// A press on the control, on a headset key, or the system taking the sound away (STOP).
enum class MediaRequest { NONE = 0, PLAY = 1, STOP = 2 };

// One tick. `request` is what arrived since the last one. PLAY and STOP do what START does, and only in
// the direction they name, so a late or doubled press cannot start what it should stop. `publish`
// hears each change of the transport once; `published` is what it heard last.
inline void media_tick(MediaRequest request, bool& published, const std::function<bool()>& playing,
                       const std::function<void()>& play, const std::function<void()>& stop,
                       const std::function<void(bool)>& publish) {
    if (request == MediaRequest::PLAY && !playing()) play();
    if (request == MediaRequest::STOP && playing()) stop();
    const bool now = playing();
    if (now == published) return;
    published = now;
    if (publish) publish(now);
}

}  // namespace ptshell

#endif  // POCKETTRACKER_MEDIA_TRANSPORT_H
