#include "DropPanel.h"
#include "../../shell/Processor.h"
#include "../../shell/Controls.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/TextControl.h"
#include "../../crossover/ParameterIds.h"
#include "../../shell/MacFilePromiseDrop.h"

#if AVA_NST_RENDERER
#include "Job.h"
#include "AceRender.h"
#include "RequiredWeights.h"
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <optional>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

namespace ava::modules::nst_drop
{
namespace
{
juce::String parameterId(size_t band, const char* suffix)
{
    return ava::crossover::parameters::makeRangeParameterId(band, suffix);
}

juce::String formatRenderElapsed(double seconds)
{
    const auto wholeSeconds = static_cast<juce::int64>(juce::jlimit(0.0, 9999.0, seconds));
    return juce::String(wholeSeconds).paddedLeft('0', 4);
}

struct RenderSettings
{
    int voiceCount;
    float strength, cfg, apg;
    int steps, seedFirst, seedSecond, chunks;
    juce::String prompt, negativePrompt;
    bool aceStep = false;
};

RenderSettings readSettings(juce::AudioProcessorValueTreeState& state, size_t band)
{
    auto value = [&](const char* suffix) { return state.getRawParameterValue(parameterId(band, suffix))->load(); };
    auto text = [&](const char* suffix) { return state.state.getProperty(parameterId(band, suffix)).toString(); };
    return {1 + juce::roundToInt(value("nst.mode")),
            value("nst.strength"), value("nst.cfg"), value("nst.apg"),
            juce::roundToInt(value("nst.steps")), juce::roundToInt(value("nst.seed-left")),
            juce::roundToInt(value("nst.seed-right")), 1 << juce::roundToInt(value("nst.chunks")),
            text("nst.prompt"), text("nst.negative-prompt")};
}
}

class Session : private juce::Timer
{
    struct ItemBinding
    {
        void* project = nullptr;
        void* item = nullptr;
        juce::String guid;
        double start = 0, end = 0;
        bool valid = false;
        bool contains(double position) const noexcept { return valid && position >= start && position < end; }
        bool operator==(const ItemBinding& other) const noexcept
        {
            return project == other.project && item == other.item && guid == other.guid
                && juce::exactlyEqual(start, other.start) && juce::exactlyEqual(end, other.end)
                && valid == other.valid;
        }
    };

    struct Audio { juce::AudioBuffer<float> data; double rate = 0; };
    using Voices = std::array<Audio, 2>;
    struct RenderRecord
    {
        juce::String guid;
        double start = 0, end = 0;
        std::array<juce::File, 3> files;
        bool operator==(const RenderRecord& other) const noexcept
        {
            return guid == other.guid && juce::exactlyEqual(start, other.start)
                && juce::exactlyEqual(end, other.end) && files == other.files;
        }
    };
    struct RenderedItem
    {
        ItemBinding binding;
        std::shared_ptr<const Voices> voices;
    };
    struct RenderInput { juce::File file; ItemBinding target; };
    struct RenderTask
    {
        juce::File work, input;
        std::array<juce::File, 3> destinations;
        ItemBinding target;
    };

public:
    explicit Session(juce::AudioProcessor& owner) : shell(dynamic_cast<AvaAudioProcessor*>(&owner)) {}
    bool available() const { return api<void*>("CreateTakeAudioAccessor") != nullptr; }
    std::atomic<bool> live {false}, kst {false};
    std::atomic<int> mono {0};
    std::atomic<int> engine {0}; // 0 Stable Audio, 1 ACE-Step.

    bool usesAceStep() const noexcept
    {
       #if AVA_NST_ACE
        return engine.load() == 1;
       #else
        return false;
       #endif
    }

    void selectEngine(int index)
    {
        if (isBusy()) return;
        engine = index;
        weightsStatusText.clear(); // Each engine has its own weights folder.
        sourceSettingsChanged();
    }
    std::atomic<bool> sourceSolo {false}, sourceMuted {false};

    void toggleLive()
    {
        if (!available()) return;
        live = !live.load();
        if (live)
        {
            if (!itemValid) bindItem();
            if (itemValid)
                attachUnboundResult(currentBinding());
            startTimerHz(10);
        }
        else stopTimer();
        sourceSettingsChanged();
    }

    void toggleKst()
    {
        if (!available() || isBusy()) return;
        kst = !kst.load();
        sourceSettingsChanged();
    }

    void sourceSettingsChanged() { if (shell) shell->notifyHostOfStateChange(); }

    // Audio thread. The position on the timeline that item positions use: the plugin
    // playhead may be shifted by the project start offset.
    std::optional<double> hostPosition() const noexcept
    {
        const auto read = playPosition.load();
        auto* target = playProject.load();
        if (read == nullptr || target == nullptr) return std::nullopt;
        return read(target);
    }

    void process(juce::AudioBuffer<float>& buffer, std::optional<double> time, double rate,
                 int mode, float sourceGainDb)
    {
        if (!live || rate <= 0 || buffer.getNumChannels() < 2) return;

        const juce::SpinLock::ScopedTryLockType lock(audioLock);
        const bool canRead = time.has_value() && lock.isLocked();
        const bool hasVoices = canRead && !renderedItems.empty();
        const auto channel = mono.load();
        const bool solo = sourceSolo.load();
        const auto gain = sourceMuted.load() ? 0.0f : juce::Decibels::decibelsToGain(sourceGainDb, -48.0f);
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto position = time.value_or(0.0) + double(i) / rate;
            auto sample = [](const Audio& audio, int c, double offset)
            {
                const auto pos = offset * audio.rate;
                const auto n = audio.data.getNumSamples();
                if (pos < 0 || pos >= n || n == 0) return 0.0f;
                const auto index = int(pos);
                const auto* data = audio.data.getReadPointer(juce::jmin(c, audio.data.getNumChannels() - 1));
                return data[index] + float(pos - index) * (data[juce::jmin(index + 1, n - 1)] - data[index]);
            };

            // SOURCE always monitors the live input. KST only selects the take
            // captured by START for generation.
            const auto l = left[i], r = right[i];
            const auto dry = gain * (channel == 0 ? .5f * (l + r) : channel == 1 ? .5f * (l - r) : channel == 2 ? l : r);

            float voice1 = 0.0f, voice2 = 0.0f;
            bool active = false;
            if (!solo && hasVoices)
                // Newest last. Where items overlap only the newest render plays, so an
                // older one of another item cannot sound under it.
                for (auto rendered = renderedItems.rbegin(); rendered != renderedItems.rend(); ++rendered)
                {
                    if (!rendered->binding.contains(position)) continue;
                    const auto offset = position - rendered->binding.start;
                    voice1 = sample((*rendered->voices)[0], 0, offset);
                    if (mode == 2) voice2 = sample((*rendered->voices)[1], 0, offset);
                    active = true;
                    break;
                }

            if (!active) left[i] = right[i] = dry;
            else if (mode == 1) { left[i] = dry; right[i] = voice1; }
            else { left[i] = dry + voice1; right[i] = dry + voice2; }
        }
    }

    ~Session() override
    {
        stopTimer();
        cancel = true;
        if (worker.joinable()) worker.join();
        for (const auto& directory : temporaryImports)
            directory.deleteRecursively();
    }

