#include "DropPanel.h"
#include "../../shell/Controls.h"
#include "../../shell/TextControl.h"
#include "../../crossover/ParameterIds.h"

#if AVA_NST_RENDERER
#include "Job.h"
#include "RequiredWeights.h"
#endif

#include <array>
#include <chrono>
#include <optional>
#include <limits>
#include <stdexcept>
#include <thread>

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
    const auto tenths = static_cast<juce::int64>(seconds * 10.0);
    const auto wholeSeconds = tenths / 10;
    const auto hours = wholeSeconds / 3600;
    const auto minutes = (wholeSeconds / 60) % 60;
    const auto prefix = hours > 0 ? juce::String(hours).paddedLeft('0', 2) + ":" : juce::String();
    return prefix + juce::String(minutes).paddedLeft('0', 2)
        + ":" + juce::String(wholeSeconds % 60).paddedLeft('0', 2) + "." + juce::String(tenths % 10);
}

struct RenderSettings
{
    int voiceCount;
    float strength, cfg, apg;
    int steps, seedFirst, seedSecond, chunks;
    juce::String prompt, negativePrompt;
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

class Session
{
public:
    ~Session()
    {
        cancel = true;
        if (worker.joinable()) worker.join();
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

    void drop(const juce::File& file, RenderSettings settings)
    {
       #if AVA_NST_RENDERER
        if (busy.load()) return;
        if (worker.joinable()) worker.join();
        if (file.isDirectory())
        {
            selectWeights(file);
            return;
        }
        finishedElapsed = 0.0;
        renderInfo.clear();
        const auto weights = selectedWeights();
        if (!hasWeights(weights))
        {
            status = "DROP\nWEIGHTS";
            return;
        }
        outputs = {};

        const auto id = juce::Uuid().toString().substring(0, 12);
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("ava-nst-" + id);
        const auto renders = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
            .getChildFile("AVA NST Renders");
        status = "FILE ERROR";
        if (work.createDirectory().failed()) return;
        const auto input = work.getChildFile("source" + file.getFileExtension());
        if (renders.createDirectory().failed() || !file.copyFileTo(input))
        {
            work.deleteRecursively();
            return;
        }

        const auto stem = file.getFileNameWithoutExtension() + " - NST " + id;
        auto destinations = std::array<juce::File, 3>{renders.getChildFile(stem + " - 1.wav"), {}, {}};
        if (settings.voiceCount == 2)
        {
            destinations[1] = renders.getChildFile(stem + " - 2.wav");
            destinations[2] = renders.getChildFile(stem + " - Both.wav");
        }
        cancel = false;
        percentage = 0;
        renderStartedAt = juce::Time::getMillisecondCounterHiRes();
        busy = true;
        try
        {
            worker = std::thread([this, work, input, weights, destinations, renderSettings = std::move(settings)]
            {
                render(work, input, weights, destinations, renderSettings);
            });
        }
        catch (...)
        {
            busy = false;
            work.deleteRecursively();
        }
       #else
        juce::ignoreUnused(file, settings);
       #endif
    }

    juce::String label() const
    {
        if (busy.load()) return "RENDER\n" + juce::String(percentage.load()) + "%";
        return status;
    }

    juce::String infoLine()
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (weightsStatusText.isEmpty() || now - lastWeightsCheck >= 1000)
        {
            weightsStatusText = weightsStatus();
            lastWeightsCheck = now;
        }

        juce::StringArray parts;
        if (isBusy())
        {
            parts.add(formatRenderElapsed((juce::Time::getMillisecondCounterHiRes() - renderStartedAt) / 1000.0));
            parts.add(cancel.load() ? "STOPPING RENDER" : "RENDER " + juce::String(percentage.load()) + "%");
        }
        else if (finishedElapsed > 0.0 || renderInfo.isNotEmpty())
        {
            if (finishedElapsed > 0.0) parts.add(formatRenderElapsed(finishedElapsed));
            if (renderInfo.isNotEmpty()) parts.add(renderInfo);
        }
        else if (status != "DROP\nHERE" && status != "DROP\nWEIGHTS" && status != weightsStatusText)
            parts.add(status);
        if (weightsStatusText.isNotEmpty()) parts.add(weightsStatusText);
        return parts.joinIntoString(" | ").replaceCharacters("\r\n", "  ").toUpperCase();
    }

