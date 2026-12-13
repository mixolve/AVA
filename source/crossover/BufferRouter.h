#pragma once

#include "Settings.h"
#include "Splitter.h"
#include "../routing/AdaptiveWorkload.h"

#include <JuceHeader.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include <type_traits>

namespace ava::crossover
{
class BufferRouter
{
public:
    static constexpr size_t numRanges = Splitter::numRanges;
    static constexpr size_t numSplits = Splitter::numSplits;
    using SplitFrequencies = Splitter::SplitFrequencies;
    using SoloMask = std::array<bool, numRanges>;
    using RangeLatencies = std::array<int, numRanges>;

    void prepare(const double sampleRate,
                 const int maxBlockSize,
                 const int channelCount,
                 const int maximumLatencySamples)
    {
        preparedChannels = juce::jlimit(1, 2, channelCount);
        preparedBlockSize = juce::jmax(1, maxBlockSize);
        alignmentBufferSize = juce::jmax(1, maximumLatencySamples + 1);
        splitter.prepare(sampleRate);
        rangeHistory = {};
        rangePlanner = {};

        for (auto& rangeBuffer : rangeBuffers)
            rangeBuffer.setSize(preparedChannels, preparedBlockSize, false, false, true);

        for (auto& rangeChannels : alignmentBuffers)
            for (auto& channel : rangeChannels)
                channel.assign(static_cast<size_t>(alignmentBufferSize), 0.0f);

        splitter.setActiveSplitCount(activeSplitCount);
        splitter.setSplitFrequencies(splitFrequencies);
        reset();
    }

    void reset()
    {
        splitter.reset();

        for (auto& rangeBuffer : rangeBuffers)
            rangeBuffer.clear();

        clearAlignmentBuffers();
    }

    void setSettings(const Settings& settings)
    {
        const auto newActiveSplitCount = std::min(settings.activeSplitCount, numSplits);
        const auto splitCountChanged = activeSplitCount != newActiveSplitCount;
        const auto frequenciesChanged = splitFrequencies != settings.splitFrequencies;

        if (splitCountChanged)
        {
            activeSplitCount = newActiveSplitCount;
            splitter.setActiveSplitCount(activeSplitCount);
        }

        if (frequenciesChanged)
        {
            splitFrequencies = settings.splitFrequencies;
            splitter.setSplitFrequencies(splitFrequencies);
        }

        soloMask = settings.soloMask;
        const auto activeRangeCount = activeSplitCount + 1;
        anySoloActive = std::any_of(soloMask.begin(),
                                    soloMask.begin() + static_cast<std::ptrdiff_t>(activeRangeCount),
                                    [] (const bool soloed) { return soloed; });

        if (splitCountChanged)
        {
            rangeHistory = {};
            rangePlanner = {};
            for (auto& rangeBuffer : rangeBuffers)
                rangeBuffer.clear();

            updateLatencyCompensation();
            clearAlignmentBuffers();
        }
    }

    void setRangeLatencies(const RangeLatencies& newRangeLatencies)
    {
        RangeLatencies constrainedLatencies {};

        for (size_t rangeIndex = 0; rangeIndex < numRanges; ++rangeIndex)
        {
            jassert(newRangeLatencies[rangeIndex] < alignmentBufferSize);
            constrainedLatencies[rangeIndex] = juce::jlimit(0,
                                                            alignmentBufferSize - 1,
                                                            newRangeLatencies[rangeIndex]);
        }

        if (rangeLatencies == constrainedLatencies)
            return;

        rangeLatencies = constrainedLatencies;
        updateLatencyCompensation();
    }

    // Set once per audio block. Nested workers pass zero to avoid re-entering
    // the host pool. The pool itself is owned by the Routing runtime/CLAP host.
    void setParallelScheduling(const uint32_t maximumWorkers, const bool hostPool) noexcept
    {
        schedulingWorkers = std::min(maximumWorkers, routing::maximumScheduledWorkers);
        schedulingHostPool = hostPool;
    }

