#include "BlockParameters.h"

#include "../../crossover/ParameterIds.h"
#include "BlockDspCore.h"
#include "ParameterFormatting.h"
#include "ParameterLayout.h"

#include <array>
#include <memory>

namespace ava::modules::chain::parameters
{
using ava::modules::parameters::ValueText;
using ava::crossover::parameters::makeRangeGroupId;
using ava::crossover::parameters::makeRangeGroupName;
using ava::crossover::parameters::makeRangeParameterId;

namespace
{
constexpr auto nstStrengthScale = 100.0 / (::nst::maxStrength - ::nst::minStrength);
const ava::modules::parameters::NumericPresentation nstStrengthText{
    nstStrengthScale, {0.0, 100.0}, ava::modules::parameters::NumericPresentation::Mapping::linear,
    -::nst::minStrength * nstStrengthScale
};

constexpr size_t numRanges = ava::modules::chain::dsp::ProcessorBank::numRanges;

juce::String makeRangeHostName(const size_t rangeIndex, const juce::String& blockName, const juce::String& parameterName)
{
    return "BAND " + juce::String(static_cast<int>(rangeIndex + 1))
        + " / " + blockName + " / " + parameterName;
}

}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
    using ava::modules::parameters::makeBoolParameter;
    using ava::modules::parameters::makeChoiceParameter;
    using ava::modules::parameters::makeFloatParameter;

    Layout layout;

    for (size_t rangeIndex = 0; rangeIndex < numRanges; ++rangeIndex)
    {
        auto group = std::make_unique<juce::AudioProcessorParameterGroup>(makeRangeGroupId(rangeIndex),
                                                                          makeRangeGroupName(rangeIndex),
                                                                          " | ");

        for (const auto& [slot, spec, label] : parameterCatalog)
        {
            const auto parameterId = makeRangeParameterId(rangeIndex, spec.suffix);
            const auto parameterName = makeRangeHostName(rangeIndex, label.block, label.label);

            if (spec.type == ParameterType::boolean)
                group->addChild(makeBoolParameter(parameterId, parameterName, spec.defaultValue >= 0.5f));
            else if (spec.type == ParameterType::choice)
            {
                const auto choices = [&]() -> juce::StringArray {
                    if (slot == ParameterSlot::satOversample || slot == ParameterSlot::mtsOversample) return { "00", "02", "04", "08", "16" };
                    if (slot == ParameterSlot::lcrMethod) return { "CENTRE", "PRIMARY" };
                    if (slot == ParameterSlot::lcrWindow) return { "1024", "2048", "4096", "8192" };
                    if (slot == ParameterSlot::lcrOverlap) return { "2", "4", "8" };
                    if (slot == ParameterSlot::mtsWindow) return { "512", "1024", "2048", "4096", "8192" };
                    if (slot == ParameterSlot::mtsType) return { "STATIC", "RANDOM" };
                    if (slot == ParameterSlot::mtsMode) return { "PHASE", "LEVEL" };
                    if (slot == ParameterSlot::mtsOverlap) return { "2", "4", "8" };
                    if (slot == ParameterSlot::nstMode) return { "1", "2" };
                    if (slot == ParameterSlot::nstChunks) return { "1", "2", "4", "8" };
                    if (slot == ParameterSlot::varispeedQuality) return { "DEFAULT", "FAST", "HIGH" };
                    if (slot == ParameterSlot::shiftOrder) return { "1", "2", "4", "6", "8" };
                    if (slot == ParameterSlot::shiftWindow) return { "SHORT", "STAND", "LONG" };
                    if (slot == ParameterSlot::shiftPitchMode) return { "SPEED", "QUALITY", "CONSIST" };
                    if (slot == ParameterSlot::shiftDetector) return { "COMPND", "PERC", "SOFT" };
                    if (slot == ParameterSlot::shiftTransients) return { "CRISP", "MIXED", "SMOOTH" };
                    return { "L", "R" };
                }();
                group->addChild(makeChoiceParameter(parameterId, parameterName, choices, juce::roundToInt(spec.defaultValue)));
            }
            else
            {
                auto range=juce::NormalisableRange<float>(spec.min,spec.max,spec.step);
                if(slot==ParameterSlot::combCount)
                {
                    range=juce::NormalisableRange<float>(spec.min,spec.max,
                        [](float minimum,float maximum,float value) { return minimum+(maximum-minimum)*value; },
                        [](float minimum,float maximum,float value) { return (value-minimum)/(maximum-minimum); },
                        [](float minimum,float maximum,float value) {
                        const auto count=juce::jlimit(minimum,maximum,static_cast<float>(juce::roundToInt(value)));
                        return count<=0.0f ? 0.0f : juce::jmax(2.0f,count);
                    });
                    range.interval=spec.step;
                }
                if (slot == ParameterSlot::shiftGainOrig || slot == ParameterSlot::shiftGainPitched)
                {
                    // Snap around zero so a nominal 0 dB remains exactly unity.
                    range = juce::NormalisableRange<float>(spec.min, spec.max,
                        [](float minimum, float maximum, float value) { return minimum + (maximum - minimum) * value; },
                        [](float minimum, float maximum, float value) { return (value - minimum) / (maximum - minimum); },
                        [](float minimum, float maximum, float value) {
                            return juce::jlimit(minimum, maximum, std::round(value * 100.0f) / 100.0f);
                        });
                    range.interval = spec.step;
                }
                if (slot == ParameterSlot::mtsProtectTop)
                    range.skew = 0.25f; // travelled by ratios, like other frequencies
                if (slot == ParameterSlot::mtsPeriod)
                {
                    // Travelled by ratios; whole seconds up to 1000, thousands above.
                    range = juce::NormalisableRange<float>(spec.min, spec.max,
                        [](float minimum, float maximum, float value) { return minimum * std::pow(maximum / minimum, value); },
                        [](float minimum, float maximum, float value) { return std::log(value / minimum) / std::log(maximum / minimum); },
                        [](float minimum, float maximum, float value) {
                            const auto step = value > 1000.0f ? 1000.0f : 1.0f;
                            return juce::jlimit(minimum, maximum, std::round(value / step) * step);
                        });
                    range.interval = spec.step;
                    range.skew = 0.25f; // below one: the editor's knob uses ratios too
                }
                if (slot == ParameterSlot::nstStrength)
                {
                    group->addChild(makeFloatParameter(parameterId, parameterName, range, spec.defaultValue,
                        [](float value) -> ValueText { return juce::String(juce::roundToInt(nstStrengthText.toDisplay(value))); },
                        {}, false, juce::AudioParameterFloatAttributes().withAutomatable(false), 1.0, nstStrengthText));
                    continue;
                }
                group->addChild(makeFloatParameter(
                    parameterId, parameterName,
                    range, spec.defaultValue,
                    [decimalPlaces = spec.displayDecimals,
                     gain = juce::String(spec.suffix).endsWith(".gain"),
                     sourceGain = slot == ParameterSlot::nstSourceGain,
                     harmonic = slot == ParameterSlot::satH1 || slot == ParameterSlot::satH2
                             || slot == ParameterSlot::satH3 || slot == ParameterSlot::satH4
                             || slot == ParameterSlot::satH5 || slot == ParameterSlot::satH6
                             || slot == ParameterSlot::satH7 || slot == ParameterSlot::satH8]
                    (float value) -> ValueText
                    {
                        if (sourceGain && value <= -48.0f) return ValueText::named("MUTED", true);
                        if (harmonic && value <= ava::modules::sat::harmonicOffDb) return ValueText::named("MUTED", true);
                        if (gain && ava::modules::dsp::isGainMuted(value)) return ValueText::named("MUTED", true);
                        return ava::modules::parameters::formatFixedDecimalValue(value, decimalPlaces);
                    }, spec.label));
            }
        }

        layout.add(std::move(group));
    }

