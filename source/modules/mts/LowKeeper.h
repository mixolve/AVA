#pragma once

#include "../delay/Processor.h"
#include "../phase/Processor.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

namespace ava::modules::mts {

// Haas with SHIFT and PROTECT: only the band between the two frequencies is
// delayed and phase-turned; the rest waits just the reported latency. The
// Linkwitz-Riley parts add up flat.
class LowKeeper final {
public:
    void prepare(double rate, int maximumDelay)
    {
        sampleRateHz = rate > 0.0 ? rate : 48000.0;
        lower.prepare({ sampleRateHz, 512u, 2u });
        upper.prepare({ sampleRateHz, 512u, 4u });
        for (auto& line : waiting) line.assign(size_t(maximumDelay) + 1, 0.0);
        reset();
    }
    void reset()
    {
        lower.reset();
        upper.reset();
        for (auto& line : waiting) std::fill(line.begin(), line.end(), 0.0);
        position = 0;
    }
    // 0 Hz and 20 kHz switch the respective end off.
    void setFrequencies(float low, float top)
    {
        const bool lowWanted = low > 0.0f, topWanted = top < 20000.0f;
        if (lowWanted) lower.setCutoffFrequency(std::min(double(low), 0.45 * sampleRateHz));
        if (topWanted) upper.setCutoffFrequency(std::min(double(top), 0.45 * sampleRateHz));
        if (lowWanted != lowOn || topWanted != topOn) { lowOn = lowWanted; topOn = topWanted; reset(); }
    }
    void process(double& left, double& right, ava::modules::chain::dsp::DelayProcessor& delay,
                 ava::modules::chain::dsp::PhaseProcessor& shift) noexcept
    {
        if (! (lowOn || topOn) || ! (delay.isActive() || shift.isActive()) || waiting[0].empty())
        {
            delay.process(left, right);
            shift.process(left, right);
            return;
        }
        std::array<double, 2> band { left, right }, kept {};
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto i = size_t(channel);
            double low = 0.0;
            if (lowOn) lower.processSample(channel, band[i], low, band[i]);
            if (topOn)
            {
                double top = 0.0, lowBelow = 0.0, lowAbove = 0.0;
                upper.processSample(channel, band[i], band[i], top);
                // The lows take the same phase turn, so the parts stay in step.
                upper.processSample(channel + 2, low, lowBelow, lowAbove);
                low = lowBelow + lowAbove + top;
            }
            kept[i] = low;
        }
        delay.process(band[0], band[1]);
        shift.process(band[0], band[1]);
        const auto size = waiting[0].size();
        const auto wait = size_t(delay.getLatencySamples() + shift.getLatencySamples()) % size;
        for (size_t channel = 0; channel < 2; ++channel)
        {
            waiting[channel][position] = kept[channel];
            kept[channel] = waiting[channel][(position + size - wait) % size];
        }
        if (++position == size) position = 0;
        left = kept[0] + band[0];
        right = kept[1] + band[1];
    }

private:
    juce::dsp::LinkwitzRileyFilter<double> lower, upper;
    std::array<std::vector<double>, 2> waiting;
    size_t position = 0;
    double sampleRateHz = 48000.0;
    bool lowOn = false, topOn = false;
};

}
