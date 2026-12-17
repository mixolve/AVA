#include "DropPanel.h"
#include "../../shell/Controls.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/TextControl.h"
#include "../../crossover/ParameterIds.h"
#include "../../shell/MacFilePromiseDrop.h"

#if AVA_NST_RENDERER
#include "Job.h"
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
    const auto wholeSeconds = static_cast<juce::int64>(juce::jmax(0.0, seconds));
    const auto minutes = wholeSeconds / 60;
    return juce::String(minutes).paddedLeft('0', 2)
        + ":" + juce::String(wholeSeconds % 60).paddedLeft('0', 2);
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
        for (const auto& directory : temporaryImports)
            directory.deleteRecursively();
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
            status = "FILE ERROR";
            return;
        }
        const auto parent = file.getParentDirectory();
        if (parent.getFileName().startsWith("ava-nst-promise-")
            && parent.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            temporaryImports.push_back(parent);
        source = file;
        outputs = {};
        finishedElapsed = 0.0;
        renderInfo.clear();
        status = "SOURCE\nREADY";
       #else
        juce::ignoreUnused(file);
       #endif
    }

    void beginImport()
    {
        if (isBusy()) return;
        source = juce::File{};
        outputs = {};
        renderInfo.clear();
        finishedElapsed = 0.0;
        status = "IMPORTING FILE";
    }

    void reportImportStatus(const juce::String& message)
    {
        if (!isBusy())
        {
            renderInfo.clear();
            status = message;
        }
    }

    bool hasSource() const { return source.existsAsFile(); }
    juce::File sourceFile() const { return source; }
    bool canStart() const { return !isBusy() && hasSource(); }
    int progress() const { return percentage.load(); }

    double elapsedSeconds() const
    {
        return isBusy()
            ? juce::jmax(0.0, (juce::Time::getMillisecondCounterHiRes() - renderStartedAt) / 1000.0)
            : finishedElapsed;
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
        if (!canStart()) return;
        drop(source, std::move(settings));
    }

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
       #if AVA_NST_RENDERER
        return "DROP\nHERE";
       #else
        return status;
       #endif
    }

    juce::String infoLine() const
    {
        // The model, numeric progress, elapsed time, and weights availability
        // are shown in their own NST controls rather than repeated here.
        juce::String message;
        if (isBusy())
            message = cancel.load() ? "STOPPING RENDER" : "RENDERING";
        else if (renderInfo.isNotEmpty())
            message = renderInfo;
        else if (status != "DROP\nHERE")
            message = status;
        return message.replace(" | ", " :: ").replaceCharacters("\r\n", "  ").toUpperCase();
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
            // The progress control already reports the render result. Keep
            // technical block/pass counts out of the hover information line.
            renderInfo.clear();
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

    juce::File source;
    std::vector<juce::File> temporaryImports;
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
        tile.getProperties().set("controlHelp", "DROP AN AUDIO FILE HERE, OR PRESS LOAD TO OPEN A FILE. START RENDERS THE SELECTED FILE.");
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

std::shared_ptr<Session> makeSession() { return std::make_shared<Session>(); }

void configureSeed(ParameterControl& control, juce::AudioProcessorValueTreeState& state)
{
    const auto id = control.getParameterId();
    const bool second = id.endsWith("nst.seed-right");
    const auto prefix = id.upToLastOccurrenceOf("nst.seed-", false, false);
    auto* seed = state.getParameter(id);
    auto* other = state.getRawParameterValue(prefix + (second ? "nst.seed-left" : "nst.seed-right"));
    auto* mode = state.getRawParameterValue(prefix + "nst.mode");
    if (seed == nullptr || other == nullptr || mode == nullptr) return;
    control.setTitleText(second ? "SEED 2" : "SEED 1");
    control.setBottomIndicatorsVisible(false, false);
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

std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session> session,
                                           juce::AudioProcessorValueTreeState& state, size_t band)
{
    juce::ignoreUnused(state, band);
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
        for (int index = 0; index < count; ++index)
            buttons[size_t(index)]->setBounds(controlStripCell(getLocalBounds(), index, count));
    }

    juce::Button& at(size_t index) { return *buttons[index]; }

private:
    std::vector<std::unique_ptr<juce::Button>> buttons;
};

