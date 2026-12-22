#include "ParameterControl.h"
#include "ParameterEditing.h"
#include "ValueEditor.h"
#include "../modules/shared/ParameterLayout.h"
#include "../modules/shared/BlockParameters.h"

#include <utility>

ParameterControl::ParameterControl(juce::AudioProcessorValueTreeState& state,
                                   const juce::String& parameterIdIn,
                                   const juce::String& titleTextIn,
                                   const int editorDecimalsIn)
    : titleText(titleTextIn),
      parameterId(parameterIdIn),
      parameter(state.getParameter(parameterIdIn)),
      editorDecimals(editorDecimalsIn)
{
    jassert(parameter != nullptr);

    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);

    parameter_control_support::configureHiddenSlider(slider);
    slider.textFromValueFunction = [this] (const double value)
    {
        return formatDisplayValue(value);
    };
    slider.valueFromTextFunction = [this] (const juce::String& text)
    {
        return parseText(text);
    };
    slider.onValueChange = [this]
    {
        if (valueBox != nullptr)
            valueBox->repaint();

        repaint();

        if (auto* parent = getParentComponent())
            parent->repaint();

        listeners.call(&Listener::parameterControlChanged, *this);
        if (onValueChanged)
            onValueChanged();
    };

    valueBox = std::make_unique<ValueBoxComponent>(slider);
    valueBox->displayTextProvider = [this]
    {
        return formatDisplayValue(valueBox->getDisplayedValue());
    };
    valueBox->editorTextProvider = [this]
    {
        return formatEditorValue();
    };
    valueBox->textToValueParser = [this] (const juce::String& text)
    {
        return parseText(text);
    };

    addChildComponent(slider);
    addAndMakeVisible(*valueBox);
    // MTS MOVE TIME: from 1000 s on it goes by thousands, one per click.
    if (parameterId.endsWith("mts.period"))
    {
        valueBox->stepsByClick = [this] { return interactionEnabled && slider.getValue() >= 999.5; };
        valueBox->onClickStep = [this](int direction)
        {
            const auto current = std::round(slider.getValue());
            const auto next = direction > 0 ? current + 1000.0 : current > 1000.0 ? current - 1000.0 : 999.0;
            juce::Slider::ScopedDragNotification gesture(slider);
            slider.setValue(juce::jlimit(slider.getMinimum(), slider.getMaximum(), next), juce::sendNotificationSync);
        };
    }
    valueBox->onResetRequested = [this]
    {
        if (!interactionEnabled || !isEnabled()) return;
        if (onResetRequested != nullptr) onResetRequested();
        else if (parameter != nullptr)
        {
            juce::Slider::ScopedDragNotification gesture(slider);
            slider.setValue(parameter->convertFrom0to1(parameter->getDefaultValue()), juce::sendNotificationSync);
        }
        clearKeyboardFocus(*this);
    };
    valueBox->setIdleTextProvider([this] { return titleText; });
    rebind(state);
}

int ParameterControl::getPreferredHeight() const noexcept
{
    return getSquareControlSize(*this);
}

double ParameterControl::getValue() const noexcept
{
    return slider.getValue();
}

void ParameterControl::detach() noexcept
{
    secondAccessory.reset();
    if (valueBox != nullptr)
    {
        valueBox->setNumericControlEnabled(false);
        valueBox->getProperties().set("persistentToggle", false);
        valueBox->bypassIndicator = {};
        valueBox->bypassAttachment.reset();
        valueBox->slotAssignment = {};
    }
    attachment.reset();
    parameter = nullptr;
    boundState = nullptr;
}

void ParameterControl::rebind(juce::AudioProcessorValueTreeState& state)
{
    rebind(state, parameterId);
}

