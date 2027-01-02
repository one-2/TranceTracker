#pragma once

// TABLETOP's buttons and what they do to the song. Its functions are in layers/tabletop*.cpp. It knows
// the app only through `Host` (tabletop_host.h).

#include "ui/dispatch/tabletop_host.h"

namespace pt::ui {

class TabletopController {
  public:
    explicit TabletopController(Host& app) : app_(app) {}

  private:
    Host& app_;
};

}  // namespace pt::ui
