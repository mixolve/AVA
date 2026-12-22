#include "Processor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ava::modules::mts {
namespace {
// -1..1, the same for a seed, channel and bin on every machine.
inline double offsetFor(int seed, int channel, int bin) noexcept
{
    auto x = (std::uint64_t(seed) << 40) ^ (std::uint64_t(channel) << 32) ^ std::uint64_t(bin);
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    x ^= x >> 31;
    return double(x >> 11) / double(1ull << 52) - 1.0;
}
// A point going to and fro between -1 and 1; evenly spread for an even phase.
inline double swing(double phase) noexcept
{
    return 4.0 * std::abs(phase - std::floor(phase) - 0.5) - 1.0;
}
// Share of the scattered part that survives overlap-add of sine-windowed frames.
constexpr double scatteredKept = 0.58;
}

void Processor::prepare(const double sampleRate)
{
    sampleRateHz = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (int i = 0; i < int(ffts.size()); ++i)
        if (ffts[size_t(i)] == nullptr) ffts[size_t(i)] = std::make_unique<juce::dsp::FFT>(9 + i);
    for (size_t channel = 0; channel < 2; ++channel) {
        input[channel].assign(maxLatencySamples, 0.0f);
        output[channel].assign(maxLatencySamples, 0.0f);
        spectrum[channel].assign(2 * maxLatencySamples, 0.0f);
        rotationReal[channel].assign(maxBins, 1.0f);
        rotationImaginary[channel].assign(maxBins, 0.0f);
    }
    window.assign(maxLatencySamples, 0.0f);
    windowSize = 0; // rebuild the window and the rotations
    setParameters(parameters);
    reset();
}

void Processor::reset() noexcept
{
    position = hopFill = 0;
    travelled = 0.0;
    for (size_t channel = 0; channel < 2; ++channel) {
        std::fill(input[channel].begin(), input[channel].end(), 0.0f);
        std::fill(output[channel].begin(), output[channel].end(), 0.0f);
    }
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const auto previous = parameters;
    parameters = p;
    if (window.empty()) return;

    const int nextWindow = windowSizes[size_t(std::clamp(parameters.window, 0, int(windowSizes.size()) - 1))];
    const int nextHop = nextWindow / overlaps[size_t(std::clamp(parameters.overlap, 0, int(overlaps.size()) - 1))];
    const bool resized = nextWindow != windowSize;
    const bool rebuild = resized || nextHop != hopSize;
    if (resized)
        for (int n = 0; n < nextWindow; ++n)
            window[size_t(n)] = float(std::sin(juce::MathConstants<double>::pi * (n + 0.5) / nextWindow));
    windowSize = nextWindow;
    hopSize = nextHop;
    if (resized || previous.mode != parameters.mode || previous.move != parameters.move
        || ! juce::exactlyEqual(previous.widthHz, parameters.widthHz) || ! juce::exactlyEqual(previous.amount, parameters.amount) || previous.seed != parameters.seed
        || ! juce::exactlyEqual(previous.protectHz, parameters.protectHz)
        || ! juce::exactlyEqual(previous.protectTopHz, parameters.protectTopHz))
        buildRotations();
    // A new frame layout, or a stage switched back on, must not replay old audio.
    if (rebuild || previous.active != parameters.active) reset();
}

