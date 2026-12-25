#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "ValueEditor.h"

ChoiceField::ChoiceField(const juce::String& title) : titleText(title)
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    parameter_control_support::configureHiddenSlider(choiceSlider);
    choiceSlider.setRange(0, 1, 1);
    valueBox = std::make_unique<ValueBoxComponent>(choiceSlider);
    valueBox->setNumericControlEnabled(false);
    valueBox->isDiscreteChoiceEnabled = [this](int index)
    {
        return juce::isPositiveAndBelow(index, int(itemEnabled.size()))
            && itemEnabled[static_cast<size_t>(index)];
    };
    valueBox->displayTextProvider = [this]
    {
        const auto index = juce::roundToInt(valueBox->getDisplayedValue());
        const auto text = overrideText.isNotEmpty() ? overrideText
            : juce::isPositiveAndBelow(index, items.size()) ? items[index] : juce::String();
        return displayFormatter != nullptr ? displayFormatter(index, text) : text;
    };
    valueBox->setIdleTextProvider([this] { return titleText; });
    valueBox->onResetRequested = [this] { resetSelection(); };
    choiceSlider.onValueChange = [this]
    {
        auto index = getDisplayIndex();
        const auto previous = previousIndex;
        if (updatingSelection) { previousIndex = index; return; }
        if (!juce::isPositiveAndBelow(index, items.size())) return;
        if (!itemEnabled[static_cast<size_t>(index)])
        {
            const auto direction = index >= previousIndex ? 1 : -1;
            while (juce::isPositiveAndBelow(index, items.size()) && !itemEnabled[static_cast<size_t>(index)])
                index += direction;
            if (!juce::isPositiveAndBelow(index, items.size()))
            {
                index = getDisplayIndex();
                while (juce::isPositiveAndBelow(index, items.size()) && !itemEnabled[static_cast<size_t>(index)])
                    index -= direction;
                if (!juce::isPositiveAndBelow(index, items.size())) index = previous;
            }
            const juce::ScopedValueSetter<bool> guard(updatingSelection, true);
            choiceSlider.setValue(index, juce::sendNotificationSync);
        }
        if (index == previous) return;
        previousIndex = index;
        if (selectionChanged != nullptr) selectionChanged(index);
    };
    addChildComponent(choiceSlider);
    addAndMakeVisible(*valueBox);
}

void ChoiceField::setItems(const juce::StringArray& newItems)
{
    items = newItems;
    itemEnabled.assign(static_cast<size_t>(items.size()), true);
    const juce::ScopedValueSetter<bool> guard(updatingSelection, true);
    choiceSlider.setRange(0, juce::jmax(1, items.size() - 1), 1);
    valueBox->setDiscreteChoiceIndicator(items.size());
}

void ChoiceField::setDisplayIndex(int index)
{
    const juce::ScopedValueSetter<bool> guard(updatingSelection, true);
    choiceSlider.setValue(juce::jlimit(0, juce::jmax(0, items.size() - 1), index), juce::sendNotificationSync);
    previousIndex = getDisplayIndex();
    valueBox->repaint();
}

int ChoiceField::getDisplayIndex() const noexcept { return juce::roundToInt(choiceSlider.getValue()); }

void ChoiceField::setDisplayItemEnabled(int index, bool enabled)
{
    if (!juce::isPositiveAndBelow(index, int(itemEnabled.size())) || itemEnabled[size_t(index)] == enabled) return;
    itemEnabled[size_t(index)] = enabled;
    if (bool(getProperties().getWithDefault("indicatorFollowsAvailableChoices", false)))
        repaintValueOverlay(*valueBox);
}

void ChoiceField::resetSelection()
{
    if (!interactionEnabled) return;
    if (onResetRequested != nullptr) { onResetRequested(); return; }
    setDisplayIndex(defaultDisplayIndex);
    if (selectionChanged != nullptr) selectionChanged(getDisplayIndex());
}

void ChoiceField::setInteractionEnabled(bool enabled)
{
    interactionEnabled = enabled;
    valueBox->setInteractionEnabled(enabled);
}

