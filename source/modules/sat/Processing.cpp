#include "Processor.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ava::modules::sat
{
void Processor::HalfBand::prepare(size_t halfLength)
{
    radius = halfLength;
    double sum = 0;
    for (size_t i = 0; i < 2 * radius; ++i)
    {
        const auto phase = double(i) + 0.5 - double(radius);
        const auto x = std::numbers::pi * phase;
        const auto angle = x / double(radius);
        const auto window = 0.42 + 0.5 * std::cos(angle) + 0.08 * std::cos(2 * angle);
        taps[i] = window * std::sin(x) / x;
        sum += taps[i];
    }
    for (auto& tap : taps) tap /= sum;
}

double Processor::HalfBand::filter(const std::array<double, 32>& history, size_t index) const noexcept
{
    double sum = 0;
    for (size_t i = 0; i < radius; ++i)
        sum += taps[i] * (history[(index - i) & 31] + history[(index - (2 * radius - 1 - i)) & 31]);
    return sum;
}

void Processor::prepare(double sampleRate)
{
    const auto rate = std::max(1.0, sampleRate);
    smoothRate = -std::expm1(-1.0 / (rate * 0.003));
    dcRate = -std::expm1(-2 * std::numbers::pi * 8.0 / rate);
    rmsRate = -std::expm1(-1.0 / (rate * 0.25));
    gainRate = -std::expm1(-1.0 / (rate * 0.08));
    release = std::exp(-1.0 / (rate * 0.04));
    // Each pair contributes 2 * radius / 2^stage samples at the input rate.
    for (size_t i = 0; i < kernels.size(); ++i)
        kernels[i].prepare(size_t(latency[i + 1] - latency[i]) * (size_t(1) << i) / 2);
    reset();
}

void Processor::reset() noexcept
{
    channels = {};
    sideChannel = {};
    lrInputPower = {};
    lrOutputPower = {};
    lrGain = {1.0, 1.0};
    delayIndex = 0;
    peak = inputPower = wetPower = 0;
    compensation = 1;
    running = false;
    current = target;
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const auto nextStages = size_t(std::clamp(p.oversample, 0, int(kernels.size())));
    const bool active = !p.hidden && !p.bypassed;
    const bool restart = nextStages != stages || enabled != active;
    stages = nextStages;
    enabled = active;
    target.driveGain = std::pow(10.0, p.driveDb / 20.0);
    target.even = p.even * 0.01;
    target.odd = p.odd * 0.01;
    for (size_t i = 0; i < target.harmonics.size(); ++i)
        target.harmonics[i] = p.harmonicsDb[i] <= harmonicOffDb ? 0.0 : std::pow(10.0, p.harmonicsDb[i] / 20.0);
    if (current.makeSide == 0.0 && target.makeSide == 0.0 && p.makeSide > 0.0f)
        sideChannel = {};
    target.makeSide = p.makeSide * 0.01;
    if (current.makeSideLr == 0.0 && target.makeSideLr == 0.0 && p.makeSideLr > 0.0f)
    {
        lrInputPower = {};
        lrOutputPower = {};
        lrGain = {1.0, 1.0};
    }
    target.makeSideLr = p.makeSideLr * 0.01;
    target.dynamics = p.dynamics * 0.01;
    target.mix = p.mix * 0.01;
    target.output = std::pow(10.0, p.outputDb / 20.0);
    target.delta = p.delta ? 1 : 0;
    target.dc = p.dc ? 1 : 0;
    target.ag = p.autoGain ? 1 : 0;
    if (restart) reset();
    if (!running) current = target;
}

void Processor::smooth() noexcept
{
    const auto step = [this](double& value, double goal)
    {
        value += smoothRate * (goal - value);
        if (std::abs(goal - value) < 1.0e-10) value = goal;
    };
    step(current.driveGain, target.driveGain);
    step(current.even, target.even);
    step(current.odd, target.odd);
    for (size_t i = 0; i < current.harmonics.size(); ++i)
        step(current.harmonics[i], target.harmonics[i]);
    step(current.makeSide, target.makeSide);
    step(current.makeSideLr, target.makeSideLr);
    step(current.dynamics, target.dynamics);
    step(current.mix, target.mix);
    step(current.output, target.output);
    step(current.delta, target.delta);
    step(current.dc, target.dc);
    step(current.ag, target.ag);
}

double Processor::residual(double input, double driveGain, double amount, bool evenOnly, double evenPolarity) const noexcept
{
    // T2..T5 with Tn(0) removed, so even terms cannot generate audio from silence.
    const auto x = std::clamp(input, -1.0, 1.0);
    const auto x2 = x * x;
    const auto& h = current.harmonics;
    auto even = x2 * (2 * h[0] + 8 * (x2 - 1) * h[2]);
    auto odd = x * ((4 * x2 - 3) * h[1] + ((16 * x2 - 20) * x2 + 5) * h[3]);
    if (driveGain > 1.0)
    {
        // Keep the rational shape fixed and drive it with actual input gain.
        // The inverse gain returns the residual to the original signal scale.
        constexpr double a = 0.8;
        constexpr double a2 = a * a;
        const auto driven = input * driveGain;
        const auto limited = std::clamp(driven, -1.0, 1.0);
        const auto squared = limited * limited;
        const auto denominator = 1.0 - a2 * squared;
        auto evenPart = -a * squared * (1.0 - a2) / denominator;
        auto oddPart = -a2 * limited * (1.0 - squared) / denominator;
        const auto excess = std::abs(driven) - 1.0;
        if (excess > 0.0)
        {
            // Continue both half-waves with matching slopes beyond full scale.
            const auto tail = 4.0 * a * excess;
            const auto positive = (1.0 - a) * excess / (1.0 + a + tail);
            const auto negative = (1.0 + a) * excess / (1.0 - a + tail);
            evenPart += 0.5 * (positive - negative);
            oddPart += limited * (0.5 * (positive + negative) - excess);
        }
        // Fade into the curve from the exact 0 dB bypass point.
        const auto inverseGain = 1.0 / driveGain;
        const auto blend = amount * (1.0 - inverseGain) * inverseGain;
        even += blend * evenPart;
        odd += blend * oddPart;
    }
    return evenPolarity * current.even * even + (evenOnly ? 0.0 : current.odd * odd);
}

double Processor::oversampled(Channel& channel, double input, size_t level, const Transfer& transfer) const noexcept
{
    if (level == stages)
        return residual(input + transfer.bias, transfer.driveGain, transfer.amount, transfer.evenOnly, transfer.evenPolarity) - transfer.origin;
    auto& state = channel.filters[level];
    const auto& kernel = kernels[level];
    const auto index = state.index;
    const auto delayed = (index - kernel.radius) & 31;
    state.input[index] = input;
    state.even[index] = oversampled(channel, state.input[delayed], level + 1, transfer);
    const auto odd = oversampled(channel, kernel.filter(state.input, index), level + 1, transfer);
    // Decimate at the even sample. The newest contributing odd sample precedes it.
    const auto output = 0.5 * (state.even[delayed] + kernel.filter(state.odd, index - 1));
    state.odd[index] = odd;
    state.index = (index + 1) & 31;
    return output;
}

void Processor::process(double& left, double& right, bool stereo) noexcept
{
    running = true;
    smooth();
    const auto delay = size_t(getLatencySamples());
    const std::array<double, 2> input {left, right};
    std::array<double, 2> dry {}, wet {};
    peak = std::max({std::abs(left), std::abs(right), peak * release});
    const auto loudness = peak / (peak + 0.125);
    const auto weight = current.dynamics >= 0 ? loudness : 1.0 - loudness;
    const auto amount = 1.0 - std::abs(current.dynamics) * (1.0 - weight);
    const auto driveGain = current.driveGain;
    for (size_t i = 0; i < channels.size(); ++i)
    {
        auto& channel = channels[i];
        dry[i] = delay == 0 ? input[i] : channel.dry[delayIndex];
        channel.dry[delayIndex] = input[i];
        Transfer transfer {driveGain, amount};
        if (stereo && current.makeSideLr > 0.0)
        {
            // residual() takes input-referred samples. Divide the bias by
            // DRIVE so the shaper receives input * driveGain + signedBias.
            const auto inputBias = current.makeSideLr / driveGain;
            transfer.bias = i == 0 ? inputBias : -inputBias;
            // Reflect the right transfer so F_R(x) = -F_L(-x), including
            // its even harmonics. Ease the reflection in as spread leaves zero.
            const auto transition = std::min(1.0, 4.0 * current.makeSideLr);
            const auto reflection = transition * transition * (3.0 - 2.0 * transition);
            if (i == 1) transfer.evenPolarity = 1.0 - 2.0 * reflection;
            transfer.origin = residual(transfer.bias, driveGain, amount, false, transfer.evenPolarity);
        }
        const auto added = oversampled(channel, input[i], 0, transfer);
        channel.dc += dcRate * (added - channel.dc);
        wet[i] = dry[i] + (added - current.dc * channel.dc);
    }
    if (++delayIndex >= delay) delayIndex = 0;

    const auto power = [](const auto& pair) { return pair[0] * pair[0] + pair[1] * pair[1]; };
    inputPower += rmsRate * (power(dry) - inputPower);
    wetPower += rmsRate * (power(wet) - wetPower);
    // Limit compensation to the available drive range and ignore the noise floor.
    constexpr double maxBoost = 251.188643150958; // +48 dB
    const auto ratio = wetPower > 1.0e-12
        ? std::clamp(std::sqrt(inputPower / wetPower), 0.125, maxBoost) : 1.0;
    compensation += gainRate * (ratio - compensation);
    const auto gain = 1.0 + current.ag * (compensation - 1.0);
    double halfWaveDifference = 0.0;
    if (stereo && current.makeSide > 0.0)
    {
        // The even part is half the difference of the two half-wave
        // magnitudes when the same saturator is evaluated at Mid and -Mid.
        const auto mid = 0.5 * (input[0] + input[1]);
        const auto difference = oversampled(sideChannel, mid, 0, {driveGain, amount, true});
        sideChannel.dc += dcRate * (difference - sideChannel.dc);
        halfWaveDifference = current.makeSide * (difference - sideChannel.dc);
    }
    std::array<double, 2> mixed;
    for (size_t i = 0; i < mixed.size(); ++i)
        mixed[i] = dry[i] + current.mix * (gain * wet[i] - dry[i]);

    if (stereo && current.makeSideLr > 0.0 && current.mix > 0.0)
    {
        // Match the input L/R energy ratio while retaining the overall level
        // of the two independently saturated channels.
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            lrInputPower[i] += rmsRate * (dry[i] * dry[i] - lrInputPower[i]);
            lrOutputPower[i] += rmsRate * (mixed[i] * mixed[i] - lrOutputPower[i]);
        }
        const auto totalInput = lrInputPower[0] + lrInputPower[1];
        const auto totalOutput = lrOutputPower[0] + lrOutputPower[1];
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            const auto desiredPower = totalInput > 1.0e-12
                ? totalOutput * lrInputPower[i] / totalInput : 0.0;
            const auto correction = lrOutputPower[i] > 1.0e-12 && desiredPower > 1.0e-12
                ? std::clamp(std::sqrt(desiredPower / lrOutputPower[i]), 0.0625, 4.0) : 1.0;
            lrGain[i] += gainRate * (correction - lrGain[i]);
            mixed[i] *= lrGain[i];
        }
    }
    const auto sideOutput = current.mix * gain * halfWaveDifference;
    left = current.output * (mixed[0] + sideOutput) - current.delta * dry[0];
    right = current.output * (mixed[1] - sideOutput) - current.delta * dry[1];
}
}
