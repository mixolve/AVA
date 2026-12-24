#include "Processor.h"
#include "GraphColours.h"
#include "SpecAveragingAndSmoothing.h"
#include "SpecFrequencyScale.h"
#include "ScopSettings.h"
#include "SpecSettings.h"
#include "SpecMonitorMode.h"
#include "CorrSettings.h"
#include "ScopNoteLengths.h"
#include "SubmoduleParameters.h"
#include "AnimationState.h"
#include "SpecSnapshots.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace ava::modules::ana_module {
namespace
{
// Settings of the analyzer view: saved with the project, not automated.
template <typename Layout>
void addBool(Layout& layout, const juce::String& id, const bool value)
{
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { id, 1 }, ana::submodules::parameterName(id), value,
        juce::AudioParameterBoolAttributes().withAutomatable(false).withMeta(true)));
}

template <typename Layout>
void addChoice(Layout& layout, const juce::String& id, const juce::StringArray& choices, const int value)
{
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { id, 1 }, ana::submodules::parameterName(id), choices, value,
        juce::AudioParameterChoiceAttributes().withAutomatable(false).withMeta(true)));
}

template <typename Layout>
void addInt(Layout& layout, const juce::String& id, const int minimum, const int maximum, const int value)
{
    layout.add(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { id, 1 }, ana::submodules::parameterName(id), minimum, maximum, value,
        juce::AudioParameterIntAttributes().withAutomatable(false).withMeta(true)));
}

template <typename Layout>
void addFloat(Layout& layout, const juce::String& id, const juce::NormalisableRange<float>& range,
              const float value, std::function<juce::String(float, int)> text = {})
{
    auto attributes = juce::AudioParameterFloatAttributes().withAutomatable(false).withMeta(true);
    if (text != nullptr) attributes = attributes.withStringFromValueFunction(std::move(text));
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { id, 1 }, ana::submodules::parameterName(id), range, value, attributes));
}

template <typename Labels>
juce::StringArray makeChoices(const Labels& labels)
{
    juce::StringArray choices;
    for (const auto* label : labels)
        choices.add(juce::String::fromUTF8(label));
    return choices;
}
}

