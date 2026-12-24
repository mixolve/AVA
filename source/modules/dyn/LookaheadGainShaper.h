#pragma once

#include "CurveWindow.h"
#include "HoldWindow.h"
#include <algorithm>

namespace dyn::dsp
{
// First find the strongest reduction in the lookahead window, then apply
// a finite curve-weighted transition. Shaping individual carrier samples
// instead modulates steady-tone gain and introduces harmonic distortion.
// Each peak stays in the window long enough for the transition to reach it
// by its carrier deadline. Recovery follows the window without an extra tail.
class LookaheadGainShaper
{
public:
    void prepare(const double sampleRate)
    {
        transition.prepare(sampleRate);
        futureReduction.prepare(std::max(1.0, sampleRate), 0.030);
        reset();
    }

    void reset() noexcept
    {
        transition.reset();
        futureReduction.reset();
    }

    double process(const double currentGain, const int lookaheadSamples,
                   const double lookCurve) noexcept
    {
        const auto instant = std::clamp(currentGain, 0.0, 1.0);
        if (transition.capacity() == 0) return instant;
        const auto length = std::clamp(lookaheadSamples, 0, transition.capacity() - 1);
        const auto strongest = futureReduction.process(1.0 - instant, length);
        const auto shaped = transition.process(strongest, length, length, lookCurve);
        if (length == 0) return instant;

        // The finite transition anticipates increases in reduction. Once the
        // window recovers, do not extend the compressor's programmed RELEASE.
        return 1.0 - std::min(strongest, std::clamp(shaped, 0.0, 1.0));
    }

private:
    HoldWindow futureReduction;
    CurveWindow transition;
};
}
