#pragma once

// The send buses as a graph: which sends would close a loop, and the order the engine runs the buses
// in. Pure; the control thread and the tests call it, never the audio thread.

#include <array>
#include <cstddef>
#include <cstdint>

#include "send_cells.h"

namespace songcore {

// [from][to] = the send level 00-FF.
using BusMatrix = std::array<std::array<uint8_t, BUS_COUNT>, BUS_COUNT>;
using BusOrder  = std::array<uint8_t, BUS_COUNT>;

// With no send to force another order: DEL, then REV (the delay's feed into the reverb), then 3..8.
inline constexpr BusOrder BUS_DEFAULT_ORDER = {BUS_DEL, BUS_REV, 2, 3, 4, 5, 6, 7};

/** Would a send `from` → `to` close a loop, given the sends already there? */
inline bool bus_send_makes_loop(const BusMatrix& m, int from, int to) {
    if (from == to) return true;
    bool seen[BUS_COUNT] = {};
    int  stack[BUS_COUNT];
    int  top   = 0;
    stack[top++] = to;
    seen[to]     = true;
    while (top > 0) {
        const int at = stack[--top];
        for (int next = 0; next < BUS_COUNT; ++next) {
            if (next == at || m[at][next] == 0) continue;
            if (next == from) return true;
            if (!seen[next]) {
                seen[next]   = true;
                stack[top++] = next;
            }
        }
    }
    return false;
}

/** Every bus once, sources before what they feed. Loading and editing let no loop in; should one
 *  arrive, the engine drops a send to a bus that already ran. */
inline BusOrder bus_order(const BusMatrix& m) {
    BusOrder order{};
    bool     done[BUS_COUNT] = {};
    for (int n = 0; n < BUS_COUNT; ++n) {
        int pick = -1, first = -1;
        for (const uint8_t p : BUS_DEFAULT_ORDER) {
            if (done[p]) continue;
            if (first < 0) first = p;
            bool fed = false;
            for (int i = 0; i < BUS_COUNT; ++i)
                if (i != p && !done[i] && m[i][p] != 0) fed = true;
            if (!fed) { pick = p; break; }
        }
        if (pick < 0) pick = first;
        order[static_cast<size_t>(n)] = static_cast<uint8_t>(pick);
        done[pick] = true;
    }
    return order;
}

}  // namespace songcore