juce::AudioProcessorValueTreeState::ParameterLayout Processor::createParameterLayout()
{
    ana::submodules::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { analysisModeParameterId, 1 },
        "MODE", juce::StringArray { "RTM", "OFL" }, 0));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { offlineMonitorParameterId, 1 }, "MONITOR", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { offlineKeepSecondTakeParameterId, 1 }, "KEEP SECOND", false));
    using Range = juce::NormalisableRange<float>;
    const Range overlapRange { ana::fft::StereoFftStream::minimumOverlap,
                               ana::fft::StereoFftStream::maximumOverlap,
                               ana::fft::StereoFftStream::overlapParameterStep };
    const Range averagingRange { ana::spectrum_processing::minimumAveragingTimeMilliseconds,
                                 ana::spectrum_processing::maximumAveragingTimeMilliseconds,
                                 ana::spectrum_processing::averagingTimeStepMilliseconds };
    const Range smoothingRange { ana::spectrum_processing::minimumSmoothingPercent,
                                 ana::spectrum_processing::maximumSmoothingPercent,
                                 ana::spectrum_processing::smoothingStepPercent };
    const Range frequencyRange { ana::frequency_scale::minimumHz, ana::frequency_scale::maximumHz,
                                 ana::frequency_scale::parameterStepHz };
    const Range levelRange { ana::lvls::minimumDisplayDecibels, ana::lvls::maximumDisplayDecibels,
                             ana::lvls::displayDecibelStep };
    const juce::StringArray frequencyScales { "LIN", "EXT-LOG", "LOG", "MEL" };
    const auto roundedText = [] (const float value, int) { return juce::String(juce::roundToInt(value)); };
    const auto percentText = [] (const float value, int) { return juce::String(juce::roundToInt(value * 100.0f)); };

    juce::StringArray fftSizeChoices;
    for (const auto size : ana::fft::StereoFftStream::supportedFftSizes)
        fftSizeChoices.add(juce::String(size));

    juce::StringArray mapTimeOverlapChoices;
    for (int choice = 0; choice < ana::spec::SpecProcessor::mapTimeOverlapChoiceCount; ++choice)
    {
        const auto factor = ana::spec::SpecProcessor::mapTimeOversamplingFactor(choice);
        mapTimeOverlapChoices.add(factor == 1 ? juce::String("NONE")
                                              : juce::String(factor) + "x");
    }

    auto timeRange = juce::NormalisableRange<float> { ana::scop::minimumTimeMilliseconds,
                                                      ana::scop::maximumTimeMilliseconds,
                                                      ana::scop::timeStepMilliseconds };
    timeRange.setSkewForCentre(ana::scop::timeRangeSkewCentreMilliseconds);
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { scopTimeParameterId, 1 },
        ana::submodules::parameterName(scopTimeParameterId),
        timeRange,
        ana::scop::defaultTimeMilliseconds,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(roundedText)));

    addChoice(layout, scopTimeBaseParameterId, juce::StringArray { "MS", "NOTE" }, 0);
    addChoice(layout, scopNoteLengthParameterId,
        makeChoices(ana::scop::noteLengthLabels), ana::scop::defaultNoteLengthIndex);

    addChoice(layout, scopStyleParameterId,
        juce::StringArray { "FILLED", "OUTLINE" }, ana::scop::defaultFilledStyle ? 0 : 1);

    addFloat(layout, scopOpacityParameterId,
        { ana::scop::minimumOpacityPercent, ana::scop::maximumOpacityPercent, ana::scop::opacityStepPercent },
        ana::scop::defaultOpacityPercent,
        roundedText);

    addBool(layout, scopVerticalZoomControlsParameterId, ana::scop::defaultZoomControlsVisible);
    addBool(layout, scopVerticalReadoutsParameterId, true);
    addBool(layout, scopMonitorControlsParameterId, ana::scop::defaultMonitorControlsVisible);
    addBool(layout, scopToolsParameterId, ana::scop::defaultToolsVisible);
    addBool(layout, scopLeftToRightParameterId, false);
    addBool(layout, scopHorizontalZoomControlsParameterId, ana::scop::defaultZoomControlsVisible);
    addBool(layout, scopHorizontalReadoutsParameterId, true);
    addChoice(layout, specFftSizeParameterId,
        fftSizeChoices, static_cast<int>(ana::fft::StereoFftStream::defaultFftSizeIndex));

    addFloat(layout, specFftOverlapParameterId, overlapRange, ana::fft::StereoFftStream::defaultOverlap, percentText);
    addChoice(layout, specMapTimeOverlapParameterId, mapTimeOverlapChoices, 0);

    auto mapTimeRange = juce::NormalisableRange<float> { ana::spec::minimumMapTimeMilliseconds,
                                                         ana::spec::maximumMapTimeMilliseconds,
                                                         ana::spec::mapTimeStepMilliseconds };
    mapTimeRange.setSkewForCentre(ana::spec::mapTimeRangeSkewCentreMilliseconds);
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { specMapTimeParameterId, 1 },
        ana::submodules::parameterName(specMapTimeParameterId),
        mapTimeRange,
        ana::spec::defaultMapTimeMilliseconds,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(roundedText)));

    addChoice(layout, specMapTimeBaseParameterId, juce::StringArray { "MS", "NOTE" }, 0);
    addChoice(layout, specMapNoteLengthParameterId,
        makeChoices(ana::scop::noteLengthLabels), ana::scop::defaultNoteLengthIndex);

    addChoice(layout, specMapColourMapParameterId,
        makeChoices(ana::spec::colourMapLabels), ana::spec::defaultColourMapIndex);

    for (const auto& [id, defaultValue] : std::array {
             std::tuple { specMapTimeRangeStartParameterId, 0.0f },
             std::tuple { specMapTimeRangeEndParameterId, 1.0f } })
        addFloat(layout, id, { 0.0f, 1.0f, 0.001f }, defaultValue);

    addFloat(layout, specAverageTimeParameterId,
        averagingRange, ana::spectrum_processing::defaultAveragingTimeMilliseconds);

    addFloat(layout, specSmoothingParameterId, smoothingRange, ana::spectrum_processing::defaultSmoothingPercent);
    addChoice(layout, specFrequencyScaleParameterId, frequencyScales, ana::frequency_scale::defaultScaleIndex);

    for (const auto& [id, defaultValue] : std::array {
             std::tuple { specFilledDisplayParameterId, true },
             std::tuple { specFirstGraphParameterId, true },
             std::tuple { specSecondGraphParameterId, false },
             std::tuple { specAntiAliasParameterId, true },
             std::tuple { specMapHighQualityRenderingParameterId, true },
             std::tuple { specMapLeftToRightParameterId, false },
             std::tuple { specHorizontalReadoutsParameterId, true },
             std::tuple { specVerticalReadoutsParameterId, true },
             std::tuple { specClearOnPlayParameterId, false },
             std::tuple { specResetClickParameterId, true },
             std::tuple { specCursorReadoutParameterId, true },
             std::tuple { specCursorVerticalReadoutParameterId, true },
             std::tuple { specCursorNotesParameterId, true },
             std::tuple { specHorizontalZoomParameterId, true },
             std::tuple { specVerticalZoomParameterId, true },
             std::tuple { specSplitViewParameterId, false } })
        addBool(layout, id, defaultValue);

    addChoice(layout, specMonitorModeParameterId, makeChoices(ana::spec::monitorModeLabels), 0);

    for (const auto* id : std::array {
             specFirstGraphTypeParameterId,
             specSecondGraphTypeParameterId })
        addChoice(layout, id, juce::StringArray { "AVG", "MAX" }, 0);

    for (const auto& [id, defaultIndex] : std::array {
             std::tuple { specFirstGraphColourParameterId, ana::ui::defaultFirstGraphColourIndex },
             std::tuple { specSecondGraphColourParameterId, ana::ui::defaultSecondGraphColourIndex } })
        addChoice(layout, id, ana::ui::graphColourNames(), defaultIndex);

    addInt(layout, specGraphOpacityParameterId, 1, 100, 50);
    addFloat(layout, specSlopeParameterId,
        { ana::spec::minimumSlopeDecibelsPerOctave, ana::spec::maximumSlopeDecibelsPerOctave, ana::spec::slopeStepDecibelsPerOctave },
        ana::spec::defaultSlopeDecibelsPerOctave);

    addFloat(layout, specLowParameterId, frequencyRange, ana::frequency_scale::minimumHz);
    addFloat(layout, specHighParameterId, frequencyRange, ana::frequency_scale::maximumHz);
    addFloat(layout, specRangeLowParameterId,
        { ana::spec::minimumDisplayDecibels, ana::spec::maximumDisplayDecibels - ana::spec::minimumDisplaySpanDecibels, ana::spec::displayRangeStepDecibels }, ana::spec::defaultDisplayLowDecibels);
    addFloat(layout, specRangeHighParameterId,
        { ana::spec::minimumDisplayDecibels + ana::spec::minimumDisplaySpanDecibels, ana::spec::maximumDisplayDecibels, ana::spec::displayRangeStepDecibels }, ana::spec::defaultDisplayHighDecibels);

    addChoice(layout, corrFftSizeParameterId,
        fftSizeChoices, static_cast<int>(ana::fft::StereoFftStream::defaultFftSizeIndex));

    addFloat(layout, corrFftOverlapParameterId, overlapRange, ana::fft::StereoFftStream::defaultOverlap, percentText);
    addFloat(layout, corrSmoothingParameterId, smoothingRange, ana::spectrum_processing::defaultSmoothingPercent);
    addChoice(layout, corrFrequencyScaleParameterId, frequencyScales, ana::frequency_scale::defaultScaleIndex);
    addFloat(layout, corrAverageTimeParameterId,
        averagingRange, ana::spectrum_processing::defaultAveragingTimeMilliseconds);

    for (const auto& [id, defaultValue] : std::array {
             std::tuple { corrFilledDisplayParameterId, true },
             std::tuple { corrFirstGraphParameterId, true },
             std::tuple { corrSecondGraphParameterId, false },
             std::tuple { corrClearOnPlayParameterId, false },
             std::tuple { corrResetClickParameterId, true },
             std::tuple { corrHorizontalReadoutsParameterId, true },
             std::tuple { corrVerticalReadoutsParameterId, true },
             std::tuple { corrCursorNotesParameterId, true },
             std::tuple { corrCursorReadoutParameterId, true },
             std::tuple { corrCursorVerticalReadoutParameterId, true },
             std::tuple { corrHorizontalZoomParameterId, true },
             std::tuple { corrVerticalZoomParameterId, true } })
        addBool(layout, id, defaultValue);

    addChoice(layout, corrFirstGraphTypeParameterId, juce::StringArray { "AVG", "MIN" }, 0);
    addChoice(layout, corrSecondGraphTypeParameterId, juce::StringArray { "AVG", "MIN" }, 1);

    for (const auto& [id, defaultIndex] : std::array {
             std::tuple { corrFirstGraphColourParameterId, ana::ui::defaultFirstGraphColourIndex },
             std::tuple { corrSecondGraphColourParameterId, ana::ui::defaultSecondGraphColourIndex } })
        addChoice(layout, id, ana::ui::graphColourNames(), defaultIndex);

    addInt(layout, corrGraphOpacityParameterId, 1, 100, 50);
    addChoice(layout, corrModeParameterId,
        juce::StringArray { "PHASE", "FREQ", "SIGNED" }, ana::corr::CorrProcessor::defaultModeIndex);
    addFloat(layout, corrLowParameterId, frequencyRange, ana::frequency_scale::minimumHz);
    addFloat(layout, corrHighParameterId, frequencyRange, ana::frequency_scale::maximumHz);
    addFloat(layout, corrRangeLowParameterId,
        { ana::corr::minimumCoefficient, ana::corr::maximumCoefficient, ana::corr::coefficientStep }, ana::corr::defaultLowCoefficient);
    addFloat(layout, corrRangeHighParameterId,
        { ana::corr::minimumCoefficient, ana::corr::maximumCoefficient, ana::corr::coefficientStep }, ana::corr::defaultHighCoefficient);

    addFloat(layout, lvlsPeakRangeHighParameterId, levelRange, ana::lvls::defaultDisplayHighDecibels);
    addFloat(layout, lvlsPeakRangeLowParameterId, levelRange, ana::lvls::defaultDisplayLowDecibels);
    addFloat(layout, lvlsLoudnessRangeHighParameterId, levelRange, ana::lvls::defaultDisplayHighDecibels);
    addFloat(layout, lvlsLoudnessRangeLowParameterId, levelRange, ana::lvls::defaultDisplayLowDecibels);
    addFloat(layout, lvlsRmsWindowMsParameterId,
        { ana::lvls::minimumRmsWindowMilliseconds, ana::lvls::maximumRmsWindowMilliseconds, ana::lvls::rmsWindowStepMilliseconds },
        ana::lvls::defaultRmsWindowMilliseconds);

    addFloat(layout, lvlsReadoutIntervalMsParameterId,
        { ana::lvls::minimumReadoutIntervalMilliseconds, ana::lvls::maximumReadoutIntervalMilliseconds, ana::lvls::readoutIntervalStepMilliseconds },
        ana::lvls::defaultReadoutIntervalMilliseconds);

    addFloat(layout, lvlsPeakHoldMsParameterId,
        { ana::lvls::minimumPeakHoldMilliseconds, ana::lvls::maximumPeakHoldMilliseconds, ana::lvls::peakHoldStepMilliseconds },
        ana::lvls::defaultPeakHoldMilliseconds);

    addBool(layout, lvlsClearOnPlayParameterId, false);
    addBool(layout, lvlsResetClickParameterId, true);

    for (const auto* id : std::array {
             lvlsPeakRmsVisibleParameterId,
             lvlsLoudnessVisibleParameterId,
             lvlsMetricsVisibleParameterId })
        addBool(layout, id, true);

    for (const auto& [id, defaultValue] : std::array {
             std::tuple { lvlsPeakModeParameterId, true },
             std::tuple { lvlsMidSideModeParameterId, false } })
        addBool(layout, id, defaultValue);

    const juce::StringArray scopChannelModes { "LEFT", "RIGHT", "MID", "SIDE", "LR", "MS", "ST" };
    for (size_t bandIndex = 0; bandIndex < scopChannelModeParameterIds.size(); ++bandIndex)
    {
        addChoice(layout, scopChannelModeParameterIds[bandIndex],
            scopChannelModes, static_cast<int>(ana::scop::defaultChannelMode));

        addFloat(layout, scopVerticalZoomParameterIds[bandIndex],
            { ana::scop::minimumVerticalZoomDecibels, ana::scop::maximumVerticalZoomDecibels, ana::scop::verticalZoomStepDecibels },
            ana::scop::defaultVerticalZoomDecibels,
            [] (const float value, int) { return juce::String::formatted( "%+.1f", std::abs(value) < 0.05f ? 0.0f : value); });

        addBool(layout, scopNormalizeParameterIds[bandIndex], ana::scop::defaultBandNormalized);

        for (const auto& [id, defaultValue] : std::array {
                 std::tuple { scopRangeStartParameterIds[bandIndex], 0.0f },
                 std::tuple { scopRangeEndParameterIds[bandIndex], 1.0f } })
            addFloat(layout, id, { 0.0f, 1.0f, 0.001f }, defaultValue);
    }

    addInt(layout, crossoverCountParameterId,
        0,
        static_cast<int>(ana::dsp::ScopCrossover::numCrossovers),
        static_cast<int>(ana::dsp::ScopCrossover::numCrossovers));

    constexpr auto& defaults = ana::dsp::ScopCrossover::defaultFrequencies;

    for (size_t index = 0; index < defaults.size(); ++index)
    {
        addFloat(layout, crossoverParameterIds[index],
            { ana::frequency_scale::minimumHz, ana::frequency_scale::maximumHz, 0.1f },
            static_cast<float>(defaults[index]),
            [] (const float value, int) { return juce::String::formatted("%07.1f", std::max(0.0, double(value))); });
    }

    addBool(layout, scopLinkedNormalizeParameterId, false);
    addFloat(layout, scopSlopeParameterId,
        { ana::scop::minimumSlopeDecibelsPerOctave, ana::scop::maximumSlopeDecibelsPerOctave, ana::scop::slopeStepDecibelsPerOctave },
        ana::scop::defaultSlopeDecibelsPerOctave);

    addChoice(layout, displayChoiceParameterId, juce::StringArray { "FREQ", "CORR", "MAP", "LVLS", "SCOP" }, 0);

    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { compensationParameterId, 1 },
        ana::submodules::parameterName(compensationParameterId),
        juce::NormalisableRange<float> { -96.0f, 96.0f, 0.01f }, 0.0f));

    // Snapshot gains have fixed host IDs; append without shifting existing indices.
    for (int index = 0; index < 64; ++index)
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { "snapshot_gain_" + juce::String(index + 1), 1 },
            ana::spec::defaultSnapshotName(static_cast<size_t>(index)) + " GAIN",
            juce::NormalisableRange<float> { -48.0f, 48.0f, 0.01f }, 0.0f));
    auto result=layout.release();
    for(const auto* id:{scopEqualHeightParameterId,scopOverallFullParameterId,scopClearParameterId})
        result.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID {id,1},ana::submodules::parameterName(id),false));
    // Keep existing parameter indices unchanged: OVERALL MONITOR is independent
    // of band 1's mode and is used only for the Overall Full display.
    addChoice(result, scopOverallMonitorParameterId,
        scopChannelModes, static_cast<int>(ana::scop::defaultChannelMode));
    addChoice(result, lvlsLoudnessChannelParameterId, juce::StringArray { "ST", "M", "S" }, 0);
    addChoice(result, lvlsStereoInputParameterId, juce::StringArray { "LR", "L", "R" }, 0);
    // Appended last: a parameter must not shift the ones that hosts already know.
    addBool(result, specFirstGraphAofParameterId, false);
    animation::addAnimationParameterLayout(result);
    for (int mode = 0; mode < 3; ++mode)
    {
        const auto* id = ana::submodules::selectedId(corrAntiAliasParameterId, false, mode);
        addBool(result, id, true);
    }
    return result;
}

}
