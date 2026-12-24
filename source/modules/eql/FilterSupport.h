#pragma once

#include "Processor.h"
#include "../shared/ParameterFormatting.h"

inline constexpr double filterPhaseDegreesPerDb = 7.5;

inline constexpr auto minimumBiquadQ = 0.025f;
inline constexpr auto maximumBiquadQ = 40.0f;
inline constexpr auto minimumBellBandwidth = 0.01f;
inline constexpr auto maximumBellBandwidth = 8.0f;
inline constexpr auto minimumVisibleFilterFrequency = 20.0f;
inline constexpr auto maximumVisibleFilterFrequency = 30000.0f;
inline constexpr auto maximumLowCutFrequency = 20000.0f;
inline constexpr auto minimumDesignFilterFrequency = 2.0;
inline constexpr auto highFrequencyExtensionStart = 20000.0;
inline constexpr auto lowFrequencyExtensionEnd = 25.0;
inline constexpr auto defaultFilterFrequencyHz = 632.46f;
inline constexpr auto defaultFilterBandwidthOctaves = 1.0f;
inline constexpr auto defaultFilterSlopeDbPerOct = EqlModuleProcessor::fixedSlopeDbPerOct;
inline constexpr auto nyquistSafetyFactor = 0.98;
inline constexpr auto flatTiltStageCount = 16;
inline const juce::StringArray filterTypeChoices { "LCT", "LSH", "BEL", "FTL", "HSH", "HCT", "VOL" };

struct FilterControlAvailability
{
    bool phase = true;
    bool order = true;
    bool frequency = true;
    bool bandwidth = true;
    bool gain = true;
};

inline FilterControlAvailability getFilterControlAvailability(const EqlModuleProcessor::FilterType type,
                                                              const int orderChoice) noexcept
{
    using Type = EqlModuleProcessor::FilterType;
    const auto volume = type == Type::volume;
    const auto cut = type == Type::lowCut || type == Type::highCut;
    return { ! volume && ! cut, ! volume && type != Type::tilt, ! volume,
             type == Type::bell && orderChoice != 0, ! cut };
}

inline ava::modules::parameters::NumericPresentation gainPresentation(bool degrees)
{
    return degrees ? ava::modules::parameters::NumericPresentation { filterPhaseDegreesPerDb, {-180.0, 180.0} }
                   : ava::modules::parameters::NumericPresentation {};
}

inline ava::modules::parameters::NumericPresentation frequencyPresentation(EqlModuleProcessor::FilterType type)
{
    return {1.0, {minimumVisibleFilterFrequency,
        type == EqlModuleProcessor::FilterType::lowCut ? maximumLowCutFrequency : maximumVisibleFilterFrequency}};
}
struct FilterParameterDomain {
    enum Kind { none, frequency, gain } kind = none;
    const EqlModuleProcessor* model = nullptr;
    bool isEditing() const noexcept { return model != nullptr && model->isModelEditInProgress(); }
    const std::atomic<float>* type = nullptr;
    const std::atomic<float>* order = nullptr;
    const std::atomic<float>* phase = nullptr;
    ava::modules::parameters::NumericPresentation presentation() const noexcept {
        if (kind == none || type == nullptr) return {};
        const auto filterType = EqlModuleProcessor::filterTypeFromChoiceIndex(juce::roundToInt(type->load()));
        if (kind == frequency) return frequencyPresentation(filterType);
        const auto degrees = phase != nullptr && phase->load() >= 0.5f
            && getFilterControlAvailability(filterType, order != nullptr ? juce::roundToInt(order->load()) : 2).phase;
        return degrees ? gainPresentation(true) : ava::modules::parameters::NumericPresentation {1.0, {-48.0, 48.0}};
    }
};

struct ShelfSlopeBlend
{
    int lowerOrder = 1;
    int upperOrder = 1;
    double blend = 0.0;
};

juce::String formatDecibelValue(float value);
juce::String formatFrequencyValue(float value);
juce::String formatBandwidthValue(float value);
juce::String makeFilterParameterId(const char* suffix, int filterIndex);
juce::StringArray getOrderDisplayChoicesForType(EqlModuleProcessor::FilterType type) noexcept;
int clampActiveFilterCount(int filterCount);

bool isShelfFilterType(EqlModuleProcessor::FilterType type) noexcept;
bool isCutFilterType(EqlModuleProcessor::FilterType type) noexcept;
bool isTiltFilterType(EqlModuleProcessor::FilterType type) noexcept;
bool isVolumeFilterType(EqlModuleProcessor::FilterType type) noexcept;
ShelfSlopeBlend mapBellSlopeToBlend(double slope) noexcept;
ShelfSlopeBlend mapShelfSlopeToBlend(double slope) noexcept;
ShelfSlopeBlend mapCutSlopeToBlend(EqlModuleProcessor::FilterType type, double slope) noexcept;

// Coefficients come as b0, b1, b2, a0, a1, a2.
template <typename Section, typename Coefficients>
void setNormalisedSection(Section& section, const Coefficients& coefficients) noexcept
{
    const auto a0 = std::max(1.0e-12, static_cast<double>(coefficients[3]));
    section.b = { static_cast<double>(coefficients[0]) / a0,
                  static_cast<double>(coefficients[1]) / a0,
                  static_cast<double>(coefficients[2]) / a0 };
    section.a = { static_cast<double>(coefficients[4]) / a0,
                  static_cast<double>(coefficients[5]) / a0 };
}

template <typename Cascade>
void clearUnusedSections(Cascade& filter) noexcept
{
    for (auto index = static_cast<size_t>(filter.stageCount); index < filter.sections.size(); ++index)
        filter.sections[index].setIdentity();
}

template <typename Cascade>
void scaleCascade(Cascade& filter, const double gain) noexcept
{
    for (auto& coefficient : filter.sections[0].b)
        coefficient *= gain;
}

double computeButterworthStageQ(int biquadStageIndex, int order) noexcept;
double computeDesignFrequency(double displayedFrequency, double sampleRate) noexcept;
double mapBandwidthToShelfShape(double octaveBandwidth) noexcept;