void ChoiceField::resized()
{
    valueBox->setBounds(getLocalBounds());
    choiceSlider.setBounds(valueBox->getBounds());
    layoutButtons(valueBox->getBounds());
}

void ChoiceField::setIdleLabelVisible(bool visible)
{
    if (visible) valueBox->setIdleTextProvider([this] { return titleText; });
    else valueBox->setIdleTextProvider({});
}

void ChoiceField::setTitleText(const juce::String& text)
{
    if (titleText == text) return;
    titleText = text;
    valueBox->repaint();
}

void ChoiceField::bindParameterIndicators(juce::AudioProcessorValueTreeState* state, const juce::String& parameterId)
{
    if (state != nullptr)
    {
        parameter_control_support::bindParameterIndicators(*valueBox, *this, [parameterId] { return parameterId; },
            [state, parameterId] { return state->getParameter(parameterId); }, *state);
        getProperties().set(juce::Identifier("oscParameterId"), parameterId);
    }
    else
    {
        valueBox->bypassIndicator = {};
        valueBox->bypassAttachment.reset();
        valueBox->slotAssignment = {};
        getProperties().remove(juce::Identifier("oscParameterId"));
    }
}

ChoiceControl::ChoiceControl(juce::AudioProcessorValueTreeState& state, const juce::String& id,
                             const juce::String& title)
    : ChoiceField(title), parameterId(id)
{
    selectionChanged = [this] (int index) { commitSelection(index); };
    choiceSlider.onDragStart = [this]
    {
        if (attachment != nullptr) { attachment->beginGesture(); gestureActive = true; }
    };
    choiceSlider.onDragEnd = [this]
    {
        if (gestureActive && attachment != nullptr) attachment->endGesture();
        gestureActive = false;
    };
    rebind(state);
    valueBox->setIdleTextProvider([this] { return titleText; });
}

ChoiceControl::~ChoiceControl() { detach(); }

void ChoiceControl::detach() noexcept
{
    valueBox->setInteractionEnabled(false);
    valueBox->bypassIndicator = {};
    valueBox->bypassAttachment.reset();
    valueBox->slotAssignment = {};
    if (gestureActive && attachment != nullptr) attachment->endGesture();
    gestureActive = false;
    attachment.reset();
    parameter = nullptr;
    boundState = nullptr;
}

void ChoiceControl::rebind(juce::AudioProcessorValueTreeState& state)
{
    detach();
    boundState = &state;
    parameter = dynamic_cast<juce::AudioParameterChoice*>(state.getParameter(parameterId));
    parameter_control_support::bindParameterIndicators(*valueBox, *this,
        [this] { return parameterId; }, [this] { return parameter; }, state);
    jassert(parameter != nullptr);
    if (parameter == nullptr) return;
    choices = parameter->choices;
    setItems(choices);
    const auto defaultIndex = juce::roundToInt(parameter->convertFrom0to1(static_cast<juce::RangedAudioParameter&>(*parameter).getDefaultValue()));
    defaultDisplayIndex = defaultIndex;
    attachment = std::make_unique<Attachment>(*parameter, [this] (float value)
    {
        setDisplayIndex(juce::roundToInt(value));
    }, state.undoManager);
    attachment->sendInitialUpdate();
    valueBox->setInteractionEnabled(interactionEnabled);
}

int ChoiceControl::getSelectedChoiceIndex() const noexcept
{
    return getDisplayIndex();
}

void ChoiceControl::commitSelection(int displayIndex)
{
    if (attachment == nullptr || !juce::isPositiveAndBelow(displayIndex, choices.size())) return;
    const auto index = static_cast<float>(displayIndex);
    if (gestureActive) attachment->setValueAsPartOfGesture(index);
    else attachment->setValueAsCompleteGesture(index);
    if (onValueChanged != nullptr) onValueChanged();
}

void ChoiceControl::setSelectedChoiceIndex(int index, bool sendNotification)
{
    if (!juce::isPositiveAndBelow(index, choices.size())) return;
    setDisplayIndex(index);
    if (sendNotification) commitSelection(index);
}

