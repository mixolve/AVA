#include "../modules/shared/TimeUnits.h"
#include "../modules/sbl/Synchronization.h"
#include "ModuleBindings.h"
#include "Page.h"
#include "../shell/EditorSetup.h"
#include "ParameterIds.h"
#include "../shell/Processor.h"
#include "../shell/Editor.h"
#include "../shell/Style.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dcl/RepairCountControl.h"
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

CrossoverControlSpec parameterControl(const char* suffix,
                                 const char* label,
                                 const int decimals,
                                 const int sourceRangeIndex = -1,
                                 const bool hasTopGap = true)
{
    CrossoverControlSpec spec;
    spec.kind = ControlKind::parameter;
    spec.suffix = suffix;
    spec.label = label;
    spec.decimals = decimals;
    spec.sourceRangeIndex = sourceRangeIndex;
    spec.hasTopGap = hasTopGap;
    return spec;
}

CrossoverControlSpec choiceControl(const char* suffix,
                              const char* label,
                              const int sourceRangeIndex = -1,
                              const bool hasTopGap = true)
{
    CrossoverControlSpec spec;
    spec.kind = ControlKind::choice;
    spec.suffix = suffix;
    spec.label = label;
    spec.sourceRangeIndex = sourceRangeIndex;
    spec.hasTopGap = hasTopGap;
    return spec;
}

CrossoverControlSpec toggleControl(const char* suffix,
                              const char* label,
                              const bool hasTopGap = true,
                              const int controlsInRow = 1)
{
    CrossoverControlSpec spec;
    spec.kind = ControlKind::toggle;
    spec.suffix = suffix;
    spec.label = label;
    spec.hasTopGap = hasTopGap;
    spec.controlsInRow = controlsInRow;
    return spec;
}

CrossoverControlSpec readoutControl(const char* suffix,
                               const char* label,
                               const char* modeSuffix,
                               const bool hasTopGap = true)
{
    CrossoverControlSpec spec;
    spec.kind = ControlKind::readout;
    spec.suffix = suffix;
    spec.label = label;
    spec.modeSuffix = modeSuffix;
    spec.hasTopGap = hasTopGap;
    return spec;
}

CrossoverControlSpec timeControl(const char* suffix,
                            const char* label,
                            const bool hasTopGap = true)
{
    CrossoverControlSpec spec;
    spec.kind = ControlKind::time;
    spec.suffix = suffix;
    spec.label = label;
    spec.decimals = 2;
    spec.hasTopGap = hasTopGap;
    return spec;
}

// One tile, two settings: the shared name, then a value per row.
// The tile shows one setting; MENU swaps its rows for a second one and BP.
CrossoverControlSpec paired(CrossoverControlSpec spec, const char* suffix, const char* label, int decimals = 2)
{
    spec.secondDecimals = decimals;
    spec.secondSuffix = suffix;
    spec.secondLabel = label;
    return spec;
}

CrossoverControlSpec withMenu(CrossoverControlSpec spec, const char* suffix, const char* label)
{
    spec.menuSuffix = suffix;
    spec.menuLabel = label;
    return spec;
}

