#pragma once

#include <array>

namespace ava::modules::sat
{
inline constexpr float harmonicOffDb = -99.0f;
// The original IMPACT detector has a 10%-to-90% width of ~38.17 dB.
// Keep this reference independent from the user-facing KNEE default, so
// a 12 dB knee actually has a 12 dB transition instead of the old curve.
inline constexpr float dynamicsOriginalKneeWidthDb = 38.17f;
inline constexpr float dynamicsKneeDefaultDb = 12.0f;
inline constexpr std::array<int, 5> latency { 0, 32, 40, 42, 43 };

struct Parameters
{
    float inGainDb = 0.0f;
    float even = 100.0f, odd = 100.0f;
    // Indices are harmonic order minus one (H1..H8). H1 is the wet source, unity by default.
    std::array<float, 8> harmonicsDb { 0.0f, harmonicOffDb, harmonicOffDb, harmonicOffDb,
                                       harmonicOffDb, harmonicOffDb, harmonicOffDb, harmonicOffDb };
    std::array<bool, 8> harmonicPhaseInverted {};
    float makeSideMs = 0.0f, makeSideLr = 0.0f;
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
