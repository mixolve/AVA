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
    { return interactionEnabled || displayValueWhenDisabled ? slider.getTextFromValue(slider.getValue()) : juce::String("OFF"); };
    valueBox.onInteractionBegin = [this] { refreshBinding(); };
    valueBox.onClick = [this] { activateValue(); };
    valueBox.onResetRequested = [this] { resetToDefault(); };
    valueBox.onChoiceClicked = [this] (int direction)
    {
        refreshBinding();
        const auto count=choiceParameter!=nullptr ? choiceParameter->choices.size() : boolParameter!=nullptr ? 2 : discreteSteps;
        if(!interactionEnabled || count<2 || (choiceEnabled && effectiveChoiceOverride
             && effectiveChoiceOverride().has_value())) return;
        const auto next=(juce::roundToInt(slider.getValue()-slider.getMinimum())+direction+count)%count;
        juce::Slider::ScopedDragNotification gesture(slider);
        slider.setValue(slider.getMinimum()+next,juce::sendNotificationSync);
        if (onUserChoiceChanged) onUserChoiceChanged();
    };
    valueBox.onDiscreteEdited = [this]
    { if (onUserChoiceChanged) onUserChoiceChanged(); };
    addAndMakeVisible(valueBox);
    valueBox.onEditorVisibilityChanged=[this](bool editing)
    { if(onTextEditingChanged) onTextEditingChanged(editing); };
    valueBox.setSlotIndicatorVisible(false);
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
    const auto id = fixedBinding ? sourceParameterId
        : juce::String(ava::modules::ana_module::resolveParameterId(parameterState, sourceParameterId.toRawUTF8()));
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
    if (valueParser)
        slider.valueFromTextFunction = valueParser;
    slider.textFromValueFunction = [this] (const double value)
    {
        return valueFormatter != nullptr ? valueFormatter(value) : juce::String(value);
    };
    valueBox.setNumericControlEnabled(rangeAdjustmentEnabled && supportsRangeAdjustment());
    valueBox.setDiscreteChoiceCount(choiceParameter!=nullptr ? choiceParameter->choices.size() : boolParameter!=nullptr ? 2 : discreteSteps);
    valueBox.setBinaryToggle(boolParameter != nullptr);
    valueBox.setIntegerParameter(dynamic_cast<juce::AudioParameterInt*>(parameter) != nullptr);
    repaint();
}

void AnaParameterControl::setValueParser(Parser parser)
{
    valueParser = std::move(parser);
    // Rebuild the binding so clearing an override restores the active parameter's parser.
    boundParameterId.clear();
    refreshBinding();
}

void AnaParameterControl::setInteractionEnabled(const bool shouldEnable,
                                             const bool showValueWhenDisabled)
{
    if (interactionEnabled == shouldEnable
        && displayValueWhenDisabled == showValueWhenDisabled)
        return;

    interactionEnabled = shouldEnable;
    if (! interactionEnabled)
    {
        titleHovered = false;
        titleHover.setHovered(false);
    }
    valueBox.setInteractionEnabled(shouldEnable);
    displayValueWhenDisabled = showValueWhenDisabled;

    repaint();
}

juce::StringArray AnaParameterControl::getChoiceNames() const
{
    return choiceParameter != nullptr ? choiceParameter->choices : juce::StringArray();
}

int AnaParameterControl::getSelectedChoiceIndex() const noexcept
{
    if (choiceParameter == nullptr) return -1;
    if (effectiveChoiceOverride)
        if (const auto forced = effectiveChoiceOverride()) return *forced;
    return juce::roundToInt(slider.getValue());
}

std::vector<bool> AnaParameterControl::getEnabledChoices() const
{
    std::vector<bool> choices;
    if (choiceParameter != nullptr && choiceEnabled)
    {
        for (int index = 0; index < choiceParameter->choices.size(); ++index)
            choices.push_back(choiceEnabled(index));
    }
    return choices;
}

void AnaParameterControl::setEffectiveChoiceOverride(std::function<std::optional<int>()> overrideChoice)
{
    effectiveChoiceOverride = std::move(overrideChoice);
    lastEffectiveChoice.reset();
    valueBox.setDisplayValueOverride([this]() -> std::optional<double>
    {
        if (effectiveChoiceOverride)
            if (const auto index = effectiveChoiceOverride()) return double(*index);
        return std::nullopt;
    });
    refreshEffectiveDisplay();
}

