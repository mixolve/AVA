#pragma once
#include <algorithm>
#include <array>

namespace nst
{
inline constexpr double minStrength = 0.1, maxStrength = 0.66;
inline constexpr int maxSteps = 16, maxSeed = 99'999;
inline constexpr std::array splitChunkCounts { 2, 4, 8 };

inline constexpr bool isChunkCount(int count) noexcept
{
    return count == 1 || std::find(splitChunkCounts.begin(), splitChunkCounts.end(), count)
                             != splitChunkCounts.end();
}
}
