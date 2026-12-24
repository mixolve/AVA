#include "Processor.h"
#include "../shared/StateValidation.h"

#include "../../crossover/UiStateSchema.h"

void DynModuleProcessor::getStateInformation(juce::MemoryBlock& destData) const
{
    ava::modules::state::writeState(ava::modules::state::copyParameterState(valueTreeState), destData);
}

bool DynModuleProcessor::setStateInformation(const void* data, const int sizeInBytes)
{
    auto restoredState = ava::modules::state::readParameterState(data, sizeInBytes, valueTreeState);
    if (!restoredState.isValid()) return false;
    crossover_ui::removeInvalidStateProperties(restoredState, "dyn");

    setParameterListenersEnabled(false);
    valueTreeState.replaceState(restoredState);
    setParameterListenersEnabled(true);
    markParametersDirty();
    return true;
}
