#include "Processor.h"
#include "../shared/DspUtilities.h"

#include <algorithm>
#include <cmath>

namespace ava::modules::lcr {
namespace {
// Centre gains for x_L and x_R from powers a, d and real cross-power b (eqs 12-15).
inline void centreGains(float a, float b, float d, float& left, float& right) noexcept
{
    left = right = 0.0f;
    b = std::min(b, 0.999999f * std::min(a, d)); // the centre cannot exceed either channel
    if (!(b > 0.0f)) return;
    const double det = double(a) * d - double(b) * b;
    if (!(det > 0.0)) return;
    left = float(double(b) * (double(d) - b) / det);
    right = float(double(b) * (double(a) - b) / det);
}
}

void Processor::prepare(const double sampleRate)
{
    sampleRateHz = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (int i = 0; i < int(ffts.size()); ++i)
        if (ffts[size_t(i)] == nullptr) ffts[size_t(i)] = std::make_unique<juce::dsp::FFT>(10 + i);
    for (auto& channel : input) channel.assign(maxLatencySamples, 0.0);
    for (auto& channel : output) channel.assign(maxLatencySamples, 0.0f);
    for (auto& channel : spectrum) channel.assign(2 * maxFftSize, 0.0f);
    window.assign(maxLatencySamples, 0.0f);
    powerLeft.assign(maxBins, 0.0f);
    powerRight.assign(maxBins, 0.0f);
    cross.assign(maxBins, 0.0f);
    for (auto& values : mask) values.assign(maxBins, 0.0f);
    gainStep = 1.0 - std::exp(-1.0 / (0.01 * sampleRateHz));
    windowSize = 0; // rebuild the window table
    setParameters(parameters);
    reset();
}

void Processor::reset() noexcept
{
    position = hopFill = 0;
    for (auto& channel : input) std::fill(channel.begin(), channel.end(), 0.0);
    for (auto& channel : output) std::fill(channel.begin(), channel.end(), 0.0f);
    std::fill(powerLeft.begin(), powerLeft.end(), 0.0f);
    std::fill(powerRight.begin(), powerRight.end(), 0.0f);
    std::fill(cross.begin(), cross.end(), 0.0f);
    for (auto& values : mask) std::fill(values.begin(), values.end(), 0.0f);
    centerGain = centerTarget;
    leftGain = leftTarget;
    rightGain = rightTarget;
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const bool wasActive = parameters.active;
    parameters = p;
    const auto linear = [](float db, bool mute) {
        return mute || db <= float(ava::modules::dsp::gainMuteThresholdDb) ? 0.0 : std::pow(10.0, db / 20.0);
    };
    centerTarget = linear(parameters.centerDb, parameters.centerMute);
    const double sides = linear(parameters.sidesDb, parameters.sidesMute);
    leftTarget = sides * linear(parameters.leftDb, parameters.leftMute);
    rightTarget = sides * linear(parameters.rightDb, parameters.rightMute);
    if (window.empty()) return;

    const int nextWindow = windowSizes[size_t(std::clamp(parameters.window, 0, int(windowSizes.size()) - 1))];
    const int nextHop = nextWindow / overlaps[size_t(std::clamp(parameters.overlap, 0, int(overlaps.size()) - 1))];
    const int nextFft = nextWindow * padding;
    const bool rebuild = nextWindow != windowSize || nextHop != hopSize || nextFft != fftSize;
    if (nextWindow != windowSize)
        for (int n = 0; n < nextWindow; ++n)
            window[size_t(n)] = float(std::sin(juce::MathConstants<double>::pi * (n + 0.5) / nextWindow));
    windowSize = nextWindow;
    hopSize = nextHop;
    fftSize = nextFft;
    fftIndex = juce::roundToInt(std::log2(double(fftSize))) - 10;

    const auto keep = [this](float ms) {
        return ms > 0.0f ? float(std::exp(-double(hopSize) / (0.001 * ms * sampleRateHz))) : 0.0f;
    };
    statisticsKeep = keep(parameters.smoothMs);
    maskKeep = keep(parameters.maskSmoothMs);
    // A new frame layout, or a stage switched back on, must not replay old audio.
    if (rebuild || wasActive != parameters.active) reset();
}

void Processor::process(double& left, double& right) noexcept
{
    if (window.empty()) return;
    const auto index = size_t(position);
    const double dryLeft = input[0][index], dryRight = input[1][index];
    const double centreLeft = output[0][index], centreRight = output[1][index];
    input[0][index] = left;
    input[1][index] = right;
    output[0][index] = output[1][index] = 0.0f;
    if (++position == windowSize) position = 0;
    if (++hopFill >= hopSize) { hopFill = 0; processFrame(); }

    centerGain += gainStep * (centerTarget - centerGain);
    leftGain += gainStep * (leftTarget - leftGain);
    rightGain += gainStep * (rightTarget - rightGain);
    left = leftGain * dryLeft + (centerGain - leftGain) * centreLeft;
    right = rightGain * dryRight + (centerGain - rightGain) * centreRight;
}

void Processor::processFrame() noexcept
{
    auto& fft = *ffts[size_t(fftIndex)];
    for (size_t channel = 0; channel < 2; ++channel) {
        auto& data = spectrum[channel];
        std::fill(data.begin(), data.begin() + 2 * fftSize, 0.0f);
        for (int n = 0; n < windowSize; ++n)
            data[size_t(n)] = float(input[channel][size_t((position + n) % windowSize)]) * window[size_t(n)];
        fft.performRealOnlyForwardTransform(data.data(), true);
    }

    const bool primary = parameters.method == 1;
    float* const l = spectrum[0].data();
    float* const r = spectrum[1].data();
    for (int k = 0; k <= fftSize / 2; ++k) {
        const float lr = l[2 * k], li = l[2 * k + 1], rr = r[2 * k], ri = r[2 * k + 1];
        const auto bin = size_t(k);
        const auto average = [this](float& state, float value) { state = value + statisticsKeep * (state - value); };
        average(powerLeft[bin], lr * lr + li * li);
        average(powerRight[bin], rr * rr + ri * ri);
        average(cross[bin], lr * rr + li * ri);
        const float a = powerLeft[bin], b = cross[bin], d = powerRight[bin];

        std::array<float, 4> gain {}; // centre left from (L, R), centre right from (L, R)
        if (!primary) {
            centreGains(a, b, d, gain[0], gain[1]);
            gain[2] = gain[0];
            gain[3] = gain[1];
        } else {
            // Rotate the scene to the middle, extract there, rotate back (eqs 16-22).
            const float theta = 0.5f * std::atan2(a - d, 2.0f * b);
            const float c = std::cos(theta), s = std::sin(theta);
            const float c11 = c * c * a - 2.0f * s * c * b + s * s * d;
            const float c22 = s * s * a + 2.0f * s * c * b + c * c * d;
            const float c12 = c * s * (a - d) + (c * c - s * s) * b;
            float gl = 0.0f, gr = 0.0f;
            centreGains(c11, c12, c22, gl, gr);
            const float p = gl * c + gr * s, q = -gl * s + gr * c;
            gain = { (c + s) * p, (c + s) * q, (c - s) * p, (c - s) * q };
        }
        for (size_t i = 0; i < 4; ++i)
            mask[i][bin] = gain[i] + maskKeep * (mask[i][bin] - gain[i]);

        l[2 * k] = mask[0][bin] * lr + mask[1][bin] * rr;
        l[2 * k + 1] = mask[0][bin] * li + mask[1][bin] * ri;
        r[2 * k] = mask[2][bin] * lr + mask[3][bin] * rr;
        r[2 * k + 1] = mask[2][bin] * li + mask[3][bin] * ri;
    }

    const float scale = 2.0f / float(windowSize / hopSize); // squared sine windows add up to overlap / 2
    for (size_t channel = 0; channel < 2; ++channel) {
        auto* data = spectrum[channel].data();
        for (int k = fftSize / 2 + 1; k < fftSize; ++k) {
            data[2 * k] = data[2 * (fftSize - k)];
            data[2 * k + 1] = -data[2 * (fftSize - k) + 1];
        }
        fft.performRealOnlyInverseTransform(data);
        for (int n = 0; n < windowSize; ++n)
            output[channel][size_t((position + n) % windowSize)] += data[n] * window[size_t(n)] * scale;
    }
}

}