void ParameterControl::rebind(juce::AudioProcessorValueTreeState& state,
                              const juce::String& parameterIdIn)
{
    if (valueBox != nullptr) valueBox->setNumericControlEnabled(false);
    attachment.reset();
    secondAccessory.reset();
    parameterId = parameterIdIn;
    boundState = &state;
    parameter = state.getParameter(parameterId);
    // Only genuine AudioParameterBool controls latch their raised/depressed face.
    // A two-item AudioParameterChoice is a discrete selection, not a toggle.
    valueBox->getProperties().set("persistentToggle",
        dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr);
    valueBox->setStepWheelEnabled(parameterId.endsWith("_nst.apg"));
    parameter_control_support::bindParameterIndicators(*valueBox, *this,
        [this] { return parameterId; }, [this] { return parameter; }, state);
    jassert(parameter != nullptr);

    if (parameter != nullptr)
    {
        const auto& range = parameter->getNormalisableRange();
        slider.setNormalisableRange({ static_cast<double>(range.start),
                                      static_cast<double>(range.end),
                                      static_cast<double>(range.interval),
                                      static_cast<double>(range.skew),
                                      range.symmetricSkew });
    }

    // Build the second button from the parameter ID for both live and docked fields.
    if (state.state.hasType("chain_state"))
    {
        const auto suffix = parameterId.fromFirstOccurrenceOf("_", false, false);
        for (const auto& spec : ava::modules::chain::parameters::parameterSpecs)
        {
            if (spec.control.secondAuxiliarySuffix[0] == 0 || suffix != spec.suffix) continue;
            secondAccessory = std::make_unique<AccessoryButton>(spec.control.secondAuxiliaryLabel);
            const auto prefix = parameterId.upToFirstOccurrenceOf("_", true, false);
            secondAccessory->bindParameter(state, prefix + spec.control.secondAuxiliarySuffix);
            secondAccessory->setEnabled(interactionEnabled);
            setBottomComponent(*secondAccessory);
            break;
        }
    }
    customSliderMapping = false;
    attachment = std::make_unique<Attachment>(state, parameterId, slider);
    updateSliderMapping();
    if (valueBox != nullptr)
    {
        const auto* choice = dynamic_cast<juce::AudioParameterChoice*>(parameter);
        valueBox->setDiscreteChoiceIndicator(choice != nullptr ? choice->choices.size()
            : dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr ? 2 : 0);
    }
    if (valueBox != nullptr)
        valueBox->setNumericControlEnabled(parameter != nullptr
            && dynamic_cast<juce::AudioParameterChoice*>(parameter) == nullptr
            && dynamic_cast<juce::AudioParameterBool*>(parameter) == nullptr);
    repaint();
}

void ParameterControl::setValue(const double value, const bool sendNotification)
{
    parameter_control_support::applySliderValue(*this, slider, valueBox.get(), value, sendNotification);
}

void ParameterControl::setOverrideText(const juce::String& text)
{
    if (overrideText == text)
        return;

    overrideText = text;

    if (valueBox != nullptr)
        valueBox->repaint();
}

void ParameterControl::clearOverrideText()
{
    if (overrideText.isEmpty())
        return;

    overrideText.clear();

    if (valueBox != nullptr)
        valueBox->repaint();
}

void ParameterControl::setInteractionEnabled(const bool shouldEnable)
{
    interactionEnabled = shouldEnable;
    if (secondAccessory) secondAccessory->setEnabled(shouldEnable);
    valueBox->setInteractionEnabled(shouldEnable);
}

void ParameterControl::setValueRange(const double minimum, const double maximum, const double interval)
{
    if (std::abs(slider.getMinimum() - minimum) <= 1.0e-9
        && std::abs(slider.getMaximum() - maximum) <= 1.0e-9
        && std::abs(slider.getInterval() - interval) <= 1.0e-9)
    {
        return;
    }

    slider.setRange(minimum, maximum, interval);
}

void ParameterControl::setTitleText(const juce::String& text)
{
    if (titleText == text) return;
    titleText = text;
    valueBox->repaint();
}

void ParameterControl::setValuePresentation(ava::modules::parameters::NumericPresentation presentation)
{
    if (valuePresentation == presentation) return;
    valuePresentation = presentation;
    updateSliderMapping();
    // An open value editor must change units too, so old rate text cannot be
    // committed as semitones. Keep the user's selection and caret position.
    const auto refresh = [this](auto&& self, juce::Component& component) -> void {
        if (auto* editor = dynamic_cast<ValueEditor*>(&component)) editor->refreshPresentationFor(slider);
        for (auto* child : component.getChildren()) self(self, *child);
    };
    refresh(refresh, *getTopLevelComponent());
    if (valueBox != nullptr) valueBox->repaint();
    repaint();
}

void ParameterControl::updateSliderMapping()
{
    if (parameter == nullptr) return;
    if (valuePresentation.mapping != ava::modules::parameters::NumericPresentation::Mapping::rateToSemitones) {
        if (customSliderMapping) slider.setNormalisableRange(ordinarySliderRange);
        customSliderMapping = false;
        return;
    }
    if (!customSliderMapping) ordinarySliderRange = slider.getNormalisableRange();
    customSliderMapping = true;
    const auto range = parameter->getNormalisableRange();
    const auto presentation = valuePresentation;
    const auto displayStart = presentation.toDisplay(range.start);
    const auto displayEnd = presentation.toDisplay(range.end);
    auto sliderRange = juce::NormalisableRange<double>(range.start, range.end,
        [range, presentation, displayStart, displayEnd](double, double, double position) {
            return presentation.mapping == ava::modules::parameters::NumericPresentation::Mapping::rateToSemitones
                ? presentation.toPlain(displayStart + position * (displayEnd - displayStart))
                : double(range.convertFrom0to1(float(position)));
        },
        [range, presentation, displayStart, displayEnd](double, double, double value) {
            return presentation.mapping == ava::modules::parameters::NumericPresentation::Mapping::rateToSemitones
                ? (presentation.toDisplay(value) - displayStart) / (displayEnd - displayStart)
                : double(range.convertTo0to1(float(value)));
        },
        [range](double, double, double value) { return double(range.snapToLegalValue(float(value))); });
    sliderRange.interval = range.interval;
    slider.setNormalisableRange(sliderRange);
}

