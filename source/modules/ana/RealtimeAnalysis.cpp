#include "Processor.h"
#include "SpecAveragingAndSmoothing.h"

#include <cmath>

namespace ava::modules::ana_module {
void Processor::prepareToPlay(const double sampleRate, const int samplesPerBlock)
{
    analysisScratch.setSize(2, juce::jmax(1, samplesPerBlock));
    multibandScop.prepare(sampleRate);
    specProcessor.prepare(sampleRate);
    corrProcessor.prepare(sampleRate);
    lvlsProcessor.prepare(sampleRate, samplesPerBlock);
    hostWasPlaying = false;
}

void Processor::resetRealtimeAnalysis()
{
    multibandScop.reset();
    specProcessor.reset();
    corrProcessor.reset();
    lvlsProcessor.reset();
    hostWasPlaying = false;
}

void Processor::releaseResources()
{
    hostTransport.store(-1, std::memory_order_relaxed);
    resetRealtimeAnalysis();
}

void Processor::analyse(const juce::AudioBuffer<float>& buffer, int transportState)
{
    hostTransport.store(transportState, std::memory_order_relaxed);
    juce::ScopedNoDenormals noDenormals;
    const auto offline = isOfflineMode();
    if (processingOffline != offline) { resetRealtimeAnalysis(); processingOffline = offline; }
    if (offline) return;
    if (analysisScratch.getNumSamples() <= 0 || buffer.getNumChannels() == 0) return;
    const bool hostTransportStateAvailable = transportState >= 0;
    const bool hostIsPlaying = transportState == 1;
    const auto* compensation = getRawParameterValue(compensationParameterId);
    const auto analysisGain = compensation != nullptr
        ? juce::Decibels::decibelsToGain(compensation->load(std::memory_order_relaxed), -100.0f) : 1.0f;

    const auto transportStarted = hostTransportStateAvailable
        && hostIsPlaying
        && ! hostWasPlaying;

    const auto& fftSizes = ana::fft::StereoFftStream::supportedFftSizes;
    const auto fftSizeChoice = [this] (const char* parameterId)
    {
        const auto* value = getRawParameterValue(parameterId);
        const auto index = value != nullptr
            ? juce::roundToInt(value->load(std::memory_order_relaxed))
            : static_cast<int>(ana::fft::StereoFftStream::defaultFftSizeIndex);
        return juce::jlimit(0,
                            static_cast<int>(ana::fft::StereoFftStream::supportedFftSizes.size()) - 1,
                            index);
    };

    const auto page = getAnalyzerPageState();
    const auto channels = juce::jmin(buffer.getNumChannels(), analysisScratch.getNumChannels());
    bool clipped = false;
    for (int channel = channels; channel < buffer.getNumChannels() && !clipped; ++channel)
        clipped = buffer.getMagnitude(channel, 0, buffer.getNumSamples()) >= 1.0f;
    for (int offset = 0; offset < buffer.getNumSamples(); offset += analysisScratch.getNumSamples())
    {
        const auto count = juce::jmin(analysisScratch.getNumSamples(), buffer.getNumSamples() - offset);
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* input = buffer.getReadPointer(channel, offset);
            auto* samples = analysisScratch.getWritePointer(channel);
            for (int sample = 0; sample < count; ++sample)
            {
                const auto raw = input[sample];
                clipped |= std::abs(raw) >= 1.0f;
                const auto adjusted = raw * analysisGain;
                samples[sample] = std::isfinite(adjusted) ? adjusted : 0.0f;
            }
        }
        juce::AudioBuffer<float> analysisBuffer(analysisScratch.getArrayOfWritePointers(), channels, count);
        const auto chunkTransportStarted = transportStarted && offset == 0;
        switch (page)
        {
        case ana::AnalyzerPage::scop:
            multibandScop.setCrossoverSettings(getCrossoverCount(), getCrossoverFrequencies());
            if (const auto* slope = getRawParameterValue(scopSlopeParameterId))
                multibandScop.setSlope(slope->load(std::memory_order_relaxed));
            multibandScop.processBlock(analysisBuffer);
            break;

        case ana::AnalyzerPage::spec:
        {
            // Slot/host automation must switch FREQ/MAP even with the editor closed.
            specProcessor.setRealtimeMapMode(isSpecMapView());
            const auto fftSizeIndex = fftSizeChoice(specFftSizeParameterId);
            const auto* fftOverlapValue = getRawParameterValue(specFftOverlapParameterId);
            const auto* averagingTime = getRawParameterValue(specAverageTimeParameterId);
            const auto* mapTimeOverlap = getRawParameterValue(specMapTimeOverlapParameterId);
            const auto* clearOnPlay = getRawParameterValue(specClearOnPlayParameterId);
            if (chunkTransportStarted)
            {
                if (clearOnPlay != nullptr && clearOnPlay->load(std::memory_order_relaxed) >= 0.5f)
                    specProcessor.requestClear();
                else
                    specProcessor.requestRealtimeReset();
            }
            specProcessor.processBlock(
                analysisBuffer, fftSizes[static_cast<size_t>(fftSizeIndex)],
                fftOverlapValue != nullptr ? fftOverlapValue->load(std::memory_order_relaxed)
                                           : ana::fft::StereoFftStream::defaultOverlap,
                averagingTime != nullptr ? averagingTime->load(std::memory_order_relaxed)
                                         : ana::spectrum_processing::defaultAveragingTimeMilliseconds,
                mapTimeOverlap != nullptr
                    ? juce::roundToInt(mapTimeOverlap->load(std::memory_order_relaxed)) : 0);
            break;
        }

        case ana::AnalyzerPage::corr:
        {
            const auto fftSizeIndex = fftSizeChoice(corrFftSizeParameterId);
            const auto* fftOverlapValue = getRawParameterValue(corrFftOverlapParameterId);
            const auto* averagingTime = getRawParameterValue(corrAverageTimeParameterId);
            const auto* mode = getRawParameterValue(corrModeParameterId);
            const auto* clearOnPlay = getRawParameterValue(corrClearOnPlayParameterId);
            if (clearOnPlay != nullptr && clearOnPlay->load(std::memory_order_relaxed) >= 0.5f
                && chunkTransportStarted)
                corrProcessor.requestClear();
            const auto modeIndex = mode != nullptr
                ? juce::jlimit(0, ana::corr::CorrProcessor::modeCount - 1,
                             juce::roundToInt(mode->load(std::memory_order_relaxed)))
                : 0;
            const auto corrMode = ana::corr::CorrProcessor::modeFromIndex(modeIndex);
            corrProcessor.processBlock(
                analysisBuffer, fftSizes[static_cast<size_t>(fftSizeIndex)],
                fftOverlapValue != nullptr ? fftOverlapValue->load(std::memory_order_relaxed)
                                           : ana::fft::StereoFftStream::defaultOverlap,
                averagingTime != nullptr ? averagingTime->load(std::memory_order_relaxed)
                                         : ana::spectrum_processing::defaultAveragingTimeMilliseconds,
                corrMode);
            break;
        }

        case ana::AnalyzerPage::lvls:
        {
            if (chunkTransportStarted && isParameterEnabled(lvlsClearOnPlayParameterId))
                lvlsProcessor.requestClear();
            const auto* rmsWindow = getRawParameterValue(lvlsRmsWindowMsParameterId);
            const auto* peakHoldTime = getRawParameterValue(lvlsPeakHoldMsParameterId);
            const auto hold = hostTransportStateAvailable && ! hostIsPlaying;
            const auto selectedRmsWindowMs = rmsWindow != nullptr
                ? rmsWindow->load(std::memory_order_relaxed)
                : ana::lvls::defaultRmsWindowMilliseconds;
            lvlsProcessor.processBlock(analysisBuffer,
                selectedRmsWindowMs,
                peakHoldTime != nullptr ? peakHoldTime->load(std::memory_order_relaxed)
                                        : ana::lvls::defaultPeakHoldMilliseconds,
                hold);
            break;
        }

        default:
            break;
        }
    }

    juce::ignoreUnused(clipped);
    if (hostTransportStateAvailable)
        hostWasPlaying = hostIsPlaying;

}

}