    juce::String saveState() const
    {
        juce::XmlElement xml("NST");
        xml.setAttribute("live", live.load());
        xml.setAttribute("kst", kst.load());
        xml.setAttribute("source", mono.load());
        xml.setAttribute("engine", engine.load());
        xml.setAttribute("solo", sourceSolo.load());
        xml.setAttribute("muted", sourceMuted.load());

        const juce::ScopedLock lock(resultLock);
        for (const auto& result : savedResults)
        {
            auto* entry = xml.createNewChildElement("RENDER");
            entry->setAttribute("guid", result.guid);
            entry->setAttribute("start", result.start);
            entry->setAttribute("end", result.end);
            for (size_t i = 0; i < result.files.size(); ++i)
                if (result.files[i] != juce::File())
                    entry->setAttribute("file" + juce::String(int(i)), result.files[i].getFullPathName());
        }
        return xml.toString(juce::XmlElement::TextFormat().singleLine());
    }

    void restoreState(const juce::String& text)
    {
        const auto xml = juce::parseXML(text);
        const bool valid = xml != nullptr && xml->hasTagName("NST");
        std::vector<RenderRecord> records;
        if (valid)
            for (auto* entry : xml->getChildIterator())
            {
                if (!entry->hasTagName("RENDER")) continue;
                RenderRecord record;
                record.guid = entry->getStringAttribute("guid");
                record.start = entry->getDoubleAttribute("start");
                record.end = entry->getDoubleAttribute("end");
                for (size_t i = 0; i < record.files.size(); ++i)
                {
                    const auto path = entry->getStringAttribute("file" + juce::String(int(i)));
                    if (juce::File::isAbsolutePath(path)) record.files[i] = juce::File(path);
                }
                if (record.files[0] != juce::File()) records.push_back(std::move(record));
            }

        live = valid && xml->getBoolAttribute("live");
        engine = valid ? juce::jlimit(0, 1, xml->getIntAttribute("engine")) : 0;
        weightsStatusText.clear();
        kst = valid && xml->getBoolAttribute("kst");
        mono = valid ? juce::jlimit(0, 3, xml->getIntAttribute("source")) : 0;
        sourceSolo = valid && xml->getBoolAttribute("solo");
        sourceMuted = valid && xml->getBoolAttribute("muted");

        bool changed;
        {
            const juce::ScopedLock lock(resultLock);
            changed = savedResults != records;
        }
        if (changed)
        {
            // State restoration can also be called without an editor, for
            // example by REAPER's offline render worker. Decode locally on
            // that thread, and resolve REAPER handles later on the timer.
            cancel = true;
            if (worker.joinable()) worker.join();
            std::vector<RenderedItem> loaded;
           #if AVA_NST_RENDERER
            for (const auto& record : records)
            {
                try
                {
                    auto audio = std::make_shared<Voices>();
                    (*audio)[0] = loadAudio(record.files[0]);
                    if (record.files[1] != juce::File()) (*audio)[1] = loadAudio(record.files[1]);
                    loaded.push_back({{nullptr, nullptr, record.guid, record.start, record.end, false}, std::move(audio)});
                }
                catch (const std::exception& error)
                {
                    juce::Logger::writeToLog("AVA NST: restore render: " + juce::String::fromUTF8(error.what()));
                }
            }
           #endif
            const bool missing = loaded.size() != records.size();
            {
                const juce::SpinLock::ScopedLockType lock(audioLock);
                renderedItems.swap(loaded);
            }
            {
                const juce::ScopedLock lock(resultLock);
                savedResults = std::move(records);
            }
            if (missing) setStatus("RENDER FILE MISSING");
            cancel = false;
        }
        if (live.load())
        {
            startTimerHz(10);
            if (auto* manager = juce::MessageManager::getInstanceWithoutCreating(); manager && manager->isThisTheMessageThread())
                timerCallback();
        }
        else stopTimer();
    }

    bool accepts(const juce::File& file) const
    {
       #if AVA_NST_RENDERER
        if (file.isDirectory()) return hasWeights(file);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        return formats.findFormatForFileExtension(file.getFileExtension()) != nullptr;
       #else
        juce::ignoreUnused(file);
        return false;
       #endif
    }

    void stop() noexcept { cancel = true; }

    // AVA has one file-based input; ARA source/item scopes are not available.

    void selectSource(const juce::File& file)
    {
       #if AVA_NST_RENDERER
        if (isBusy()) return;
        if (file.isDirectory()) { selectWeights(file); return; }
        if (!file.existsAsFile() || !accepts(file))
        {
            setStatus("FILE ERROR");
            return;
        }
        const auto parent = file.getParentDirectory();
        if (parent.getFileName().startsWith("ava-nst-promise-")
            && parent.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            temporaryImports.push_back(parent);
        source = file;
        sourceFromItem = false;
        bindItem();
        finishedElapsed = 0.0;
        setStatus("SOURCE\nREADY");
       #else
        juce::ignoreUnused(file);
       #endif
    }

    void beginImport()
    {
        if (isBusy()) return;
        source = juce::File{};
        sourceFromItem = false;
        finishedElapsed = 0.0;
        setStatus("IMPORTING FILE");
    }

    void reportImportStatus(const juce::String& message)
    {
        if (!isBusy()) setStatus(message);
    }

    bool hasSource() const { return source.existsAsFile(); }
    juce::File sourceFile() const { return source; }
    bool canStart() const
    {
       #if AVA_NST_RENDERER
        return !isBusy() && (hasSource() || available());
       #else
        return false;
       #endif
    }
    int progress() const { return percentage.load(); }

    double elapsedSeconds() const
    {
        return isBusy()
            ? juce::jmax(0.0, (juce::Time::getMillisecondCounterHiRes() - renderStartedAt.load()) / 1000.0)
            : finishedElapsed.load();
    }

    juce::String weightsState()
    {
       #if AVA_NST_RENDERER
        const auto now = juce::Time::getMillisecondCounter();
        if (weightsStatusText.isEmpty() || now - lastWeightsCheck >= 1000)
        {
            weightsStatusText = hasWeights(selectedWeights()) ? "LOADED" : "NOT LOADED";
            lastWeightsCheck = now;
        }
        return weightsStatusText;
       #else
        return "NOT LOADED";
       #endif
    }

    void start(RenderSettings settings)
    {
       #if AVA_NST_RENDERER
        if (!canStart()) return;
        std::vector<RenderInput> inputs;
        size_t captureErrors = 0;
        if (available() && (live.load() || kst.load() || !hasSource() || sourceFromItem))
        {
            const auto candidates = collectItems();
            if (candidates.empty()) { reportImportStatus("SELECT REAPER ITEM"); return; }
            const auto takeIndex = kst.load() ? 1 : 0;
            for (const auto& target : candidates)
            {
                const auto file = captureItemForRender(target, takeIndex);
                if (file != juce::File()) inputs.push_back({file, target});
                else ++captureErrors;
            }
            if (inputs.empty()) return;
            if (captureErrors > 0)
                juce::Logger::writeToLog("AVA NST: skipped " + juce::String(int(captureErrors)) + " unavailable items");
            source = inputs.back().file;
            sourceFromItem = true;
        }
        else if (hasSource())
            inputs.push_back({source, currentBinding()});
        else
        {
            reportImportStatus("LOAD AUDIO");
            return;
        }
        startBatch(inputs, std::move(settings), captureErrors);
       #else
        juce::ignoreUnused(settings);
       #endif
    }

    void startBatch(const std::vector<RenderInput>& inputs, RenderSettings settings, size_t skipped)
    {
       #if AVA_NST_RENDERER
        if (busy.load()) return;
        if (worker.joinable()) worker.join();
        finishedElapsed = 0.0;
        settings.aceStep = usesAceStep();
        const auto weights = selectedWeights();
        if (!hasWeights(weights)) { setStatus("DROP\nWEIGHTS"); return; }

        const auto renders = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
            .getChildFile("AVA NST Renders");
        setStatus("FILE ERROR");
        if (renders.createDirectory().failed()) return;
        std::vector<RenderTask> tasks;
        for (const auto& entry : inputs)
        {
            const auto id = juce::Uuid().toString().substring(0, 12);
            auto work = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ava-nst-" + id);
            const auto input = work.getChildFile("source" + entry.file.getFileExtension());
            if (work.createDirectory().failed() || !entry.file.copyFileTo(input))
            {
                work.deleteRecursively();
                ++skipped;
                continue;
            }
            const auto stem = entry.file.getFileNameWithoutExtension() + " - NST " + id;
            auto destinations = std::array<juce::File, 3>{renders.getChildFile(stem + " - 1.wav"), {}, {}};
            if (settings.voiceCount == 2)
            {
                destinations[1] = renders.getChildFile(stem + " - 2.wav");
                destinations[2] = renders.getChildFile(stem + " - Both.wav");
            }
            tasks.push_back({work, input, destinations, entry.target});
        }
        if (tasks.empty()) return;
        cancel = false;
        percentage = 0;
        renderStartedAt = juce::Time::getMillisecondCounterHiRes();
        busy = true;
        try
        {
            worker = std::thread([this, tasks, weights, skipped, renderSettings = std::move(settings)]
            {
                bool failed = false;
                for (size_t i = 0; i < tasks.size(); ++i)
                {
                    const auto& task = tasks[i];
                    if (!cancel.load())
                        failed = !render(task.work, task.input, weights, task.destinations,
                                         renderSettings, task.target, i, tasks.size()) || failed;
                    task.work.deleteRecursively();
                }
                if (skipped > 0)
                    juce::Logger::writeToLog("AVA NST: " + juce::String(int(skipped)) + " items skipped");
                setStatus(failed && !cancel.load() ? "RENDER\nERROR" : "DROP\nHERE");
                finishedElapsed = (juce::Time::getMillisecondCounterHiRes() - renderStartedAt.load()) / 1000.0;
                busy = false;
            });
        }
        catch (...)
        {
            busy = false;
            for (const auto& task : tasks) task.work.deleteRecursively();
        }
       #else
        juce::ignoreUnused(inputs, settings, skipped);
       #endif
    }

    juce::String label() const
    {
        const juce::ScopedLock lock(statusLock);
       #if AVA_NST_RENDERER
        if (status == "SOURCE\nREADY") return "DROP\nREADY";
        if (status == "SELECT REAPER ITEM") return "DROP\nITEM";
        if (status == "SECOND TAKE MISSING") return "DROP\nNO TAKE";
        if (status.contains("ERROR") || status == "RENDER FILE MISSING" || status == "DROP TIMEOUT")
            return "DROP\nERROR";
        if (status == "IMPORTING FILE") return "DROP\nIMPORTING";
        if (status == "UNSUPPORTED FILE" || status == "DROP ONE FILE") return "DROP\nFILE";
        if (status == "DROP\nWEIGHTS") return status;
        return "DROP\nHERE";
       #else
        return status;
       #endif
    }

    juce::File weightsPreferences() const
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile(usesAceStep() ? "mixolve/NST/weights-directory-ace.txt"
                                        : "mixolve/NST/weights-directory.txt");
    }

