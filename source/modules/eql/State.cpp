#include "Processor.h"
#include "PresetStorage.h"
#include "StateValidation.h"
#include "../shared/StateValidation.h"

namespace eql_state
{
bool isValidModuleState(const juce::ValueTree& state,
                    juce::AudioProcessorValueTreeState& parameters)
{
    if (! ava::modules::state::hasValidParameterState(state, parameters))
        return false;

    if (state.hasProperty(EqlModuleProcessor::activeFilterCountStateKey))
    {
        const auto countText = state.getProperty(EqlModuleProcessor::activeFilterCountStateKey).toString();
        const auto count = countText.getIntValue();
        if (countText != juce::String(count) || count < 0 || count > EqlModuleProcessor::maxFilterCount)
            return false;
    }

    if (state.hasProperty(EqlModuleProcessor::filterPresetSelectedStateKey))
    {
        const auto selectedPreset = state.getProperty(EqlModuleProcessor::filterPresetSelectedStateKey).toString();

        if (selectedPreset.isEmpty() || selectedPreset != selectedPreset.trim())
            return false;
    }

    return true;
}
}

bool EqlModuleProcessor::restoreState(juce::ValueTree restoredState, const bool resolvePreset) noexcept
{
    if (! eql_state::isValidModuleState(restoredState, parameters))
        return false;

    const auto restoredFilterCount = static_cast<int>(restoredState.getProperty(activeFilterCountStateKey, getActiveFilterCount()));
    const ModelEdit edit(*this);
    parameters.replaceState(restoredState);
    setActiveFilterCount(restoredFilterCount);
    restoreGainsRequested.store(true, std::memory_order_release);
    resetRequested.store(true, std::memory_order_release);
    markEqlFiltersDirty();

    if (resolvePreset)
    {
        const auto catalog = loadFilterPresetsXml();
        resolveFilterPresetSelection(catalog.get());
    }
    return true;
}
