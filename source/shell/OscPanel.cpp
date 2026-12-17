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
    enableControl->setBottomIndicatorsVisible(false, false);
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
        control->setBottomIndicatorsVisible(false, false);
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
    auto input = makePortControl("INPORT", true, OscSettings::defaultInputPort);
    auto output = makePortControl("OUTPORT", false, OscSettings::defaultOutputPort);
    inputPortControl = input.get();
    outputPortControl = output.get();
    inputPortControl->setName("IN-PORT");
    outputPortControl->setName("OUT-PORT");

    outputHostControl = std::make_unique<TextControl>("HOST&PORTS", OscSettings().outputHost);
    outputHostControl->setName("HOST");
    outputHostControl->getProperties().set("unitWideDockControl", true);
    outputHostControl->getProperties().set("sharedValueTitle", true);
    outputHostControl->getProperties().set("footerValue", true);
    outputHostControl->getProperties().set("layoutCellSpan", 5);
    outputHostControl->setBottomValue(std::move(input));
    outputHostControl->setSecondBottomValue(std::move(output));
    outputHostControl->setFittedText();
    outputHostControl->setBottomIndicatorsVisible(false, false);
    outputHostControl->onValueChanged = [this](const juce::String& text)
    {
        const auto host = text.trim();
        if (host.isEmpty() || host.length() > 253) return false;
        auto settings = actions.getSettings();
        settings.outputHost = host;
        return actions.setSettings(settings);
    };
    addAndMakeVisible(*outputHostControl);
    refresh();
}

std::array<juce::Component*, 2> OscPanel::getControls() const noexcept
{
    return { enableControl.get(), outputHostControl.get() };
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
            if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText() == label)
                return;
    field.setBottomActions({{label, {}, {}, -1, true}});
}