    template <typename ProcessRange>
    void process(juce::AudioBuffer<float>& buffer, ProcessRange&& processRange)
    {
        process(buffer, std::forward<ProcessRange>(processRange),
                [] (uint32_t, void*, void (*)(void*, uint32_t) noexcept, int) noexcept { return false; });
    }

    // The dispatcher returns true only after ALL range tasks have completed.
    // On false it must not execute any task: the caller runs them serially.
    // Every task owns a distinct range buffer; splitter and alignment state
    // remain exclusively on the calling audio thread.
    template <typename ProcessRange, typename DispatchRanges>
    void process(juce::AudioBuffer<float>& buffer, ProcessRange&& processRange,
                 DispatchRanges&& dispatchRanges)
    {
        const auto channelCount = juce::jmin(preparedChannels, buffer.getNumChannels());
        const auto totalSampleCount = buffer.getNumSamples();

        if (channelCount <= 0 || totalSampleCount <= 0)
            return;

        const auto activeRangeCount = activeSplitCount + 1;

        for (auto blockStart = 0; blockStart < totalSampleCount; blockStart += preparedBlockSize)
        {
            const auto sampleCount = juce::jmin(preparedBlockSize, totalSampleCount - blockStart);

            // The splitter overwrites every active sample/channel, so clearing
            // each range buffer first is redundant and doubles write traffic.
            std::array<float*, numRanges> rangeLeft {};
            std::array<float*, numRanges> rangeRight {};
            for (size_t i = 0; i < activeRangeCount; ++i)
            {
                rangeLeft[i] = rangeBuffers[i].getWritePointer(0);
                if (channelCount > 1)
                    rangeRight[i] = rangeBuffers[i].getWritePointer(1);
            }

            const auto* inputLeft = buffer.getReadPointer(0, blockStart);
            const auto* inputRight = channelCount > 1 ? buffer.getReadPointer(1, blockStart) : nullptr;

            for (int sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex)
            {
                const auto left = static_cast<double>(inputLeft[sampleIndex]);
                const auto right = inputRight != nullptr ? static_cast<double>(inputRight[sampleIndex]) : left;
                const auto ranges = splitter.processSample(left, right);

                for (size_t rangeIndex = 0; rangeIndex < activeRangeCount; ++rangeIndex)
                {
                    rangeLeft[rangeIndex][sampleIndex] = static_cast<float>(ranges[rangeIndex].left);

                    if (channelCount > 1)
                        rangeRight[rangeIndex][sampleIndex] = static_cast<float>(ranges[rangeIndex].right);
                }
            }

            std::array<uint64_t, numRanges> rangeElapsedNs {};
            auto processOneRange = [&] (const uint32_t taskIndex)
            {
                const auto rangeIndex = static_cast<size_t>(taskIndex);
                const auto started = routing::schedulerNowNs();
                juce::AudioBuffer<float> rangeView(rangeBuffers[rangeIndex].getArrayOfWritePointers(),
                                                   channelCount, sampleCount);
                if constexpr (std::is_invocable_v<ProcessRange, size_t, juce::AudioBuffer<float>&, int>)
                    processRange(rangeIndex, rangeView, blockStart);
                else
                    processRange(rangeIndex, rangeView);
                rangeElapsedNs[rangeIndex] = routing::schedulerNowNs() - started;
            };

            // Dynamic work queue: costly ranges are claimed first. A CLAP
            // callback represents a worker, not a range; it may run several.
            std::array<uint32_t, numRanges> rangeKeys {};
            for (uint32_t i = 0; i < activeRangeCount; ++i) rangeKeys[i] = i;
            const auto selectedWorkers = rangePlanner.plan(rangeHistory, rangeKeys,
                rangeOrder, static_cast<uint32_t>(activeRangeCount), sampleCount,
                schedulingWorkers, schedulingHostPool);
            std::atomic<uint32_t> nextRange { 0 };
            std::array<uint64_t, routing::maximumScheduledWorkers> workerWallNs {};
            auto executeWorker = [&] (const uint32_t workerIndex) noexcept
            {
                const auto started = routing::schedulerNowNs();
                for (;;)
                {
                    const auto rank = nextRange.fetch_add(1, std::memory_order_relaxed);
                    if (rank >= activeRangeCount) break;
                    processOneRange(rangeOrder[rank]);
                }
                workerWallNs[workerIndex] = routing::schedulerNowNs() - started;
            };
            const auto runTask = [] (void* opaque, uint32_t workerIndex) noexcept
            {
                (*static_cast<decltype(executeWorker)*>(opaque))(workerIndex);
            };
            bool parallel = false;
            if (selectedWorkers >= 2)
            {
                const auto started = routing::schedulerNowNs();
                parallel = dispatchRanges(selectedWorkers, &executeWorker, runTask, sampleCount);
                if (parallel)
                {
                    const auto wallNs = routing::schedulerNowNs() - started;
                    uint64_t totalWorkNs = 0, longestWorkerNs = 0;
                    for (uint32_t i = 0; i < activeRangeCount; ++i)
                        totalWorkNs += rangeElapsedNs[i];
                    for (uint32_t i = 0; i < selectedWorkers; ++i)
                        longestWorkerNs = std::max(longestWorkerNs, workerWallNs[i]);
                    rangePlanner.completedBatch(schedulingHostPool, wallNs,
                                                totalWorkNs, longestWorkerNs);
                }
            }
            if (!parallel)
                for (size_t rangeIndex = 0; rangeIndex < activeRangeCount; ++rangeIndex)
                    processOneRange(static_cast<uint32_t>(rangeIndex));
            for (uint32_t i = 0; i < activeRangeCount; ++i)
                rangeHistory[i].observe(rangeElapsedNs[i], sampleCount);

            // When every band has the same (zero) latency there is no ring
            // lookup in the output path. Sum contiguous bands with JUCE's
            // vector operations, preserving band order and stereo separation.
            // Retain the final ring contents for later latency transitions.
            if (targetLatencySamples == 0 && sampleCount >= 32)
            {
                const auto retained = juce::jmin(sampleCount, alignmentBufferSize);
                const auto skipped = sampleCount - retained;
                const auto start = (alignmentWritePosition + skipped) % alignmentBufferSize;
                const auto firstPart = juce::jmin(retained, alignmentBufferSize - start);
                const auto secondPart = retained - firstPart;
                auto* const outputLeft = buffer.getWritePointer(0, blockStart);
                auto* const outputRight = channelCount > 1
                    ? buffer.getWritePointer(1, blockStart) : nullptr;

                juce::FloatVectorOperations::clear(outputLeft, sampleCount);
                if (outputRight != nullptr)
                    juce::FloatVectorOperations::clear(outputRight, sampleCount);
                for (size_t i = 0; i < activeRangeCount; ++i)
                {
                    auto* const alignedLeft = alignmentBuffers[i][0].data();
                    juce::FloatVectorOperations::copy(alignedLeft + start,
                                                      rangeLeft[i] + skipped, firstPart);
                    if (secondPart > 0)
                        juce::FloatVectorOperations::copy(alignedLeft,
                            rangeLeft[i] + skipped + firstPart, secondPart);
                    if (outputRight != nullptr)
                    {
                        auto* const alignedRight = alignmentBuffers[i][1].data();
                        juce::FloatVectorOperations::copy(alignedRight + start,
                                                          rangeRight[i] + skipped, firstPart);
                        if (secondPart > 0)
                            juce::FloatVectorOperations::copy(alignedRight,
                                rangeRight[i] + skipped + firstPart, secondPart);
                    }
                    if (!anySoloActive || soloMask[i])
                    {
                        juce::FloatVectorOperations::add(outputLeft, rangeLeft[i], sampleCount);
                        if (outputRight != nullptr)
                            juce::FloatVectorOperations::add(outputRight, rangeRight[i], sampleCount);
                    }
                }
                alignmentWritePosition = (alignmentWritePosition + sampleCount) % alignmentBufferSize;
                alignmentFilled = juce::jmin(alignmentBufferSize, alignmentFilled + sampleCount);
                continue;
            }

            // Hoist unchanged latency offsets, solo selection and memory
            // addresses out of the per-sample summation loop. Preserve the
            // original left-to-right summation order and ring-buffer semantics.
            std::array<int, numRanges> compensation {};
            std::array<bool, numRanges> included {};
            std::array<float*, numRanges> alignedLeft {};
            std::array<float*, numRanges> alignedRight {};
            for (size_t i = 0; i < activeRangeCount; ++i)
            {
                compensation[i] = targetLatencySamples - rangeLatencies[i];
                included[i] = !anySoloActive || soloMask[i];
                alignedLeft[i] = alignmentBuffers[i][0].data();
                if (channelCount > 1)
                    alignedRight[i] = alignmentBuffers[i][1].data();
            }
            auto* const outputLeft = buffer.getWritePointer(0, blockStart);
            auto* const outputRight = channelCount > 1
                ? buffer.getWritePointer(1, blockStart) : nullptr;
            for (int sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex)
            {
                auto sumLeft = 0.0f;
                auto sumRight = 0.0f;

                for (size_t i = 0; i < activeRangeCount; ++i)
                {
                    auto readPosition = alignmentWritePosition - compensation[i];
                    if (readPosition < 0)
                        readPosition += alignmentBufferSize;

                    alignedLeft[i][alignmentWritePosition] = rangeLeft[i][sampleIndex];
                    if (included[i])
                        sumLeft += alignmentFilled >= compensation[i]
                            ? alignedLeft[i][readPosition] : 0.0f;

                    if (outputRight != nullptr)
                    {
                        alignedRight[i][alignmentWritePosition] = rangeRight[i][sampleIndex];
                        if (included[i])
                            sumRight += alignmentFilled >= compensation[i]
                                ? alignedRight[i][readPosition] : 0.0f;
                    }
                }
                outputLeft[sampleIndex] = sumLeft;
                if (outputRight != nullptr)
                    outputRight[sampleIndex] = sumRight;

                alignmentFilled = juce::jmin(alignmentBufferSize, alignmentFilled + 1);
                if (++alignmentWritePosition == alignmentBufferSize)
                    alignmentWritePosition = 0;
            }
        }
    }

private:
    void clearAlignmentBuffers()
    {
        alignmentFilled = 0;
        alignmentWritePosition = 0;
    }

    void updateLatencyCompensation()
    {
        const auto activeRangeCount = activeSplitCount + 1;
        targetLatencySamples = *std::max_element(rangeLatencies.begin(),
                                                 rangeLatencies.begin() + static_cast<std::ptrdiff_t>(activeRangeCount));
    }

    std::array<routing::WorkloadEstimate, numRanges> rangeHistory {};
    routing::AdaptiveWorkload rangePlanner {};
    std::array<uint32_t, numRanges> rangeOrder {};
    uint32_t schedulingWorkers = 0;
    bool schedulingHostPool = false;
    Splitter splitter;
    SplitFrequencies splitFrequencies { 134.0, 523.0, 2093.0, 5000.0, 10000.0 };
    SoloMask soloMask {};
    std::array<juce::AudioBuffer<float>, numRanges> rangeBuffers;
    std::array<std::array<std::vector<float>, 2>, numRanges> alignmentBuffers;
    RangeLatencies rangeLatencies {};
    size_t activeSplitCount = 0;
    int preparedChannels = 2;
    int preparedBlockSize = 1;
    int alignmentBufferSize = 1;
    int alignmentWritePosition = 0, alignmentFilled = 0;
    int targetLatencySamples = 0;
    bool anySoloActive = false;
};
}
