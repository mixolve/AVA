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
    inputPortControl = makePortControl("PORTS", true, OscSettings::defaultInputPort);
    inputPortControl->setName("IN-PORT");
    inputPortControl->getProperties().set("unitWideDockControl", true);
    configureOutputPort(*inputPortControl);
    addAndMakeVisible(*inputPortControl);

    outputHostControl = std::make_unique<TextControl>("HOST", OscSettings().outputHost);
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

std::array<juce::Component*, 3> OscPanel::getControls() const noexcept
{
    return { enableControl.get(), inputPortControl.get(), outputHostControl.get() };
}

void OscPanel::refresh()
{
    const auto settings = actions.getSettings();
    enableControl->setSelectedChoiceIndex(settings.enabled ? 1 : 0, false);
    refreshStatusRow(*enableControl);
    refreshPorts(*inputPortControl);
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

void OscPanel::configureOutputPort(TextControl& parent) const
{
    auto output = std::make_unique<TextControl>("OUTPORT", juce::String(OscSettings::defaultOutputPort));
    output->onValueChanged = [this](const juce::String& text)
    {
        const auto digits = text.trim();
        if (digits.isEmpty() || digits.length() > 5 || !digits.containsOnly("0123456789")) return false;
        const auto port = digits.getIntValue();
        if (port < 1 || port > 65535) return false;
        auto settings = actions.getSettings();
        settings.outputPort = port;
        return actions.setSettings(settings);
    };
    output->getProperties().set("controlHelp", "OUTPORT. Destination UDP port for outgoing OSC.");
    parent.setBottomValue(std::move(output));
    refreshPorts(parent);
}

void OscPanel::refreshPorts(TextControl& parent) const
{
    const auto settings = actions.getSettings();
    if (parent.getValue() != juce::String(settings.inputPort)) parent.setValue(juce::String(settings.inputPort));
    if (auto* output = dynamic_cast<TextControl*>(parent.getBottomValue()))
        if (output->getValue() != juce::String(settings.outputPort)) output->setValue(juce::String(settings.outputPort));
}
