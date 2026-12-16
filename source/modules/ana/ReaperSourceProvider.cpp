#include "ReaperSourceProvider.h"
#include "Processor.h"
#include "OfflineAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <utility>
#include <juce_audio_formats/juce_audio_formats.h>

namespace ava::modules::ana_module {
namespace {
// Opaque handles have the same C ABI as REAPER SDK pointer types.
using Handle = void*;
using Read = int (*)(Handle, int, int, double, int, double*);
using Destroy = void (*)(Handle);
using Changed = bool (*)(Handle);
struct Entry {
    ana::offline::SourceChoice choice;
    Handle accessor = nullptr;
    double start = 0.0;
    int rate = 48000;
};
template<class F> F api(const ava::host::TrackContext& host, const char* name) {
    return reinterpret_cast<F>(host.getReaperApi(name));
}
juce::String key(Handle handle) { return juce::String::toHexString(juce::int64(reinterpret_cast<uintptr_t>(handle))); }
class AccessorReader final : public juce::AudioFormatReader {
public:
    AccessorReader(const Entry& e, Read read, float gainIn)
        : juce::AudioFormatReader(nullptr, "REAPER Audio Accessor"), entry(e), readApi(read), gain(gainIn) {
        sampleRate = e.rate; numChannels = 2; bitsPerSample = 32; usesFloatingPointData = true;
        lengthInSamples = juce::int64(std::ceil(e.choice.playbackDurationSeconds * sampleRate));
    }
    bool readSamples(int* const* dest, int channels, int destOffset, juce::int64 position, int count) override {
        if (count <= 0) return true;
        for (int c = 0; c < channels; ++c)
            if (dest[c]) std::fill_n(reinterpret_cast<float*>(dest[c]) + destOffset, count, 0.0f);
        const auto first = std::max<juce::int64>(0, position);
        const auto last = std::min<juce::int64>(lengthInSamples, position + count);
        if (last <= first) return true;
        const auto frames = int(last - first);
        interleaved.assign(size_t(frames) * 2, 0.0);
        const auto rc = readApi(entry.accessor, entry.rate, 2, entry.start + double(first) / entry.rate, frames, interleaved.data());
        if (rc < 0) return false;
        if (rc == 0) return true;
        for (int c = 0; c < std::min(2, channels); ++c)
            if (dest[c]) {
                auto* out = reinterpret_cast<float*>(dest[c]) + destOffset + int(first - position);
                for (int i = 0; i < frames; ++i) {
                    const auto value = interleaved[size_t(i) * 2 + size_t(c)] * gain;
                    out[i] = std::isfinite(value) ? float(value) : 0.0f;
                }
            }
        return true;
    }
private:
    Entry entry;
    Read readApi;
    float gain;
    std::vector<double> interleaved;
};
struct CatalogItem { Handle item, take; int takeNumber; double position, length; };
}
struct ReaperSourceProvider::Batch {
    std::vector<Entry> entries;
    Read read = nullptr;
    Destroy destroy = nullptr;
    Changed changed = nullptr;
    ~Batch() { if (destroy) for (const auto& e : entries) if (e.accessor) destroy(e.accessor); }
    bool isChanged() const { return changed && std::any_of(entries.begin(), entries.end(), [this](const auto& e) { return changed(e.accessor); }); }
};
ReaperSourceProvider::ReaperSourceProvider(const ava::host::TrackContext& host) : context(host) {}
ReaperSourceProvider::~ReaperSourceProvider() { stop(); }
void ReaperSourceProvider::stop() {
    // The view owns this provider and destroys it on the message thread.
    if (worker) worker->stop();
    worker.reset(); batch.reset(); signature.clear();
    retainedResult.reset();
    sourceUnavailable = false;
    retryPending = false;
}
bool ReaperSourceProvider::isAvailable() const {
    return context.getReaperApi("CreateTakeAudioAccessor") && context.getReaperApi("GetAudioAccessorSamples")
        && context.getReaperApi("DestroyAudioAccessor");
}
std::shared_ptr<const ana::offline::AnalysisResult> ReaperSourceProvider::getResult() const {
    if (worker)
        if (auto result = worker->getAnalysisResult()) return result;
    return retainedResult;
}
int ReaperSourceProvider::getProgress() const { return !sourceUnavailable && worker ? worker->getProgress() : -1; }
void ReaperSourceProvider::temporarilyUnavailable(const char* message)
{
    // Never keep reading an accessor after the host context has disappeared.
    // Retain the completed result for recovery, but signal ER while unavailable.
    if (worker || batch)
    {
        auto previous = getResult();
        auto previousSignature = signature;
        stop();
        retainedResult = std::move(previous);
        signature = std::move(previousSignature);
    }
    sourceUnavailable = true;
    status = message;
}
void ReaperSourceProvider::request(Processor& p, size_t columns, bool force, bool map, size_t rows) {
    const auto page = p.getAnalyzerPageState();
    const auto nextColumns = juce::jlimit<size_t>(1, 32768, columns);
    if (page == ana::AnalyzerPage::scop && !map) scopColumns = nextColumns;
    if (page == ana::AnalyzerPage::spec && p.isSpecMapView() && map) {
        mapColumns = nextColumns;
        mapRows = juce::jlimit<size_t>(2, 8193, rows);
    }
    // The View timer polls REAPER independently of display refresh. Geometry
    // requests only update the desired raster; a manual refresh is immediate.
    if (force) update(p, true);
}
void ReaperSourceProvider::update(Processor& p, bool force) {
    if (!p.isOfflineMode()) { if (worker || batch || retainedResult) stop(); status.clear(); return; }
    const auto now = juce::Time::getMillisecondCounter();
    if (!force && now - lastPoll < 350) return;
    lastPoll = now;
    if (!isAvailable()) { temporarilyUnavailable("OFFLINE REQUIRES REAPER"); return; }
    const auto location = context.getFxLocation();
    auto project = reinterpret_cast<Handle>(location.project);
    auto track = reinterpret_cast<Handle>(location.track);
    const auto countItems = api<int (*)(Handle)>(context, "CountTrackMediaItems");
    const auto trackItem = api<Handle (*)(Handle, int)>(context, "GetTrackMediaItem");
    const auto selectedCount = api<int (*)(Handle)>(context, "CountSelectedMediaItems");
    const auto selectedItem = api<Handle (*)(Handle, int)>(context, "GetSelectedMediaItem");
    const auto selectedTrack = api<Handle (*)(Handle, int)>(context, "GetSelectedTrack");
    const auto getTake = api<Handle (*)(Handle, int)>(context, "GetTake");
    const auto itemValue = api<double (*)(Handle, const char*)>(context, "GetMediaItemInfo_Value");
    const auto revision = api<int (*)(Handle)>(context, "GetProjectStateChangeCount");
    const auto changed = api<Changed>(context, "AudioAccessorStateChanged");
    const auto validate = api<Changed>(context, "AudioAccessorValidateState");
    const auto validPointer = api<bool (*)(Handle, Handle, const char*)>(context, "ValidatePtr2");
    const auto isMidi = api<bool (*)(Handle)>(context, "TakeIsMIDI");
    const auto create = api<Handle (*)(Handle)>(context, "CreateTakeAudioAccessor");
    const auto start = api<double (*)(Handle)>(context, "GetAudioAccessorStartTime");
    const auto end = api<double (*)(Handle)>(context, "GetAudioAccessorEndTime");
    const auto destroy = api<Destroy>(context, "DestroyAudioAccessor");
    const auto read = api<Read>(context, "GetAudioAccessorSamples");
    if (!project || !countItems || !trackItem || !getTake || !itemValue || !create || !start || !end || !destroy || !read) {
        temporarilyUnavailable("REAPER SOURCE API UNAVAILABLE"); return;
    }
    const auto value = [&p](const char* id, float fallback = 0.0f) {
        const auto* v = p.getRawParameterValue(id); return v ? v->load(std::memory_order_relaxed) : fallback;
    };
    const bool monitor = value(Processor::offlineMonitorParameterId) >= 0.5f;
    const int takeNumber = value(Processor::offlineKeepSecondTakeParameterId) >= 0.5f ? 2 : 1;
    std::vector<CatalogItem> items;
    const auto add = [&](Handle item) {
        if (!item || (validPointer && !validPointer(project, item, "MediaItem*"))) return;
        int actual = takeNumber;
        auto take = getTake(item, actual - 1);
        if (!take && actual == 2) { actual = 1; take = getTake(item, 0); }
        const double pos = itemValue(item, "D_POSITION"), length = itemValue(item, "D_LENGTH");
        if (take && (!validPointer || validPointer(project, take, "MediaItem_Take*")) && (!isMidi || !isMidi(take)) && std::isfinite(pos) && std::isfinite(length) && length > 0.0)
            items.push_back({item, take, actual, pos, length});
    };
    if (monitor && selectedCount && selectedItem && selectedCount(project) > 0) {
        for (int i = 0, n = selectedCount(project); i < n; ++i) add(selectedItem(project, i));
    } else {
        if (monitor && selectedTrack) track = selectedTrack(project, 0);
        if (!track && !monitor) { temporarilyUnavailable("REAPER TRACK UNAVAILABLE"); return; }
        if (track && validPointer && !validPointer(project, track, "MediaTrack*")) {
            temporarilyUnavailable("REAPER TRACK UNAVAILABLE"); return;
        }
        if (track) for (int i = 0, n = countItems(track); i < n; ++i) add(trackItem(track, i));
    }
    std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.position < b.position; });
    // A project edit is not necessarily an audio edit (including AVA's own
    // state changes). Prefer source identity and accessor sample invalidation.
    int rate = 48000;
    if (const auto getInfo = api<double (*)(Handle, const char*, double, bool)>(context, "GetSetProjectInfo")) {
        const auto configured = getInfo(project, "PROJECT_SRATE", 0, false);
        if (std::isfinite(configured) && configured >= 8000.0 && configured <= 384000.0) rate = juce::roundToInt(configured);
    }
    juce::String nextSignature = key(project) + ":" + key(track) + ":" + juce::String(rate)
        + ":" + juce::String(takeNumber) + ":" + juce::String(int(monitor));
    if (!changed && revision) nextSignature += ":" + juce::String(revision(project));
    for (const auto& i : items) nextSignature += ":" + key(i.item) + ":" + key(i.take) + ":" + juce::String(i.position, 9) + ":" + juce::String(i.length, 9);
    const bool sameSources = signature == nextSignature;
    const bool mediaChanged = sameSources && batch && batch->isChanged();
    bool retry = false;
    if (sameSources && !mediaChanged && !force && worker && worker->getProgress() < 0) {
        if (!retryPending) { retryPending = true; retryStarted = now; }
        if (now - retryStarted < 1000) return;
        retry = true;
    }
    sourceUnavailable = false;
    if (force || retry || !batch || !sameSources || mediaChanged) {
        auto previous = sameSources ? getResult() : nullptr;
        stop();
        retainedResult = std::move(previous);
        signature = nextSignature;
        auto candidate = std::make_unique<Batch>();
        candidate->read = read; candidate->destroy = destroy; candidate->changed = changed;
        for (const auto& i : items) {
            auto accessor = create(i.take);
            if (!accessor) { sourceUnavailable = true; status = "CANNOT OPEN TAKE ACCESSOR"; return; }
            if (validate) validate(accessor);
            Entry e; e.accessor = accessor; e.rate = rate; e.start = start(accessor);
            const auto duration = end(accessor) - e.start;
            if (!std::isfinite(e.start) || !std::isfinite(duration) || duration <= 0.0) {
                destroy(accessor); sourceUnavailable = true; status = "TAKE ACCESSOR NOT READY"; return;
            }
            e.choice.sourceId = key(i.item); e.choice.takeId = key(i.take); e.choice.takeNumber = i.takeNumber;
            e.choice.playbackStartSeconds = i.position; e.choice.playbackDurationSeconds = std::min(i.length, duration);
            e.choice.sourceStartSeconds = 0.0; e.choice.playRate = 1.0; e.choice.gain = 1.0; e.choice.hostEnumerated = true;
            candidate->entries.push_back(std::move(e));
        }
        batch = std::move(candidate);
        const auto* immutableBatch = batch.get();
        worker = std::make_unique<ana::offline::Worker>("AVA ANA offline", [immutableBatch](const auto& request, const auto& cancel, const auto& progress) {
            const auto factory = [immutableBatch, gain = juce::Decibels::decibelsToGain(request.compensationDb)](const ana::offline::SourceChoice& choice) -> std::unique_ptr<juce::AudioFormatReader> {
                for (const auto& e : immutableBatch->entries) if (e.choice.takeId == choice.takeId)
                    return std::make_unique<AccessorReader>(e, immutableBatch->read, gain);
                return {};
            };
            return ana::offline::analyseReaperSources(factory, request, request.revision, cancel, progress);
        });
    }
    if (!worker || !batch) return;
    ana::offline::AnalysisRequest req;
    req.analyzerPage = p.getAnalyzerPageState(); req.takeNumber = takeNumber; req.useHostTakeChoices = true;
    req.compensationDb = value(Processor::compensationParameterId);
    req.frequencies = p.getCrossoverFrequencies(); req.crossoverCount = p.getCrossoverCount();
    req.scopSlopeDbPerOctave = value(Processor::scopSlopeParameterId);
    req.specMapMode = p.isSpecMapView();
    req.columnCount = req.analyzerPage == ana::AnalyzerPage::scop ? scopColumns
        : req.analyzerPage == ana::AnalyzerPage::spec && req.specMapMode ? mapColumns : size_t { 1 };
    req.specMapRowCount = mapRows;
    const auto fft = [&value](const char* id) { const auto& sizes = ana::fft::StereoFftStream::supportedFftSizes;
        return sizes[size_t(juce::jlimit(0, int(sizes.size()) - 1, juce::roundToInt(value(id, float(ana::fft::StereoFftStream::defaultFftSizeIndex)))))]; };
    req.specFftSize = fft(Processor::specFftSizeParameterId); req.corrFftSize = fft(Processor::corrFftSizeParameterId);
    req.specFftOverlap = value(Processor::specFftOverlapParameterId, ana::fft::StereoFftStream::defaultOverlap);
    req.corrFftOverlap = value(Processor::corrFftOverlapParameterId, ana::fft::StereoFftStream::defaultOverlap);
    req.specMapTimeOverlapFraction = ana::spec::SpecProcessor::mapTimeOverlapFraction(juce::roundToInt(value(Processor::specMapTimeOverlapParameterId)));
    req.corrMode = p.getCorrModeIndex();
    req.lvlsRmsWindowMs = value(Processor::lvlsRmsWindowMsParameterId, ana::lvls::defaultRmsWindowMilliseconds);
    req.lvlsPeakHoldMs = value(Processor::lvlsPeakHoldMsParameterId, ana::lvls::defaultPeakHoldMilliseconds);
    for (const auto& e : batch->entries) req.sourceChoices.push_back(e.choice);
    status = batch->entries.empty() ? "NO AUDIO TAKES" : juce::String(int(batch->entries.size())) + " TAKE(S)";
    worker->request(std::move(req), force);
    if (worker->getAnalysisResult()) retainedResult.reset();
}
}