void ChoiceControl::setChoices(const juce::StringArray& newChoices)
{
    if (newChoices == choices || newChoices.size() != choices.size()) return;
    const auto selected = getSelectedChoiceIndex();
    choices = newChoices;
    setItems(choices);
    setSelectedChoiceIndex(selected, false);
}

void ChoiceControl::setChoiceEnabled(int index, bool enabled)
{
    setDisplayItemEnabled(index, enabled);
}

void ChoiceControl::setOverrideText(const juce::String& text)
{
    overrideText = text.trim().isEmpty() ? juce::String("OFF") : text.trim();
    valueBox->repaint();
}

void ChoiceControl::clearOverrideText() { overrideText.clear(); valueBox->repaint(); }

LocalChoiceControl::LocalChoiceControl(const juce::String& title, const juce::StringArray& choices, int defaultIndex)
    : ChoiceField(title)
{
    setItems(choices);
    defaultDisplayIndex = defaultIndex;
    setDisplayIndex(defaultIndex);
    selectionChanged = [this] (int) { if (onValueChanged != nullptr) onValueChanged(); };
    valueBox->setIdleTextProvider([this] { return titleText; });
}

void LocalChoiceControl::setSelectedChoiceIndex(int index, bool sendNotification)
{
    // The editor polls these choices for external state changes. Do not
    // invalidate an unchanged static tile on every service timer tick.
    const auto clamped = juce::jlimit(0, juce::jmax(0, items.size() - 1), index);
    if (clamped != getDisplayIndex() || displayFormatter != nullptr)
        setDisplayIndex(index);
    if (sendNotification && onValueChanged != nullptr) onValueChanged();
}

void LocalChoiceControl::setChoices(const juce::StringArray& choices)
{
    if (items == choices) return;
    const auto index = getDisplayIndex();
    setItems(choices);
    setDisplayIndex(index);
}

LocalContinuousControl::LocalContinuousControl(const juce::String& title)
    : titleText(title)
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    parameter_control_support::configureHiddenSlider(slider);
    slider.setRange(0.0, 1.0, 0.0);
    slider.setValue(0.0, juce::dontSendNotification);
    valueBox = std::make_unique<ValueBoxComponent>(slider);
    // Preserve the existing macOS cursor-hide/deferred-reveal path on scroll drags.
    valueBox->setHideCursorOnDrag(true);
    // The name and the SCRL label occupy separate rows; the position is shown
    // by the rail alone.
    valueBox->setIdleTextProvider([this] { return titleText; });
    valueBox->displayTextProvider = [this] { return valueText; };
    valueBox->setTextInputEnabled(false);
    // Dedicated scroll tiles use the same disabled caption colour when
    // their viewport has no overflow. Named content rows keep their caption.
    valueBox->getProperties().set("keepScrollCaptionActive",
        !title.equalsIgnoreCase("VSCR") && !title.equalsIgnoreCase("HSCR"));
    valueBox->onResetRequested = [this] { setValue(0.0, true); flushPendingScroll(); };
    slider.onValueChange = [this] { queueScroll(); };
    setBypassIndicatorVisible(false);
    // The fixed pinned strip is outside the scrolling content and must paint
    // its continuous indicator locally rather than behind an overlay.
    getProperties().set("paintRangeLocally", true);
    addChildComponent(slider);
    addAndMakeVisible(*valueBox);
}

LocalContinuousControl::~LocalContinuousControl() = default;

void LocalContinuousControl::queueScroll()
{
    if (scrollPending) return;
    scrollPending = true;
    const auto generation = ++scrollGeneration;
    ava::ui_frame::request(*this, [safe = juce::Component::SafePointer<LocalContinuousControl>(this), generation]
    {
        if (safe == nullptr || generation != safe->scrollGeneration) return;
        safe->flushPendingScroll();
    });
}

void LocalContinuousControl::flushPendingScroll()
{
    if (!scrollPending) return;
    cancelPendingScroll();
    if (!interactionEnabled || !isShowing()) return;
    if (valueBox != nullptr) valueBox->repaint();
    repaint();
    if (const auto action = onValueChanged) action();
}

void LocalContinuousControl::cancelPendingScroll() noexcept
{
    scrollPending = false;
    ++scrollGeneration;
}

