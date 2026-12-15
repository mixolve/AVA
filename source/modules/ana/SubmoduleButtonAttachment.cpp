#include "SubmoduleButtonAttachment.h"
#include "Controls.h"
#include "Processor.h"

AnaSubmoduleButtonAttachment::AnaSubmoduleButtonAttachment(
    juce::AudioProcessorValueTreeState& stateIn, const juce::String& id, juce::Button& buttonIn, bool fixed)
    : state(stateIn), sourceId(id), button(buttonIn), fixedBinding(fixed)
{
    refreshBinding();
    button.addMouseListener(this, false);
    if (!fixedBinding) startTimerHz(10);
}

AnaSubmoduleButtonAttachment::~AnaSubmoduleButtonAttachment()
{
    stopTimer();
    button.removeMouseListener(this);
}

void AnaSubmoduleButtonAttachment::refreshBinding()
{
    const auto id = fixedBinding ? sourceId : juce::String(ava::modules::ana_module::resolveParameterId(state, sourceId.toRawUTF8()));
    if (boundId == id)
        return;
    attachment.reset();
    boundId = id;
    button.getProperties().set("sourceParameterId", sourceId);
    button.getProperties().set("oscParameterId", id);
    if(auto* control=dynamic_cast<AnaControlButton*>(&button)) control->setSlotIndicatorVisible(false);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(state, id, button);
}
