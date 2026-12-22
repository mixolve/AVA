#pragma once

#include "ScopChannelData.h"
#include "AnalyzerPage.h"
#include "ScopCrossover.h"
#include "SpecChannels.h"
#include "StereoFftStream.h"
#include "CorrSettings.h"
#include "SpecMapTimeline.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace ana
{
namespace spec
{
class SpecProcessor;
}

namespace corr
{
class CorrProcessor;
}

namespace lvls
{
class LvlsProcessor;
}

namespace offline
{
struct SpectrogramMap
{
    static constexpr size_t channelCount = spec::channelCount;
    static constexpr size_t minimumRowCount = 2;
    static constexpr size_t maximumRowCount =
        static_cast<size_t>(fft::StereoFftStream::maximumFftSize / 2 + 1);

    // MAP rows are log-frequency mapped; Time Overlap oversamples the base time raster.
    size_t columnCount = 0;
    size_t rowCount = minimumRowCount;
    size_t binCount = 0;
    double sampleRate = 0.0;
    int fftSize = 0;
    std::vector<bool> populatedColumns;
    std::vector<SpectrogramTimeSpan> timeSpans;
    // Raw STEREO bins keep LOG/range zoom render-only; other modes use mapped rows.
    std::vector<float> stereoDecibels; // column-major: column * binCount + bin
    std::array<std::vector<float>, channelCount - 1> mappedLevels;

    float mappedLevel(size_t channel, size_t row, size_t column) const noexcept
    {
        return mappedLevels[channel - 1][row * columnCount + column];
    }

    bool isValid() const noexcept
    {
        if (columnCount == 0 || sampleRate <= 0.0)
            return false;

        if (rowCount < minimumRowCount || rowCount > maximumRowCount
            || ! fft::StereoFftStream::isSupportedFftSize(fftSize)
            || binCount != static_cast<size_t>(fftSize / 2 + 1)
            || populatedColumns.size() != columnCount
            || stereoDecibels.size() != columnCount * binCount)
            return false;

        const auto expectedSize = columnCount * rowCount;
        for (const auto& channel : mappedLevels)
            if (channel.size() != expectedSize)
                return false;
        return true;
    }
};

struct AnalysisResult
{
    std::array<scop::AnalysisChannelEnvelopes, dsp::ScopCrossover::numBands> bands;
    scop::AnalysisChannelEnvelopes wideband;
    size_t activeBandCount = 0;
    double startTimeSeconds = 0.0;
    double durationSeconds = 0.0;
    uint64_t revision = 0;
    AnalyzerPage analyzerPage = AnalyzerPage::spec;
    bool specMapMode = false;
    std::shared_ptr<spec::SpecProcessor> spec;
    double sampleRate = 0.0;
    std::shared_ptr<SpectrogramMap> specMap;
    std::shared_ptr<corr::CorrProcessor> corr;
    int corrMode = ana::corr::defaultModeIndex;
    std::shared_ptr<lvls::LvlsProcessor> lvls;
    bool selectionEmpty = false;
};
}
}
