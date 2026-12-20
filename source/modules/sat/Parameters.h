#pragma once

#include <array>

namespace ava::modules::sat
{
inline constexpr float harmonicOffDb = -99.0f;
// Width of the unscaled sigmoid between 10% and 90%.
inline constexpr float dynamicsSigmoidWidthDb = 38.17f;
inline constexpr float dynamicsKneeDefaultDb = 12.0f;
inline constexpr std::array<int, 5> latency { 0, 32, 40, 42, 43 };

struct Parameters
{
    float inGainDb = 0.0f;
    float even = 0.0f, odd = 0.0f;
    // Indices are harmonic order minus one (H1..H8). H1 is the wet source, unity by default.
    std::array<float, 8> harmonicsDb { 0.0f, harmonicOffDb, harmonicOffDb, harmonicOffDb,
                                       harmonicOffDb, harmonicOffDb, harmonicOffDb, harmonicOffDb };
    std::array<bool, 8> harmonicPhaseInverted {};
    float makeSideMs = 0.0f, makeSideLr = 0.0f; // makeSideLr is the MIX of SIDE LR
    float makeSideMsDriveDb = 0.0f; // input gain of SIDE MS alone
    float makeSideLrBias = 12.0f; // dB: the most either channel is raised or lowered
    float dynamics = 0.0f, mix = 100.0f, outputDb = 0.0f;
    // IMPACT detector defaults: instantaneous attack, 40 ms release,
    // -18 dBFS threshold and 12 dB knee.
    float dynamicsAttackMs = 0.0f;
    float dynamicsReleaseMs = 40.0f;
    float dynamicsSensitivityDb = -18.0f;
    float dynamicsKneeDb = dynamicsKneeDefaultDb;
    int oversample = 0;
    bool delta = false, dc = false, autoGain = false;
    bool bypassed = false, hidden = true;
};
}
