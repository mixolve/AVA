#include "ScopHistory.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace ana
{
void ScopHistory::reset(const size_t columnCount,
                         const double newTimeMilliseconds,
                         const size_t activeBandCount,
                         const uint64_t writeCursor,
                         const std::array<ScopChannelMode, dsp::ScopCrossover::numBands>& modes)
{
    timeMilliseconds = newTimeMilliseconds;
    bandCount = activeBandCount;
    channelModes = modes;
    readCursor = writeCursor;
    columnSampleProgress = 0.0;
    resetColumnAccumulator();

    const auto count = std::max<size_t>(1, columnCount);
    const auto initialise = [count] (auto& envelopes)
    {
        for (auto& envelope : envelopes)
        {
            envelope.minimums.assign(count, std::numeric_limits<float>::max());
            envelope.maximums.assign(count, std::numeric_limits<float>::lowest());
        }
    };

    for (auto& band : bands)
        initialise(band);
    initialise(wideband);
}

void ScopHistory::resize(const size_t columnCount)
{
    const auto targetColumnCount = std::max<size_t>(1, columnCount);
    const auto resizeEnvelopes = [targetColumnCount] (auto& envelopes)
    {
        for (auto& envelope : envelopes)
        {
            const auto oldMinimums = std::move(envelope.minimums);
            const auto oldMaximums = std::move(envelope.maximums);
            envelope.minimums.assign(targetColumnCount, std::numeric_limits<float>::max());
            envelope.maximums.assign(targetColumnCount, std::numeric_limits<float>::lowest());

            if (oldMinimums.empty() || oldMaximums.size() != oldMinimums.size())
                continue;

            const auto sourceColumnCount = oldMinimums.size();
            for (size_t targetColumn = 0; targetColumn < targetColumnCount; ++targetColumn)
            {
                const auto firstSourceColumn = std::min(sourceColumnCount - 1,
                    targetColumn * sourceColumnCount / targetColumnCount);
                const auto endSourceColumn = std::max(firstSourceColumn + 1,
                    std::min(sourceColumnCount,
                        static_cast<size_t>(std::ceil(
                            static_cast<double>(targetColumn + 1)
                            * static_cast<double>(sourceColumnCount)
                            / static_cast<double>(targetColumnCount)))));

                for (auto sourceColumn = firstSourceColumn;
                     sourceColumn < endSourceColumn;
                     ++sourceColumn)
                {
                    if (oldMinimums[sourceColumn] <= oldMaximums[sourceColumn])
                    {
                        envelope.minimums[targetColumn] = std::min(
                            envelope.minimums[targetColumn], oldMinimums[sourceColumn]);
                        envelope.maximums[targetColumn] = std::max(
                            envelope.maximums[targetColumn], oldMaximums[sourceColumn]);
                    }
                }
            }
        }
    };

    for (auto& band : bands)
        resizeEnvelopes(band);
    resizeEnvelopes(wideband);
}

namespace
{
void clearEnvelopes(scop::AnalysisChannelEnvelopes& envelopes)
{
    for (auto& envelope : envelopes)
    {
        std::fill(envelope.minimums.begin(), envelope.minimums.end(), std::numeric_limits<float>::max());
        std::fill(envelope.maximums.begin(), envelope.maximums.end(), std::numeric_limits<float>::lowest());
    }
}

void shiftLeft(std::vector<float>& values)
{
    std::move(values.begin() + 1, values.end(), values.begin());
}
}

void ScopHistory::clearBand(const size_t bandIndex)
{
    if (bandIndex >= bands.size())
        return;

    clearEnvelopes(bands[bandIndex]);
    columnMinimums[bandIndex].fill(std::numeric_limits<float>::max());
    columnMaximums[bandIndex].fill(std::numeric_limits<float>::lowest());
}

void ScopHistory::clearWideband()
{
    clearEnvelopes(wideband);
    widebandColumnMinimums.fill(std::numeric_limits<float>::max());
    widebandColumnMaximums.fill(std::numeric_limits<float>::lowest());
}

void ScopHistory::clearRecordedData()
{
    for (auto& band : bands)
        clearEnvelopes(band);
    clearEnvelopes(wideband);
}

void ScopHistory::resetColumnAccumulator()
{
    for (auto& band : columnMinimums)
        band.fill(std::numeric_limits<float>::max());
    for (auto& band : columnMaximums)
        band.fill(std::numeric_limits<float>::lowest());
    widebandColumnMinimums.fill(std::numeric_limits<float>::max());
    widebandColumnMaximums.fill(std::numeric_limits<float>::lowest());
}

void ScopHistory::accumulateBand(const size_t bandIndex, const AnalysisChannelSamples& samples) noexcept
{
    if (bandIndex >= columnMinimums.size())
        return;

    for (size_t modeIndex = 0; modeIndex < samples.size(); ++modeIndex)
    {
        columnMinimums[bandIndex][modeIndex] = std::min(
            columnMinimums[bandIndex][modeIndex], samples[modeIndex]);
        columnMaximums[bandIndex][modeIndex] = std::max(
            columnMaximums[bandIndex][modeIndex], samples[modeIndex]);
    }
}

void ScopHistory::accumulateWidebandExtrema(const AnalysisChannelSamples& minimums,
                                            const AnalysisChannelSamples& maximums) noexcept
{
    for (size_t modeIndex = 0; modeIndex < minimums.size(); ++modeIndex)
    {
        widebandColumnMinimums[modeIndex] = std::min(
            widebandColumnMinimums[modeIndex], minimums[modeIndex]);
        widebandColumnMaximums[modeIndex] = std::max(
            widebandColumnMaximums[modeIndex], maximums[modeIndex]);
    }
}

void ScopHistory::appendColumn(const size_t activeBandCount)
{
    const auto columnCount = bands.front().front().minimums.size();
    if (columnCount == 0)
        return;

    const auto shiftEnvelopes = [] (scop::AnalysisChannelEnvelopes& envelopes)
    {
        for (auto& envelope : envelopes)
        {
            shiftLeft(envelope.minimums);
            shiftLeft(envelope.maximums);
        }
    };
    for (size_t bandIndex = 0; bandIndex < std::min(activeBandCount, bands.size()); ++bandIndex)
        shiftEnvelopes(bands[bandIndex]);
    shiftEnvelopes(wideband);
    writeColumn(activeBandCount, columnCount - 1);
}

void ScopHistory::writeColumn(const size_t activeBandCount, const size_t columnIndex)
{
    if (columnIndex >= bands.front().front().minimums.size())
        return;

    const auto write = [columnIndex] (scop::AnalysisChannelEnvelopes& envelopes,
                                      const AnalysisChannelSamples& minimums,
                                      const AnalysisChannelSamples& maximums)
    {
        for (size_t modeIndex = 0; modeIndex < envelopes.size(); ++modeIndex)
        {
            envelopes[modeIndex].minimums[columnIndex] = minimums[modeIndex];
            envelopes[modeIndex].maximums[columnIndex] = maximums[modeIndex];
        }
    };
    for (size_t bandIndex = 0; bandIndex < std::min(activeBandCount, bands.size()); ++bandIndex)
        write(bands[bandIndex], columnMinimums[bandIndex], columnMaximums[bandIndex]);
    write(wideband, widebandColumnMinimums, widebandColumnMaximums);
}
}
