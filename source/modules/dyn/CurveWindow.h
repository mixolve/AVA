#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dyn::dsp
{
// A running average whose weights rise or fall exponentially along the window:
// LOOK-CURVE makes the transition early, linear or late.
// Processing is allocation-free and amortised O(1) per sample.
class CurveWindow
{
public:
    void prepare(const double sampleRate)
    {
        history.assign(static_cast<size_t>(std::ceil(std::max(1.0, sampleRate) * 0.030)) + 2, 0.0);
        reset();
    }

    void reset() noexcept
    {
        std::fill(history.begin(), history.end(), 0.0);
        writeIndex = 0;
        window = 0;
        curve = 0.0;
        weightedSum = 0.0;
        sinceRebuild = 0;
    }

    int capacity() const noexcept { return static_cast<int>(history.size()); }

    // The value enters the window; a length of 0 only remembers it.
    // The curve spans that many samples: the window, or one sample less.
    double process(const double value, const int length, const int span, const double lookCurve) noexcept
    {
        const auto amount = std::clamp(lookCurve, -1.0, 1.0);
        if (length > 0)
        {
            if (length != window || std::abs(amount - curve) > 1.0e-12)
            {
                window = length;
                curve = amount;
                constexpr double maximumExponent = 4.605170185988091;
                const auto exponent = 4.0 * std::atanh(std::abs(amount)
                    * std::tanh(maximumExponent * 0.25));
                weightRatio = std::exp((amount > 0.0 ? -exponent : exponent) / span);
                oldestWeight = std::pow(weightRatio, window);
                normalisation = 0.0;
                auto weight = 1.0;
                for (int age = 0; age < window; ++age)
                {
                    normalisation += weight;
                    weight *= weightRatio;
                }
                sinceRebuild = window;
            }

            // Periodic exact recomputation bounds numerical drift even for
            // late curves (ratio > 1), with amortised constant work/sample.
            if (++sinceRebuild >= window)
            {
                weightedSum = value;
                auto weight = weightRatio;
                for (int age = 1; age < window; ++age)
                {
                    weightedSum += weight * readAge(age);
                    weight *= weightRatio;
                }
                sinceRebuild = 0;
            }
            else
                weightedSum = weightRatio * weightedSum + value - oldestWeight * readAge(window);
        }
        else
            window = 0;

        history[writeIndex] = value;
        writeIndex = (writeIndex + 1) % history.size();
        return weightedSum / normalisation;
    }

private:
    double readAge(const int age) const noexcept
    {
        return history[(writeIndex + history.size() - static_cast<size_t>(age)) % history.size()];
    }

    std::vector<double> history;
    size_t writeIndex = 0;
    int window = 0;
    int sinceRebuild = 0;
    double curve = 0.0;
    double weightRatio = 1.0;
    double oldestWeight = 1.0;
    double normalisation = 1.0;
    double weightedSum = 0.0;
};
}