    void selectWeights(const juce::File& directory)
    {
       #if AVA_NST_RENDERER
        if (isBusy()) return;
        const auto preferences = weightsPreferences();
        weightsStatusText.clear();
        setStatus(hasWeights(directory) && preferences.getParentDirectory().createDirectory().wasOk()
            && preferences.replaceWithText(directory.getFullPathName()) ? "DROP\nHERE" : "WEIGHTS\nERROR");
       #else
        juce::ignoreUnused(directory);
       #endif
    }

    bool isBusy() const { return busy.load(); }
    juce::File result(Result which) const
    {
        const juce::ScopedLock lock(resultLock);
        return savedResults.empty() ? juce::File() : savedResults.back().files[size_t(which)];
    }

private:
    void setStatus(juce::String value)
    {
        const juce::ScopedLock lock(statusLock);
        status = std::move(value);
    }

   #if AVA_NST_RENDERER
    juce::File selectedWeights() const
    {
        const auto path = weightsPreferences().loadFileAsString().trim();
        return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
    }

    bool hasWeights(const juce::File& directory) const
    {
        const auto holds = [&directory](const auto& files)
        {
            return std::all_of(files.begin(), files.end(),
                               [&](const char* name) { return directory.getChildFile(name).existsAsFile(); });
        };
        return directory.isDirectory()
            && (usesAceStep() ? holds(::nst::native::aceModelFiles) : holds(::nst::modelFiles));
    }

