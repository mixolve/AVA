#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace dyn::dsp
{
class TruePeakLimiter
{
public:
private:
    static constexpr int radius = 48;
    static constexpr int maxFactor = 16;
    // -0.1 dBTP: headroom for what the finite detector and gain movement add.
    static constexpr double ceiling = 0.9885530946569389;
    // The gain holds each peak this far around a sample and fades over the
    // rest of the FIR footprint, so it never steps inside the lookahead.
    static constexpr std::size_t hold = radius / 2;
    static constexpr std::size_t fadeCount = 2 * (radius - hold) + 1;
    static constexpr std::size_t tapCount = 2 * radius + 1;
    using PhaseTable = std::array<std::array<double, tapCount>, maxFactor>;

public:
    static constexpr int delaySamples = 2 * radius;
    using Stereo = std::array<double, 2>;

    void reset() noexcept
    {
        history = {};
        peaks = {};
        gains.fill(1.0);
        gainPosition = 0;
        position = 0;
    }

    Stereo process(Stereo audio, int factor) noexcept
    {
        history[position] = history[position + tapCount] = audio;
        const auto first = (position + 1) % tapCount;
        const auto& aligned = history[(position + tapCount - radius) % tapCount];
        const auto& previous = history[(position + tapCount - radius - 1) % tapCount];
        auto peak = std::max({std::abs(aligned[0]), std::abs(aligned[1]),
                              std::abs(previous[0]), std::abs(previous[1])});
        const auto phaseStep = maxFactor / factor;
        for (int phase = phaseStep; phase < maxFactor; phase += phaseStep)
        {
            Stereo interpolated {};
            const auto& coefficients = phases[std::size_t(phase)];
            for (std::size_t tap = 0; tap < tapCount; ++tap)
            {
                const auto& sample = history[first + tap];
                interpolated[0] += sample[0] * coefficients[tap];
                interpolated[1] += sample[1] * coefficients[tap];
            }
            peak = std::max({peak, std::abs(interpolated[0]), std::abs(interpolated[1])});
        }

        // Use a common gain for both channels.
        peaks[position] = peak;
        double held = 0.0;
        for (std::size_t i = 0; i <= 2 * hold; ++i)
            held = std::max(held, peaks[(position + tapCount - i) % tapCount]);
        gains[gainPosition] = gains[gainPosition + fadeCount] = ceiling / std::max(ceiling, held);
        gainPosition = (gainPosition + 1) % fadeCount;
        double gain = 0.0;
        for (std::size_t i = 0; i < fadeCount; ++i)
            gain += fadeWeights[i] * gains[gainPosition + i];
        const auto& delayed = history[first];
        position = first;
        return {delayed[0] * gain, delayed[1] * gain};
    }

private:
    static PhaseTable makePhases()
    {
        const auto sinc = [](double x)
        {
            if (std::abs(x) < 1.0e-12) return 1.0;
            const auto angle = std::numbers::pi * x;
            return std::sin(angle) / angle;
        };
        // Kaiser window: stays flat much closer to Nyquist than Lanczos.
        // Its constant denominator is absorbed by the normalisation below.
        const auto bessel = [](double value)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                term *= value * value / (4.0 * k * k);
                sum += term;
            }
            return sum;
        };
        PhaseTable table {};
        for (int phase = 1; phase < maxFactor; ++phase)
        {
            const auto point = double(phase) / maxFactor - 1.0;
            auto& coefficients = table[std::size_t(phase)];
            double sum = 0.0;
            for (std::size_t i = 0; i < tapCount; ++i)
            {
                const auto distance = point - (double(i) - radius);
                coefficients[i] = std::abs(distance) < radius
                    ? sinc(distance) * bessel(10.0 * std::sqrt(1.0 - distance * distance / (radius * radius)))
                    : 0.0;
                sum += coefficients[i];
            }
            for (auto& value : coefficients) value /= sum;
        }
        return table;
    }

    static std::array<double, fadeCount> makeFadeWeights()
    {
        std::array<double, fadeCount> weights {};
        double sum = 0.0;
        for (std::size_t i = 0; i < fadeCount; ++i)
        {
            weights[i] = 1.0 - std::cos(2.0 * std::numbers::pi * double(i + 1) / double(fadeCount + 1));
            sum += weights[i];
        }
        for (auto& weight : weights) weight /= sum;
        return weights;
    }

    inline static const PhaseTable phases = makePhases();
    inline static const std::array<double, fadeCount> fadeWeights = makeFadeWeights();
    std::array<Stereo, 2 * tapCount> history {};
    std::array<double, tapCount> peaks {};
    std::array<double, 2 * fadeCount> gains {};
    std::size_t gainPosition = 0;
    std::size_t position = 0;
};
}
