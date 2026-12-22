#include "OfflineAnalysisWorker.h"

#include <exception>
#include <utility>

namespace ana::offline
{
namespace
{
std::atomic<uint64_t> nextRevision { 0 };
uint64_t newRevision() noexcept
{
    return nextRevision.fetch_add(1, std::memory_order_relaxed) + 1;
}
}
Worker::Worker(const juce::String& threadName,
               BuildAnalysis buildAnalysisIn)
    : juce::Thread(threadName),
      buildAnalysis(std::move(buildAnalysisIn))
{
    startThread(juce::Thread::Priority::high);
}

Worker::~Worker()
{
    stop();
}

void Worker::stop()
{
    if (stopped.exchange(true, std::memory_order_acq_rel))
        return;

    signalThreadShouldExit();
    notify();
    stopThread(-1);
}

void Worker::request(AnalysisRequest request)
{
    const juce::ScopedLock scopedLock(stateLock);
    if (stopped.load(std::memory_order_acquire))
        return;

    if (latestSettings.revision != 0 && latestSettings.hasSameSettings(request))
        return;

    // Returning to an already analysed page is a view change, not a media edit.
    // A matching cached result must not schedule a new background scan.
    for (auto it = completedCache.begin(); it != completedCache.end(); ++it)
        if (it->settings.hasSameSettings(request))
        {
            request.revision = newRevision();
            latestRevision.store(request.revision, std::memory_order_relaxed);
            latestSettings = std::move(request);
            analysis = it->result;
            pendingRequest.reset();
            progress.store(100, std::memory_order_release);
            if (it + 1 != completedCache.end())
            {
                auto entry = std::move(*it);
                completedCache.erase(it);
                completedCache.push_back(std::move(entry));
            }
            return;
        }

    request.revision = newRevision();
    latestRevision.store(request.revision, std::memory_order_relaxed);
    latestSettings = std::move(request);
    pendingRequest = latestSettings;
    progress.store(0, std::memory_order_release);
    notify();
}

std::shared_ptr<const AnalysisResult> Worker::getAnalysisResult() const
{
    const juce::ScopedLock scopedLock(stateLock);
    return analysis;
}

void Worker::run()
{
    while (! threadShouldExit())
    {
        wait(-1);

        if (threadShouldExit())
            break;

        std::optional<AnalysisRequest> requestToBuild;
        {
            const juce::ScopedLock scopedLock(stateLock);
            requestToBuild = pendingRequest;
            pendingRequest.reset();
        }

        if (! requestToBuild.has_value())
            continue;

        const auto revision = requestToBuild->revision;
        const ShouldCancel shouldCancel = [this, revision]
        {
            return threadShouldExit()
                || revision != latestRevision.load(std::memory_order_relaxed);
        };
        const ProgressCallback onProgress = [this, revision] (const float value)
        {
            const juce::ScopedLock scopedLock(stateLock);
            if (revision == latestRevision.load(std::memory_order_relaxed))
                progress.store(juce::jlimit(0, 99, juce::roundToInt(value * 100.0f)),
                               std::memory_order_release);
        };

        std::shared_ptr<AnalysisResult> builtAnalysis;
        try
        {
            builtAnalysis = buildAnalysis(*requestToBuild, shouldCancel, onProgress);
        }
        catch (const std::exception& error)
        {
            juce::Logger::writeToLog("AVA ANA: " + juce::String::fromUTF8(error.what()));
        }
        catch (...)
        {
            juce::Logger::writeToLog("AVA ANA: offline analysis failed");
        }

        const juce::ScopedLock scopedLock(stateLock);
        if (revision == latestRevision.load(std::memory_order_relaxed))
        {
            if (builtAnalysis != nullptr)
            {
                analysis = std::move(builtAnalysis);
                // Reuse completed pages only when source identity and analysis settings match.
                for (auto it = completedCache.begin(); it != completedCache.end(); ++it)
                    if (it->settings.hasSameSettings(*requestToBuild))
                    {
                        completedCache.erase(it);
                        break;
                    }
                completedCache.push_back({ *requestToBuild, analysis });
                if (completedCache.size() > maximumCachedAnalyses)
                    completedCache.erase(completedCache.begin());
                progress.store(100, std::memory_order_release);
            }
            else
            {
                // The provider recreates failed audio accessors before retrying.
                progress.store(-1, std::memory_order_release);
            }
        }
    }
}
}