    static std::unique_ptr<juce::AudioFormatReader> openAudio(const juce::File& input)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(input));
        if (!reader || reader->lengthInSamples <= 1 || reader->lengthInSamples > std::numeric_limits<int>::max()
            || reader->numChannels == 0 || !(reader->sampleRate > 0))
            throw std::runtime_error("Invalid audio file");
        return reader;
    }

    static void writeAudio(const juce::File& file, const juce::AudioBuffer<float>& samples, double rate)
    {
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (!stream) throw std::runtime_error("Cannot create WAV");
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}
            .withSampleRate(rate).withNumChannels(samples.getNumChannels()).withBitsPerSample(32));
        if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples()))
            throw std::runtime_error("Cannot write WAV");
    }

    static juce::AudioBuffer<float> readSource(juce::AudioFormatReader& reader)
    {
        const auto count = int(reader.lengthInSamples);
        juce::AudioBuffer<float> channels(int(std::min(2u, reader.numChannels)), count);
        if (!reader.read(&channels, 0, count, 0, true, true))
            throw std::runtime_error("Cannot read source");
        juce::AudioBuffer<float> mono(1, count);
        for (int i = 0; i < count; ++i)
        {
            const auto left = channels.getSample(0, i);
            const auto right = channels.getSample(channels.getNumChannels() - 1, i);
            mono.setSample(0, i, .5f * (left + right));
        }
        return mono;
    }

    bool render(const juce::File& work, const juce::File& input, const juce::File& weights,
                const std::array<juce::File, 3>& destinations, const RenderSettings& settings,
                ItemBinding target, size_t index, size_t total) noexcept
    {
        bool ready = false;
        try
        {
            auto reader = openAudio(input);
            const auto rate = reader->sampleRate;
            const auto staged = work.getChildFile("input.wav");
            writeAudio(staged, readSource(*reader), rate);

            ::nst::native::RenderRequest request;
            request.input = staged;
            request.outputs = destinations;
            request.weights = weights;
            request.log = work.getChildFile("render.log");
            request.voiceCount = settings.voiceCount;
            request.strength = settings.strength;
            request.steps = settings.steps;
            request.seedFirst = settings.seedFirst;
            request.seedSecond = settings.seedSecond;
            request.chunkCount = settings.chunks;
            request.cfg = settings.cfg;
            request.apg = settings.apg;
            request.prompt = settings.prompt;
            request.negativePrompt = settings.negativePrompt;
            request.aceStep = settings.aceStep;
            ::nst::native::RenderJob job(std::move(request));
            while (!job.isFinished())
            {
                if (cancel.load()) job.cancel();
                percentage = int((index * 100 + size_t(juce::jlimit(0, 100, job.progress()))) / total);
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
            }
            if (!cancel.load() && job.exitCode() == 0)
            {
                auto generated = std::make_shared<Voices>();
                (*generated)[0] = loadAudio(destinations[0]);
                if (settings.voiceCount == 2) (*generated)[1] = loadAudio(destinations[1]);
                if (!cancel.load())
                {
                    publishRender(target, destinations, std::move(generated));
                    percentage = int((index + 1) * 100 / total);
                    ready = true;
                }
            }
        }
        catch (const std::exception& error)
        {
            juce::Logger::writeToLog("AVA NST: " + juce::String::fromUTF8(error.what()));
        }

        if (!ready)
        {
            const auto detail = work.getChildFile("render.log").loadFileAsString().trim();
            if (detail.isNotEmpty()) juce::Logger::writeToLog("AVA NST: " + detail);
            for (const auto& destination : destinations)
                if (destination != juce::File()) destination.deleteFile();
        }
        return ready;
    }
   #endif

    AvaAudioProcessor* const shell;
    bool sourceFromItem = false;
    juce::SpinLock audioLock;
    std::vector<RenderedItem> renderedItems;
    void* project = nullptr;
    void* item = nullptr;
    juce::String itemGuid;
    std::atomic<bool> itemValid {false};
    std::atomic<double (*)(void*)> playPosition {nullptr};
    std::atomic<void*> playProject {nullptr};
    std::atomic<double> itemPosition {0}, itemEnd {0};

    template<class F> F api(const char* name) const
    { return shell ? reinterpret_cast<F>(shell->getHostTrackContext().getReaperApi(name)) : nullptr; }

    ItemBinding currentBinding() const noexcept
    {
        return {project, item, itemGuid, itemPosition.load(), itemEnd.load(), itemValid.load()};
    }

    juce::String guidFor(void* handle) const
    {
        const auto getGuid = api<bool (*)(void*, const char*, char*, bool)>("GetSetMediaItemInfo_String");
        char guid[64]{};
        if (handle && getGuid && getGuid(handle, "GUID", guid, false))
            return juce::String::fromUTF8(guid);
        return {};
    }

    ItemBinding bindingFor(void* projectHandle, void* itemHandle) const
    {
        ItemBinding binding;
        const auto valid = api<bool (*)(void*, void*, const char*)>("ValidatePtr2");
        const auto value = api<double (*)(void*, const char*)>("GetMediaItemInfo_Value");
        if (!projectHandle || !itemHandle || !valid || !value || !valid(projectHandle, itemHandle, "MediaItem*"))
            return binding;
        binding.project = projectHandle;
        binding.item = itemHandle;
        binding.guid = guidFor(itemHandle);
        binding.start = value(itemHandle, "D_POSITION");
        binding.end = binding.start + value(itemHandle, "D_LENGTH");
        binding.valid = std::isfinite(binding.start) && std::isfinite(binding.end) && binding.end > binding.start;
        return binding;
    }

    void publishRender(const ItemBinding& target, const std::array<juce::File, 3>& files,
                       std::shared_ptr<const Voices> audio)
    {
        RenderedItem next{target, std::move(audio)};
        {
            const juce::SpinLock::ScopedLockType lock(audioLock);
            const auto existing = std::find_if(renderedItems.begin(), renderedItems.end(),
                [&target](const auto& entry) { return entry.binding.guid == target.guid; });
            if (existing == renderedItems.end()) renderedItems.push_back(std::move(next));
            else
            {
                std::swap(*existing, next);
                std::rotate(existing, existing + 1, renderedItems.end());
            }
        }
        // Old audio in next is released on the render worker after the swap.
        {
            const juce::ScopedLock lock(resultLock);
            std::erase_if(savedResults, [&target](const auto& entry) { return entry.guid == target.guid; });
            savedResults.push_back({target.guid, target.start, target.end, files});
        }
        sourceSettingsChanged();
    }

    void attachUnboundResult(const ItemBinding& target)
    {
        if (!target.valid || target.guid.isEmpty()) return;
        RenderedItem retired;
        bool attached = false;
        {
            const juce::SpinLock::ScopedLockType lock(audioLock);
            auto unbound = std::find_if(renderedItems.begin(), renderedItems.end(), [](const auto& entry)
            { return entry.binding.guid.isEmpty(); });
            if (unbound != renderedItems.end())
            {
                auto duplicate = std::find_if(renderedItems.begin(), renderedItems.end(), [&](const auto& entry)
                { return entry.binding.guid == target.guid; });
                if (duplicate != renderedItems.end())
                {
                    std::swap(retired, *duplicate);
                    renderedItems.erase(duplicate);
                    unbound = std::find_if(renderedItems.begin(), renderedItems.end(), [](const auto& entry)
                    { return entry.binding.guid.isEmpty(); });
                }
                unbound->binding = target;
                attached = true;
            }
        }
        if (attached)
        {
            const juce::ScopedLock lock(resultLock);
            std::erase_if(savedResults, [&](const auto& record) { return record.guid == target.guid; });
            for (auto& record : savedResults)
                if (record.guid.isEmpty())
                {
                    record.guid = target.guid;
                    record.start = target.start;
                    record.end = target.end;
                }
        }
    }

    void timerCallback() override
    {
        if (!available()) return;
        const auto location = shell->getHostTrackContext().getFxLocation();
        auto* hostProject = reinterpret_cast<void*>(location.project);
        if (!hostProject) return;
        playProject = hostProject;
        playPosition = api<double (*)(void*)>("GetPlayPosition2Ex");

        const auto selected = bindingFor(project, item);
        itemPosition = selected.start;
        itemEnd = selected.end;
        itemValid = selected.valid;
        if (selected.valid) itemGuid = selected.guid;

        std::vector<ItemBinding> previous;
        {
            const juce::SpinLock::ScopedTryLockType lock(audioLock);
            if (!lock.isLocked()) return;
            for (const auto& entry : renderedItems) previous.push_back(entry.binding);
        }
        const auto count = api<int (*)(void*)>("CountMediaItems");
        const auto at = api<void* (*)(void*, int)>("GetMediaItem");
        auto refreshed = previous;
        for (auto& binding : refreshed)
        {
            auto current = binding.project == hostProject ? bindingFor(hostProject, binding.item) : ItemBinding{};
            if (current.valid && current.guid == binding.guid)
            {
                binding = std::move(current);
                continue;
            }
            binding.valid = false;
            binding.item = nullptr;
            binding.project = hostProject;
            if (binding.guid.isEmpty() || !count || !at) continue;
            for (int i = 0, n = count(hostProject); i < n; ++i)
            {
                auto* candidate = at(hostProject, i);
                if (guidFor(candidate) != binding.guid) continue;
                binding = bindingFor(hostProject, candidate);
                break;
            }
        }
        if (refreshed == previous) return;
        {
            const juce::SpinLock::ScopedTryLockType lock(audioLock);
            if (!lock.isLocked()) return;
            for (size_t i = 0; i < previous.size(); ++i)
            {
                const auto found = std::find_if(renderedItems.begin(), renderedItems.end(),
                    [&](const auto& entry) { return entry.binding == previous[i]; });
                if (found != renderedItems.end()) found->binding = refreshed[i];
            }
        }
    }

    std::vector<ItemBinding> collectItems() const
    {
        std::vector<ItemBinding> items;
        if (!available()) return items;
        const auto location = shell->getHostTrackContext().getFxLocation();
        auto* hostProject = reinterpret_cast<void*>(location.project);
        if (!hostProject) return items;
        const auto add = [&](void* handle)
        {
            auto binding = bindingFor(hostProject, handle);
            if (binding.valid && binding.guid.isNotEmpty()) items.push_back(std::move(binding));
        };
        const auto selected = api<void* (*)(void*, int)>("GetSelectedMediaItem");
        const auto selectedCount = api<int (*)(void*)>("CountSelectedMediaItems");
        const auto takeItem = api<void* (*)(void*)>("GetMediaItemTake_Item");
        const auto countItems = api<int (*)(void*)>("CountTrackMediaItems");
        const auto trackItem = api<void* (*)(void*, int)>("GetTrackMediaItem");
        const auto selectedTrack = api<void* (*)(void*, int)>("GetSelectedTrack");
        auto* track = reinterpret_cast<void*>(location.track);
        if (location.take && takeItem)
            add(takeItem(reinterpret_cast<void*>(location.take)));
        else if (selected && selectedCount && selectedCount(hostProject) > 0)
        {
            for (int i = 0, n = selectedCount(hostProject); i < n; ++i) add(selected(hostProject, i));
        }
        else if (countItems && trackItem)
        {
            if ((!track || location.trackNumber == 0) && selectedTrack)
                track = selectedTrack(hostProject, 0);
            if (track)
                for (int i = 0, n = countItems(track); i < n; ++i) add(trackItem(track, i));
        }
        std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
        return items;
    }

    bool bindItem()
    {
        const auto items = collectItems();
        const auto binding = items.empty() ? ItemBinding{} : items.front();
        project = binding.project;
        item = binding.item;
        itemGuid = binding.guid;
        itemPosition = binding.start;
        itemEnd = binding.end;
        itemValid = binding.valid;
        return binding.valid;
    }

    juce::File captureItemForRender(const ItemBinding& target, int takeIndex)
    {
       #if AVA_NST_RENDERER
        if (!available()) return {};
        const auto fail = [this](const char* message)
        {
            reportImportStatus(message);
            return juce::File{};
        };
        const auto getTake = api<void* (*)(void*, int)>("GetTake");
        const auto create = api<void* (*)(void*)>("CreateTakeAudioAccessor");
        const auto destroy = api<void (*)(void*)>("DestroyAudioAccessor");
        const auto read = api<int (*)(void*, int, int, double, int, double*)>("GetAudioAccessorSamples");
        const auto validate = api<bool (*)(void*)>("AudioAccessorValidateState");
        const auto start = api<double (*)(void*)>("GetAudioAccessorStartTime");
        const auto end = api<double (*)(void*)>("GetAudioAccessorEndTime");
        if (!target.valid || !getTake || !create || !destroy || !read || !start || !end) return fail("TAKE AUDIO ERROR");
        auto* take = getTake(target.item, takeIndex);
        if (!take) return fail(takeIndex == 1 ? "SECOND TAKE MISSING" : "TAKE AUDIO ERROR");
        auto* accessor = create(take);
        if (!accessor) return fail("TAKE AUDIO ERROR");
        const juce::ScopeGuard cleanup {[&] { destroy(accessor); }};
        if (validate) validate(accessor);
        constexpr int rate = 48000;
        const auto first = start(accessor);
        const auto duration = end(accessor) - first;
        if (!(duration > 0 && duration * rate < std::numeric_limits<int>::max())) return fail("TAKE AUDIO ERROR");
        juce::AudioBuffer<float> samples(2, int(std::ceil(duration * rate)));
        std::vector<double> interleaved(8192);
        for (int i = 0; i < samples.getNumSamples(); i += 4096)
        {
            const int count = juce::jmin(4096, samples.getNumSamples() - i);
            std::fill(interleaved.begin(), interleaved.end(), 0.0);
            if (read(accessor, rate, 2, first + double(i) / rate, count, interleaved.data()) < 0) return fail("TAKE AUDIO ERROR");
            for (int j = 0; j < count; ++j)
                for (int c = 0; c < 2; ++c) samples.setSample(c, i + j, float(interleaved[size_t(2*j+c)]));
        }
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ava-nst-take-" + juce::Uuid().toString());
        if (dir.createDirectory().failed()) return fail("TAKE AUDIO ERROR");
        temporaryImports.push_back(dir);
        const auto file = dir.getChildFile("take.wav");
        try { writeAudio(file, samples, rate); } catch (...) { return fail("TAKE AUDIO ERROR"); }
        return file;
       #else
        juce::ignoreUnused(target, takeIndex);
        return {};
       #endif
    }

   #if AVA_NST_RENDERER
    static Audio loadAudio(const juce::File& file)
    {
        auto reader = openAudio(file);
        Audio audio;
        audio.rate = reader->sampleRate;
        audio.data.setSize(int(juce::jmin(2u, reader->numChannels)), int(reader->lengthInSamples));
        if (!reader->read(&audio.data, 0, audio.data.getNumSamples(), 0, true, true))
            throw std::runtime_error("Cannot read live audio");
        return audio;
    }
   #endif
    juce::File source;
    std::vector<juce::File> temporaryImports;
    std::thread worker;
    std::atomic<bool> cancel {false}, busy {false};
    std::atomic<int> percentage {0};
    mutable juce::CriticalSection resultLock;
    std::vector<RenderRecord> savedResults;
    std::atomic<double> renderStartedAt {0.0}, finishedElapsed {0.0};
    mutable juce::CriticalSection statusLock;
    juce::String weightsStatusText;
    juce::uint32 lastWeightsCheck = 0;
   #if AVA_NST_RENDERER
    juce::String status = "DROP\nHERE";
   #else
    juce::String status = "NST\nUNAVAILABLE";
   #endif
};