    static juce::String weightsStatus()
    {
       #if AVA_NST_RENDERER
        return hasWeights(selectedWeights()) ? "LOADED | SA3 MEDIUM" : "WAITING FOR LOADING WEIGHTS";
       #else
        return {};
       #endif
    }

    static juce::File weightsPreferences()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("mixolve/NST/weights-directory.txt");
    }

    void selectWeights(const juce::File& directory)
    {
       #if AVA_NST_RENDERER
        if (isBusy()) return;
        const auto preferences = weightsPreferences();
        weightsStatusText.clear();
        status = hasWeights(directory) && preferences.getParentDirectory().createDirectory().wasOk()
            && preferences.replaceWithText(directory.getFullPathName()) ? "DROP\nHERE" : "WEIGHTS\nERROR";
       #else
        juce::ignoreUnused(directory);
       #endif
    }

    bool isBusy() const { return busy.load(); }
    juce::File result(Result which) const { return busy.load() ? juce::File() : outputs[size_t(which)]; }

private:
   #if AVA_NST_RENDERER
    static juce::File selectedWeights()
    {
        const auto path = weightsPreferences().loadFileAsString().trim();
        return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
    }

    static bool hasWeights(const juce::File& directory)
    {
        return directory.isDirectory()
            && std::all_of(::nst::modelFiles.begin(), ::nst::modelFiles.end(),
                           [&](const char* name) { return directory.getChildFile(name).existsAsFile(); });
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

    void render(const juce::File& work, const juce::File& input, const juce::File& weights,
                const std::array<juce::File, 3>& destinations, const RenderSettings& settings) noexcept
    {
        bool ready = false;
        juce::String exceptionDetail;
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
            ::nst::native::RenderJob job(std::move(request));
            while (!job.isFinished())
            {
                if (cancel.load()) job.cancel();
                percentage = job.progress();
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
            }
            ready = !cancel.load() && job.exitCode() == 0;
        }
        catch (const std::exception& error)
        {
            exceptionDetail = juce::String::fromUTF8(error.what());
            juce::Logger::writeToLog("AVA NST: " + exceptionDetail);
        }

        const auto detail = work.getChildFile("render.log").loadFileAsString().trim();
        if (ready)
        {
            outputs = destinations;
            const auto timing = detail.fromFirstOccurrenceOf("NST_RENDER_TIMING ", false, false);
            renderInfo = timing.isEmpty() ? juce::String("RENDERED") : "RENDERED | " + timing;
        }
        else
        {
            if (detail.isNotEmpty()) juce::Logger::writeToLog("AVA NST: " + detail);
            for (const auto& destination : destinations)
                if (destination != juce::File()) destination.deleteFile();
            const auto error = exceptionDetail.isNotEmpty() ? exceptionDetail : detail;
            renderInfo = cancel.load() ? juce::String("RENDER STOPPED") : "RENDER ERROR";
            if (!cancel.load() && error.isNotEmpty()) renderInfo += " | " + error;
        }
        status = (ready || cancel.load()) ? "DROP\nHERE" : "RENDER\nERROR";
        finishedElapsed = (juce::Time::getMillisecondCounterHiRes() - renderStartedAt) / 1000.0;
        work.deleteRecursively();
        busy = false;
    }
   #endif

    std::thread worker;
    std::atomic<bool> cancel {false}, busy {false};
    std::atomic<int> percentage {0};
    std::array<juce::File, 3> outputs;
    double renderStartedAt = 0.0, finishedElapsed = 0.0;
    juce::String renderInfo, weightsStatusText;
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
    DropPanel(std::shared_ptr<Session> renderSession, juce::AudioProcessorValueTreeState& stateIn, size_t bandIn)
        : session(std::move(renderSession)), state(stateIn), band(bandIn)
    {
        setComponentID("nst-drop");
        addAndMakeVisible(tile);
        tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
        getProperties().set("disableDockSelection", true);
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return files.size() == 1 && !session->isBusy() && session->accepts(juce::File(files[0]));
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (isInterestedInFileDrag(files)) session->drop(juce::File(files[0]), readSettings(state, band));
        timerCallback();
    }

private:
    void timerCallback() override
    {
        const auto label = session->label();
        if (tile.getButtonText() != label) tile.setButtonText(label);
        const bool busy = session->isBusy();
        if (busy != wasBusy)
        {
            wasBusy = busy;
            tile.setBottomIndicator(0, busy ? ValueBoxComponent::BottomIndicator{
                [] { return 0; }, [owner = session](bool) { owner->stop(); }} : ValueBoxComponent::BottomIndicator{},
                busy ? "STOP" : "");
        }
    }

