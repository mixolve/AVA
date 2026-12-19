#include "Processor.h"
#include "PresetStorage.h"
#include "StateValidation.h"
#include "../shared/StateValidation.h"

bool EqlModuleProcessor::restoreState(juce::ValueTree restoredState, const bool resolvePreset) noexcept
{
    if (!ava::modules::state::prepareParameterState(restoredState, parameters)) return false;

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
