#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "OfflineAnalysisRequest.h"
#include "OfflineAnalysisResult.h"
#include <functional>
#include <span>

namespace ana::offline
{
struct TakeSegment
{
    double playbackStartSeconds = 0.0;
    double playbackDurationSeconds = 0.0;
};

using ReaderFactory = std::function<std::unique_ptr<juce::AudioFormatReader>(size_t)>;

std::shared_ptr<AnalysisResult> analyseReaperSources(const ReaderFactory&, std::span<const TakeSegment>,
    double sampleRate, const AnalysisRequest&, const std::function<bool()>&,
    const std::function<void(float)>&);
}