    std::shared_ptr<Session> session;
    juce::AudioProcessorValueTreeState& state;
    const size_t band;
    bool wasBusy = false;
    BoxTextButton tile;
};

std::shared_ptr<Session> makeSession() { return std::make_shared<Session>(); }

std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session> session,
                                           juce::AudioProcessorValueTreeState& state, size_t band)
{
    return std::make_unique<DropPanel>(std::move(session), state, band);
}

class FileAction final : public juce::Component, private juce::Timer
{
public:
    FileAction(std::shared_ptr<Session> sessionIn, std::optional<Result> resultIn)
        : session(std::move(sessionIn)), result(resultIn)
    {
        addAndMakeVisible(tile);
        tile.getProperties().set("disableDockSelection", true);
        if (result)
        {
            constexpr const char* labels[] {"DRAG 1", "DRAG 2", "DRAG\nBOTH"};
            tile.setButtonText(labels[size_t(*result)]);
            tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
            tile.setDragRequiresControl(false);
            tile.onControlDragStarted = [this]
            {
                const auto file = session->result(*result);
                if (file.existsAsFile())
                    juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, &tile);
            };
            tile.setBottomIndicator(0, {[] { return 0; }, [this](bool) { chooseFile(); }}, "SAVE");
        }
        else
        {
            tile.setButtonText("LOAD\nWEIGHTS");
            tile.onClick = [this] { chooseFile(); };
           #if AVA_NST_RENDERER
            tile.setBottomIndicator(0, {[] { return 0; }, [](bool)
            {
                constexpr auto base = "https://huggingface.co/stabilityai/stable-audio-3-optimized/resolve/main/MLX/";
                for (const auto* file : ::nst::modelFiles)
                    juce::URL(juce::String(base) + file + "?download=true").launchInDefaultBrowser();
            }}, "DOWNLOAD");
           #endif
        }
       #if AVA_NST_RENDERER
        timerCallback();
        startTimerHz(8);
       #else
        tile.setEnabled(false);
       #endif
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        tile.setEnabled(result ? session->result(*result).existsAsFile() : !session->isBusy());
    }

    void chooseFile()
    {
        if (chooser != nullptr) return;
        const auto file = result ? session->result(*result) : juce::File();
        if (result && !file.existsAsFile()) return;
        auto initial = file;
        if (!result)
        {
            const auto directory = Session::weightsPreferences().loadFileAsString().trim();
            initial = juce::File::isAbsolutePath(directory) ? juce::File(directory)
                : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        }
        chooser = std::make_unique<juce::FileChooser>(result ? "Save NST WAV" : "Select SA3 weights folder",
                                                     initial, result ? "*.wav" : "");
        const int flags = result
            ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting
            : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
        chooser->launchAsync(flags, [safe = juce::Component::SafePointer<FileAction>(this), file](const auto& picker)
        {
            if (safe == nullptr) return;
            const auto selected = picker.getResult();
            if (selected != juce::File())
            {
                if (safe->result)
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
    const std::optional<Result> result;
    BoxTextButton tile;
    std::unique_ptr<juce::FileChooser> chooser;
};

std::unique_ptr<juce::Component> makeWeightsControl(std::shared_ptr<Session> session)
{
    return std::make_unique<FileAction>(std::move(session), std::nullopt);
}

std::unique_ptr<juce::Component> makeResultControl(std::shared_ptr<Session> session, Result result)
{
    return std::make_unique<FileAction>(std::move(session), result);
}

juce::String getStatusText(Session& session)
{
    return session.infoLine();
}

class Prompt final : public juce::Component, private juce::Timer
{
public:
    Prompt(juce::AudioProcessorValueTreeState& stateIn, size_t band, bool negative)
        : state(stateIn), key(parameterId(band, negative ? "nst.negative-prompt" : "nst.prompt")),
          field(negative ? "NEGATIVE\nPROMPT" : "PROMPT", {})
    {
        addAndMakeVisible(field);
        field.setFreeformInput();
        field.setBottomIndicatorsVisible(false, false);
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