void AnaParameterControl::refreshEffectiveDisplay()
{
    // The realtime choice parameter does not change when AOF takes over in
    // offline mode. Its slider attachment therefore cannot trigger a repaint.
    const auto displayed = effectiveChoiceOverride ? effectiveChoiceOverride() : std::optional<int>();
    if (lastEffectiveChoice != displayed)
    {
        lastEffectiveChoice = displayed;
        valueBox.repaint();
    }
    if (inlineToggleEnabled)
    {
        const bool active = inlineToggleIsOn && inlineToggleIsOn();
        if (!lastInlineToggleState.has_value() || *lastInlineToggleState != active)
        {
            lastInlineToggleState = active;
            valueBox.refreshInlineFooter();
        }
    }
}

void AnaParameterControl::setInlineFooterToggle(juce::String label, std::function<bool()> isOn,
                                              std::function<void()> onToggle)
{
    inlineToggleEnabled = true;
    inlineToggleLabel = std::move(label);
    inlineToggleIsOn = std::move(isOn);
    inlineToggleOnClick = std::move(onToggle);
    lastInlineToggleState.reset();
    valueBox.setInlineFooterToggle(inlineToggleLabel, inlineToggleIsOn, inlineToggleOnClick);
    refreshEffectiveDisplay();
}

void AnaParameterControl::setSelectedChoiceIndex(const int choiceIndex)
{
    refreshBinding();
    // A forced offline choice is visual/processing-only: selecting even AVG in
    // the popup must not overwrite the user's separate realtime MAX choice.
    if (choiceParameter == nullptr || ! juce::isPositiveAndBelow(choiceIndex, choiceParameter->choices.size())
        || (effectiveChoiceOverride && effectiveChoiceOverride().has_value())
        || (choiceEnabled && !choiceEnabled(choiceIndex)))
        return;

    slider.setValue(choiceIndex, juce::sendNotificationSync);
    if (onUserChoiceChanged) onUserChoiceChanged();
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

void AnaParameterControl::setSquareStyle(bool enabled)
{
    squareStyle=enabled;
    valueBox.setSquareStyle(enabled ? std::function<juce::String()>([this] { return titleText; }) : nullptr);
    resized(); repaint();
}

void AnaParameterControl::paint(juce::Graphics& graphics)
{
    ava::manual_text::Scope manualText(*this);
    if(squareStyle) return;
    const auto hoverAmount = titleHover.amount(interactionEnabled && titleHovered);
    AnaControlAppearance style(false, hoverAmount);
    style.paint(graphics,titleBounds);
    graphics.setFont(ana::ui::makeFont());
    graphics.setColour(interactionEnabled?style.contentColour():ana::ui::light);
    const auto nameScrolling = ana::ui::drawLoopingText(graphics, ana_uppercaseText(titleText),
        titleBounds.reduced(ana::ui::textPadding, 1), ana::ui::makeFont(), juce::Justification::centredLeft);
    if (nameScrolling) ana::ui::scheduleMarqueeRepaint(*this, marqueePending);
}

void AnaParameterControl::resized()
{
    auto row = getLocalBounds();

    if(squareStyle)
    {
        titleBounds={};
        valueBounds=row;
    }
    else if (! compact)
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
    const auto hovered = interactionEnabled && titleBounds.contains(event.getPosition());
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
    if (!interactionEnabled) return;
    if (choiceParameter != nullptr)
    {
        if (onChoiceRequested)
            onChoiceRequested(*this);
    }
    else if (boolParameter != nullptr)
    {
        slider.setValue(slider.getValue() < 0.5 ? 1.0 : 0.0, juce::sendNotificationSync);
    }
    else
    {
        valueBox.showEditor();
    }
}

void AnaParameterControl::cancelPendingEditor()
{
    valueBox.cancelGesture();
    valueBox.hideEditor(true);
}

void AnaParameterControl::mouseExit(const juce::MouseEvent&)
{
    titleHovered = false;
    titleHover.setHovered(false);

    repaint();
}

void AnaParameterControl::resetToDefault()
{
    refreshBinding();
    if (parameter == nullptr || ! interactionEnabled)
        return;

    {
        juce::Slider::ScopedDragNotification gesture(slider);
        slider.setValue(parameter->convertFrom0to1(parameter->getDefaultValue()), juce::sendNotificationSync);
    }
    if (onUserChoiceChanged) onUserChoiceChanged();
}
