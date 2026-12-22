#include "OfflineAnalyzer.h"
#include "CorrProcessor.h"
#include "ScopChannelData.h"
#include "ScopSlopeCompensator.h"
#include "SpecProcessor.h"
#include "SpecMapFrameStream.h"
#include "SpecMapWriter.h"
#include "LvlsProcessor.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace ana::offline
{
namespace
{
using Cancel = std::function<bool()>;
using Progress = std::function<void(float)>;

constexpr int readBlockSize = 4096;

template <typename Process>
bool readTakeBlocks(juce::AudioFormatReader& reader, Process&& process,
                    const Cancel& shouldCancel, const Progress& onProgress)
{
    const auto sampleCount = reader.lengthInSamples;
    juce::AudioBuffer<float> buffer(2, readBlockSize);
    for (juce::int64 position = 0; position < sampleCount; position += readBlockSize)
    {
        if (shouldCancel()) return false;
        const auto samples = static_cast<int>(std::min<juce::int64>(readBlockSize, sampleCount - position));
        if (!reader.read(&buffer, 0, samples, position, true, true)) return false;
        juce::AudioBuffer<float> block(buffer.getArrayOfWritePointers(), 2, samples);
        process(block, position);
        onProgress(static_cast<float>(position + samples) / static_cast<float>(sampleCount));
    }
    return true;
}

void initialiseEnvelopes(AnalysisResult& result, const size_t columnCount)
{
    const auto initialise = [columnCount](auto& envelopes)
    {
        for (auto& envelope : envelopes)
        {
            envelope.minimums.assign(columnCount, std::numeric_limits<float>::max());
            envelope.maximums.assign(columnCount, std::numeric_limits<float>::lowest());
        }
    };
    for (auto& band : result.bands) initialise(band);
    initialise(result.wideband);
}

void finishEnvelopes(AnalysisResult& result)
{
    const auto finish = [](auto& envelopes)
    {
        for (auto& envelope : envelopes)
            for (size_t column = 0; column < envelope.minimums.size(); ++column)
                if (envelope.minimums[column] > envelope.maximums[column])
                    envelope.minimums[column] = envelope.maximums[column] = 0.0f;
    };
    for (auto& band : result.bands) finish(band);
    finish(result.wideband);
}

void accumulateEnvelope(scop::AnalysisChannelEnvelopes& envelopes, const size_t column,
                        const scop::AnalysisChannelSamples& samples) noexcept
{
    for (size_t mode = 0; mode < samples.size(); ++mode)
    {
        auto& envelope = envelopes[mode];
        envelope.minimums[column] = std::min(envelope.minimums[column], samples[mode]);
        envelope.maximums[column] = std::max(envelope.maximums[column], samples[mode]);
    }
}

bool analyseScopTake(AnalysisResult& result, juce::AudioFormatReader& reader,
                     const TakeSegment& segment, const AnalysisRequest& request,
                     const Cancel& shouldCancel, const Progress& onProgress)
{
    dsp::ScopCrossover crossover;
    crossover.prepare(result.sampleRate);
    crossover.setCrossoverCount(result.activeBandCount - 1);
    crossover.setCrossoverFrequencies(request.frequencies);
    scop::SlopeCompensator slopeCompensator;
    slopeCompensator.prepare(result.sampleRate);
    slopeCompensator.setSlope(request.scopSlopeDbPerOctave);
    const auto columns = result.wideband.front().minimums.size();
    return readTakeBlocks(reader, [&](const juce::AudioBuffer<float>& block, juce::int64 position)
    {
        const auto* left = block.getReadPointer(0);
        const auto* right = block.getReadPointer(1);
        for (int sample = 0; sample < block.getNumSamples(); ++sample)
        {
            const auto time = segment.playbackStartSeconds - result.startTimeSeconds
                + static_cast<double>(position + sample) / result.sampleRate;
            const auto column = std::min(columns - 1, static_cast<size_t>(
                std::max(0.0, time / result.durationSeconds) * static_cast<double>(columns)));
            const auto tilted = slopeCompensator.processSample(left[sample], right[sample]);
            accumulateEnvelope(result.wideband, column, scop::makeAnalysisChannelSamples(
                static_cast<float>(tilted.left), static_cast<float>(tilted.right)));
            const auto bands = crossover.processSample(tilted.left, tilted.right);
            for (size_t band = 0; band < result.activeBandCount; ++band)
                accumulateEnvelope(result.bands[band], column, scop::makeAnalysisChannelSamples(
                    static_cast<float>(bands[band].left), static_cast<float>(bands[band].right)));
        }
    }, shouldCancel, onProgress);
}

int mapHopSizeForRaster(double sampleRate, double duration, size_t columns, float overlap) noexcept
{
    const auto baseHop = sampleRate * duration / static_cast<double>(columns);
    const auto oversampling = 1.0 - static_cast<double>(juce::jlimit(0.0f, 0.9375f, overlap));
    // An extremely long timeline may need a hop larger than an int. The
    // stream clamps this to the available take length before processing.
    return static_cast<int>(std::clamp(std::round(baseHop * oversampling), 1.0,
                                      double(std::numeric_limits<int>::max())));
}

bool analyseMapTake(AnalysisResult& result, juce::AudioFormatReader& reader,
                    const TakeSegment& segment, const AnalysisRequest& request,
                    SpectrogramMapWriter& writer, const Cancel& shouldCancel,
                    const Progress& onProgress)
{
    result.spec->prepare(result.sampleRate);
    const auto relativeStart = segment.playbackStartSeconds - result.startTimeSeconds;
    const auto relativeEnd = relativeStart + static_cast<double>(reader.lengthInSamples) / result.sampleRate;
    writer.addTimeSpan(relativeStart / result.durationSeconds, relativeEnd / result.durationSeconds);
    const auto hop = mapHopSizeForRaster(result.sampleRate, result.durationSeconds,
                                        writer.getColumnCount(), request.specMapTimeOverlapFraction);
    return readSpectrogramFrames(reader, 0, reader.lengthInSamples, request.specFftSize, hop,
        [&result](const auto& buffer, int fftSize, int frameHop, const auto& onFrame)
        {
            result.spec->processOfflineMapBlock(buffer, fftSize, frameHop, onFrame);
        },
        [&](const fft::StereoFftFrame& frame, double centreSample)
        {
            const auto time = relativeStart + centreSample / result.sampleRate;
            writer.addFrame(frame, time / result.durationSeconds);
        }, shouldCancel, onProgress);
}

bool analyseTake(AnalysisResult& result, juce::AudioFormatReader& reader, const TakeSegment& segment,
                 const AnalysisRequest& request, SpectrogramMapWriter* mapWriter,
                 const Cancel& shouldCancel, const Progress& onProgress)
{
    if (reader.lengthInSamples <= 0) return true;
    switch (request.analyzerPage)
    {
        case AnalyzerPage::scop:
            return analyseScopTake(result, reader, segment, request, shouldCancel, onProgress);
        case AnalyzerPage::spec:
            if (mapWriter != nullptr)
                return analyseMapTake(result, reader, segment, request, *mapWriter, shouldCancel, onProgress);
            result.spec->resetOfflineStream();
            return readTakeBlocks(reader, [&](auto& buffer, auto)
            {
                result.spec->processOfflineBlock(buffer, request.specFftSize, request.specFftOverlap);
            }, shouldCancel, onProgress);
        case AnalyzerPage::corr:
            result.corr->resetOfflineStream();
            return readTakeBlocks(reader, [&](auto& buffer, auto)
            {
                result.corr->processOfflineBlock(buffer, request.corrFftSize, request.corrFftOverlap,
                                                 corr::CorrProcessor::modeFromIndex(result.corrMode));
            }, shouldCancel, onProgress);
        case AnalyzerPage::lvls:
            return readTakeBlocks(reader, [&](auto& buffer, auto)
            {
                result.lvls->processBlock(buffer, request.lvlsRmsWindowMs, request.lvlsPeakHoldMs,
                                          false, {true, true, true, true});
            }, shouldCancel, onProgress);
    }
    return false;
}
}

std::shared_ptr<AnalysisResult> analyseReaperSources(const ReaderFactory& readerFactory,
    std::span<const TakeSegment> segments, const double sampleRate, const AnalysisRequest& request,
    const Cancel& shouldCancel, const Progress& onProgress)
{
    auto result = std::make_shared<AnalysisResult>();
    result->sampleRate = sampleRate;
    result->revision = request.revision;
    result->analyzerPage = request.analyzerPage;
    result->specMapMode = request.specMapMode;
    result->activeBandCount = std::min(request.crossoverCount, dsp::ScopCrossover::numCrossovers) + 1;
    result->selectionEmpty = segments.empty();
    const auto columns = std::max<size_t>(1, request.columnCount);
    std::unique_ptr<SpectrogramMapWriter> mapWriter;
    switch (request.analyzerPage)
    {
        case AnalyzerPage::scop:
            initialiseEnvelopes(*result, columns);
            break;
        case AnalyzerPage::spec:
            result->spec = std::make_shared<spec::SpecProcessor>();
            result->spec->prepare(sampleRate);
            if (request.specMapMode && !segments.empty())
            {
                result->specMap = std::make_shared<SpectrogramMap>();
                mapWriter = std::make_unique<SpectrogramMapWriter>(*result->specMap, columns,
                    request.specMapRowCount, request.specFftSize, sampleRate);
            }
            break;
        case AnalyzerPage::corr:
            result->corr = std::make_shared<corr::CorrProcessor>();
            result->corr->prepare(sampleRate);
            result->corrMode = juce::jlimit(0, corr::CorrProcessor::modeCount - 1, request.corrMode);
            break;
        case AnalyzerPage::lvls:
            result->lvls = std::make_shared<lvls::LvlsProcessor>();
            result->lvls->prepare(sampleRate);
            break;
    }

    if (!segments.empty())
    {
        result->startTimeSeconds = segments.front().playbackStartSeconds;
        auto endTime = result->startTimeSeconds;
        double totalDuration = 0.0;
        for (const auto& segment : segments)
        {
            result->startTimeSeconds = std::min(result->startTimeSeconds, segment.playbackStartSeconds);
            endTime = std::max(endTime, segment.playbackStartSeconds + segment.playbackDurationSeconds);
            totalDuration += segment.playbackDurationSeconds;
        }
        result->durationSeconds = endTime - result->startTimeSeconds;
        const int passes = request.analyzerPage == AnalyzerPage::corr ? 2 : 1;
        for (int pass = 0; pass < passes; ++pass)
        {
            if (pass == 1) result->corr->beginOfflineMinimumPass();
            double completedDuration = 0.0;
            for (size_t index = 0; index < segments.size(); ++index)
            {
                if (shouldCancel()) return {};
                auto reader = readerFactory(index);
                if (reader == nullptr) return {};
                const auto& segment = segments[index];
                const auto progress = [&](float localProgress)
                {
                    const auto fraction = (completedDuration + segment.playbackDurationSeconds * localProgress)
                        / std::max(0.001, totalDuration);
                    onProgress(static_cast<float>((pass + fraction) / passes));
                };
                if (!analyseTake(*result, *reader, segment, request, mapWriter.get(), shouldCancel, progress))
                    return {};
                progress(1.0f);
                completedDuration += segment.playbackDurationSeconds;
            }
        }
    }
    if (request.analyzerPage == AnalyzerPage::scop) finishEnvelopes(*result);
    return result;
}
}
