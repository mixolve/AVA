#include "../modules/shared/TimeUnits.h"
#include "../modules/sbl/Synchronization.h"
#include "ModuleBindings.h"
#include "../shell/EditorSetup.h"
#include "ParameterIds.h"
#include "../shell/Processor.h"
#include "../shell/Editor.h"
#include "../shell/Style.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dcl/RepairCountControl.h"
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
    config.crossoverDecimals = 2;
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
        toggleControl("lc", "LEFT\nCENTER", false),
        toggleControl("rc", "RIGHT\nCENTER"),
        toggleControl("mc", "MID\nCENTER"),
        toggleControl("sc", "SIDE\nCENTER"),
        toggleControl("ms+3", "MS+3"),
        toggleControl("ll", "LEFT\nLEFT"),
        toggleControl("rr", "RIGHT\nRIGHT"),
        toggleControl("ss", "SIDE\nSIDE"),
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
        toggleControl("delay.link.opp", "LINK\nOPPOSITE", false),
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
        parameterControl("impact", "IMPACT", 2, -1, true),
        choiceControl("direction", "DIRECT"),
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
        toggleControl("flip-right", "FLIP\nRIGHT", false),
        readoutControl("degree", "POSITION", "flip-right", false),
    });
    addBlock(Id::rect, {
        toggleControl("hpos", "HALF\nPOSITIVE", true, 2),
        toggleControl("hneg", "HALF\nNEGATIVE"),
        toggleControl("fpos", "FULL\nPOSITIVE", true, 2),
        toggleControl("fneg", "FULL\nNEGATIVE"),
    });
    addBlock(Id::comb, {
        [] {
            auto spec=parameterControl("comb.count", "COUNT", 0);
            spec.hasTopGap = true;
            return spec;
        }(),
        []
        {
            auto spec=parameterControl("comb.shift", "SHIFT", 0);
            return spec;
        }(),
        parameterControl("comb.mix", "MIX", 2),
    });
    addBlock(Id::shift, {
        parameterControl("shift.pitch", "PITCH", 2, -1, true),
        parameterControl("shift.freq", "FREQ", 2),
        choiceControl("shift.order", "ORDER"),
        parameterControl("shift.q", "Q", 2),
        [] {
            auto spec = parameterControl("shift.gain-orig", "GAIN\nORIG", 2);
            spec.startNewControlRow = true;
            return spec;
        }(),
        parameterControl("shift.gain-pitched", "GAIN\nPITCHED", 2),
        toggleControl("shift.solo-orig", "SOLO\nORIG"),
        toggleControl("shift.solo-pitched", "SOLO\nPITCHED"),
        [] {
            auto spec = choiceControl("shift.window", "WINDOW");
            spec.startNewControlRow = true;
            return spec;
        }(),
        choiceControl("shift.pitch-mode", "MODE"),
        choiceControl("shift.detector", "DETECT"),
        choiceControl("shift.transients", "TRANS"),
        toggleControl("shift.independent-phase", "INDEP\nPHASE"),
    });
    addBlock(Id::varispeed, {
        parameterControl("varispeed.rate", "RATE", 3),
        toggleControl("varispeed.preserve", "PRESERVE\nPITCH"),
        choiceControl("varispeed.quality", "ST-QUALITY"),
        parameterControl("varispeed.threshold", "THRESH", 2),
        parameterControl("varispeed.retrigger", "RETRIG", 2),
        parameterControl("varispeed.crossfade", "FADE", 2),
    });
    addBlock(Id::sibil, {
        toggleControl("sibil.solo-rest", "SOLO\nTONAL"),
        parameterControl("sibil.gain-rest", "GAIN\nTONAL", 2),
        toggleControl("sibil.solo-s", "SOLO\nS"),
        parameterControl("sibil.gain-s", "GAIN\nS", 2),
        []{CrossoverControlSpec spec;spec.kind=ControlKind::custom;spec.suffix="sibil.sync";spec.label="SYNC";return spec;}(),
        startControlRow(parameterControl("sibil.level", "LEVEL\nDETECT", 2)),
        parameterControl("sibil.brightness", "SENS", 2),
        parameterControl("sibil.lookahead", "LOOK\nAHEAD", 2),
        parameterControl("sibil.hold", "HOLD", 2),
        parameterControl("sibil.fade", "CROSS\nFADE", 2),
    });
    addBlock(Id::sat, {
        parameterControl("sat.drive", "IN\nGAIN", 2),
        parameterControl("sat.even", "EVEN", 2),
        parameterControl("sat.odd", "ODD", 2),
        parameterControl("sat.make-side-lr", "MAKE\nSIDE LR", 2),
        parameterControl("sat.make-side-ms", "MAKE\nSIDE MS", 2),
        choiceControl("sat.oversample", "OVER\nSAMPLE"),
        parameterControl("sat.mix", "MIX", 2),
        parameterControl("sat.output", "OUTPUT", 2),
        startControlRow(parameterControl("sat.dynamics", "IMPACT", 2)),
        parameterControl("sat.dynamics-sensitivity", "THRESH", 2),
        parameterControl("sat.dynamics-knee", "KNEE", 2),
        parameterControl("sat.dynamics-attack", "ATTACK", 2),
        parameterControl("sat.dynamics-release", "RELEASE", 2),
        startControlRow(parameterControl("sat.h1", "H1", 2)),
        parameterControl("sat.h2", "H2", 2),
        parameterControl("sat.h3", "H3", 2),
        parameterControl("sat.h4", "H4", 2),
        parameterControl("sat.h5", "H5", 2),
        parameterControl("sat.h6", "H6", 2),
        parameterControl("sat.h7", "H7", 2),
        parameterControl("sat.h8", "H8", 2),
    });
    addBlock(Id::declick, {
        parameterControl("dcl.sensitivity", "SENS", 1),
        parameterControl("dcl.width", "MAX WIDTH", 2),
        [] { CrossoverControlSpec spec; spec.kind = ControlKind::custom;
             spec.suffix = "dcl.clicks"; spec.label = ""; return spec; }(),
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
        choiceControl("nst.mode", "MODE"),
        parameterControl("nst.strength", "STRENGTH", 0),
        parameterControl("nst.steps", "STEPS", 0),
        parameterControl("nst.seed-left", "SEED 1", 0),
        parameterControl("nst.seed-right", "SEED 2", 0),
        parameterControl("nst.cfg", "CFG", 2),
        parameterControl("nst.apg", "APG", 2),
        choiceControl("nst.chunks", "CHUNKS"),
        startControlRow(nstControl("nst.file", "DROP\nHERE")),
        nstControl("nst.start", "START"),
        nstControl("nst.progress", "PROGRESS"),
        nstControl("nst.drag-1", "DRAG 1"),
        nstControl("nst.drag-2", "DRAG 2"),
        nstControl("nst.drag-both", "DRAG\nBOTH"),
        nstControl("nst.weights", "LOAD\nWEIGHTS"),
        startControlRow(nstControl("nst.prompt", "PROMPT")),
        nstControl("nst.negative-prompt", "NEGATIVE\nPROMPT"),
    });
    return controls;
}