class DropPanel final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit DropPanel(std::shared_ptr<Session> renderSession)
        : session(std::move(renderSession))
    {
        setComponentID("nst-drop");
        addAndMakeVisible(tile);
        tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
        tile.setInteractionOutlineEnabled(false); // Passive drop body; LOAD keeps its own hover.
        tile.getProperties().set("rowReadout", true);
        tile.getProperties().set("readoutFooterAction", true);
        tile.setBottomIndicator(0, { [this] { return session->isBusy() ? -1 : 0; },
            [this](bool) { chooseSource(); }}, "LOAD");
        tile.getProperties().set("controlHelp", "Drop an audio file here or click LOAD to choose the source");
        getProperties().set("disableDockSelection", true);
        timerCallback();
        startTimerHz(8);
    }

    ~DropPanel() override
    {
       #if JUCE_MAC
        uninstallMacFilePromiseDrop(*this);
       #endif
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        // A REAPER render-on-drag URL may be advertised before its WAV exists.
        // Check the extension now, and wait for the exported file after drop.
        return files.size() == 1 && !session->isBusy() && session->accepts(juce::File(files[0]));
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (files.size() != 1)
            session->reportImportStatus("DROP ONE FILE");
        else if (isInterestedInFileDrag(files))
            receiveFile(juce::File(files[0]), {});
        else
            session->reportImportStatus("UNSUPPORTED FILE");
        timerCallback();
    }