void ParameterControl::resized()
{
    valueBox->setBounds(getLocalBounds());
    slider.setBounds(valueBox->getBounds());
    layoutBottomAccessory(valueBox->getBounds());

}

double ParameterControl::parseText(const juce::String& text) const
{
    if (parameterId.endsWith("mts.period") && text.trim().endsWithIgnoreCase("k"))
        return 1000.0 * parseNumericInput(text.trim().dropLastCharacters(1));
    if (const auto* value = dynamic_cast<const ava::modules::parameters::ValueParameter*>(parameter))
        return value->parsePlainValue(text, valuePresentation);
    if (const auto* choices = dynamic_cast<const juce::AudioParameterChoice*>(parameter))
        return findNearestChoiceIndex(parseNumericInput(text), choices->choices, text);
    return parameter != nullptr ? parameter->convertFrom0to1(parameter->getValueForText(text)) : parseNumericInput(text);
}

juce::String ParameterControl::formatNumericValue(const double value) const
{
    if (const auto* formatted = dynamic_cast<const ava::modules::parameters::ValueParameter*>(parameter))
        return formatted->formatUiValue(value, slider.getMinimum(), slider.getMaximum(), editorDecimals, true, valuePresentation);
    return formatRangeDecimalValue(value, slider.getMinimum(), slider.getMaximum(), editorDecimals);
}

juce::String ParameterControl::formatDisplayValue(const double value) const
{
    if (overrideText.isNotEmpty()) return overrideText;
    if (parameterId.endsWith("mts.period") && value >= 999.5)
        return juce::String(juce::roundToInt(value / 1000.0)) + "k";
    if (const auto* formatted = dynamic_cast<const ava::modules::parameters::ValueParameter*>(parameter))
        return formatted->formatUiValue(value, slider.getMinimum(), slider.getMaximum(), editorDecimals, false, valuePresentation);
    return parameter != nullptr ? parameter->getText(parameter->convertTo0to1(float(value)), 64) : formatNumericValue(value);
}

juce::String ParameterControl::formatEditorValue() const
{
    if (overrideText.isNotEmpty()) return overrideText;
    if (dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr
        || dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr)
        return formatDisplayValue(slider.getValue());
    return formatNumericValue(slider.getValue());
}

void ParameterControl::setDiscreteChoiceIndicator(int count, int selected)
{
    if (valueBox != nullptr) valueBox->setDiscreteChoiceIndicator(count, selected);
}

AccessoryButton::AccessoryButton(const juce::String& label)
    : juce::Button(label)
{
    onStateChange=[this]{repaintValueOverlay(*this);};
    setName("accessory-"+label.toLowerCase());
    setButtonText(label);
    getProperties().set("embeddedControlButton",true);
    // Ctrl+click must pin this auxiliary parameter, not its parent field.
    getProperties().set("independentDockSelection", true);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

AccessoryButton::~AccessoryButton()
{
    detach();
    if (thresholdSource != nullptr) thresholdSource->removeListener(this);
}

void AccessoryButton::detach() noexcept
{
    attachment.reset();
    parameter = nullptr;
    boundState = nullptr;
    persistentToggle = false;
    getProperties().remove("oscParameterId");
}

void AccessoryButton::bindParameter(juce::AudioProcessorValueTreeState& state,
                                        const juce::String& id, bool cycleChoices)
{
    if (auto* target = state.getParameter(id))
    {
        bindParameter(*target, cycleChoices, state.undoManager);
        boundState = &state;
    }
    else { detach(); jassertfalse; }
}

void AccessoryButton::bindParameter(juce::RangedAudioParameter& target, bool cycleChoices, juce::UndoManager* undo)
{
    detach();
    parameter = &target;
    persistentToggle = !cycleChoices;
    getProperties().set("oscParameterId", parameter->getParameterID());
    attachment = std::make_unique<juce::ParameterAttachment>(*parameter, [this] (float)
    {
        repaintValueOverlay(*this);
        if (onValueChanged != nullptr) onValueChanged();
    }, undo);
    attachment->sendInitialUpdate();
    onClick = [this, cycleChoices]
    {
        if (parameter == nullptr || attachment == nullptr || !isEnabled()) return;
        float next = 0.0f;
        if (thresholdSource != nullptr && thresholdSource->getValue() < muteThreshold)
            thresholdSource->setValue(muteThreshold, true);
        else if (cycleChoices)
        {
            const auto& range = parameter->getNormalisableRange();
            const auto current = parameter->convertFrom0to1(parameter->getValue());
            next = juce::jlimit(range.start, range.end, current + (reverseCycleOnClick ? -1.0f : 1.0f));
            if (juce::exactlyEqual(next, current))
            {
                // An on/off pair (MD) has to come back; longer lists stop at the end.
                if (range.end - range.start > 1.0f) return;
                next = current > range.start ? range.start : range.end;
            }
        }
        else next = parameter->getValue() >= 0.5f ? 0.0f : 1.0f;
        attachment->setValueAsCompleteGesture(next);
    };
}

void AccessoryButton::bindLowerMuteThreshold(ParameterControl& gain, double threshold)
{
    if (thresholdSource != nullptr) thresholdSource->removeListener(this);
    thresholdSource = &gain;
    muteThreshold = threshold;
    gain.addListener(this);
}

void AccessoryButton::placeIn(juce::Rectangle<int> valueBounds)
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    const auto zone = field != nullptr ? field->getBottomTextZone(valueBounds, 0, field->getBottomComponentCount())
                                       : valueBounds.reduced(RangeIndicator::edgeInset).removeFromBottom(RangeIndicator::compactMarkerSize);
    // Mouse hit testing, button fill and the hover frame all use this exact
    // indicator rectangle. An invisible hit area above it made presses
    // and hover highlights appear before the pointer reached the button.
    setBounds(zone);
    toFront(false);
}