    return layout;
}
}

namespace ava::modules::chain::parameters
{
ControlPolicy getControlPolicy(const juce::AudioProcessorValueTreeState& state, size_t range, const juce::String& suffix)
{
    ControlPolicy result;
    for (const auto& spec : parameterSpecs) if (suffix == spec.suffix) result.metadata = spec.control;
    if (suffix == "varispeed.rate") {
        static const char* const dependencies[] {"varispeed.units"};
        result.dependencies = dependencies;
        const auto* value = state.getParameter(ava::crossover::parameters::makeRangeParameterId(range, "varispeed.units"));
        const auto semitones = value != nullptr && value->getValue() >= .5f;
        result.title = semitones ? "PITCH" : "RATE";
        if (semitones) result.presentation = {1.0, {-24.0, 24.0}, ava::modules::parameters::NumericPresentation::Mapping::rateToSemitones};
    }
    if (suffix == "varispeed.quality") {
        static const char* const dependencies[] {"varispeed.preserve"};
        result.dependencies = dependencies;
        const auto* preserve = state.getParameter(ava::crossover::parameters::makeRangeParameterId(range, "varispeed.preserve"));
        result.visible = result.enabled = preserve != nullptr && preserve->getValue() >= .5f;
    }
    if (suffix == "comb.shift" || suffix == "comb.mix")
    {
        const auto id = ava::crossover::parameters::makeRangeParameterId(range, "comb.count");
        static const char* const dependencies[] { "comb.count" };
        result.dependencies = dependencies;
        const auto* count = state.getRawParameterValue(id);
        result.enabled = count != nullptr && count->load() > 0.0f;
    }
    if (suffix == "nst.seed-right")
    {
        static const char* const dependencies[] { "nst.mode" };
        result.dependencies = dependencies;
        const auto* mode = state.getRawParameterValue(ava::crossover::parameters::makeRangeParameterId(range, "nst.mode"));
        result.visible = result.enabled = mode != nullptr && mode->load() >= .5f;
    }
    if (suffix == "nst.apg")
    {
        static const char* const dependencies[] { "nst.cfg" };
        result.dependencies = dependencies;
        const auto* cfg = state.getRawParameterValue(ava::crossover::parameters::makeRangeParameterId(range, "nst.cfg"));
        result.enabled = cfg != nullptr && !juce::approximatelyEqual(cfg->load(), 1.f);
    }
    return result;
}
}
