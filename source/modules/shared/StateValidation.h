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
    if (!value) return std::nullopt;
    return static_cast<float>(juce::jlimit(double(range.start), double(range.end), *value));
}

// Restore current parameter IDs independently. Invalid or unknown records
// cannot prevent other values from being loaded into the live APVTS.
inline bool prepareParameterState(juce::ValueTree& candidate,
                                  const juce::AudioProcessorValueTreeState& parameters)
{
    if (!candidate.hasType(parameters.state.getType())) return false;

    juce::HashMap<juce::String, bool> received;
    for (int index = candidate.getNumChildren(); --index >= 0;)
    {
        auto child = candidate.getChild(index);
        const auto id = child.getProperty("id").toString();
        const auto* parameter = child.hasType("PARAM") ? parameters.getParameter(id) : nullptr;
        const auto value = parameter != nullptr ? readSavedParameterValue(child, *parameter) : std::nullopt;
        if (!value || received.contains(id))
        {
            candidate.removeChild(index, nullptr);
            continue;
        }
        received.set(id, true);
        child.setProperty("value", *value, nullptr);
    }
    return true;
}

inline juce::ValueTree readParameterState(const void* data, const int size,
                                          const juce::AudioProcessorValueTreeState& parameters)
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data, size);
    if (xml == nullptr) return {};
    auto state = juce::ValueTree::fromXml(*xml);
    return prepareParameterState(state, parameters) ? state : juce::ValueTree {};
}

inline juce::ValueTree copyParameterState(const juce::AudioProcessorValueTreeState& parameters)
{
    return const_cast<juce::AudioProcessorValueTreeState&>(parameters).copyState();
}

inline void writeState(const juce::ValueTree& state, juce::MemoryBlock& destination)
{
    if (const auto xml = state.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, destination);
}
}
