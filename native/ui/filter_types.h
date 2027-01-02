#pragma once

// An instrument's filters, as the model stores them.

#include <string>
#include <vector>

namespace pt::ui {

inline const std::vector<std::string>& filter_types() {
    static const std::vector<std::string> v{"off", "lp", "ld", "k35", "bp", "nt", "hp"};
    return v;
}

}  // namespace pt::ui
