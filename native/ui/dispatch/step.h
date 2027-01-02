#pragma once

// Steps through a pool, for the dispatcher's files and TABLETOP's controller.

#include <algorithm>

namespace pt::ui {

/** B+LEFT/RIGHT through a pool of `count` items, wrapping at both ends. */
inline int step_wrapping(int value, int delta, int count) {
    return ((value + delta) % count + count) % count;
}

/** B+UP/DOWN through the same pool, 16 at a time. Stops at the ends, where a single step wraps. */
inline int page_clamping(int value, int direction, int count) {
    return std::clamp(value + direction * 16, 0, count - 1);
}

}  // namespace pt::ui
