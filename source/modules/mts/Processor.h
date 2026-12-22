#pragma once

#include "Parameters.h"

#include <JuceHeader.h>
#include <array>
#include <memory>
#include <vector>

namespace ava::modules::mts {

// Random stereo on short overlapping frames; delay: one window.
// PHASE: every frequency gets a random phase offset, its own per channel;
// levels stay about the same, the shape in time is blurred.
// LEVEL: bands of random sign are raised in one channel and lowered by the
// same share in the other, so identical channels still sum to the original.
class Processor final {
public:
    static constexpr std::array<int, 5> windowSizes { 512, 1024, 2048, 4096, 8192 };
    static constexpr std::array<int, 3> overlaps { 2, 4, 8 };
    static constexpr int maxLatencySamples = 8192;

    void prepare(double sampleRate);
    void reset() noexcept;
    void setParameters(const Parameters& p) noexcept;
    bool isActive() const noexcept { return parameters.active; }
    int getLatencySamples() const noexcept { return isActive() ? windowSize : 0; }
    void process(double& left, double& right) noexcept;

private:
    static constexpr int maxBins = maxLatencySamples / 2 + 1;

    void buildRotations() noexcept;
    bool moving() const noexcept { return parameters.move && parameters.amount > 0.0f; }
    void processFrame() noexcept;

    Parameters parameters;
    double sampleRateHz = 48000.0;
    int windowSize = 1024, hopSize = 256;
    int position = 0, hopFill = 0;
    double travelled = 0.0; // swings made since reset, while moving
    std::array<std::unique_ptr<juce::dsp::FFT>, 5> ffts; // 512 .. 8192
    std::array<std::vector<float>, 2> input, output, spectrum, rotationReal, rotationImaginary;
    std::vector<float> window;
};

}
