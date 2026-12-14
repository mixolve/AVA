#include "FilterSupport.h"

#include <array>
#include <cmath>
#include <limits>

namespace
{
constexpr std::array<float, 6> orderSlopeDbPerOctValues
{
    6.0f,
    12.0f,
    24.0f,
    48.0f,
    96.0f,
    96.1f
};
}

juce::StringArray EqlModuleProcessor::getFilterOrderChoices() noexcept
{
    return { "01", "02", "04", "08", "16", "++" };
}

float EqlModuleProcessor::getSlopeDbPerOctForOrderChoice(const int choiceIndex) noexcept
{
    if (! juce::isPositiveAndBelow(choiceIndex, static_cast<int>(orderSlopeDbPerOctValues.size())))
        return fixedSlopeDbPerOct;

    return orderSlopeDbPerOctValues[static_cast<size_t>(choiceIndex)];
}

int EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(const float slope) noexcept
{
    if (! std::isfinite(slope))
        return juce::jlimit(0, static_cast<int>(orderSlopeDbPerOctValues.size()) - 1, 3);

    if (slope > 96.0f)
        return static_cast<int>(orderSlopeDbPerOctValues.size()) - 1;

    auto bestIndex = 0;
    auto bestDistance = std::numeric_limits<float>::max();

    for (int index = 0; index < static_cast<int>(orderSlopeDbPerOctValues.size()) - 1; ++index)
    {
        const auto distance = std::abs(orderSlopeDbPerOctValues[static_cast<size_t>(index)] - slope);

        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestIndex = index;
        }
    }

    return bestIndex;
}

juce::String EqlModuleProcessor::getFilterTypeParamId(const int filterIndex)
{
    return "filter-" + juce::String(filterIndex + 1) + "_type";
}

juce::String EqlModuleProcessor::getFilterPhaseParamId(const int filterIndex)
{
    return "filter-" + juce::String(filterIndex + 1) + "_phase";
}

juce::String EqlModuleProcessor::getFilterFrequencyParamId(const int filterIndex)
{
    return makeFilterParameterId("freq", filterIndex);
}

juce::String EqlModuleProcessor::getFilterBandwidthParamId(const int filterIndex)
{
    return makeFilterParameterId("bw", filterIndex);
}

juce::String EqlModuleProcessor::getFilterOrderParamId(const int filterIndex)
{
    return makeFilterParameterId("order", filterIndex);
}

juce::String EqlModuleProcessor::getFilterGainParamId(const int filterIndex)
{
    return makeFilterParameterId("gain", filterIndex);
}

juce::String EqlModuleProcessor::getFilterBypassParamId(const int filterIndex)
{
    return makeFilterParameterId("bp", filterIndex);
}

juce::String EqlModuleProcessor::getFilterHeaderText(const int filterIndex, const int displayPosition) const noexcept
{
    if (displayPosition < 0 || ! juce::isPositiveAndBelow(filterIndex, static_cast<int>(filterTypeParams.size())))
        return {};

    const auto ordinal = juce::String::formatted("%02d", displayPosition + 1);
    const auto filterArrayIndex = static_cast<size_t>(filterIndex);
    const auto filterType = getFilterTypeForSection(filterArrayIndex);
    const auto phaseEnabled = filterPhaseParams[filterArrayIndex] != nullptr
        && filterPhaseParams[filterArrayIndex]->load(std::memory_order_relaxed) >= 0.5f
        && !isCutFilterType(filterType) && !isVolumeFilterType(filterType);
    const auto frequency = filterFrequencyParams[filterArrayIndex] != nullptr
        ? filterFrequencyParams[filterArrayIndex]->load(std::memory_order_relaxed)
        : defaultFilterFrequencyHz;

    if (filterType == FilterType::volume) {
        const auto gain = filterGainParams[filterArrayIndex] != nullptr
            ? filterGainParams[filterArrayIndex]->load(std::memory_order_relaxed) : 0.0f;
        return ordinal + " VOL\n" + juce::String::formatted("%+.2f", double(gain)) + " ";
    }
    return ordinal + (phaseEnabled ? "E " : "F ") + filterTypeDisplayPrefix(filterType)
        + "\n" + juce::String::formatted("%05d", static_cast<int>(std::lround(frequency))) + " ";
}

juce::StringArray getOrderDisplayChoicesForType(const EqlModuleProcessor::FilterType type) noexcept
{
    if (type == EqlModuleProcessor::FilterType::bell)
        return { "OFF", "02", "04", "08", "16", "++" };

    if (type == EqlModuleProcessor::FilterType::volume)
        return { "OFF", "OFF", "OFF", "OFF", "OFF", "OFF" };

    return { "01", "02", "04", "08", "16", "++" };
}

EqlModuleProcessor::FilterType EqlModuleProcessor::filterTypeFromChoiceIndex(const int choiceIndex) noexcept
{
    switch (choiceIndex)
    {
        case 0: return FilterType::lowCut;
        case 1: return FilterType::lowShelf;
        case 2: return FilterType::bell;
        case 3: return FilterType::tilt;
        case 4: return FilterType::highShelf;
        case 5: return FilterType::highCut;
        case 6: return FilterType::volume;
        default: return FilterType::bell;
    }
}

int EqlModuleProcessor::choiceIndexFromFilterType(const FilterType type) noexcept
{
    switch (type)
    {
        case FilterType::lowCut: return 0;
        case FilterType::lowShelf: return 1;
        case FilterType::bell: return 2;
        case FilterType::tilt: return 3;
        case FilterType::highShelf: return 4;
        case FilterType::highCut: return 5;
        case FilterType::volume: return 6;
        default: return 2;
    }
}

juce::String formatDecibelValue(const float value)
{
    return juce::String::formatted("%.2f dB", static_cast<double>(value));
}

juce::String formatFrequencyValue(const float value)
{
    return juce::String::formatted("%.2f Hz", static_cast<double>(value));
}

juce::String formatBandwidthValue(const float value)
{
    return juce::String::formatted("%.2f oct", static_cast<double>(value));
}

juce::String makeFilterParameterId(const char* suffix, const int filterIndex)
{
    return "filter-" + juce::String(filterIndex + 1) + "_" + suffix;
}

int clampActiveFilterCount(const int filterCount)
{
    return juce::jlimit(1, EqlModuleProcessor::maxFilterCount, filterCount);
}

juce::String filterTypeDisplayPrefix(const EqlModuleProcessor::FilterType type)
{
    switch (type)
    {
        case EqlModuleProcessor::FilterType::lowShelf: return "LSH";
        case EqlModuleProcessor::FilterType::lowCut: return "LCT";
        case EqlModuleProcessor::FilterType::highCut: return "HCT";
        case EqlModuleProcessor::FilterType::highShelf: return "HSH";
        case EqlModuleProcessor::FilterType::tilt: return "FTL";
        case EqlModuleProcessor::FilterType::volume: return "VOL";
        case EqlModuleProcessor::FilterType::bell:
        default: return "BEL";
    }
}
