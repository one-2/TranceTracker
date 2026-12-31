#pragma once

// The app's MP3 encoder: songcore::Mp3Encoder on the vendored libmp3lame.

#include <memory>

#include "songcore/mp3_export.h"

namespace ptmp3 {

std::unique_ptr<songcore::Mp3Encoder> make_lame_encoder();

}  // namespace ptmp3
