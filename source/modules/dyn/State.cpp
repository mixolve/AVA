#include "Processor.h"
#include "../shared/StateValidation.h"

#include "../../crossover/UiStateSchema.h"

void DynModuleProcessor::getStateInformation(juce::MemoryBlock& destData) const
{
    auto state = const_cast<juce::AudioProcessorValueTreeState&>(valueTreeState).copyState();
    if (auto stateXml = state.createXml())
        juce::AudioProcessor::copyXmlToBinary(*stateXml, destData);
}

bool DynModuleProcessor::setStateInformation(const void* data, const int sizeInBytes)
{
    auto xmlState = juce::AudioProcessor::getXmlFromBinary(data, sizeInBytes);

    if (xmlState == nullptr)
        return false;

    auto restoredState = juce::ValueTree::fromXml(*xmlState);

    if (!ava::modules::state::prepareParameterState(restoredState, valueTreeState)) return false;
    crossover_ui::removeInvalidStateProperties(restoredState, "dyn");

    setParameterListenersEnabled(false);
    valueTreeState.replaceState(restoredState);
    setParameterListenersEnabled(true);
    markParametersDirty();
    syncParameters(true);
    return true;
}
