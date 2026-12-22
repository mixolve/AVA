#pragma once

#include "Parameters.h"

#include <JuceHeader.h>
#include <array>
#include <memory>
#include <vector>

namespace ava::modules::lcr {

// Splits stereo into centre and left/right rests by short-time spectra, after
// Paulus and Torcoli, "Geometrically-motivated primary-ambient decomposition
// with center-channel extraction" (arXiv 2206.02125). Centre and rests add back
// to the input exactly; the delay is one window.
class Processor final {
public:
    static constexpr std::array<int, 4> windowSizes { 1024, 2048, 4096, 8192 };
    static constexpr std::array<int, 3> overlaps { 2, 4, 8 };
    static constexpr int padding = 2; // zero padding: the FFT is twice the window
    static constexpr int maxLatencySamples = 8192;

    void prepare(double sampleRate);
    void reset() noexcept;
    void setParameters(const Parameters& p) noexcept;
    bool isActive() const noexcept { return parameters.active; }
    int getLatencySamples() const noexcept { return isActive() ? windowSize : 0; }
    void process(double& left, double& right) noexcept;

private:
    static constexpr int maxFftSize = 16384;
    static constexpr int maxBins = maxFftSize / 2 + 1;

    void processFrame() noexcept;

    Parameters parameters;
    double sampleRateHz = 48000.0;
    int windowSize = 4096, hopSize = 1024, fftSize = 8192, fftIndex = 3;
    int position = 0, hopFill = 0;
    double centerGain = 1.0, leftGain = 1.0, rightGain = 1.0, gainStep = 1.0;
    double centerTarget = 1.0, leftTarget = 1.0, rightTarget = 1.0;
    float statisticsKeep = 0.0f, maskKeep = 0.0f;
    std::array<std::unique_ptr<juce::dsp::FFT>, 5> ffts;      // 1024 .. 16384
    std::array<std::vector<double>, 2> input;                  // dry delay, one window
    std::array<std::vector<float>, 2> output;                  // centre, overlap-added
    std::array<std::vector<float>, 2> spectrum;
    std::vector<float> window, powerLeft, powerRight, cross;
    std::array<std::vector<float>, 4> mask;
};

}
