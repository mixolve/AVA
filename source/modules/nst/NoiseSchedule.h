#pragma once
#include <cmath>
#include <stdexcept>
#include <vector>

namespace nst::native {
// Warping the strength-scaled grid can push the second step above the initial noise budget.
inline std::vector<float> pingpongSchedule(int steps, float strength) {
    if (steps < 1 || !std::isfinite(strength) || strength <= 0.f || strength > 1.f)
        throw std::invalid_argument("Invalid sampling schedule");
    std::vector<float> times(static_cast<size_t>(steps + 1));
    times.front() = strength;
    for (int i = 1; i < steps; ++i) {
        const float t = 1.f - static_cast<float>(i) / static_cast<float>(steps);
        times[static_cast<size_t>(i)] = strength / (1.f + std::exp(2.f - t * 8.2f));
    }
    times.back() = 0.f;
    return times;
}
}
