#pragma once

#include "Parameters.h"
#include <cstddef>

namespace ava::modules::sat
{
class Processor
{
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void setParameters(const Parameters& parameters) noexcept;
    bool isActive() const noexcept { return enabled; }
    int getLatencySamples() const noexcept { return enabled ? latency[stages] : 0; }
    void process(double& left, double& right) noexcept;

private:
    // In each 2x half-band FIR, the even phase is a pure delay.
    // Only the odd phase needs a convolution.
    struct HalfBand
    {
        std::array<double, 32> taps {};
        size_t radius = 0;
        void prepare(size_t halfLength);
        double filter(const std::array<double, 32>& history, size_t index) const noexcept;
    };
    struct Stage
    {
        std::array<double, 32> input {}, odd {};
        std::array<double, 32> even {};
        size_t index = 0;
    };
    struct Channel
    {
        std::array<Stage, 4> filters {};
        std::array<double, latency.back()> dry {};
        double dc = 0.0;
    };
    struct Settings
    {
        double driveDb = 0, even = 1, odd = 1;
        std::array<double, 4> harmonics {};
        double dynamics = 0, mix = 1, output = 1, delta = 0, dc = 1, ag = 0;
    };
    void smooth() noexcept;
    double residual(double input, double curve, double amount) const noexcept;
    double oversampled(Channel& channel, double input, size_t level, double curve, double amount) const noexcept;
    std::array<HalfBand, 4> kernels {};
    std::array<Channel, 2> channels {};
    Settings target, current;
    size_t stages = 0, delayIndex = 0;
    bool enabled = false, running = false;
    double smoothRate = 1, dcRate = 1, rmsRate = 1, release = 0, gainRate = 1;
    double peak = 0, inputPower = 0, wetPower = 0, compensation = 1;
};
}
