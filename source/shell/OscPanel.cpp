#include "OscPanel.h"
#include "Style.h"
#include "../crossover/UiSupport.h"

#include <utility>

OscPanel::OscPanel(Actions actionsIn) : actions(std::move(actionsIn))
{
    getProperties().set("emptyEditorBackground",true);
    enableControl = std::make_unique<LocalChoiceControl>("OSC", juce::StringArray { "OFF", "ON" }, 0);
    enableControl->setToggleAppearance(true);
    enableControl->getProperties().set("unitWideDockControl", true);
    enableControl->setBypassIndicatorVisible(false);
    enableControl->onValueChanged = [this]
    {
        auto settings = actions.getSettings();
        settings.enabled = enableControl->getSelectedChoiceIndex() == 1;
        actions.setSettings(settings);
        refresh();
    };
    addAndMakeVisible(*enableControl);

    const auto makePortControl = [this](const juce::String& name, bool input, int defaultPort)
    {
        auto control = std::make_unique<TextControl>(name, juce::String(defaultPort));
        control->setBypassIndicatorVisible(false);
        control->onValueChanged = [this, input](const juce::String& text)
        {
            const auto digits = text.trim();
            if (digits.isEmpty() || digits.length() > 5 || !digits.containsOnly("0123456789")) return false;
            const auto port = digits.getIntValue();
            if (port < 1 || port > 65535) return false;
            auto settings = actions.getSettings();
            if (input) settings.inputPort = port;
            else settings.outputPort = port;
            return actions.setSettings(settings);
        };
        return control;
    };
    inputPortControl = makePortControl("INPORT", true, OscSettings::defaultInputPort);
    outputPortControl = makePortControl("OUTPORT", false, OscSettings::defaultOutputPort);
    inputPortControl->setName("IN-PORT");
    outputPortControl->setName("OUT-PORT");
    addAndMakeVisible(*inputPortControl);
    addAndMakeVisible(*outputPortControl);

    outputHostControl = std::make_unique<TextControl>("HOST", OscSettings().outputHost);
    outputHostControl->setName("HOST");
    outputHostControl->getProperties().set("unitWideDockControl", true);
    outputHostControl->getProperties().set("layoutCellSpan", 5);
    outputHostControl->setFittedText();
    outputHostControl->setBypassIndicatorVisible(false);
    outputHostControl->onValueChanged = [this](const juce::String& text)
    {
        const auto host = text.trim();
        if (host.isEmpty() || host.length() > 253) return false;
        auto settings = actions.getSettings();
        settings.outputHost = host;
        return actions.setSettings(settings);
    };
    addAndMakeVisible(*outputHostControl);
    for (auto* control : getControls())
    {
        control->getProperties().set("tileRows", 2);
        control->getProperties().set("menuOnlyFooter", true);
    }
    refresh();
}

std::array<juce::Component*, 4> OscPanel::getControls() const noexcept
{
    return { enableControl.get(), inputPortControl.get(), outputPortControl.get(), outputHostControl.get() };
}

void OscPanel::refresh()
{
    const auto settings = actions.getSettings();
    enableControl->setSelectedChoiceIndex(settings.enabled ? 1 : 0, false);
    refreshStatusRow(*enableControl);
    if (inputPortControl->getValue() != juce::String(settings.inputPort))
        inputPortControl->setValue(juce::String(settings.inputPort));
    if (outputPortControl->getValue() != juce::String(settings.outputPort))
        outputPortControl->setValue(juce::String(settings.outputPort));
    outputHostControl->setValue(settings.outputHost);
}

void OscPanel::refreshStatusRow(ChoiceField& field) const
{
    const juce::String label = actions.isInputPortBusy() ? "BUSY" : "FREE";
    for (auto* child : field.getChildren())
        if (bool(child->getProperties().getWithDefault("passiveBottomAction", false)))
            if (auto* button = dynamic_cast<juce::Button*>(child))
            {
                if (button->getButtonText() != label) button->setButtonText(label);
                return;
            }
    field.getProperties().set("menuPassiveActions", true); // FREE or BUSY is read in the menu
    field.setBottomActions({{label, {}, {}, -1, true}});
}