void configureActionTile(BoxTextButton& tile, ActionRow& row, const juce::String& title)
{
    tile.getProperties().set("disableDockSelection", true);
    tile.setButtonText(title);
    tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
    tile.setInteractionOutlineEnabled(false);
    tile.setReadoutActionRow(row);
}

InternalControlButton& addPush(ActionRow& row, const juce::String& label, const juce::String& help,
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
        addPush(row, "START", "START. RENDERS THE LOADED AUDIO FILE.", [this]
        {
            if (session->canStart()) session->start(readSettings(state, band));
            timerCallback();
        });
        tile.getProperties().set("readoutFooterAction", true);
        tile.setBottomIndicator(0, { [this] { return session->isBusy() ? 0 : -1; }, [this](bool)
        {
            if (session->isBusy()) session->stop();
            timerCallback();
        }}, "STOP");
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        row.at(0).setEnabled(session->canStart());
        tile.refreshBottomIndicatorStates();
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
        tile.getProperties().set("rowReadout", true);
        tile.getProperties().set("rowReadoutBottomValue", true);
        tile.getProperties().set("informationalReadout", true);
        tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
        tile.setInteractionOutlineEnabled(false);
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void timerCallback() override
    {
        const auto text = getProgressText(*session);
        if (tile.getButtonText() != text) tile.setButtonText(text);
    }

    std::shared_ptr<Session> session;
    BoxTextButton tile;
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

class FileAction final : public juce::Component, private juce::Timer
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
            addPush(row, "LOAD", "LOAD. CHOOSES THE MODEL WEIGHTS FOLDER.",
                    [this] { chooseFile(std::nullopt); });
            tile.getProperties().set("readoutFooterAction", true);
            tile.setBottomIndicator(0, { [this]
            {
               #if AVA_NST_RENDERER
                return session->isBusy() ? -1 : 0;
               #else
                juce::ignoreUnused(this);
                return -1;
               #endif
            }, [](bool)
            {
               #if AVA_NST_RENDERER
                constexpr auto base = "https://huggingface.co/stabilityai/stable-audio-3-optimized/resolve/main/MLX/";
                for (const auto* file : ::nst::modelFiles)
                    juce::URL(juce::String(base) + file + "?download=true").launchInDefaultBrowser();
               #endif
            }}, "DWNLOAD");
        }
        else
        {
            constexpr const char* labels[] {"1", "2", "BOTH"};
            tile.addAndMakeVisible(footer);
            constexpr const char* hints[] {
                "DRAG 1. DRAG THE FIRST GENERATED VOICE AS A MONO WAV.",
                "DRAG 2. DRAG THE SECOND GENERATED VOICE AS A MONO WAV.",
                "BOTH. DRAG THE TWO VOICES AS A STEREO WAV."};
            for (size_t index = 0; index < 3; ++index)
            {
                const auto result = static_cast<Result>(index);
                auto& targetRow = index == 2 ? footer : row;
                if (kind == Kind::saves)
                {
                    addPush(targetRow, labels[index], juce::String("SAVE ") + labels[index] + ". SAVES THE GENERATED WAV FILE.",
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
                targetRow.add(std::move(button));
            }
        }
        timerCallback();
       #if AVA_NST_RENDERER
        startTimerHz(8);
       #endif
    }

    void resized() override
    {
        tile.setBounds(getLocalBounds());
        if (kind != Kind::weights)
            footer.setBounds(getInternalControlStrip(tile, tile.getLocalBounds()));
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
                tile.getProperties().set("controlHelp", "WEIGHTS. " + state + ". LOAD CHOOSES THE WEIGHTS FOLDER. DWNLOAD OPENS THE MODEL DOWNLOADS.");
            }
           #if AVA_NST_RENDERER
            const bool available = !session->isBusy();
           #else
            const bool available = false;
           #endif
            row.setEnabled(available);
            tile.refreshBottomIndicatorStates();
        }
        else
        {
            for (size_t index = 0; index < 3; ++index)
                (index == 2 ? footer.at(0) : row.at(index))
                    .setEnabled(session->result(static_cast<Result>(index)).existsAsFile());
            tile.refreshBottomIndicatorStates();
        }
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

juce::String getStatusText(Session& session)
{
    return session.infoLine();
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