private:
    void receiveFile(const juce::File& file, const juce::String& error)
    {
        if (session->isBusy()) return;
        if (error.isNotEmpty())
        {
            pendingFile = juce::File{};
            juce::Logger::writeToLog("AVA NST drop: " + error);
            session->reportImportStatus("DROP ERROR :: " + error);
        }
        else if (!session->accepts(file))
        {
            session->reportImportStatus("UNSUPPORTED FILE");
        }
        else if (file.existsAsFile())
        {
            pendingFile = juce::File{};
            session->selectSource(file);
        }
        else
        {
            // Some hosts resolve promised file URLs only after drop returns.
            pendingFile = file;
            pendingLastSize = -1;
            pendingSizeChangedAt = juce::Time::getMillisecondCounter();
            pendingUntil = pendingSizeChangedAt + 120000u;
            session->beginImport();
        }
    }

    void timerCallback() override
    {
       #if JUCE_MAC
        // JUCE's native file URL receiver does not materialise macOS file
        // promises. Install the scoped AppKit adapter for REAPER item drags.
        installMacFilePromiseDrop(*this,
            [safe = juce::Component::SafePointer<DropPanel>(this)]
            (const juce::File& file, const juce::String& error)
            {
                if (safe != nullptr) safe->receiveFile(file, error);
            });
       #endif
        if (pendingFile != juce::File())
        {
            const auto now = juce::Time::getMillisecondCounter();
            if (pendingFile.existsAsFile() && pendingFile.getSize() > 44)
            {
                const auto size = pendingFile.getSize();
                if (size != pendingLastSize)
                {
                    pendingLastSize = size;
                    pendingSizeChangedAt = now;
                }
                else if (now - pendingSizeChangedAt >= 1000u)
                {
                    auto file = pendingFile;
                    pendingFile = juce::File{};
                    session->selectSource(file);
                }
            }
            if (pendingFile != juce::File()
                && static_cast<juce::int32>(now - pendingUntil) >= 0)
            {
                pendingFile = juce::File{};
                session->reportImportStatus("DROP TIMEOUT");
            }
        }
        const auto label = juce::String("DROP\n") + session->label().replace("DROP\n", "").replaceCharacters("\r\n", "  ");
        if (tile.getButtonText() != label) tile.setButtonText(label);
        tile.setEnabled(!session->isBusy());
    }

    void chooseSource()
    {
       #if AVA_NST_RENDERER
        if (chooser != nullptr || session->isBusy()) return;
        const auto source = session->sourceFile();
        const auto initial = source.existsAsFile() ? source
            : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
        chooser = std::make_unique<juce::FileChooser>("Select NST audio file", initial, "");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<DropPanel>(this)](const auto& picker)
            {
                if (safe == nullptr) return;
                const auto file = picker.getResult();
                if (file != juce::File())
                {
                    safe->pendingFile = juce::File{};
                    if (safe->session->accepts(file)) safe->session->selectSource(file);
                    else juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "NST", "This audio format is not supported.");
                }
                safe->timerCallback();
                juce::MessageManager::callAsync([safe]
                {
                    if (safe != nullptr) safe->chooser.reset();
                });
            });
       #endif
    }

    std::shared_ptr<Session> session;
    BoxTextButton tile;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File pendingFile;
    juce::int64 pendingLastSize = -1;
    juce::uint32 pendingSizeChangedAt = 0, pendingUntil = 0;
};

std::shared_ptr<Session> makeSession(juce::AudioProcessor& owner) { return std::make_shared<Session>(owner); }
juce::String saveSessionState(const Session& session) { return session.saveState(); }
void restoreSessionState(Session& session, const juce::String& state) { session.restoreState(state); }
void processLive(Session& session, juce::AudioBuffer<float>& buffer, std::optional<double> position, double rate, int mode, float sourceGainDb)
{ session.process(buffer, position, rate, mode, sourceGainDb); }
std::optional<double> hostPosition(const Session& session) { return session.hostPosition(); }

std::unique_ptr<juce::Component> makeModeControl(std::shared_ptr<Session> session, juce::AudioProcessorValueTreeState& state, size_t band)
{
    auto control = std::make_unique<ChoiceControl>(state, parameterId(band, "nst.mode"), "MODE");
    control->setBottomActions({
        {"LIVE", [session] { session->toggleLive(); }, [session] { return session->live.load(); }},
        {"KEEP2T", [session] { session->toggleKst(); }, [session] { return session->kst.load(); }}
    });
    control->setPermanentFooterActions(true);
    control->getProperties().set("menuStackedRows", true);
    return control;
}

class EngineControl final : public juce::Component, private juce::Timer
{
public:
    EngineControl(std::shared_ptr<Session> sessionIn, std::function<void(juce::Component&)> onChangeIn)
        : session(std::move(sessionIn)), onChange(std::move(onChangeIn)), shown(session->usesAceStep()),
          choice("ENGINE", juce::StringArray{"SA3", "ACE"}, session->engine.load())
    {
        choice.setBypassIndicatorVisible(false);
        choice.onValueChanged = [this] { session->selectEngine(choice.getSelectedChoiceIndex()); timerCallback(); };
       #if ! AVA_NST_ACE
        choice.setInteractionEnabled(false);
       #endif
        addAndMakeVisible(choice);
        startTimerHz(8);
    }

    void resized() override { choice.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        const auto selected = session->usesAceStep() ? 1 : 0;
        if (choice.getSelectedChoiceIndex() != selected) choice.setSelectedChoiceIndex(selected, false);
        // Also catches a project or preset that restored the other engine.
        if (std::exchange(shown, selected == 1) != (selected == 1) && onChange) onChange(*this);
    }

    std::shared_ptr<Session> session;
    std::function<void(juce::Component&)> onChange;
    bool shown = false;
    LocalChoiceControl choice;
};

std::unique_ptr<juce::Component> makeEngineControl(std::shared_ptr<Session> session,
                                                   std::function<void(juce::Component&)> onChange)
{
    return std::make_unique<EngineControl>(std::move(session), std::move(onChange));
}

bool usesAceStep(const Session& session) { return session.usesAceStep(); }

class SourceControl final : public juce::Component, private juce::Timer
{
public:
    SourceControl(std::shared_ptr<Session> sessionIn, juce::AudioProcessorValueTreeState& state, size_t band)
        : session(std::move(sessionIn)),
          choice("SOURCE", juce::StringArray{"MC", "SC", "LC", "RC"}, session->mono.load())
    {
        choice.setBypassIndicatorVisible(false);
        choice.getProperties().set("controlHelp", "Live source: MC mid, SC side, LC left, RC right");
        choice.getProperties().set("menuOneRow", true);
        choice.setBottomActions({
            {"SOL", [this] { session->sourceSolo = !session->sourceSolo.load(); session->sourceSettingsChanged(); },
                  [this] { return session->sourceSolo.load(); }, -1, false, {}, false, "Plays only the source, without the generated voices"},
            {"MT", [this] { session->sourceMuted = !session->sourceMuted.load(); session->sourceSettingsChanged(); },
                  [this] { return session->sourceMuted.load(); }, -1, false, {}, false, "Mutes the source; the generated voices stay"}
        });
        choice.onValueChanged = [this] { session->mono = choice.getSelectedChoiceIndex(); session->sourceSettingsChanged(); };
        // GAIN, SOL and MUTE are in the menu cell.
        auto value = std::make_unique<ParameterControl>(state, parameterId(band, "nst.source-gain"), "GAIN", 1);
        value->setRangeIndicatorsVisible(false);
        gain = value.get();
        choice.setMenuValue(std::move(value));

        addAndMakeVisible(choice);
        timerCallback();
        startTimerHz(20);
    }

    void resized() override { choice.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        const auto selected = session->mono.load();
        if (choice.getSelectedChoiceIndex() != selected) choice.setSelectedChoiceIndex(selected, false);
        const bool enabled = session->live.load();
        if (gain->isInteractionEnabled() != enabled) gain->setInteractionEnabled(enabled);
        if (enabled == choice.isEnabled()) return;
        choice.setEnabled(enabled);
        choice.setInteractionEnabled(enabled);
        choice.repaint();
    }

    std::shared_ptr<Session> session;
    LocalChoiceControl choice;
    ParameterControl* gain = nullptr;
};

std::unique_ptr<juce::Component> makeSourceControl(std::shared_ptr<Session> session,
    juce::AudioProcessorValueTreeState& state, size_t band)
{
    return std::make_unique<SourceControl>(std::move(session), state, band);
}

