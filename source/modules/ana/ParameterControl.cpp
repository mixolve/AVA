#include "ParameterControl.h"
#include "Theme.h"
#include "Processor.h"

#include <algorithm>
#include <utility>

AnaParameterControl::AnaParameterControl(juce::AudioProcessorValueTreeState& state,
                                   const juce::String& parameterId,
                                   juce::String title,
                                   Formatter formatter)
    : parameterState(state), sourceParameterId(parameterId),
      titleText(std::move(title)), valueFormatter(std::move(formatter)), valueBox(slider), compact(titleText.isEmpty())
{
    slider.onValueChange = [this]
    {
        repaint();

        if (! updatingBinding && onValueChanged)
            onValueChanged();
    };
    valueBox.displayTextProvider = [this]
    { return slider.getTextFromValue(slider.getValue()); };
    valueBox.onInteractionBegin = [this] { refreshBinding(); };
    valueBox.onClick = [this] { activateValue(); };
    addAndMakeVisible(valueBox);
    refreshBinding();
    // Attachments propagate parameter values; this timer only resolves dynamic
    // FREQ/MAP/CORR submodule parameter IDs. No 30 Hz polling is necessary.
    startTimerHz(10);
}

AnaParameterControl::~AnaParameterControl()
{
    stopTimer();
}

void AnaParameterControl::refreshBinding()
{
    if (updatingBinding)
        return;
    const auto id = juce::String(ava::modules::ana_module::resolveParameterId(
        parameterState, sourceParameterId.toRawUTF8()));
    if (boundParameterId == id)
        return;
    const juce::ScopedValueSetter<bool> blockNotifications(updatingBinding, true);
    valueBox.cancelGesture();
    valueBox.hideEditor(true);
    valueBox.setNumericControlEnabled(false);
    attachment.reset();
    boundParameterId = id;
    valueBox.getProperties().set("oscParameterId", id);
    parameter = parameterState.getParameter(id);
    choiceParameter = dynamic_cast<juce::AudioParameterChoice*>(parameter);
    boolParameter = dynamic_cast<juce::AudioParameterBool*>(parameter);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        parameterState, id, slider);
    slider.textFromValueFunction = [this] (const double value)
    {
        return valueFormatter != nullptr ? valueFormatter(value) : juce::String(value);
    };
    valueBox.setNumericControlEnabled(rangeAdjustmentEnabled && supportsRangeAdjustment());
    valueBox.setDiscreteChoiceCount(choiceParameter!=nullptr ? choiceParameter->choices.size() : boolParameter!=nullptr ? 2 : 0);
    valueBox.setIntegerParameter(dynamic_cast<juce::AudioParameterInt*>(parameter) != nullptr);
    repaint();
}

void AnaParameterControl::setRangeAdjustmentEnabled(bool enabled)
{
    rangeAdjustmentEnabled = enabled;
    valueBox.setNumericControlEnabled(enabled && supportsRangeAdjustment());
}

void AnaParameterControl::setCompact(const bool shouldUseCompactLayout)
{
    if (compact == shouldUseCompactLayout)
        return;

    compact = shouldUseCompactLayout;
    resized();
    repaint();
}

void AnaParameterControl::paint(juce::Graphics& graphics)
{
    ava::manual_text::Scope manualText(*this);
    const auto hoverAmount = titleHover.amount(titleHovered);
    AnaControlAppearance style(false, hoverAmount);
    style.paint(graphics,titleBounds);
    graphics.setFont(ana::ui::makeFont());
    graphics.setColour(style.contentColour());
    ana::ui::drawScrollableText(graphics, ana_uppercaseText(titleText),
        titleBounds.reduced(ana::ui::textPadding, 1), ana::ui::makeFont(), juce::Justification::centredLeft);

}

void AnaParameterControl::resized()
{
    auto row = getLocalBounds();

    if (! compact)
    {
        const auto availableWidth = std::max(0, row.getWidth() - ana::ui::gap.pixels());
        titleBounds = row.removeFromLeft(availableWidth / 2);
        ana::ui::gap.removeFromLeft(row);
        valueBounds = row;
    }
    else
    {
        titleBounds = {};
        valueBounds = row;
    }
    valueBox.setBounds(valueBounds);
}

void AnaParameterControl::mouseDown(const juce::MouseEvent&)
{
    refreshBinding();
}

void AnaParameterControl::mouseEnter(const juce::MouseEvent& event)
{
    mouseMove(event);
}

void AnaParameterControl::mouseMove(const juce::MouseEvent& event)
{
    const auto hovered = titleBounds.contains(event.getPosition());
    if (titleHovered != hovered)
    {
        titleHovered = hovered;
        titleHover.setHovered(hovered);
        repaint();
    }
}

void AnaParameterControl::activateValue()
{
    refreshBinding();
    if (choiceParameter != nullptr)
        return;
    if (boolParameter != nullptr)
    {
        slider.setValue(slider.getValue() < 0.5 ? 1.0 : 0.0, juce::sendNotificationSync);
    }
    else
    {
        valueBox.showEditor();
    }
}

void AnaParameterControl::mouseExit(const juce::MouseEvent&)
{
    titleHovered = false;
    titleHover.setHovered(false);

    repaint();
}
