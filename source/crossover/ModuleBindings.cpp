#include "../modules/shared/TimeUnits.h"
#include "../modules/sibil/Synchronization.h"
#include "ModuleBindings.h"
#include "Page.h"
#include "../shell/EditorSetup.h"
#include "ParameterIds.h"
#include "../shell/Processor.h"
#include "../shell/Editor.h"
#include "../shell/Style.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/declick/RepairCountControl.h"
#include "../shell/ToggleGridControl.h"
#include "../modules/dyn/Processor.h"
#include "../modules/shared/DspUtilities.h"

#include <algorithm>
#include <iterator>

namespace crossover_configs
{
namespace
{
using CrossoverControlSpec = CrossoverModuleComponent::CrossoverControlSpec;
using ControlKind = CrossoverModuleComponent::ControlKind;

CrossoverControlSpec makeControl(ControlKind kind, const char* suffix, const char* label, int decimals = 2)
{
    CrossoverControlSpec spec;
    spec.kind = kind;
    spec.suffix = suffix;
    spec.label = label;
    spec.decimals = decimals;
    return spec;
}

CrossoverControlSpec parameterControl(const char* suffix, const char* label, int decimals)
{
    return makeControl(ControlKind::parameter, suffix, label, decimals);
}

CrossoverControlSpec choiceControl(const char* suffix, const char* label)
{
    return makeControl(ControlKind::choice, suffix, label);
}

CrossoverControlSpec toggleControl(const char* suffix, const char* label)
{
    return makeControl(ControlKind::toggle, suffix, label);
}

CrossoverControlSpec timeControl(const char* suffix, const char* label)
{
    return makeControl(ControlKind::time, suffix, label);
}

CrossoverControlSpec customControl(const char* suffix, const char* label)
{
    return makeControl(ControlKind::custom, suffix, label);
}

CrossoverControlSpec readoutControl(const char* suffix, const char* label, const char* flipSuffix)
{
    auto spec = makeControl(ControlKind::readout, suffix, label);
    spec.flipSuffix = flipSuffix;
    return spec;
}

CrossoverControlSpec withMenu(CrossoverControlSpec spec, const char* suffix, const char* label)
{
    spec.menuSuffix = suffix;
    spec.menuLabel = label;
    return spec;
}

// The tile starts a new line even when the previous one has free cells.
CrossoverControlSpec startLine(CrossoverControlSpec spec)
{
    spec.startsLine = true;
    return spec;
}

CrossoverControlSpec wide(CrossoverControlSpec spec, int cells)
{
    spec.cellSpan = cells;
    return spec;
}
}

CrossoverModuleComponent::Config makeCrossoverConfig(AvaAudioProcessor& processor)
{
    CrossoverModuleComponent::Config config;
    config.processorIdentity = &processor;
    config.moduleKey = "crossover";
    config.valueTreeState = &processor.getValueTreeState();
    config.markParametersDirty = [&processor] { processor.notifyHostOfStateChange(); };
    config.makeCrossoverParameterId = [] (const char* suffix)
    {
        return AvaAudioProcessor::getCrossoverParameterId(suffix);
    };
    config.makeCrossoverSoloParameterId = [] (const size_t rangeIndex)
    {
        return AvaAudioProcessor::getCrossoverSoloParameterId(rangeIndex);
    };
    config.makeCrossoverSplitCountParameterId = []
    {
        return juce::String(AvaAudioProcessor::paramCrossoverActiveSplitCountId);
    };
    config.processingInputParameterId = AvaAudioProcessor::paramProcessingInputId;
    config.outputMuteParameterId = AvaAudioProcessor::paramOutputMuteId;
    config.soloChannelParameterId = AvaAudioProcessor::paramSoloChannelId;
    config.isProcessingInputAvailable = [&processor] (int choice) { return processor.isProcessingInputAvailable(choice); };
    config.crossoverDecimals = 1;
    config.ownsCrossover = true;
    return config;
}

std::vector<CrossoverModuleComponent::CrossoverControlSpec> makeBlockRangeControls()
{
    using ava::modules::chain::blocks::Id;
    std::vector<CrossoverControlSpec> controls;
    const auto addBlock = [&controls](Id id, std::initializer_list<CrossoverControlSpec> fields)
    {
        for (auto field : fields)
        {
            field.blockIndex = static_cast<int>(id);
            controls.push_back(field);
        }
    };

    addBlock(Id::listen, {
        customControl("listen.center", "CENTER"),
        customControl("listen.place", "PLACE"),
        toggleControl("ms+3", "MS+3"),
    });
    addBlock(Id::gain, {
        parameterControl("stereo.gain", "STEREO", 2),
        parameterControl("left.gain", "LEFT", 2),
        parameterControl("right.gain", "RIGHT", 2),
        parameterControl("mid.gain", "MID", 2),
        parameterControl("side.gain", "SIDE", 2),
    });
    addBlock(Id::delay, {
        parameterControl("stereo.delay", "STEREO", 2),
        parameterControl("left.delay", "LEFT", 2),
        parameterControl("right.delay", "RIGHT", 2),
    });
    addBlock(Id::phase, {
        parameterControl("stereo.phase", "STEREO", 2),
        parameterControl("left.phase", "LEFT", 2),
        parameterControl("right.phase", "RIGHT", 2),
    });
    addBlock(Id::panorama, {
        parameterControl("left.pan", "LEFT", 2),
        parameterControl("right.pan", "RIGHT", 2),
        parameterControl("law", "LAW", 2),
    });
    addBlock(Id::shear, {
        parameterControl("impact", "IMPACT", 2),
    });
    addBlock(Id::balance, {
        parameterControl("mid.balance", "MID", 2),
        parameterControl("side.balance", "SIDE", 2),
    });
    addBlock(Id::ortho, {
        parameterControl("degree", "DEGREE", 2),
        wide(readoutControl("degree", "INFO", "flip-right"), 2),
    });
    addBlock(Id::rect, {
        customControl("rect.half", "HALF"),
        customControl("rect.full", "FULL"),
    });
    addBlock(Id::shift, {
        parameterControl("shift.pitch", "PITCH", 2),
        parameterControl("shift.freq", "FREQ", 1),
        withMenu(parameterControl("shift.q", "Q", 2), "shift.order", "ORDER"),
        parameterControl("shift.gain-orig", "ORIG", 2),
        parameterControl("shift.gain-pitched", "PITCHED", 2),
        startLine(choiceControl("shift.window", "WINDOW")),
        choiceControl("shift.pitch-mode", "MODE"),
        choiceControl("shift.detector", "DETECT"),
        choiceControl("shift.transients", "TRANS"),
        toggleControl("shift.independent-phase", "IND-PH"),
    });
    addBlock(Id::varispeed, {
        parameterControl("varispeed.rate", "RATE", 3),
        withMenu(toggleControl("varispeed.preserve", "PRESERV"), "varispeed.quality", "QUALITY"),
        parameterControl("varispeed.threshold", "THRESH", 2),
        parameterControl("varispeed.retrigger", "RETRIG", 2),
        parameterControl("varispeed.crossfade", "FADE", 2),
    });
    addBlock(Id::sibil, {
        parameterControl("sibil.gain-rest", "TONAL", 2),
        parameterControl("sibil.gain-s", "SIB", 2),
        startLine(customControl("sibil.sync", "SYNC")),
        parameterControl("sibil.level", "DET-LVL", 2),
        parameterControl("sibil.brightness", "SENS", 2),
        parameterControl("sibil.lookahead", "LA", 2),
        parameterControl("sibil.hold", "HOLD", 2),
        parameterControl("sibil.fade", "X-FADE", 2),
    });
    addBlock(Id::sat, {
        parameterControl("sat.drive", "IN-GAIN", 2),
        withMenu(parameterControl("sat.even", "EVEN", 2), "sat.even-curve", "CURVE"),
        withMenu(parameterControl("sat.odd", "ODD", 2), "sat.odd-curve", "CURVE"),
        choiceControl("sat.oversample", "OVERSMP"),
        parameterControl("sat.mix", "MIX", 2),
        parameterControl("sat.output", "OUTPUT", 2),
        startLine(parameterControl("sat.h1", "H1", 2)),
        parameterControl("sat.h2", "H2", 2),
        parameterControl("sat.h3", "H3", 2),
        parameterControl("sat.h4", "H4", 2),
        parameterControl("sat.h5", "H5", 2),
        parameterControl("sat.h6", "H6", 2),
        parameterControl("sat.h7", "H7", 2),
        parameterControl("sat.h8", "H8", 2),
        // Level dynamics of the saturation.
        startLine(parameterControl("sat.dynamics", "AMOUNT", 2)),
        parameterControl("sat.dynamics-sensitivity", "THRESH", 2),
        parameterControl("sat.dynamics-knee", "KNEE", 2),
        parameterControl("sat.dynamics-attack", "TIMING", 2),
        parameterControl("sat.dynamics-release", "RELEASE", 2),
    });
    addBlock(Id::declick, {
        parameterControl("dcl.sensitivity", "SENS", 1),
        parameterControl("dcl.width", "WIDTH", 2),
        customControl("dcl.clicks", "COUNTER"),
    });
    addBlock(Id::lcr, {
        choiceControl("lcr.method", "METHOD"),
        choiceControl("lcr.window", "WINDOW"),
        choiceControl("lcr.overlap", "OVERLAP"),
        parameterControl("lcr.smooth", "SMOOTH", 0),
        parameterControl("lcr.mask-smooth", "M-SMTH", 2),
        startLine(parameterControl("lcr.center", "CENTER", 2)),
        parameterControl("lcr.sides", "L&R", 2),
        parameterControl("lcr.left", "LEFT", 2),
        parameterControl("lcr.right", "RIGHT", 2),
    });
    addBlock(Id::mts, {
        // First row: what every TYPE and MODE uses.
        choiceControl("mts.type", "TYPE"),
        choiceControl("mts.mode", "MODE"),
        parameterControl("mts.protect", "PROTECT", 0),
        parameterControl("mts.protect-top", "TOP", 0),
        startLine(parameterControl("comb.count", "BANDS", 0)),
        parameterControl("comb.mix", "MIX", 2),
        parameterControl("comb.shift", "SHIFT", 0),
        parameterControl("mts.haas-left", "D-LEFT", 2),
        parameterControl("mts.haas-right", "D-RIGHT", 2),
        startLine(parameterControl("mts.amount", "AMOUNT", 2)),
        parameterControl("mts.width", "WIDTH", 0),
        parameterControl("mts.seed", "SEED", 0),
        parameterControl("mts.period", "MOVE", 0),
        choiceControl("mts.window", "WINDOW"),
        choiceControl("mts.overlap", "OVERLAP"),
        startLine(withMenu(parameterControl("mts.side", "BIAS", 2), "mts.side-mid", "MID")),
        withMenu(parameterControl("mts.asym", "ASYM", 2), "mts.asym-floor", "FLOOR"),
        parameterControl("mts.odd", "ODD", 2),
        choiceControl("mts.oversample", "OVERSMP"),
    });
    addBlock(Id::nst, {
        customControl("nst.mode", "MODE"),
        customControl("nst.engine", "ENGINE"),
        parameterControl("nst.strength", "POWER", 0),
        parameterControl("nst.steps", "STEPS", 0),
        customControl("nst.source", "SOURCE"),
        startLine(parameterControl("nst.seed-left", "SEED-1", 0)),
        parameterControl("nst.seed-right", "SEED-2", 0),
        parameterControl("nst.cfg", "GUIDE", 2),
        parameterControl("nst.apg", "APG", 2),
        []
        {
            auto spec = choiceControl("nst.chunks", "CHUNKS");
            spec.lastColumn = true;
            return spec;
        }(),
        startLine(customControl("nst.file", "DROP")),
        customControl("nst.start", "ACTIONS"),
        customControl("nst.progress", "INFO"),
        customControl("nst.drags", "DRAGS"),
        customControl("nst.saves", "SAVES"),
        customControl("nst.weights", "WEIGHTS"),
        startLine(wide(customControl("nst.prompt", "PROMPT"), 3)),
        wide(customControl("nst.negative-prompt", "NEGATIVE PROMPT"), 3),
    });
    return controls;
}

CrossoverModuleComponent::Config makeBlockChainCrossoverConfig(BlockChainProcessor& processor)
{
    CrossoverModuleComponent::Config config;
    config.processorIdentity = &processor;
    config.makeCustomControl=[&processor](size_t band,const juce::String& suffix)->std::unique_ptr<juce::Component>{
        const auto toggleGrid = [&processor, band](const char* title, const char* help,
                                                   std::initializer_list<std::pair<const char*, const char*>> items)
            -> std::unique_ptr<juce::Component>
        {
            const auto id = [band](const char* local) { return ava::crossover::parameters::makeRangeParameterId(band, local); };
            auto& state = processor.getValueTreeState();
            const auto* item = items.begin();
            if (items.size() == 2)
                return std::make_unique<ToggleGridControl>(state, title, help, std::initializer_list<ToggleGridControl::Item> {
                    { item[0].first, id(item[0].second) }, { item[1].first, id(item[1].second) } });
            if (items.size() == 3)
                return std::make_unique<ToggleGridControl>(state, title, help, std::initializer_list<ToggleGridControl::Item> {
                    { item[0].first, id(item[0].second) }, { item[1].first, id(item[1].second) }, { item[2].first, id(item[2].second) } });
            jassert(items.size() == 4);
            return std::make_unique<ToggleGridControl>(state, title, help, std::initializer_list<ToggleGridControl::Item> {
                { item[0].first, id(item[0].second) }, { item[1].first, id(item[1].second) },
                { item[2].first, id(item[2].second) }, { item[3].first, id(item[3].second) } });
        };
        if (suffix == "listen.center")
            return toggleGrid("CENTER", "Listen to left, right, mid or side alone through both speakers",
                              { {"L", "lc"}, {"R", "rc"}, {"M", "mc"}, {"S", "sc"} });
        if (suffix == "listen.place")
            return toggleGrid("PLACE", "Listen to left, right or side alone, where it normally sits",
                              { {"L", "ll"}, {"R", "rr"}, {"S", "ss"} });
        if (suffix == "rect.half")
            return toggleGrid("HALF", "Half-wave: removes one side of the waveform, up or down",
                              { {"UP", "hpos"}, {"DW", "hneg"} });
        if (suffix == "rect.full")
            return toggleGrid("FULL", "Full-wave: folds one side of the waveform over, up or down",
                              { {"UP", "fpos"}, {"DW", "fneg"} });
        if (suffix == "dcl.clicks")
            return ava::modules::declick::makeRepairCountControl(processor, band);
        if (suffix == "nst.file")
            return ava::modules::nst_drop::makePanel(processor.getNstSession(band));
        namespace nst = ava::modules::nst_drop;
        if (suffix == "nst.mode") return nst::makeModeControl(processor.getNstSession(band), processor.getValueTreeState(), band);
        if (suffix == "nst.engine") return nst::makeEngineControl(processor.getNstSession(band),
            [](juce::Component& control)
            {
                if (auto* page = control.findParentComponentOfClass<CrossoverModulePage>()) page->refreshExternalState();
            });
        if (suffix == "nst.source") return nst::makeSourceControl(processor.getNstSession(band), processor.getValueTreeState(), band);
        if (suffix == "nst.start")
            return nst::makeStartControl(processor.getNstSession(band), processor.getValueTreeState(), band);
        if (suffix == "nst.progress") return nst::makeProgressControl(processor.getNstSession(band));
        if (suffix == "nst.weights") return nst::makeWeightsControl(processor.getNstSession(band));
        if (suffix == "nst.drags") return nst::makeDragsControl(processor.getNstSession(band));
        if (suffix == "nst.saves") return nst::makeSavesControl(processor.getNstSession(band));
        if (suffix == "nst.prompt" || suffix == "nst.negative-prompt")
            return ava::modules::nst_drop::makePrompt(processor.getValueTreeState(), band, suffix == "nst.negative-prompt");
        return suffix=="sibil.sync"?ava::modules::sibil::makeLinkControl(processor,band):nullptr;
    };
    config.moduleKey = "chain";
    config.getControlPolicy = [&processor] (size_t range, const juce::String& suffix)
    {
        auto policy = ava::modules::chain::parameters::getControlPolicy(processor.getValueTreeState(), range, suffix);
        // ACE-Step turbo takes no guidance.
        if (suffix == "nst.cfg" || suffix == "nst.apg")
            if (const auto session = processor.getNstSession(range);
                session != nullptr && ava::modules::nst_drop::usesAceStep(*session))
                policy.enabled = false;
        // MTS shows every control; the ones the TYPE and MODE do not use are off.
        {
            const auto value = [&](const char* id)
            {
                const auto full = ava::crossover::parameters::makeRangeParameterId(range, id);
                const auto* raw = processor.getValueTreeState().getRawParameterValue(full);
                return raw != nullptr ? raw->load() : 0.0f;
            };
            const bool random = value("mts.type") >= .5f;
            const bool level = value("mts.mode") >= .5f;
            static constexpr const char* typeDependencies[] { "mts.type" };
            static constexpr const char* modeDependencies[] { "mts.type", "mts.mode" };
            static constexpr const char* combDependencies[] { "comb.count", "mts.type", "mts.mode" };
            static constexpr const char* seedDependencies[] { "mts.type", "mts.move" };
            if (suffix == "comb.count" || suffix == "comb.mix")
            { policy.dependencies = modeDependencies; policy.enabled &= ! random && level; }
            if (suffix == "mts.haas-left" || suffix == "mts.haas-right")
            { policy.dependencies = modeDependencies; policy.enabled &= ! random && ! level; }
            // SHIFT serves both static modes; only the comb needs BANDS first.
            if (suffix == "comb.shift")
            { policy.dependencies = combDependencies; policy.enabled = ! random && (! level || value("comb.count") > 0.0f); }
            if (suffix == "mts.amount" || suffix == "mts.period" || suffix == "mts.window" || suffix == "mts.overlap")
            { policy.dependencies = typeDependencies; policy.enabled &= random; }
            if (suffix == "mts.width") { policy.dependencies = modeDependencies; policy.enabled = random && level; }
            if (suffix == "mts.seed") { policy.dependencies = seedDependencies; policy.enabled = random && value("mts.move") < .5f; }
        }
        return policy;
    };
    config.valueTreeState = &processor.getValueTreeState();
    config.markParametersDirty = [&processor] { processor.markParametersDirty(); };
    config.makeRangeParameterId = ava::crossover::parameters::makeRangeParameterId;
    config.crossoverDecimals = 2;
    config.rangeControls = makeBlockRangeControls();
    config.getGainOrder = [&processor](size_t range) { return processor.getGainOrder(range); };
    config.setGainOrder = [&processor](size_t range, const ava::modules::chain::gain::Order& order)
        { processor.setGainOrder(range, order); };
    return config;
}

std::vector<CrossoverModuleComponent::CrossoverControlSpec> makeDynRangeControls(
    const DynModuleProcessor& processor, const size_t rangeIndex)
{
    const auto correlationMode = processor.isCorrelationRange(rangeIndex);
    std::vector<CrossoverControlSpec> controls {
        choiceControl("sc-channel", "SC-CH"),
        parameterControl("input", "INPUT", 2),
        choiceControl("mode", "MODE"),
        parameterControl("ratio", "RATIO", 2),
        parameterControl(correlationMode ? "corr-knee" : "comp-knee", "CP-KNEE", 2),

        parameterControl("morph", "STYLE", 2),
        parameterControl("feedback", "FWD/FB", 2),
        parameterControl("clip-knee", "CL-KNEE", 2),
        withMenu(choiceControl("fft-size", "FFT"), "fft-overlap", "OVERLAP"),
        parameterControl(correlationMode ? "corr-slope" : "spectral-slope", "SLOPE", 2),
        parameterControl("trans-gain", "TRANS-G", 2),
        parameterControl("sust-gain", "SUST-G", 2),
        parameterControl("retrigger", "RETRIG", 2),
        parameterControl("corr-smoothing", "SMOOTH", 0),
        parameterControl("corr-impact", "IMPACT", 2),

        parameterControl("peak-rms", "PK/RMS", 2),
        parameterControl(correlationMode ? "corr-peak-crest" : "peak-crest", "P-CREST", 2),
        parameterControl("rms-time", "RMS-TM", 2),
        parameterControl("tension", "TENSION", 2),
        parameterControl(correlationMode ? "corr-tension-floor" : "tension-floor", "TEN-FL", 2),
        parameterControl("tension-hyst", "TEN-HYS", 2),

        parameterControl(correlationMode ? "corr-threshold" : "threshold", "THRESH", 2),
        parameterControl(correlationMode ? "corr-thresh-hyst" : "thresh-hyst", "TH-HYST", 2),
        parameterControl("range", "RANGE", 2),
        parameterControl("adaptive", "ADAP-TH", 2),
        parameterControl("adap-time", "ADAPT", 1),
        parameterControl(correlationMode ? "corr-offset" : "offset", "ADAP-OS", 2),

        parameterControl("lookahead", "LA", 2),
        parameterControl("lookahead-curve", "LA-CRV", 2),
        timeControl("processor-attack", "ATTACK"),
        parameterControl("attack-curve", "AT-CRV", 2),
        timeControl("processor-hold", "HOLD"),
        timeControl("processor-release-peak", "REL-PK"),
        timeControl("processor-release-rms", "REL-RMS"),
        parameterControl("release-curve", "REL-CRV", 2),
        parameterControl("auto-rel", "REL-AT", 2),
        parameterControl("rel-memory", "REL-MEM", 2),
        parameterControl("rel-depth", "REL-DEP", 2),
        toggleControl("true-peak", "TRUE-P"),
        parameterControl("make-up", "MAKE-UP", 2),
        parameterControl("mix", "MIX", 2),
        parameterControl("output", "OUTPUT", 2),
    };
    // Each module has only the controls of its own domain.
    std::erase_if(controls, [spectral = processor.isSpectral()] (const auto& control)
    {
        const juce::String suffix(control.suffix);
        return spectral
            ? suffix == "morph" || suffix == "feedback" || suffix == "clip-knee" || suffix == "trans-gain" || suffix == "sust-gain" || suffix == "retrigger"
            : suffix == "fft-size" || suffix == "spectral-slope" || suffix.startsWith("corr-");
    });
    // DYN: one list, ordered by function; MIX and OUTPUT close it.
    static constexpr const char* dynRowOrder[] {
        // processing
        "sc-channel", "input", "mode", "ratio", "comp-knee", "corr-knee", "morph", "feedback",
        "clip-knee", "fft-size", "spectral-slope", "corr-slope", "trans-gain",
        "sust-gain", "retrigger", "corr-smoothing", "corr-impact",
        // detector
        "threshold", "corr-threshold", "thresh-hyst", "corr-thresh-hyst",
        "range", "adaptive", "adap-time", "offset", "corr-offset", "peak-rms",
        "peak-crest", "corr-peak-crest", "rms-time", "tension", "tension-floor",
        "corr-tension-floor", "tension-hyst",
        // time
        "lookahead", "lookahead-curve", "processor-attack", "attack-curve",
        "processor-hold", "processor-release-peak", "processor-release-rms",
        "release-curve", "auto-rel", "rel-memory", "rel-depth",
        // pinned to the bottom right corner
        "true-peak", "make-up", "mix", "output"
    };
    const auto orderedIndex = [] (const CrossoverControlSpec& spec)
    {
        for (int i = 0; i < int(std::size(dynRowOrder)); ++i)
            if (juce::String(spec.suffix) == dynRowOrder[i]) return i;
        jassertfalse; // Every DYN control should have an explicit position.
        return int(std::size(dynRowOrder));
    };
    std::stable_sort(controls.begin(), controls.end(), [&] (const auto& a, const auto& b)
    {
        return orderedIndex(a) < orderedIndex(b);
    });
    // The tiles that start a new line.
    for (auto& control : controls)
    {
        const juce::String suffix(control.suffix);
        control.startsLine = suffix == "fft-size" || suffix == "threshold" || suffix == "corr-threshold"
            || suffix == "lookahead" || suffix == "processor-release-peak" || suffix == "morph";
    }
    return controls;
}

CrossoverModuleComponent::Config makeDynCrossoverConfig(DynModuleProcessor& processor,
                                                        AvaAudioProcessorEditor& editor,
                                                        const size_t rangeIndex)
{
    CrossoverModuleComponent::Config config;
    config.processorIdentity = processor.getDomainEditorIdentity(rangeIndex);
    config.moduleKey = "dyn";
    config.getControlPolicy = [&processor] (size_t range, const juce::String& suffix) { return dyn::parameters::getControlPolicy(processor.getValueTreeState(), range, suffix); };
    config.valueTreeState = &processor.getValueTreeState();
    config.markParametersDirty = [&processor] { processor.markParametersDirty(); };
    config.makeRangeParameterId = ava::crossover::parameters::makeRangeParameterId;
    config.clearKeyboardFocus = [&editor] { clearKeyboardFocus(editor); };
    config.getNoteChoices = ava::modules::parameters::getTimeNoteChoices;
    config.getTempoBpm = [&processor] { return processor.getTempoBpm(); };
    config.isRangeChoiceAvailable = [&processor] (const juce::String& suffix, const int choice)
    {
        return suffix != "sc-channel" || processor.isSidechainChannelAvailable(choice);
    };
    config.configureSidechainControl = [&editor](ChoiceControl& control) { editor.configureReaperSidechainControl(control); };
    config.rangeControls = makeDynRangeControls(processor, rangeIndex);
    return config;
}

}
