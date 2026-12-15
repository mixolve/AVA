#pragma once
#include "../../crossover/Splitter.h"
#include <algorithm>

namespace ana::dsp
{
// Compatibility names for SCOP; all filter coefficients and processing live in AVA.
// Each analyzer owns independent history; never mutate the audio-path splitter.
class LinkwitzRileyCrossover final
{
public:
    using Splitter = ava::crossover::Splitter;
    static constexpr size_t numBands = Splitter::numRanges;
    static constexpr size_t numCrossovers = Splitter::numSplits;
    using StereoSample = Splitter::StereoSample;
    using BandArray = Splitter::RangeArray;
    using CrossoverFrequencies = Splitter::SplitFrequencies;
    inline static constexpr auto defaultFrequencies = Splitter::defaultFrequencies;
    void prepare(double sampleRate) { splitter.prepare(std::max(10.0 / 0.499, sampleRate)); }
    void reset() { splitter.reset(); }
    void setCrossoverCount(size_t count) { splitter.setActiveSplitCount(count); }
    void setCrossoverFrequencies(const CrossoverFrequencies& frequencies) { splitter.setSplitFrequencies(frequencies, true); }
    BandArray processSample(double left, double right) { return splitter.processSample(left, right); }
private:
    Splitter splitter;
};
}
