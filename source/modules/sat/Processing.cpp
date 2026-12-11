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
    target.driveDb = p.driveDb;
    target.even = p.even * 0.01;
    target.odd = p.odd * 0.01;
    for (size_t i = 0; i < target.harmonics.size(); ++i)
        target.harmonics[i] = p.harmonicsDb[i] <= harmonicOffDb ? 0.0 : std::pow(10.0, p.harmonicsDb[i] / 20.0);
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
    step(current.driveDb, target.driveDb);
    step(current.even, target.even);
    step(current.odd, target.odd);
    for (size_t i = 0; i < current.harmonics.size(); ++i)
        step(current.harmonics[i], target.harmonics[i]);
    step(current.dynamics, target.dynamics);
    step(current.mix, target.mix);
    step(current.output, target.output);
    step(current.delta, target.delta);
    step(current.dc, target.dc);
    step(current.ag, target.ag);
}

double Processor::residual(double input, double curve, double amount) const noexcept
{
    // T2..T5 with Tn(0) removed, so even terms cannot generate audio from silence.
    const auto x = std::clamp(input, -1.0, 1.0);
    const auto x2 = x * x;
    const auto& h = current.harmonics;
    auto even = x2 * (2 * h[0] + 8 * (x2 - 1) * h[2]);
    auto odd = x * ((4 * x2 - 3) * h[1] + ((16 * x2 - 20) * x2 + 5) * h[3]);
    if (curve > 0.0)
    {
        // Split (1-a²)x / (1+ax) into even and odd parts. The scale keeps
        // the response bounded as a approaches one. The dry path supplies x.
        const auto a = curve;
        const auto a2 = a * a;
        const auto denominator = 1.0 - a2 * x2;
        auto evenPart = -a * x2 * (1.0 - a2) / denominator;
        auto oddPart = -a2 * x * (1.0 - x2) / denominator;
        const auto excess = std::abs(input) - 1.0;
        if (excess > 0.0)
        {
            // Continue both half-waves with matching slopes at +/-1. Neither
            // branch can reach the pole, even with intersample overshoots.
            const auto tail = 4.0 * a * excess;
            const auto positive = (1.0 - a) * excess / (1.0 + a + tail);
            const auto negative = (1.0 + a) * excess / (1.0 - a + tail);
            evenPart += 0.5 * (positive - negative);
            oddPart += x * (0.5 * (positive + negative) - excess);
        }
        even += amount * evenPart;
        odd += amount * oddPart;
    }
    return current.even * even + current.odd * odd;
}

double Processor::oversampled(Channel& channel, double input, size_t level, double curve, double amount) const noexcept
{
    if (level == stages) return residual(input, curve, amount);
    auto& state = channel.filters[level];
    const auto& kernel = kernels[level];
    const auto index = state.index;
    const auto delayed = (index - kernel.radius) & 31;
    state.input[index] = input;
    state.even[index] = oversampled(channel, state.input[delayed], level + 1, curve, amount);
    const auto odd = oversampled(channel, kernel.filter(state.input, index), level + 1, curve, amount);
    // Decimate at the even sample. The newest contributing odd sample precedes it.
    const auto output = 0.5 * (state.even[delayed] + kernel.filter(state.odd, index - 1));
    state.odd[index] = odd;
    state.index = (index + 1) & 31;
    return output;
}

void Processor::process(double& left, double& right) noexcept
{
    running = true;
    smooth();
    const auto delay = size_t(getLatencySamples());
    const std::array<double, 2> input {left, right};
    std::array<double, 2> dry {}, wet {};
    peak = std::max({std::abs(left), std::abs(right), peak * release});
    const auto loudness = peak / (peak + 0.125);
    const auto weight = current.dynamics >= 0 ? loudness : 1.0 - loudness;
    // Modulate the amount of distortion, keeping the spectral slope set by DRIVE.
    const auto amount = 1.0 - std::abs(current.dynamics) * (1.0 - weight);
    const auto driveDb = current.driveDb;
    // On a unit sine the ratio of successive harmonics is r. At 12 dB
    // r = 1/2 and a = 0.8. Lower input levels produce a steeper slope.
    const auto r = driveDb / (driveDb + 12.0);
    const auto curve = 2.0 * r / (1.0 + r * r);
    for (size_t i = 0; i < channels.size(); ++i)
    {
        auto& channel = channels[i];
        dry[i] = delay == 0 ? input[i] : channel.dry[delayIndex];
        channel.dry[delayIndex] = input[i];
        const auto added = oversampled(channel, input[i], 0, curve, amount);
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
    const auto output = [&](size_t i)
    {
        const auto blend = dry[i] + current.mix * (gain * wet[i] - dry[i]);
        return current.output * blend - current.delta * dry[i];
    };
    left = output(0);
    right = output(1);
}
}