void configureSeed(ParameterControl& control, juce::AudioProcessorValueTreeState& state)
{
    const auto id = control.getParameterId();
    if (id.endsWith("mts.seed"))
    {
        auto* pattern = state.getParameter(id);
        if (pattern == nullptr) return;
        control.setBypassIndicatorVisible(false);
        control.setPermanentFooterActions(true);
        control.setBottomActions({{"RANDOM", [pattern]
        {
            // Never the number already set: a click always changes the sound.
            const auto current = juce::roundToInt(pattern->convertFrom0to1(pattern->getValue()));
            auto value = 1 + juce::Random::getSystemRandom().nextInt(998);
            if (value >= current) ++value;
            pattern->beginChangeGesture();
            pattern->setValueNotifyingHost(pattern->convertTo0to1(float(value)));
            pattern->endChangeGesture();
        }}});
        refreshSeed(control, control.isInteractionEnabled());
        return;
    }
    const bool second = id.endsWith("nst.seed-right");
    const auto prefix = id.upToLastOccurrenceOf("nst.seed-", false, false);
    auto* seed = state.getParameter(id);
    auto* other = state.getRawParameterValue(prefix + (second ? "nst.seed-left" : "nst.seed-right"));
    auto* mode = state.getRawParameterValue(prefix + "nst.mode");
    if (seed == nullptr || other == nullptr || mode == nullptr) return;
    control.setTitleText(second ? "SEED-2" : "SEED-1");
    control.setBypassIndicatorVisible(false);
    control.setPermanentFooterActions(true);
    control.setBottomActions({{"RANDOM", [seed, other, mode, second]
    {
        if (second && mode->load() < .5f) return;
        auto value = juce::Random::getSystemRandom().nextInt(100000);
        if (value == juce::roundToInt(other->load())) value = (value + 1) % 100000;
        seed->beginChangeGesture();
        seed->setValueNotifyingHost(seed->convertTo0to1(float(value)));
        seed->endChangeGesture();
    }}});
    refreshSeed(control, control.isInteractionEnabled());
}

void refreshSeed(ParameterControl& control, bool enabled)
{
    if (control.getParameterId().endsWith("nst.seed-right"))
    {
        const auto* state = control.getBoundState();
        const auto prefix = control.getParameterId().upToLastOccurrenceOf("nst.seed-", false, false);
        const auto* mode = state != nullptr ? state->getRawParameterValue(prefix + "nst.mode") : nullptr;
        enabled = enabled && mode != nullptr && mode->load() >= .5f;
    }
    control.setInteractionEnabled(enabled);
    control.setBottomActionEnabled("RANDOM", enabled);
}

std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session> session)
{
    return std::make_unique<DropPanel>(std::move(session));
}

// A row of independent push buttons, using the same three-cell geometry as Q.
class ActionRow final : public juce::Component
{
public:
    ActionRow() { setInterceptsMouseClicks(false, true); }

    template <typename Button>
    Button& add(std::unique_ptr<Button> button)
    {
        auto& added = *button;
        added.getProperties().set("disableDockSelection", true);
        addAndMakeVisible(added);
        buttons.push_back(std::move(button));
        resized();
        return added;
    }

    void resized() override
    {
        const auto count = int(buttons.size());
        if (oneToTwo && count == 2)
        {
            buttons[0]->setBounds(controlStripCell(getLocalBounds(), 0, 3));
            buttons[1]->setBounds(controlStripCell(getLocalBounds(), 1, 3)
                                      .getUnion(controlStripCell(getLocalBounds(), 2, 3)));
            return;
        }
        for (int index = 0; index < count; ++index)
            buttons[size_t(index)]->setBounds(controlStripCell(getLocalBounds(), index, count));
    }

    juce::Button& at(size_t index) { return *buttons[index]; }
    bool oneToTwo = false;

private:
    std::vector<std::unique_ptr<juce::Button>> buttons;
};

static void configureActionTile(BoxTextButton& tile, ActionRow& row, const juce::String& title)
{
    tile.getProperties().set("disableDockSelection", true);
    tile.setButtonText(title);
    tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
    tile.setInteractionOutlineEnabled(false);
    tile.setReadoutActionRow(row);
}

static InternalControlButton& addPush(ActionRow& row, const juce::String& label, const juce::String& help,
                               std::function<void()> action)
{
    auto button = std::make_unique<InternalControlButton>(label);
    button->setButtonText(label);
    button->getProperties().set("controlHelp", help);
    button->onClick = std::move(action);
    return row.add(std::move(button));
}

// START and STOP remain independent so STOP works while rendering.
class StartAction final : public juce::Component, private juce::Timer
{
public:
    StartAction(std::shared_ptr<Session> sessionIn, juce::AudioProcessorValueTreeState& stateIn, size_t bandIn)
        : session(std::move(sessionIn)), state(stateIn), band(bandIn)
    {
        getProperties().set("disableDockSelection", true);
        addAndMakeVisible(tile);
        configureActionTile(tile, row, "ACTIONS");
        row.oneToTwo = true;
        addPush(row, "GO", "Generates audio from the loaded file or the selected REAPER item", [this]
        {
            if (session->canStart()) session->start(readSettings(state, band));
            timerCallback();
        });
        addPush(row, "STOP", "Stops the render", [this]
        {
            if (session->isBusy()) session->stop();
            timerCallback();
        });
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        row.at(0).setEnabled(session->canStart());
        row.at(1).setEnabled(session->isBusy());
    }

    std::shared_ptr<Session> session;
    juce::AudioProcessorValueTreeState& state;
    const size_t band;
    BoxTextButton tile;
    ActionRow row;
};

// INFO / numeric progress / elapsed time in the full-width footer.
// ARA item counters are not applicable to AVA's single-file render.
class RenderProgress final : public juce::Component, private juce::Timer
{
public:
    explicit RenderProgress(std::shared_ptr<Session> sessionIn) : session(std::move(sessionIn))
    {
        addAndMakeVisible(tile);
        tile.setComponentID("nst-render-progress");
        tile.getProperties().set("informationalReadout", true);
        configureActionTile(tile, row, "INFO");
        row.oneToTwo = true;
        for (const auto* help : {"Render progress, percent", "Render time"})
        {
            auto value = std::make_unique<InternalControlButton>("value", InternalControlButton::Mode::indicator);
            value->getProperties().set("controlHelp", help);
            row.add(std::move(value));
        }
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        const auto lines = juce::StringArray::fromLines(getProgressText(*session));
        for (size_t index = 0; index < 2; ++index)
            row.at(index).setButtonText(lines[int(index) + 1]);
    }

    std::shared_ptr<Session> session;
    BoxTextButton tile;
    ActionRow row;
};

std::unique_ptr<juce::Component> makeStartControl(std::shared_ptr<Session> session,
    juce::AudioProcessorValueTreeState& state, size_t band)
{
    return std::make_unique<StartAction>(std::move(session), state, band);
}

juce::String getProgressText(Session& session)
{
    const auto percent = session.isBusy() ? juce::jlimit(0, 99, session.progress()) : 0;
    const auto progress = juce::String(percent).paddedLeft('0', 2);
    return juce::String("INFO\n") + progress + "\n" + formatRenderElapsed(session.elapsedSeconds());
}

std::unique_ptr<juce::Component> makeProgressControl(std::shared_ptr<Session> session)
{
    return std::make_unique<RenderProgress>(std::move(session));
}

class FileAction final : public juce::Component, public MenuSource, private juce::Timer
{
public:
    enum class Kind { weights, drags, saves };

