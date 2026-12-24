#pragma once

#include "CurveWindow.h"
#include <algorithm>
#include <cmath>

namespace dyn::dsp
{
// Curve-weighted finite transition for TENSION's forecast gain in log space.
// The caller supplies a peak-window detector envelope (already previewing the
// delayed carrier), so this smoother must NOT delay its output again.
// Both upward expansion and downward attenuation are preserved.
// Lookahead=0 is an exact gain bypass.
class LookaheadTensionShaper
{
public:
    void prepare(const double sampleRate) { transition.prepare(sampleRate); }
    void reset() noexcept { transition.reset(); }

    double process(const double targetGain, const int lookaheadSamples,
                   const double lookCurve) noexcept
    {
        if (transition.capacity() == 0) return targetGain;

        const auto lookahead = std::clamp(lookaheadSamples, 0, transition.capacity() - 2);
        // TENSION includes both downward attenuation and upward expansion.
        // Clamping to [0,1] (as the compressor lookahead does) loses boosts.
        const auto logGain = std::log(std::clamp(targetGain, 1.0e-12, 1.0e12));
        const auto shaped = transition.process(logGain, lookahead > 0 ? lookahead + 1 : 0, lookahead, lookCurve);
        return lookahead == 0 ? targetGain : std::exp(shaped);
    }

private:
    CurveWindow transition;
};
}
