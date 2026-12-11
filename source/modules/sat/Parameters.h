#pragma once

#include <array>

namespace ava::modules::sat
{
inline constexpr float harmonicOffDb = -60.0f;
inline constexpr std::array<int, 5> latency { 0, 32, 40, 42, 43 };

struct Parameters
{
    float driveDb = 0.0f;
    float even = 100.0f, odd = 100.0f;
    std::array<float, 4> harmonicsDb { harmonicOffDb, harmonicOffDb, harmonicOffDb, harmonicOffDb };
    float makeSide = 0.0f, makeSideLr = 0.0f;
    float dynamics = 0.0f, mix = 100.0f, outputDb = 0.0f;
    int oversample = 0;
    bool delta = false, dc = false, autoGain = false;
    bool bypassed = false, hidden = true;
};
}