    FileAction(std::shared_ptr<Session> sessionIn, Kind kindIn)
        : session(std::move(sessionIn)), kind(kindIn)
    {
        getProperties().set("disableDockSelection", true);
        addAndMakeVisible(tile);
        configureActionTile(tile, row, kind == Kind::weights ? "WEIGHTS" : kind == Kind::drags ? "DRAGS" : "SAVES");
        if (kind == Kind::weights)
        {
            addPush(row, "LOAD", "Load the model weights folder",
                    [this] { chooseFile(std::nullopt); });
            // The downloads are in the menu cell, one above the other.
            tile.getProperties().set("menuStackedRows", true);
            addPush(footer, "DWN-SA3", "Opens the download of the Stable Audio 3 weights", []
            {
               #if AVA_NST_RENDERER
                openDownloads("https://huggingface.co/stabilityai/stable-audio-3-optimized/resolve/main/MLX/",
                              ::nst::modelFiles);
               #endif
            });
            addPush(footer, "DWN-ACE", "Opens the download of the ACE-Step weights", []
            {
               #if AVA_NST_RENDERER
                openDownloads("https://huggingface.co/Serveurperso/ACE-Step-1.5-GGUF/resolve/main/",
                              ::nst::native::aceModelFiles);
               #endif
            });
        }
        else
        {
            constexpr const char* labels[] {"1", "2", "B"};
            constexpr const char* hints[] {
                "Drag generated voice 1 as mono WAV",
                "Drag generated voice 2 as mono WAV",
                "Drag both voices as a stereo WAV"};
            for (size_t index = 0; index < 3; ++index)
            {
                const auto result = static_cast<Result>(index);
                if (kind == Kind::saves)
                {
                    addPush(row, labels[index], juce::String("SAVE ") + (index == 2 ? "both voices" : labels[index]) + ": exports generated WAV",
                            [this, result] { chooseFile(result); });
                    continue;
                }
                auto button = std::make_unique<BoxTextButton>();
                button->setButtonText(labels[index]);
                button->getProperties().set("compactActionFace", true);
                button->getProperties().set("embeddedControlButton", true);
                button->getProperties().set("controlHelp", hints[index]);
                button->setClickOnRelease(BoxTextButton::ClickOnRelease::none);
                button->setDragRequiresControl(false);
                // Use the existing drag threshold and native external file drag.
                button->onControlDrag = [](const juce::MouseEvent&, bool) {};
                button->onControlDragStarted = [this, result, source = button.get()]
                {
                    const auto file = session->result(result);
                    if (file.existsAsFile()
                        && !juce::DragAndDropContainer::performExternalDragDropOfFiles(
                            {file.getFullPathName()}, false, source))
                        session->reportImportStatus("DRAG ERROR");
                };
                row.add(std::move(button));
            }
        }
        timerCallback();
       #if AVA_NST_RENDERER
        startTimerHz(8);
       #endif
    }

    void resized() override { tile.setBounds(getLocalBounds()); }
    std::vector<juce::Button*> getMenuButtons() override
    {
        if (kind != Kind::weights) return {};
        return {&footer.at(0), &footer.at(1)};
    }

private:
    void timerCallback() override
    {
        if (kind == Kind::weights)
        {
            const auto state = session->weightsState();
            if (state != displayedWeightsState)
            {
                displayedWeightsState = state;
                tile.getProperties().set("controlHelp", "Weights " + state + "; LOAD/DWN-SA3/DWN-ACE");
            }
           #if AVA_NST_RENDERER
            const bool available = !session->isBusy();
           #else
            const bool available = false;
           #endif
            row.setEnabled(available);
            footer.at(0).setEnabled(available);
           #if AVA_NST_ACE
            footer.at(1).setEnabled(available);
           #else
            footer.at(1).setEnabled(false);
           #endif
        }
        else
        {
            for (size_t index = 0; index < 3; ++index)
                row.at(index).setEnabled(session->result(static_cast<Result>(index)).existsAsFile());
        }
    }

    template <typename Files>
    static void openDownloads(const juce::String& base, const Files& files)
    {
        for (const auto* file : files)
            juce::URL(base + file + "?download=true").launchInDefaultBrowser();
    }

    void chooseFile(std::optional<Result> result)
    {
        if (chooser != nullptr) return;
        const auto file = result ? session->result(*result) : juce::File();
        if (result && !file.existsAsFile()) return;
        if (!result && session->isBusy()) return;
        auto initial = file;
        if (!result)
        {
            const auto directory = session->weightsPreferences().loadFileAsString().trim();
            initial = juce::File::isAbsolutePath(directory) ? juce::File(directory)
                : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        }
        chooser = std::make_unique<juce::FileChooser>(result ? juce::String("Save NST WAV") : juce::String(session->usesAceStep() ? "Select ACE-Step weights folder" : "Select SA3 weights folder"),
                                                     initial, result ? "*.wav" : "");
        const int flags = result
            ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting
            : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
        chooser->launchAsync(flags, [safe = juce::Component::SafePointer<FileAction>(this), file, result](const auto& picker)
        {
            if (safe == nullptr) return;
            const auto selected = picker.getResult();
            if (selected != juce::File())
            {
                if (result)
                {
                    const auto destination = selected.withFileExtension(".wav");
                    if (file != destination && !file.copyFileTo(destination))
                        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "NST",
                                                               "Could not save the WAV file.");
                }
                else safe->session->selectWeights(selected);
            }
            juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->chooser.reset(); });
        });
    }

    std::shared_ptr<Session> session;
    const Kind kind;
    BoxTextButton tile;
    ActionRow row, footer;
    juce::String displayedWeightsState;
    std::unique_ptr<juce::FileChooser> chooser;
};

std::unique_ptr<juce::Component> makeWeightsControl(std::shared_ptr<Session> session)
{
    return std::make_unique<FileAction>(std::move(session), FileAction::Kind::weights);
}

std::unique_ptr<juce::Component> makeDragsControl(std::shared_ptr<Session> session)
{
    return std::make_unique<FileAction>(std::move(session), FileAction::Kind::drags);
}

std::unique_ptr<juce::Component> makeSavesControl(std::shared_ptr<Session> session)
{
    return std::make_unique<FileAction>(std::move(session), FileAction::Kind::saves);
}

class Prompt final : public juce::Component, private juce::Timer
{
public:
    Prompt(juce::AudioProcessorValueTreeState& stateIn, size_t band, bool negative)
        : state(stateIn), key(parameterId(band, negative ? "nst.negative-prompt" : "nst.prompt")),
          field(negative ? "NEGATIVE PROMPT" : "PROMPT", {})
    {
        addAndMakeVisible(field);
        field.setFreeformInput();
        field.setBypassIndicatorVisible(false);
        field.getProperties().set("disableDockSelection", true);
        field.onValueChanged = [this](const juce::String& value)
        {
            state.state.setProperty(key, value, nullptr);
            return true;
        };
        timerCallback();
        setComponentID(negative ? "nst-negative-prompt" : "nst-prompt");
        startTimerHz(4);
    }

    void resized() override { field.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        const auto text = state.state.getProperty(key).toString();
        if (text != field.getValue()) field.setValue(text);
        if (key.toString().endsWith("nst.negative-prompt"))
        {
            const auto configKey = key.toString().upToLastOccurrenceOf("nst.", false, false) + "nst.cfg";
            const auto* cfg = state.getRawParameterValue(configKey);
            field.setEnabled(cfg != nullptr && !juce::approximatelyEqual(cfg->load(), 1.f));
        }
    }
    juce::AudioProcessorValueTreeState& state;
    juce::Identifier key;
    TextControl field;
};

std::unique_ptr<juce::Component> makePrompt(juce::AudioProcessorValueTreeState& state, size_t band, bool negative)
{
    return std::make_unique<Prompt>(state, band, negative);
}
}
