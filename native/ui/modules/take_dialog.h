#pragma once

// The popup after a render or a take from the tape: keep it as WAV, or make an MP3 below 10 MB.
//   WAV    the file as it is (a phone shares it, a browser downloads it)
//   MP3    converted first, then the same
//   CLOSE

#include <string>
#include <vector>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace pt::ui {

enum class TakeRow { WAV = 0, MP3 = 1, CLOSE = 2, COUNT = 3 };

struct TakeDialogState {
    bool isOpen   = false;
    bool recorded = false;   // from the tape, else from RENDER

    std::vector<std::string> files;   // one, or a WAV per stem; the MP3s once converted
    int cursorRow = 0;

    std::string note;     // what went wrong with the take: "DISK FULL: CUT SHORT"
    long long   wavBytes = 0;
    int         kbps     = 0;   // the MP3's rate (the lowest of several files); 0: no MP3
    std::string noMp3;          // and why not

    bool        converting = false;
    float       progress   = 0.0f;
    std::string result;         // after converting: "MP3 4.2 MB", or why it failed
};

// The rows under the cursor's reach: converting leaves none, and a file that is an MP3 already leaves
// CLOSE alone.
inline bool take_row_works(const TakeDialogState& s, TakeRow row) {
    if (row == TakeRow::CLOSE) return true;
    if (s.files.empty() || s.files[0].size() < 4 || s.files[0].compare(s.files[0].size() - 4, 4, ".wav") != 0)
        return false;
    return row == TakeRow::WAV || s.kbps > 0;
}

void draw_take_dialog(Canvas& c, const TakeDialogState& s, const Theme& t);

}  // namespace pt::ui
