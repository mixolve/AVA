#pragma once

#include "Parameters.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace ava::modules::sat
{
class Processor
{
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void setParameters(const Parameters& parameters) noexcept;
    bool isActive() const noexcept { return enabled; }
    // ODD turns its Side by 90 degrees, which costs this much delay.
    static int getTurnSamples(double sampleRate) noexcept { return int(std::lround(sampleRate * 0.005)); }
    int getLatencySamples() const noexcept
    {
        return enabled ? latency[stages] + (turning ? int(turnDelay.size()) : 0) : 0;
    }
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
        std::array<double, 32> sideOdd {}, sideEven {}; // SIDE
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
        // SIDE MS: running mean and power of the Mid, and the point its bend is
        // centred on.
        double midMean = 0.0, midPower = 0.0, midCentre = 0.0;
        double harmonicPeak = 0.0;
        int harmonicPeakHold = 0;
        int quietSamples = 0;
        double harmonicPresence = 1.0;
    };
    struct Settings
    {
        double inGain = 1, even = 1, odd = 1;
        double evenSolo = 0, oddSolo = 0;
        double evenCurve = 0.8, oddCurve = 0.8;
        std::array<double, 8> harmonicSolo {};
        // How far any SOLO is on.
        double solo() const noexcept
        {
            auto most = std::max(evenSolo, oddSolo);
            for (const auto value : harmonicSolo) most = std::max(most, value);
            return most;
        }
        std::array<double, 8> harmonics {};
        double oddSide = 0; // ODD in dB
        double oddTurn = 1;
        double asym = 0, side = 0, sideLr = 0; // side: BIAS in dB. sideLr: share of a pass per channel
        double dynamics = 0, mix = 1, output = 1, delta = 0, dc = 0, ag = 0;
        double sideBalance = 1, asymBalance = 1, asymFloor = 1.0e-4;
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
        double side = 0.0; // what SIDE adds
    };
    ShapedSample residual(double input, double inGain, double amount, bool evenOnly,
                          double harmonicReference) const noexcept;
    struct Transfer
    {
        double inGain, amount;
        bool evenOnly = false, sideOnly = false, rectify = false, oddOnly = false;
        double harmonicReference = 1.0;
        double side = 0.0, sideCentre = 0.0, sourceGain = 1.0; // signed SIDE shift, in dB
    };
    ShapedSample oversampled(Channel& channel, double input, size_t level, const Transfer& transfer) const noexcept;
    std::array<HalfBand, 4> kernels {};
    std::array<Channel, 2> channels {};
    Channel sideChannel, oddChannel;
    // The 90 degree turn of ODD: a Hilbert filter, and a delay of the same
    // length for everything that is not turned.
    std::vector<double> turnTaps, turnHistory;
    std::vector<std::array<double, 3>> turnDelay; // left, right, other Side
    size_t turnIndex = 0, turnDelayIndex = 0;
    bool turning = false;
    // Delayed by the turn length, turned as far as the amount says.
    double turn(double input, double amount) noexcept;
    // ASYM: the peaks of the last upper and lower half-wave of the Mid, and
    // the running statistics that keep its Side from leaning on the Mid.
    struct Asymmetry
    {
        Channel channel;
        double upper = 0, lower = 0, running = 0, difference = 0;
        double midMean = 0, sideMean = 0, midPower = 0, product = 0;
        int sign = 1;
    };
    Asymmetry asymmetry;
    double asymSide(double mid, double delayedMid) noexcept;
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