void Processor::buildRotations() noexcept
{
    constexpr double pi = juce::MathConstants<double>::pi;
    const double amount = std::clamp(double(parameters.amount) * 0.01, 0.0, 1.0);
    // Offsets spread over +-amount*pi keep this much of the original in place;
    // the rest is scattered and loses level when frames overlap. Make it up.
    const double kept = amount > 0.0 ? std::sin(amount * pi) / (amount * pi) : 1.0;
    const double gain = 1.0 / std::sqrt(kept * kept + (1.0 - kept * kept) * scatteredKept);
    const double top = parameters.protectTopHz < 20000.0f ? double(parameters.protectTopHz) : sampleRateHz;
    if (parameters.mode == 1) {
        // Bands go in pairs, one to each side, so the channels stay balanced;
        // which side comes first is random. The sine meets zero between pairs.
        const double width = std::max(1.0, double(parameters.widthHz));
        for (int k = 0; k <= windowSize / 2; ++k) {
            const double frequency = double(k) * sampleRateHz / windowSize;
            double lean = 0.0;
            if (k != 0 && k != windowSize / 2 && frequency >= parameters.protectHz && frequency <= top) {
                const double x = frequency / width;
                const int pair = int(x / 2.0);
                double way = offsetFor(parameters.seed, 3, pair) < 0.0 ? -1.0 : 1.0;
                if (parameters.move) {
                    const double own = offsetFor(5, 0, pair);
                    way = swing(0.5 * offsetFor(4, 0, pair) + travelled * std::copysign(1.0 + 0.5 * std::abs(own), own));
                }
                lean = amount * way * std::clamp(2.0 * std::sin(pi * x), -1.0, 1.0);
            }
            for (size_t channel = 0; channel < 2; ++channel) {
                rotationReal[channel][size_t(k)] = float(channel == 0 ? 1.0 + lean : 1.0 - lean);
                rotationImaginary[channel][size_t(k)] = 0.0f;
            }
        }
        return;
    }
    for (size_t channel = 0; channel < 2; ++channel) {
        for (int k = 0; k <= windowSize / 2; ++k) {
            const bool untouched = k == 0 || k == windowSize / 2
                || double(k) * sampleRateHz / windowSize < parameters.protectHz
                || double(k) * sampleRateHz / windowSize > top;
            double offset = 0.0;
            if (! untouched && parameters.move) {
                // Every bin swings from its own start at its own speed and way.
                const double start = 0.5 * offsetFor(1, int(channel), k);
                const double own = offsetFor(2, int(channel), k);
                offset = swing(start + travelled * std::copysign(1.0 + 0.5 * std::abs(own), own));
            } else if (! untouched) {
                offset = offsetFor(parameters.seed, int(channel), k);
            }
            const double angle = amount * pi * offset;
            const double scale = untouched ? 1.0 : gain;
            rotationReal[channel][size_t(k)] = float(scale * std::cos(angle));
            rotationImaginary[channel][size_t(k)] = float(scale * std::sin(angle));
        }
    }
}

void Processor::process(double& left, double& right) noexcept
{
    if (window.empty()) return;
    const auto index = size_t(position);
    const double outputLeft = output[0][index], outputRight = output[1][index];
    input[0][index] = float(left);
    input[1][index] = float(right);
    output[0][index] = output[1][index] = 0.0f;
    if (++position == windowSize) position = 0;
    if (++hopFill >= hopSize) { hopFill = 0; processFrame(); }
    left = outputLeft;
    right = outputRight;
}

void Processor::processFrame() noexcept
{
    auto& fft = *ffts[size_t(juce::roundToInt(std::log2(double(windowSize))) - 9)];
    const float scale = 2.0f / float(windowSize / hopSize); // squared sine windows add up to overlap / 2
    if (moving()) {
        travelled += hopSize / (sampleRateHz * std::max(1.0, double(parameters.periodS)));
        buildRotations();
    }
    for (size_t channel = 0; channel < 2; ++channel) {
        auto* data = spectrum[channel].data();
        std::fill(data, data + 2 * windowSize, 0.0f);
        for (int n = 0; n < windowSize; ++n)
            data[n] = input[channel][size_t((position + n) % windowSize)] * window[size_t(n)];
        fft.performRealOnlyForwardTransform(data, true);
        for (int k = 0; k <= windowSize / 2; ++k) {
            const float re = data[2 * k], im = data[2 * k + 1];
            const float c = rotationReal[channel][size_t(k)], s = rotationImaginary[channel][size_t(k)];
            data[2 * k] = re * c - im * s;
            data[2 * k + 1] = re * s + im * c;
        }
        for (int k = windowSize / 2 + 1; k < windowSize; ++k) {
            data[2 * k] = data[2 * (windowSize - k)];
            data[2 * k + 1] = -data[2 * (windowSize - k) + 1];
        }
        fft.performRealOnlyInverseTransform(data);
        for (int n = 0; n < windowSize; ++n)
            output[channel][size_t((position + n) % windowSize)] += data[n] * window[size_t(n)] * scale;
    }
}

}
