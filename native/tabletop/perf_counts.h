#pragma once

// The TABLETOP devices by kind, for the performance log: what PerfInfo::tabletopCounts takes.

#include <string>
#include <utility>
#include <vector>

#include "tabletop/rig.h"
#include "tabletop/state.h"
#include "ui/app_state.h"

namespace pt::tabletop {

inline std::vector<std::pair<std::string, int>> perf_counts(const pt::ui::AppState& s) {
    int n[KIND_COUNT] = {};
    if (s.tabletop.open) {
        for (int i = 0; i < s.tabletop.rig.count; ++i) ++n[static_cast<int>(s.tabletop.rig.device[i].kind)];
    } else if (s.project && s.project->tabletop.present) {
        // ⚠️ `type` is text from the file: only its match in KINDS is counted, never the text itself.
        for (const songcore::TableDevice& d : s.project->tabletop.devices)
            for (int k = 0; k < KIND_COUNT; ++k)
                if (d.type == stored_name(static_cast<DeviceKind>(k))) {
                    ++n[k];
                    break;
                }
    }
    std::vector<std::pair<std::string, int>> out;
    for (int k = 0; k < KIND_COUNT; ++k)
        if (n[k] > 0) out.emplace_back(KINDS[k].name, n[k]);
    return out;
}

}  // namespace pt::tabletop
