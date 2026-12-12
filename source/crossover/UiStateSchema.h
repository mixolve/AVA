#pragma once

#include "Splitter.h"
#include "../modules/gn/Order.h"
#include "../modules/shared/StateValidation.h"

#include <JuceHeader.h>

#include <limits>
#include <optional>

namespace crossover_ui
{
inline juce::String makeStatePropertyName(const juce::String& moduleKey, const juce::String& property)
{
    return "ava.crossover." + moduleKey + "." + property;
}

inline juce::Identifier makeStatePropertyId(const juce::String& moduleKey, const juce::String& property)
{
    return juce::Identifier { makeStatePropertyName(moduleKey, property) };
}

inline bool hasExactIntegerValue(const juce::var& value, const int minimum, const int maximum)
{
    const auto text = value.toString();
    const auto parsed = text.getIntValue();
    return text == juce::String(parsed) && parsed >= minimum && parsed <= maximum;
}

inline bool hasExactBooleanValue(const juce::var& value)
{
    const auto text = value.toString();
    return text == "0" || text == "1";
}

inline std::optional<bool> validateStateProperty(const juce::ValueTree& state,
                                                 const juce::Identifier& property,
                                                 const juce::String& moduleKey)
{
    for (const auto* name : { "auto_solo_enabled", "manual_solo_inclusive", "has_ui_state" })
    {
        const auto id = makeStatePropertyId(moduleKey, name);
        if (property == id)
            return hasExactBooleanValue(state.getProperty(id));
    }

    const auto visibleRangeId = makeStatePropertyId(moduleKey, "visible_band_index");
    if (property == visibleRangeId)
        return hasExactIntegerValue(state.getProperty(visibleRangeId),
                                    0,
                                    static_cast<int>(ava::crossover::Splitter::numRanges - 1));

    const auto pageScrollId = makeStatePropertyId(moduleKey, "page_scroll_y");
    if (property == pageScrollId)
        return hasExactIntegerValue(state.getProperty(pageScrollId), 0, std::numeric_limits<int>::max());

    for (size_t rangeIndex = 0; rangeIndex < ava::crossover::Splitter::numRanges; ++rangeIndex)
    {
        const auto manualSoloId = makeStatePropertyId(
            moduleKey, "manual_solo." + juce::String(static_cast<int>(rangeIndex)));

        if (property == manualSoloId)
            return hasExactBooleanValue(state.getProperty(manualSoloId));
    }

    if (moduleKey == "chain") {
        for(size_t range=0;range<ava::crossover::Splitter::numRanges;++range) {
            if(property==ava::modules::chain::gain::stateKey(range)) {
                auto order=ava::modules::chain::gain::defaultOrder;
                return ava::modules::chain::gain::parse(state.getProperty(property).toString(),order);
            }
        }
    }

    return std::nullopt;
}

inline bool hasValidStateProperties(const juce::ValueTree& state, const juce::String& moduleKey)
{
    for (int propertyIndex = 0; propertyIndex < state.getNumProperties(); ++propertyIndex)
    {
        const auto property = state.getPropertyName(propertyIndex);

        if (!validateStateProperty(state, property, moduleKey).value_or(true))
            return false;
    }

    return true;
}
}