CrossoverModuleComponent::Config makeBlockChainCrossoverConfig(BlockChainProcessor& processor)
{
    CrossoverModuleComponent::Config config;
    config.processorIdentity = &processor;
    config.makeCustomControl=[&processor](size_t band,const juce::String& suffix)->std::unique_ptr<juce::Component>{
        if (suffix == "dcl.clicks")
            return ava::modules::declick::makeRepairCountControl(processor, band);
        if (suffix == "nst.file")
            return ava::modules::nst_drop::makePanel(processor.getNstSession(band), processor.getValueTreeState(), band);
        namespace nst = ava::modules::nst_drop;
        if (suffix == "nst.start")
            return nst::makeStartControl(processor.getNstSession(band), processor.getValueTreeState(), band);
        if (suffix == "nst.progress") return nst::makeProgressControl(processor.getNstSession(band));
        if (suffix == "nst.weights") return nst::makeWeightsControl(processor.getNstSession(band));
        if (suffix == "nst.drag-1") return nst::makeResultControl(processor.getNstSession(band), nst::Result::first);
        if (suffix == "nst.drag-2") return nst::makeResultControl(processor.getNstSession(band), nst::Result::second);
        if (suffix == "nst.drag-both") return nst::makeResultControl(processor.getNstSession(band), nst::Result::both);
        if (suffix == "nst.prompt" || suffix == "nst.negative-prompt")
            return ava::modules::nst_drop::makePrompt(processor.getValueTreeState(), band, suffix == "nst.negative-prompt");
        return suffix=="sibil.sync"?ava::modules::sibil::makeLinkControl(processor,band):nullptr;
    };
    config.moduleKey = "chain";
    config.getControlPolicy = [&processor] (size_t range, const juce::String& suffix) { return ava::modules::chain::parameters::getControlPolicy(processor.getValueTreeState(), range, suffix); };
    config.valueTreeState = &processor.getValueTreeState();
    config.markParametersDirty = [&processor] { processor.markParametersDirty(); };
    config.makeRangeParameterId = ava::crossover::parameters::makeRangeParameterId;
    config.crossoverDecimals = 2;
    config.showCrossoverControls = false;
    config.showCrossoverNavigation = false;
    config.showCrossoverSolo = false;
    config.rangeControls = makeBlockRangeControls();
    config.getGainOrder = [&processor](size_t range) { return processor.getGainOrder(range); };
    return config;
}

