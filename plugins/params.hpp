#pragma once

#include <algorithm>
#include <cmath>

namespace rackfx {
// Host parameters use [0,1]. Processors work in the units shown to the user.
struct Param {
    const char* name;
    const char* unit;
    float lo, hi, initial;
    float step = 0;
    const char* const* labels = nullptr;

    float plain(float value) const {
        if (!std::isfinite(value)) return initial;
        float x = lo + std::clamp(value, 0.f, 1.f) * (hi - lo);
        if (step > 0) x = lo + std::round((x - lo) / step) * step;
        return std::clamp(x, lo, hi);
    }
    float normalized(float x) const {
        return std::clamp(((std::isfinite(x) ? x : initial) - lo) / (hi - lo), 0.f, 1.f);
    }
};
} // namespace rackfx