// Preserve a group boundary even when the preceding row has free cells.
CrossoverControlSpec startControlRow(CrossoverControlSpec spec)
{
    spec.startNewControlRow = true;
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

    const auto toggleGroup = [](const char* suffix, const char* label)
    {
        CrossoverControlSpec spec;
        spec.kind = ControlKind::custom;
        spec.suffix = suffix;
        spec.label = label;
        return spec;
    };
    addBlock(Id::listen, {
        toggleGroup("lsn.center", "CENTER"),
        toggleGroup("lsn.place", "PLACE"),
        toggleControl("ms+3", "MS+3"),
    });
    addBlock(Id::gain, {
        []
        {
            auto spec = parameterControl("stereo.gain", "STEREO", 2);
            spec.hasTopGap = true;
            return spec;
        }(),
        parameterControl("left.gain", "LEFT", 2),
        parameterControl("right.gain", "RIGHT", 2),
        parameterControl("mid.gain", "MID", 2),
        parameterControl("side.gain", "SIDE", 2),
    });
    addBlock(Id::delay, {
        parameterControl("stereo.delay", "STEREO", 2, -1, true),
        parameterControl("left.delay", "LEFT", 2),
        parameterControl("right.delay", "RIGHT", 2),
    });
    addBlock(Id::phase, {
        parameterControl("stereo.phase", "STEREO", 2, -1, true),
        parameterControl("left.phase", "LEFT", 2),
        parameterControl("right.phase", "RIGHT", 2),
    });
    addBlock(Id::panorama, {
        parameterControl("left.pan", "LEFT", 2, -1, true),
        parameterControl("right.pan", "RIGHT", 2),
        parameterControl("law", "LAW", 2),
    });
    addBlock(Id::shear, {
        parameterControl("impact", "IMPACT", 2),
    });
    addBlock(Id::balance, {
        parameterControl("mid.balance", "MID", 2, -1, true),
        parameterControl("side.balance", "SIDE", 2),
    });
    addBlock(Id::ortho, {
        [] {
            auto spec = parameterControl("degree", "DEGREE", 2);
            spec.hasTopGap = true;
            return spec;
        }(),
        readoutControl("degree", "INFO", "flip-right", false),
    });
    addBlock(Id::rect, {
        toggleGroup("rct.impact", "IMPACT"),
    });
    addBlock(Id::comb, {
        [] {
            auto spec=paired(parameterControl("comb.count", "BANDS", 0), "comb.mix", "MIX");
            spec.hasTopGap = true;
            return spec;
        }(),
        []
        {
            auto spec=parameterControl("comb.shift", "SHIFT", 0);
            return spec;
        }(),
    });
    addBlock(Id::shift, {
        parameterControl("shift.pitch", "PITCH", 2, -1, true),
        parameterControl("shift.freq", "FREQ", 1),
        choiceControl("shift.order", "ORDER"),
        parameterControl("shift.q", "Q", 2),
        [] {
            auto spec = parameterControl("shift.gain-orig", "ORIG-G", 2);
            spec.startNewControlRow = true;
            return spec;
        }(),
        parameterControl("shift.gain-pitched", "PITCH-G", 2),
        toggleControl("shift.solo-orig", "ORIG-S"),
        toggleControl("shift.solo-pitched", "PITCH-S"),
        [] {
            auto spec = choiceControl("shift.window", "WINDOW");
            spec.startNewControlRow = true;
            return spec;
        }(),
        choiceControl("shift.pitch-mode", "MODE"),
        choiceControl("shift.detector", "DETECT"),
        choiceControl("shift.transients", "TRANS"),
        toggleControl("shift.independent-phase", "IND-PH"),
    });
    addBlock(Id::varispeed, {
        parameterControl("varispeed.rate", "RATE", 3),
        toggleControl("varispeed.preserve", "PRESERV"),
        choiceControl("varispeed.quality", "QUALITY"),
        parameterControl("varispeed.threshold", "THRESH", 2),
        parameterControl("varispeed.retrigger", "RETRIG", 2),
        parameterControl("varispeed.crossfade", "FADE", 2),
    });
    addBlock(Id::sibil, {
        toggleControl("sibil.solo-rest", "TONAL-S"),
        parameterControl("sibil.gain-rest", "TONAL-G", 2),
        toggleControl("sibil.solo-s", "SOLO-S"),
        parameterControl("sibil.gain-s", "GAIN-S", 2),
        []{CrossoverControlSpec spec;spec.kind=ControlKind::custom;spec.suffix="sibil.sync";spec.label="SYNC";return spec;}(),
        startControlRow(parameterControl("sibil.level", "DET-LVL", 2)),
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
        startControlRow(parameterControl("sat.h1", "H1", 2)),
        parameterControl("sat.h2", "H2", 2),
        parameterControl("sat.h3", "H3", 2),
        parameterControl("sat.h4", "H4", 2),
        parameterControl("sat.h5", "H5", 2),
        parameterControl("sat.h6", "H6", 2),
        parameterControl("sat.h7", "H7", 2),
        parameterControl("sat.h8", "H8", 2),
        // Level dynamics of the saturation.
        startControlRow(parameterControl("sat.dynamics", "AMOUNT", 2)),
        paired(parameterControl("sat.dynamics-sensitivity", "THRESH", 2), "sat.dynamics-knee", "KNEE"),
        paired(parameterControl("sat.dynamics-attack", "TIMING", 2), "sat.dynamics-release", "RELEASE"),
    });
    addBlock(Id::declick, {
        parameterControl("dcl.sensitivity", "SENS", 1),
        parameterControl("dcl.width", "WIDTH", 2),
        [] { CrossoverControlSpec spec; spec.kind = ControlKind::custom;
             spec.suffix = "dcl.clicks"; spec.label = "COUNTER"; return spec; }(),
    });
    addBlock(Id::lcr, {
        choiceControl("lcr.method", "METHOD"),
        parameterControl("lcr.center", "CENTER", 2),
        parameterControl("lcr.sides", "L+R", 2),
        paired(parameterControl("lcr.left", "L/R", 2), "lcr.right", "RIGHT"),
        startControlRow(paired(choiceControl("lcr.window", "WINDOW"), "lcr.overlap", "OVERLAP")),
        paired(parameterControl("lcr.smooth", "SMOOTH", 0), "lcr.mask-smooth", "M-SMTH"),
    });
    addBlock(Id::mts, {
        paired(choiceControl("mts.type", "TYPE"), "mts.mode", "MODE"),
        paired(parameterControl("mts.protect", "PROTECT", 0), "mts.protect-top", "TOP", 0),
        paired(parameterControl("comb.count", "BANDS", 0), "comb.mix", "MIX"),
        parameterControl("comb.shift", "SHIFT", 0),
        paired(parameterControl("mts.amount", "AMOUNT", 2), "mts.width", "WIDTH", 0),
        parameterControl("mts.seed", "SEED", 0),
        parameterControl("mts.period", "MOVE", 0),
        paired(choiceControl("mts.window", "WINDOW"), "mts.overlap", "OVERLAP"),
        startControlRow(withMenu(parameterControl("mts.side", "BIAS", 2), "mts.side-mid", "MID")),
        withMenu(parameterControl("mts.asym", "ASYM", 2), "mts.asym-floor", "FLOOR"), parameterControl("mts.odd", "ODD", 2),
    });
    const auto nstControl = [](const char* suffix, const char* label)
    {
        CrossoverControlSpec spec;
        spec.kind = ControlKind::custom;
        spec.suffix = suffix;
        spec.label = label;
        return spec;
    };
    addBlock(Id::nst, {
        nstControl("nst.mode", "MODE"),
        nstControl("nst.engine", "ENGINE"),
        nstControl("nst.source", "SOURCE"),
        parameterControl("nst.strength", "POWER", 0),
        parameterControl("nst.seed-left", "SEED-1", 0),
        parameterControl("nst.seed-right", "SEED-2", 0),
        parameterControl("nst.cfg", "GUIDE", 2),
        choiceControl("nst.chunks", "CHUNKS"),
        startControlRow(nstControl("nst.file", "DROP")),
        nstControl("nst.start", "ACTIONS"),
        nstControl("nst.progress", "INFO"),
        nstControl("nst.drags", "DRAGS"),
        nstControl("nst.saves", "SAVES"),
        nstControl("nst.weights", "WEIGHTS"),
        startControlRow(nstControl("nst.prompt", "PROMPT")),
        nstControl("nst.negative-prompt", "NEGATIVE PROMPT"),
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
            if (items.size() == 3)
                return std::make_unique<ToggleGridControl>(state, title, help, std::initializer_list<ToggleGridControl::Item> {
                    { item[0].first, id(item[0].second) }, { item[1].first, id(item[1].second) }, { item[2].first, id(item[2].second) } });
            jassert(items.size() == 4);
            return std::make_unique<ToggleGridControl>(state, title, help, std::initializer_list<ToggleGridControl::Item> {
                { item[0].first, id(item[0].second) }, { item[1].first, id(item[1].second) },
                { item[2].first, id(item[2].second) }, { item[3].first, id(item[3].second) } });
        };
        if (suffix == "lsn.center")
            return toggleGrid("CENTER", "Listen to left, right, mid or side alone through both speakers",
                              { {"L", "lc"}, {"R", "rc"}, {"M", "mc"}, {"S", "sc"} });
        if (suffix == "lsn.place")
            return toggleGrid("PLACE", "Listen to left, right or side alone, where it normally sits",
                              { {"L", "ll"}, {"R", "rr"}, {"S", "ss"} });
        if (suffix == "rct.impact")
            return toggleGrid("IMPACT", "Half-wave removes one side of the waveform; full-wave folds it over. Positive or negative",
                              { {"HUP", "hpos"}, {"HDW", "hneg"}, {"FUP", "fpos"}, {"FDW", "fneg"} });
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
                policy.visible = policy.enabled = false;
        // MTS: controls of the other TYPE are off; WIDTH needs RANDOM + LEVEL.
        {
            const auto value = [&](const char* id)
            {
                const auto full = ava::crossover::parameters::makeRangeParameterId(range, id);
                const auto* raw = processor.getValueTreeState().getRawParameterValue(full);
                return raw != nullptr ? raw->load() : 0.0f;
            };
            const bool random = value("mts.type") >= .5f;
            static constexpr const char* countDependencies[] { "mts.type", "mts.mode" };
            static constexpr const char* combDependencies[] { "comb.count", "mts.type", "mts.mode" };
            static constexpr const char* typeDependencies[] { "mts.type" };
            static constexpr const char* widthDependencies[] { "mts.type", "mts.mode" };
            static constexpr const char* seedDependencies[] { "mts.type", "mts.move" };
            if (suffix == "comb.count") { policy.dependencies = countDependencies; policy.enabled &= ! random; policy.visible = ! random; }
            if (suffix == "comb.mix")
            {
                policy.dependencies = combDependencies;
                policy.visible = ! random && value("mts.mode") >= .5f;
                policy.enabled &= policy.visible;
            }
            // SHIFT serves both static modes; only the comb needs BANDS first.
            if (suffix == "comb.shift")
            {
                policy.dependencies = combDependencies;
                policy.visible = ! random;
                policy.enabled = ! random && (value("mts.mode") < .5f || value("comb.count") > 0.0f);
            }
            if (suffix == "mts.amount" || suffix == "mts.period" || suffix == "mts.window" || suffix == "mts.overlap")
            {
                policy.dependencies = typeDependencies;
                policy.enabled &= random;
                policy.visible = random;
            }
            if (suffix == "mts.width") { policy.dependencies = widthDependencies; policy.visible = policy.enabled = random && value("mts.mode") >= .5f; }
            if (suffix == "mts.seed") { policy.dependencies = seedDependencies; policy.visible = policy.enabled = random && value("mts.move") < .5f; }
        }
        return policy;
    };
    config.valueTreeState = &processor.getValueTreeState();
    config.markParametersDirty = [&processor] { processor.markParametersDirty(); };
    config.makeRangeParameterId = ava::crossover::parameters::makeRangeParameterId;
    config.crossoverDecimals = 2;
    config.showCrossoverControls = false;
    config.showCrossoverNavigation = false;
    config.showCrossoverSolo = false;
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
        parameterControl("input", "INPUT", 2, -1, false),
        paired(choiceControl("domain", "PROCESS", -1, true), "mode", "MODE"),
        paired(parameterControl("ratio", "CURVE", 2, 0, true),
               correlationMode ? "corr-knee" : "comp-knee", "CP-KNEE"),
        choiceControl("sc-channel", "SC-CH", -1, false),

        startControlRow(paired(parameterControl("morph", "STYLE", 2, 0, true), "feedback", "FWD/FB")),
        parameterControl("clip-knee", "CL-KNEE", 2, 0, true),
        startControlRow(paired(choiceControl("fft-size", "FFT"), "fft-overlap", "OVERLAP")),
        parameterControl(correlationMode ? "corr-slope" : "spectral-slope", "SLOPE", 2),
        startControlRow(parameterControl("trans-gain", "TRANS-G", 2)),
        parameterControl("sust-gain", "SUST-G", 2),
        parameterControl("retrigger", "RETRIG", 2),
        parameterControl("corr-smoothing", "SMOOTH", 0),
        parameterControl("corr-impact", "IMPACT", 2),

        startControlRow(paired(parameterControl("peak-rms", "PK/RMS", 2, -1, true),
                               correlationMode ? "corr-peak-crest" : "peak-crest", "P-CREST")),
        parameterControl("rms-time", "RMS-TM", 2, -1, true),
        parameterControl("tension", "TENSION", 2, -1, true),
        parameterControl(correlationMode ? "corr-tension-floor" : "tension-floor", "TEN-FL", 2, 0),
        parameterControl("tension-hyst", "TEN-HYS", 2, 0),

        startControlRow(parameterControl(correlationMode ? "corr-threshold" : "threshold", "THRESH", 2, -1, true)),
        parameterControl(correlationMode ? "corr-thresh-hyst" : "thresh-hyst", "TH-HYST", 2),
        parameterControl("range", "RANGE", 2),
        parameterControl("adaptive", "ADAP-TH", 2),
        paired(parameterControl("adap-time", "ADAPT", 1, 0, true),
               correlationMode ? "corr-offset" : "offset", "ADAP-OS"),

        startControlRow(parameterControl("lookahead", "LA", 2, 0, true)),
        parameterControl("lookahead-curve", "LA-CRV", 2, 0, true),
        timeControl("processor-attack", "ATTACK"),
        parameterControl("attack-curve", "AT-CRV", 2, 0, true),
        startControlRow(timeControl("processor-hold", "HOLD", true)),
        timeControl("processor-release-peak", "REL-PK"),
        timeControl("processor-release-rms", "REL-RMS"),
        parameterControl("release-curve", "REL-CRV", 2, 0),
        startControlRow(parameterControl("auto-rel", "REL-AT", 2, 1)),
        parameterControl("rel-memory", "REL-MEM", 2, 0),
        parameterControl("rel-depth", "REL-DEP", 2, 0),
        parameterControl("make-up", "MAKE-UP", 2, -1, true),
        parameterControl("mix", "MIX", 2),
        parameterControl("output", "OUTPUT", 2),
    };
    std::erase_if(controls, [&] (const auto& control)
    {
        return !dyn::parameters::getControlPolicy(processor.getValueTreeState(), rangeIndex, control.suffix).visible;
    });
    {
        const auto rowEnd = processor.isSpectralRange(rangeIndex) ? (correlationMode ? "corr-slope" : "spectral-slope")
            : processor.isTransientSustainRange(rangeIndex) ? "retrigger" : "clip-knee";
        const auto position = std::find_if(controls.begin(), controls.end(), [rowEnd](const auto& control)
        {
            return juce::String(control.suffix) == rowEnd;
        });
        if (position != controls.end())
            controls.insert(std::next(position), toggleControl("true-peak", "TRUE-P"));
    }
    // DYN: arrange the three horizontal rows by function, not by the old
    // nine-group presentation. Keep mode-specific parameters in the main row,
    // detector parameters in DETECT and envelopes/ballistics in TIME.
    // The ordering also covers CORR, spectral and TRANS/SUST variants.
    static constexpr const char* dynRowOrder[] {
        // DYN: processing and output
        "input", "domain", "mode", "morph", "ratio", "comp-knee", "corr-knee",
        "feedback", "clip-knee", "fft-size", "fft-overlap", "spectral-slope",
        "corr-slope", "trans-gain", "sust-gain", "retrigger", "corr-smoothing",
        "corr-impact", "true-peak", "make-up", "mix", "output",
        // DETECT: channel, thresholds and detector shape
        "sc-channel", "threshold", "corr-threshold", "thresh-hyst", "corr-thresh-hyst",
        "range", "adaptive", "adap-time", "offset", "corr-offset", "peak-rms",
        "peak-crest", "corr-peak-crest", "rms-time", "tension", "tension-floor",
        "corr-tension-floor", "tension-hyst",
        // TIME: lookahead, attack, hold and release
        "lookahead", "lookahead-curve", "processor-attack", "attack-curve",
        "processor-hold", "processor-release-peak", "processor-release-rms",
        "release-curve", "auto-rel", "rel-memory", "rel-depth"
    };
    constexpr int detectorStart = 22;
    constexpr int timeStart = 40;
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
    int previousRow = 0;
    for (auto& control : controls)
    {
        const auto index = orderedIndex(control);
        const int currentRow = index < detectorStart ? 0 : index < timeStart ? 1 : 2;
        control.startNewControlRow = currentRow != previousRow;
        previousRow = currentRow;
    }
    const auto modeControl = std::find_if(controls.begin(), controls.end(),
        [] (const auto& control) { return juce::String(control.suffix) == "domain"; });
    if (modeControl != controls.end() && std::next(modeControl) != controls.end())
        std::next(modeControl)->hasTopGap = true;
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
    config.showCrossoverControls = false;
    config.showCrossoverNavigation = false;
    config.showCrossoverSolo = false;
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