std::vector<CrossoverModuleComponent::CrossoverControlSpec> makeDynRangeControls(
    const DynModuleProcessor& processor, const size_t rangeIndex)
{
    const auto correlationMode = processor.isCorrelationRange(rangeIndex);
    std::vector<CrossoverControlSpec> controls {
        parameterControl("input", "INPUT", 2, -1, false),
        choiceControl("domain", "DOMAIN", -1, true),
        choiceControl("mode", "MODE"),
        parameterControl("ratio", "RATIO", 2, 0, true),
        parameterControl(correlationMode ? "corr-knee" : "comp-knee", "COMP-KNEE", 2, 0, true),
        choiceControl("sc-channel", "SC-CHANNEL", -1, false),

        startControlRow(parameterControl("morph", "MORPH", 2, 0, true)),
        parameterControl("feedback", "FWD/FB", 2, 0, true),
        parameterControl("clip-knee", "CLIP-KNEE", 2, 0, true),
        startControlRow(choiceControl("fft-size", "WIN-SIZE")),
        choiceControl("fft-overlap", "OVERLAP"),
        parameterControl(correlationMode ? "corr-slope" : "spectral-slope", "SLOPE", 2),
        startControlRow(parameterControl("trans-gain", "TRANS-GAIN", 2)),
        parameterControl("sust-gain", "SUST-GAIN", 2),
        parameterControl("retrigger", "RETRIG", 2),
        parameterControl("corr-smoothing", "SMOOTH", 0),
        parameterControl("corr-impact", "IMPACT", 2),

        startControlRow(parameterControl("peak-rms", "PEAK/RMS", 2, -1, true)),
        parameterControl(correlationMode ? "corr-peak-crest" : "peak-crest", "PEAK-CREST", 2, -1, true),
        parameterControl("rms-time", "RMS-TIME", 2, -1, true),
        parameterControl("tension", "TENSION", 2, -1, true),
        parameterControl(correlationMode ? "corr-tension-floor" : "tension-floor", "TENSION-FLOOR", 2, 0),
        parameterControl("tension-hyst", "TENSION-HYST", 2, 0),

        startControlRow(parameterControl(correlationMode ? "corr-threshold" : "threshold", "THRESH", 2, -1, true)),
        parameterControl(correlationMode ? "corr-thresh-hyst" : "thresh-hyst", "THRESH-HYST", 2),
        parameterControl("range", "RANGE", 2),
        parameterControl("adaptive", "ADAP THRESH", 2),
        parameterControl("adap-time", "ADAP-TIME", 2, 0, true),
        parameterControl(correlationMode ? "corr-offset" : "offset", "ADAP-OFFSET", 2, -1, true),

        startControlRow(parameterControl("lookahead", "LOOK AHEAD", 2, 0, true)),
        parameterControl("lookahead-curve", "LOOK-CURVE", 2, 0, true),
        timeControl("processor-attack", "ATTACK"),
        parameterControl("attack-curve", "ATTACK-CURVE", 2, 0, true),
        startControlRow(timeControl("processor-hold", "HOLD", true)),
        timeControl("processor-release-peak", "RELEASE-PEAK"),
        timeControl("processor-release-rms", "RELEASE-RMS"),
        parameterControl("release-curve", "RELEASE-CURVE", 2, 0),
        startControlRow(parameterControl("auto-rel", "AUTO RELEASE", 2, 1)),
        parameterControl("rel-memory", "REL-MEMORY", 2, 0),
        parameterControl("rel-depth", "REL-DEPTH", 2, 0),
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
            : processor.isTransientSustainRange(rangeIndex) ? "corr-impact" : "clip-knee";
        const auto position = std::find_if(controls.begin(), controls.end(), [rowEnd](const auto& control)
        {
            return juce::String(control.suffix) == rowEnd;
        });
        if (position != controls.end())
            controls.insert(std::next(position), toggleControl("true-peak", "TRUE\nPEAK"));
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
        [] (const auto& control) { return juce::String(control.suffix) == "mode"; });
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