bool AccessoryButton::isActive() const
{
    if (activeProvider != nullptr) return activeProvider();
    const auto active = (parameter!=nullptr && parameter->convertFrom0to1(parameter->getValue())>=.5f)
        || (thresholdSource!=nullptr && thresholdSource->getValue()<muteThreshold);
    return active;
}

void AccessoryButton::paintButton(juce::Graphics& graphics, bool hovered, bool pressed)
{
    ava::manual_text::Scope manualText(*this);
    pressed = pressed || (!selectionGesture.isActive() && isMouseButtonDown()
        && juce::ModifierKeys::getCurrentModifiers().isLeftButtonDown());
    const auto textBounds = getLocalBounds();
    const auto hover = isEnabled() && !pressed && isHoverInversionReady(*this, hovered, "indicator");
    juce::Colour textColour;
    auto face = textBounds;
    if (isManualControlSelected(*this))
        face = paintControlTextButton(graphics, textBounds, hover, isActive(), pressed, uiGreyLight,
            persistentToggle, false, &textColour, controlNameAccent(*this), true);
    else
        textColour = paintInternalControl(graphics, textBounds, isEnabled(), isActive(),
                                          pressed, hover, false, persistentToggle, &face);
    const auto text = getButtonText();
    drawEmbeddedButtonText(graphics, text, face, textColour);
    // The existing indicator hover outline is drawn by ParameterField after
    // children, so its expanded frame is never clipped at this button's edge.
}

void AccessoryButton::mouseMove(const juce::MouseEvent& event)
{
    juce::Button::mouseMove(event);
    if (auto* field = findParentComponentOfClass<ParameterField>())
        field->repaintBottomHover(*this);
    else if (auto* parent = getParentComponent())
        parent->repaint(getBounds().expanded(3));
}

void AccessoryButton::mouseDown(const juce::MouseEvent& event)
{
    if (HostSlotGesture::matches(event.mods))
    {
        slotGesture.begin(*this, event, getLocalBounds(), parameter_control_support::makeSlotAssignment(*this, getParameterId()));
        return;
    }
    // A mirrored auxiliary button is not the dock tile's name row.
    if (!bool(getProperties().getWithDefault("independentDockSelection", true))
        && event.mods.isCtrlDown() && !event.mods.isShiftDown()
        && !event.mods.isAltDown() && !event.mods.isCommandDown()) return;
    if (!selectionGesture.begin(*this, event)) juce::Button::mouseDown(event);
}

void AccessoryButton::mouseDrag(const juce::MouseEvent& event)
{
    if (!slotGesture.isActive() && !selectionGesture.isActive()) juce::Button::mouseDrag(event);
}

void AccessoryButton::mouseUp(const juce::MouseEvent& event)
{
    if (slotGesture.finish(*this, event)) return;
    repaintValueOverlay(*this);
    if (!selectionGesture.finish(event))
    {
        const juce::ScopedValueSetter<bool> reverseClick(reverseCycleOnClick,
            event.mods.isShiftDown() && !event.mods.isCtrlDown() && !event.mods.isAltDown());
        juce::Button::mouseUp(event);
    }
}

