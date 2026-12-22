#pragma once

#include "OfflineAnalysisResult.h"
#include "SpecFrequencyScale.h"
#include "SpecMapFrequencyScale.h"
#include "SpecChannelLevels.h"

namespace ana::offline
{
class SpectrogramMapWriter
{
public:
    SpectrogramMapWriter(SpectrogramMap& mapIn, size_t columns, size_t rows,
                         int fftSize, double sampleRate)
        : map(mapIn)
    {
        map.columnCount = std::max<size_t>(1, columns);
        map.rowCount = std::clamp(rows, SpectrogramMap::minimumRowCount, SpectrogramMap::maximumRowCount);
        map.fftSize = fftSize;
        map.sampleRate = sampleRate;
        map.binCount = static_cast<size_t>(fftSize / 2 + 1);
        map.populatedColumns.assign(map.columnCount, false);
    }

    size_t getColumnCount() const noexcept { return map.columnCount; }

    void addTimeSpan(double start, double end)
    {
        if (end > start)
            map.timeSpans.push_back({std::clamp(start, 0.0, 1.0), std::clamp(end, 0.0, 1.0)});
    }

    void addFrame(const fft::StereoFftFrame& frame, double normalisedTime)
    {
        if (frame.size != map.fftSize || map.sampleRate <= 0.0 || !std::isfinite(normalisedTime)) return;
        if (map.stereoDecibels.empty())
        {
            map.stereoDecibels.assign(map.columnCount * map.binCount, spectrogramFloorDb);
            for (auto& channel : map.mappedLevels)
                channel.assign(map.columnCount * map.rowCount, spectrogramFloorDb);
        }
        const auto column = std::min(map.columnCount - 1, static_cast<size_t>(
            std::clamp(normalisedTime, 0.0, 1.0) * static_cast<double>(map.columnCount)));
        const bool populated = map.populatedColumns[column];
        const auto storePeak = [populated](float& destination, float value)
        {
            destination = populated ? std::max(destination, value) : value;
        };
        map.populatedColumns[column] = true;

        // The REAPER accessors all use the project sample rate. Stereo retains
        // raw FFT bins, while the other four channels use the log raster.
        binLevels.resize(map.binCount);
        for (size_t bin = 0; bin < map.binCount; ++bin)
        {
            binLevels[bin] = fft::calculateStereoSpectrumLevels(
                frame, static_cast<int>(bin), 1.0f, spectrogramFloorDb).decibelValues();
            storePeak(map.stereoDecibels[column * map.binCount + bin], binLevels[bin][0]);
        }

        const auto binFrequency = static_cast<float>(map.sampleRate) / static_cast<float>(frame.size);
        for (size_t row = 0; row < map.rowCount; ++row)
        {
            const auto centre = 1.0f - (static_cast<float>(row) + 0.5f) / static_cast<float>(map.rowCount);
            const auto frequency = map_frequency_scale::frequencyAt(frequency_scale::minimumHz,
                                                                     frequency_scale::maximumHz, centre);
            if (frequency > static_cast<float>(map.sampleRate * 0.5)) continue;
            const auto exactBin = juce::jlimit(1.0f, static_cast<float>(map.binCount - 1), frequency / binFrequency);
            const auto first = static_cast<size_t>(std::floor(exactBin));
            const auto second = std::min(map.binCount - 1, first + 1);
            const auto mix = exactBin - static_cast<float>(first);
            for (size_t channel = 1; channel < SpectrogramMap::channelCount; ++channel)
            {
                const auto value = binLevels[first][channel]
                    + mix * (binLevels[second][channel] - binLevels[first][channel]);
                storePeak(map.mappedLevels[channel - 1][row * map.columnCount + column], value);
            }
        }
    }

private:
    static constexpr float spectrogramFloorDb = -200.0f;
    SpectrogramMap& map;
    std::vector<std::array<float, SpectrogramMap::channelCount>> binLevels;
};
}
