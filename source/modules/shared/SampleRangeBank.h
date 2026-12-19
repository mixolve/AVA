#pragma once

#include "../../crossover/Splitter.h"

#include <JuceHeader.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <memory>

namespace ava::modules
{
template <typename DspCore>
class SampleRangeBank
{
public:
    static constexpr size_t numRanges = ava::crossover::Splitter::numRanges;

    using Parameters = typename DspCore::Parameters;
    using RangeParameters = std::array<Parameters, numRanges>;

    SampleRangeBank()
    {
        ensureRangeCount(1);
    }

    size_t ensureRangeCount(const size_t requestedRangeCount)
    {
        const auto targetRangeCount = std::clamp(requestedRangeCount, size_t { 1 }, numRanges);

        while (createdRangeCount < targetRangeCount)
        {
            auto processor = std::make_unique<DspCore>();

            if (prepared)
                processor->prepare(preparedSampleRate, preparedBlockSize, preparedChannelCount);

            const auto index = createdRangeCount.load(std::memory_order_relaxed);
            processor->setParameters(Parameters {});
            rangeProcessors[index] = std::move(processor);
            createdRangeCount.store(index + 1, std::memory_order_release);
        }

        return createdRangeCount.load(std::memory_order_acquire);
    }

    size_t getCreatedRangeCount() const noexcept
    {
        return createdRangeCount;
    }

    DspCore* getProcessor(const size_t rangeIndex) noexcept
    {
        return rangeIndex < createdRangeCount ? rangeProcessors[rangeIndex].get() : nullptr;
    }

    const DspCore* getProcessor(const size_t rangeIndex) const noexcept
    {
        return rangeIndex < createdRangeCount ? rangeProcessors[rangeIndex].get() : nullptr;
    }

    void prepare(const double sampleRate, const int maxBlockSize, const int numChannels)
    {
        preparedSampleRate = sampleRate;
        preparedBlockSize = juce::jmax(1, maxBlockSize);
        preparedChannelCount = juce::jlimit(1, 2, numChannels);
        prepared = true;

        ensureRangeCount(1);

        for (size_t rangeIndex = 0; rangeIndex < createdRangeCount; ++rangeIndex)
        {
            rangeProcessors[rangeIndex]->prepare(preparedSampleRate,
                                                 preparedBlockSize,
                                                 preparedChannelCount);
            rangeProcessors[rangeIndex]->setParameters(parameters[rangeIndex]);
        }

        updateRangeLatencies();
        reset();
    }

    void releaseResources()
    {
        reset();
        prepared = false;
    }

    void reset()
    {
        for (size_t rangeIndex = 0; rangeIndex < createdRangeCount; ++rangeIndex)
            rangeProcessors[rangeIndex]->reset();
    }

    void setRangeParameters(const RangeParameters& newParameters)
    {
        parameters = newParameters;

        for (size_t rangeIndex = 0; rangeIndex < createdRangeCount; ++rangeIndex)
            rangeProcessors[rangeIndex]->setParameters(parameters[rangeIndex]);

        updateRangeLatencies();
    }

    int getRangeLatency(size_t range) const noexcept
    {
        return range < rangeLatencies.size() ? rangeLatencies[range].load(std::memory_order_acquire) : 0;
    }

private:
    void updateRangeLatencies() noexcept
    {
        for (auto& latency : rangeLatencies) latency.store(0, std::memory_order_relaxed);

        for (size_t rangeIndex = 0; rangeIndex < createdRangeCount; ++rangeIndex)
            rangeLatencies[rangeIndex].store(rangeProcessors[rangeIndex]->getLatencySamples(), std::memory_order_release);
    }

    RangeParameters parameters {};
    std::array<std::unique_ptr<DspCore>, numRanges> rangeProcessors;
    std::array<std::atomic<int>, numRanges> rangeLatencies {};
    std::atomic<size_t> createdRangeCount { 0 };
    double preparedSampleRate = 44100.0;
    int preparedBlockSize = 1;
    int preparedChannelCount = 2;
    bool prepared = false;
};
}
