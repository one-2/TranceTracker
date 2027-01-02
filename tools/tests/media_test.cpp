// The media control and the transport (shell/media-transport.h): what a press does, and that the control
// hears each start and stop once.

#include "../../shell/media-transport.h"

#include <cstdio>
#include <vector>

using ptshell::MediaRequest;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failed; } } while (0)

int main() {
    bool playing = false, published = false;
    int  plays = 0, stops = 0;
    std::vector<bool> heard;
    const auto tick = [&](MediaRequest r) {
        ptshell::media_tick(r, published, [&] { return playing; }, [&] { ++plays; playing = true; },
                            [&] { ++stops; playing = false; }, [&](bool p) { heard.push_back(p); });
    };

    tick(MediaRequest::NONE);
    CHECK(heard.empty());   // no control before START

    playing = true;         // START
    tick(MediaRequest::NONE);
    tick(MediaRequest::NONE);
    CHECK(heard == std::vector<bool>({true}));

    tick(MediaRequest::PLAY);
    CHECK(plays == 0 && playing);

    tick(MediaRequest::STOP);
    CHECK(stops == 1 && !playing);
    CHECK(heard == std::vector<bool>({true, false}));

    tick(MediaRequest::STOP);   // a second press starts nothing
    CHECK(plays == 0 && stops == 1 && heard.size() == 2);

    tick(MediaRequest::PLAY);
    CHECK(plays == 1 && playing);
    CHECK(heard == std::vector<bool>({true, false, true}));

    playing = false;            // the song ends by itself
    tick(MediaRequest::NONE);
    CHECK(heard.size() == 4 && !heard.back());

    // START that auditions a file and starts no transport: no control.
    ptshell::media_tick(MediaRequest::PLAY, published, [] { return false; }, [] {}, [] {},
                        [&](bool p) { heard.push_back(p); });
    CHECK(heard.size() == 4);

    std::printf("media: %s\n", g_failed ? "FAIL" : "PASS");
    return g_failed ? 1 : 0;
}
