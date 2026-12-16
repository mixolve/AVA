#pragma once
#include "OfflineAnalysisRequest.h"
#include "OfflineAnalysisWorker.h"
#include "../../shell/HostTrackContext.h"
#include <memory>

namespace ava::modules::ana_module {
class Processor;
// All catalog / accessor lifecycle operations are message-thread only. The
// worker reads samples from a frozen batch and is stopped before batch teardown.
class ReaperSourceProvider final {
public:
    explicit ReaperSourceProvider(const ava::host::TrackContext& host);
    ~ReaperSourceProvider();
    bool isAvailable() const;
    void update(Processor&, bool forceRefresh = false);
    void request(Processor&, size_t, bool, bool, size_t);
    void stop();
    std::shared_ptr<const ana::offline::AnalysisResult> getResult() const;
    int getProgress() const;
    const juce::String& getStatus() const noexcept { return status; }
private:
    struct Batch;
    void temporarilyUnavailable(const char* message);
    const ava::host::TrackContext& context;
    std::unique_ptr<Batch> batch;
    std::unique_ptr<ana::offline::Worker> worker;
    juce::String signature, status;
    std::shared_ptr<const ana::offline::AnalysisResult> retainedResult;
    bool sourceUnavailable = false;
    bool retryPending = false;
    uint32_t retryStarted = 0;
    uint32_t lastPoll = 0;
    size_t scopColumns = 512, mapColumns = 512, mapRows = 256;
};
}
