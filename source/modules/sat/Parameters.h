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
    // How sharply EVEN and ODD bend: the higher, the louder the upper harmonics.
    float evenCurve = 0.8f, oddCurve = 0.8f;
    bool evenSolo = false, oddSolo = false; // hear only what that knob adds
    std::array<bool, 8> harmonicSolo {}; // the same for H2..H8
    // Indices are harmonic order minus one (H1..H8). H1 is the wet source, unity by default.
    std::array<float, 8> harmonicsDb { 0.0f, harmonicOffDb, harmonicOffDb, harmonicOffDb,
                                       harmonicOffDb, harmonicOffDb, harmonicOffDb, harmonicOffDb };
    std::array<bool, 8> harmonicPhaseInverted {};
    float sideDb = 0.0f; // BIAS: the most a pass is raised or lowered
    float asym = 0.0f; // ASYM: percent of Side taken from the half-waves' difference
    float oddDb = 0.0f; // ODD: like BIAS, but loud against quiet instead of plus against minus
    bool oddTurn = true; // turn the ODD Side by 90 degrees
    float sideMid = 0.0f; // percent: how much of the passes reaches the Mid
    float asymFloorDb = -80.0f; // ASYM: quieter than this there are no half-waves
    bool asymBalance = true; // keep ASYM from making one channel louder
    bool sideBalance = true; // keep SIDE from making one channel louder
    float dynamics = 0.0f, mix = 100.0f, outputDb = 0.0f;
    // IMPACT detector defaults: instantaneous attack, 40 ms release,
    // -18 dBFS threshold and 12 dB knee.
    float dynamicsAttackMs = 0.0f;
    float dynamicsReleaseMs = 40.0f;
    float dynamicsSensitivityDb = -18.0f;
    float dynamicsKneeDb = dynamicsKneeDefaultDb;
    int oversample = 0;
    bool delta = false, dc = false, autoGain = false;
    bool active = true;
};
}
