#pragma once

#include <JuceHeader.h>

#include <cmath>
#include <limits>
#include <optional>

namespace ava::modules::state
{
template <typename Order>
inline bool isPermutation(const Order& order, const int count) noexcept
{
    if (count < 0 || static_cast<int>(order.size()) < count) return false;
    for (int index = 0; index < count; ++index)
    {
        const auto value = static_cast<int>(order[static_cast<size_t>(index)]);
        if (!juce::isPositiveAndBelow(value, count)) return false;
        for (int previous = 0; previous < index; ++previous)
            if (order[static_cast<size_t>(previous)] == order[static_cast<size_t>(index)]) return false;
    }
    return true;
}

inline std::optional<double> parseExactFiniteNumber(const juce::var& value)
{
    const auto valueText = value.toString();

    if (valueText.isEmpty())
        return std::nullopt;

    auto index = 0;

    if (valueText[index] == '-')
    {
        if (++index >= valueText.length())
            return std::nullopt;
    }

    const auto integerStart = index;

    while (index < valueText.length() && valueText[index] >= '0' && valueText[index] <= '9')
        ++index;

    if (index == integerStart)
        return std::nullopt;

    if (index - integerStart > 1 && valueText[integerStart] == '0')
        return std::nullopt;

    if (index < valueText.length() && valueText[index] == '.')
    {
        const auto fractionStart = ++index;

        while (index < valueText.length() && valueText[index] >= '0' && valueText[index] <= '9')
            ++index;

        if (index == fractionStart)
            return std::nullopt;
    }

    if (index < valueText.length() && (valueText[index] == 'e' || valueText[index] == 'E'))
    {
        ++index;

        if (index < valueText.length() && (valueText[index] == '+' || valueText[index] == '-'))
            ++index;

        const auto exponentStart = index;

        while (index < valueText.length() && valueText[index] >= '0' && valueText[index] <= '9')
            ++index;

        if (index == exponentStart)
            return std::nullopt;
    }

    if (index != valueText.length())
        return std::nullopt;

    // Syntax has already been checked in full. JUCE parses with the C locale,
    // independent of the host's decimal separator.
    const auto parsedValue = valueText.getDoubleValue();

    if (! std::isfinite(parsedValue))
        return std::nullopt;

    return parsedValue;
}

inline std::optional<float> readParameterPlainValue(const juce::ValueTree& state,
                                                    const juce::String& parameterId)
{
    for (int childIndex = 0; childIndex < state.getNumChildren(); ++childIndex)
    {
        const auto child = state.getChild(childIndex);

        if (! child.hasType("PARAM") || child.getProperty("id").toString() != parameterId)
            continue;

        const auto value = parseExactFiniteNumber(child.getProperty("value"));

        if (! value.has_value()
            || std::abs(*value) > static_cast<double>(std::numeric_limits<float>::max()))
            return std::nullopt;

        return static_cast<float>(*value);
    }

    return std::nullopt;
}

inline std::optional<float> readSavedParameterValue(const juce::ValueTree& child,
                                                   const juce::RangedAudioParameter& parameter)
{
    if (child.getNumChildren() != 0) return std::nullopt;
    const auto value = parseExactFiniteNumber(child.getProperty("value"));
    const auto& range = parameter.getNormalisableRange();
    if (!value || *value < double(range.start) - 1.0e-5 || *value > double(range.end) + 1.0e-5)
        return std::nullopt;
    return static_cast<float>(*value);
}

// JUCE applies the recognized IDs and supplies the live values for absent IDs.
inline bool hasValidParameterState(const juce::ValueTree& candidate,
                                   const juce::AudioProcessorValueTreeState& parameters)
{
    if (!candidate.hasType(parameters.state.getType())) return false;

    juce::HashMap<juce::String, bool> received;
    for (const auto child : candidate)
    {
        if (!child.hasType("PARAM")) return false;

        const auto id = child.getProperty("id").toString();
        if (id.isEmpty()) return false;

        const auto* parameter = parameters.getParameter(id);
        if (parameter == nullptr) continue;

        if (received.contains(id) || !readSavedParameterValue(child, *parameter))
            return false;

        received.set(id, true);
    }
    return true;
}
}
