#pragma once

// Undo and redo of parameter changes (songcore/param_lock.h): PARAM's edits and the rack's takes. An
// entry is one step's changes before and after. Entries of one take, or of one action, share a group:
// they can go back one step at a time or all together. Kept in memory only; a new or loaded project
// starts empty.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "songcore/model.h"

namespace pt::ui {

using StepLocks = std::map<std::string, int>;

class ParamHistory {
public:
    static constexpr size_t LIMIT = 2048;   // entries; the oldest go first

    uint32_t new_group() { return ++groups_; }

    void clear() {
        done_.clear();
        undone_.clear();
    }

    // Step `step` of phrase `phrase` went from `before` to `after`. Repeats on one step in one group are
    // one entry.
    void record(int phrase, int step, const StepLocks& before, const StepLocks& after, uint32_t group) {
        if (before == after) return;
        undone_.clear();
        if (!done_.empty()) {
            Entry& last = done_.back();
            if (last.phrase == phrase && last.step == step && last.group == group) {
                last.after = after;
                if (last.after == last.before) done_.pop_back();
                return;
            }
        }
        done_.push_back({phrase, step, before, after, group});
        if (done_.size() > LIMIT) done_.erase(done_.begin());
    }

    // Takes back the last entry, or every entry of its group. Returns the entries changed; `step` is the
    // last step touched.
    int undo(songcore::Project& p, bool wholeGroup, int& step) { return move(p, done_, undone_, wholeGroup, step, true); }
    int redo(songcore::Project& p, bool wholeGroup, int& step) { return move(p, undone_, done_, wholeGroup, step, false); }

private:
    struct Entry {
        int       phrase, step;
        StepLocks before, after;
        uint32_t  group;
    };

    static int move(songcore::Project& p, std::vector<Entry>& from, std::vector<Entry>& to, bool wholeGroup,
                    int& step, bool back) {
        int n = 0;
        while (!from.empty()) {
            Entry e = std::move(from.back());
            from.pop_back();
            if (e.phrase >= 0 && e.phrase < static_cast<int>(p.phrases.size())) {
                p.phrases[static_cast<size_t>(e.phrase)].steps[static_cast<size_t>(e.step)].locks =
                    back ? e.before : e.after;
                step = e.step;
                ++n;
            }
            const uint32_t group = e.group;
            to.push_back(std::move(e));
            if (!wholeGroup || from.empty() || from.back().group != group) break;
        }
        return n;
    }

    std::vector<Entry> done_, undone_;
    uint32_t           groups_ = 0;
};

}  // namespace pt::ui
