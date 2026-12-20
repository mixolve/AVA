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
    void process(double& left, double& right, bool stereo = true) noexcept;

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
        // The even harmonic generator has its own AC-coupled output. Keep its
        // oversampling history separate from the saturator/odd-harmonic signal.
        std::array<double, 32> evenHarmonicOdd {}, evenHarmonicEven {};
        std::array<double, 32> sideOdd {}, sideEven {}; // MAKE SIDE LR
        size_t index = 0;
    };
    struct Channel
    {
        std::array<Stage, 4> filters {};
        std::array<double, latency.back()> dry {};
        double dc = 0.0;
        double evenHarmonicDc = 0.0;
        double sideDc = 0.0;
        // Power and mean of the signal after raising and after lowering it.
        double sideRaised = 0.0, sideLowered = 0.0, sideRaisedMean = 0.0, sideLoweredMean = 0.0;
        double harmonicPeak = 0.0;
        int harmonicPeakHold = 0;
        int quietSamples = 0;
        double harmonicPresence = 1.0;
    };
    struct Settings
    {
        double inGain = 1, even = 1, odd = 1;
        std::array<double, 8> harmonics {};
        double makeSideMs = 0, makeSideLr = 0, makeSideLrBias = 12, makeSideMsDrive = 1;
        double dynamics = 0, mix = 1, output = 1, delta = 0, dc = 0, ag = 0;
        double dynamicsAttackCoeff = 1.0, dynamicsReleaseCoeff = 1.0;
        double dynamicsSensitivity = 0.12589254117941673; // -18 dBFS
        double dynamicsKneeDb = dynamicsKneeDefaultDb;
    };
    void smooth() noexcept;
    // Hold a per-channel input peak as a reference for level-aware harmonics.
    double updateHarmonicReference(Channel& channel, double input) const noexcept;
    struct ShapedSample
    {
        double remainder = 0.0;
        double evenHarmonic = 0.0;
        double side = 0.0; // what MAKE SIDE LR adds to this channel
    };
    ShapedSample residual(double input, double inGain, double amount, bool evenOnly,
                          double harmonicReference) const noexcept;
    struct Transfer
    {
        double inGain, amount;
        bool evenOnly = false, halfWaveSide = false;
        double harmonicReference = 1.0;
        double side = 0.0, sideCentre = 0.0, sourceGain = 1.0; // signed MAKE SIDE LR bias
    };
    ShapedSample oversampled(Channel& channel, double input, size_t level, const Transfer& transfer) const noexcept;
    std::array<HalfBand, 4> kernels {};
    std::array<Channel, 2> channels {};
    Channel sideChannel;
    // Two all-pass chains whose outputs stay 90 degrees apart over the audio band.
    struct PhaseChain
    {
        std::array<std::array<double, 4>, 4> state {}; // x1, x2, y1, y2 per section
        double held = 0;
        double process(double x, const std::array<double, 4>& coefficients) noexcept
        {
            for (size_t i = 0; i < state.size(); ++i)
            {
                auto& s = state[i];
                const auto y = coefficients[i] * coefficients[i] * (x + s[3]) - s[1];
                s = {x, s[0], y, s[2]};
                x = y;
            }
            return x;
        }
    };
    std::array<PhaseChain, 2> midPhase {};
    PhaseChain sidePhase;
    double msPhase = 0;
    Settings target, current;
    size_t stages = 0, delayIndex = 0;
    bool enabled = false, running = false;
    double smoothRate = 1, dcRate = 1, evenHarmonicDcRate = 1;
    double rmsRate = 1, harmonicRelease = 0, gainRate = 1;
    double sampleRateHz = 44100.0;
    double harmonicQuietDecay = 0, harmonicWakeRate = 1;
    int harmonicPeakHoldSamples = 0, harmonicQuietHoldSamples = 0;
    double peak = 0, inputPower = 0, wetPower = 0, compensation = 1;
};
}