void LocalContinuousControl::setTitleText(const juce::String& text)
{
    if (titleText == text) return;
    titleText = text;
    if (valueBox != nullptr) valueBox->repaint();
}

void LocalContinuousControl::setValueText(const juce::String& text)
{
    if (valueText == text) return;
    valueText = text;
    if (valueBox != nullptr) valueBox->repaint();
}

void LocalContinuousControl::setValue(double normalized, bool sendNotification)
{
    // A polling/layout sync must not replace the latest pointer value before
    // its queued frame has applied it to the viewport.
    if (!sendNotification && scrollPending) return;
    normalized = juce::jlimit(0.0, 1.0, normalized);
    if (juce::exactlyEqual(slider.getValue(), normalized)) return;
    slider.setValue(normalized, sendNotification ? juce::sendNotificationSync : juce::dontSendNotification);
    if (!sendNotification && valueBox != nullptr) valueBox->repaint();
}

void LocalContinuousControl::setInteractionEnabled(bool enabled)
{
    if (!enabled && scrollPending) cancelPendingScroll();
    interactionEnabled = enabled;
    if (valueBox != nullptr)
    {
        // No viewport overflow: dim the moving thumb. Dedicated HSCR/VSCR
        // captions also dim; independent internal action buttons stay usable.
        valueBox->getProperties().set("scrollHandleDisabled", !enabled);
        valueBox->setInteractionEnabled(enabled);
    }
}

void LocalContinuousControl::mouseWheelMove(const juce::MouseEvent& event,
                                            const juce::MouseWheelDetails& wheel)
{
    // This class is reserved for viewport controls. Do not use their
    // visible captions to decide whether wheel input is supported.
    // A visible but inactive scroll tile must not move the viewport.
    if (!interactionEnabled || !isEnabled() || !isShowing()) return;

    // Trackpads report fractional deltas in X/Y. A vertical tile uses the
    // vertical gesture; horizontal rows also accept a normal mouse wheel.
    const auto delta = titleText.equalsIgnoreCase("VSCR") ? wheel.deltaY
        : std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    if (delta == 0.0f) return;

    // Express wheel/trackpad movement as an equivalent pointer drag, then use
    // exactly the same travel-based sensitivity as RangeIndicator::drag().
    // A full wheel delta corresponds to one quarter of the standard tile width;
    // fractional trackpad deltas retain sub-step precision.
    const auto rail = RangeIndicator::valueGestureBounds(*valueBox, valueBox->getValueBounds());
    const auto increment = RangeIndicator::normalizedWheelDelta(-delta, *this, rail,
                                                                 event.mods.isShiftDown());
    // Keep the existing wheel direction. SCROLL pointer drags are reversed to
    // match it; setValue clamps both ends and never wraps around.
    setValue(getValue() + increment, true);
    valueBox->showRangeActivity();
}

void LocalContinuousControl::resized()
{
    if (valueBox != nullptr)
    {
        valueBox->setBounds(getLocalBounds());
        slider.setBounds(valueBox->getBounds());
        layoutButtons(valueBox->getBounds());
    }
}

PushControl::PushControl(const juce::String& title, bool showStateIndicators) : ChoiceField(title)
{
    setItems({ "OFF", "ON" });
    if (!showStateIndicators) valueBox->setDiscreteChoiceIndicator(0);
    setDisplayIndex(0);
    valueBox->setMomentaryAction([this]
    {
        const auto trigger = onTrigger;
        if (trigger != nullptr) trigger();
    });
}

std::unique_ptr<LocalChoiceControl> makeSwitchList(juce::RangedAudioParameter& parameter,
                                                   const juce::String& title, const juce::StringArray& choices)
{
    auto list = std::make_unique<LocalChoiceControl>(title, choices, int(parameter_control_support::isOn(parameter)));
    list->getProperties().set("switchParameter", parameter.getParameterID());
    list->onValueChanged = [target = &parameter, control = list.get()]
        { parameter_control_support::setWithGesture(*target, control->getSelectedChoiceIndex() == 1 ? 1.0f : 0.0f); };
    return list;
}
