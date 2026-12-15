#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "OfflineAnalysisRequest.h"
#include "OfflineAnalysisResult.h"
#include <functional>
namespace ana::offline {
using ReaderFactory = std::function<std::unique_ptr<juce::AudioFormatReader>(const SourceChoice&)>;
std::shared_ptr<AnalysisResult> analyseReaperSources(const ReaderFactory&, const AnalysisRequest&, uint64_t,
    const std::function<bool()>&, const std::function<void(float)>&);
}
