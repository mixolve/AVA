#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"

void ValueBoxComponent::mouseDown(const juce::MouseEvent& event)
{
    resetDoubleClickConsumed = false;
    resetHandlePressed = false;
    const auto point = event.getEventRelativeTo(this).getPosition();
    // Two-option lists are click-only switches, including clicks on the
    // rail. Never start the draggable RangeIndicator for those controls.
    if (hasTopInternalControls() && !isTwoPositionChoice())
    {
        const auto rail = RangeIndicator::potentiometerBounds(*this, getValueBounds());
        if (rail.contains(point))
        {
            if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()
                && !event.mods.isAnyModifierKeyDown() && getResetHandleBounds().contains(point))
            {
                resetHandlePressed = true;
                repaintValueOverlay(*this);
            }
            return;
        }
    }

    if (selectionGesture.begin(*this, event))
    {
        pointerDown = false;
        setPressPreviewPosition(-1.0);
        return;
    }
    if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr)
    {
        if (field->getProperties()["dockInstanceNumber"].toString().isNotEmpty()
            && getBottomIndicatorBounds(RangeIndicator::boundsInside(*this, getValueBounds()), 0)
                   .contains(event.getPosition()))
            return;
    }

    const auto bottom = bottomIndicatorAt(event.getEventRelativeTo(this).getPosition());
    if (bottom == 0 && canUseBottomIndicator(0) && event.mods.isLeftButtonDown())
    {
        pressedBottomIndicator = bottom;
        repaintValueOverlay(*this);
        return;
    }
    if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr
        && bool(field->getProperties().getWithDefault("readOnlyControl", false))) return;
    if (bottom >= 0 && canUseBottomIndicator(bottom) && event.mods.isLeftButtonDown())
    {
        pressedBottomIndicator = bottom;
        repaintValueOverlay(*this);
        return;
    }
    if (!event.mods.isLeftButtonDown() || event.originalComponent != this)
        return;

    if (momentaryAction != nullptr)
    {
        if (!canAdjustValue() || event.mods.isPopupMenu() || !getValueBounds().contains(point))
            return;
        pointerDown = true;
        momentaryPressed = true;
        setPressPreviewPosition(1.0);
        return;
    }

    if (isTwoPositionChoice())
    {
        if (!canAdjustValue() || event.mods.isPopupMenu() || !getValueBounds().contains(point))
            return;
        // A two-option list is committed only on mouseUp. Do not preview the
        // next value or move its handle when the button is first pressed.
        pointerDown = true;
        repaint();
        return;
    }

    pointerDown = true;
    if (canAdjustValue() && getValueBounds().contains(point))
    {
        const auto* continuous = findParentComponentOfClass<LocalContinuousControl>();
        const bool isScroll = continuous != nullptr;
        directIndicator->beginFromValue(event.getEventRelativeTo(this),
            RangeIndicator::potentiometerBounds(*this, getValueBounds()),
            slider, choiceCount(), liveDiscreteDrag, hideCursorOnDrag, isDiscreteChoiceEnabled, isScroll);
        repaint();
    }
}

void ValueBoxComponent::mouseDoubleClick(const juce::MouseEvent&)
{
}

void ValueBoxComponent::setPressPreviewPosition(double position)
{
    if (juce::exactlyEqual(pressPreviewPosition, position)) return;
    pressPreviewPosition = position;
    if (position >= 0.0)
        revealValue();
    else if (!pointerOnValue())
        valueTransitionAt = juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
    repaintValueOverlay(*this);
}

void ValueBoxComponent::setMomentaryRestingState(bool active)
{
    momentaryRestingState = active;
    if (!momentaryPressed)
    {
        auto& source = slider;
        source.setValue(active ? source.getMaximum() : source.getMinimum(), juce::sendNotificationSync);
    }
    repaintValueOverlay(*this);
}

void ValueBoxComponent::cancelMomentaryPress()
{
    if (std::exchange(momentaryDragging, false)) {
        juce::Component::beginDragAutoRepeat(0);
        setMouseCursor(momentaryDragCursor);
        const auto cancelled = onMomentaryDragCancelled;
        if (cancelled) cancelled();
    }
    if (!momentaryPressed) return;
    momentaryPressed = pointerDown = false;
    slider.setValue(momentaryRestingState ? slider.getMaximum() : slider.getMinimum(), juce::sendNotificationSync);
    setPressPreviewPosition(-1.0);
}

void ValueBoxComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (selectionGesture.isActive() || resetDoubleClickConsumed) return;
    if (resetHandlePressed) return;
    if (onMomentaryDrag && momentaryPressed && (momentaryDragging || event.getDistanceFromDragStart() >= 4)) {
        if (!momentaryDragging) {
            momentaryDragging = true;
            momentaryDragCursor = getMouseCursor();
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            juce::Component::beginDragAutoRepeat(40);
        }
        const auto action = onMomentaryDrag;
        action(event, false);
        return;
    }
    if (momentaryPressed && !momentaryDragging)
    {
        // A push control remains pressed while held inside, even if the
        // pointer moved. Leaving cancels the preview; re-entering restores it.
        const auto inside = getValueBounds().contains(event.getEventRelativeTo(this).getPosition());
        setPressPreviewPosition(inside ? 1.0 : -1.0);
    }

    if (directIndicator->isActive())
    {
        directIndicator->drag(event);
        if (directIndicator->wasDragged()) revealValue();
        requestDragRepaint();
        return;
    }

}

void ValueBoxComponent::mouseUp(const juce::MouseEvent& event)
{
    if (std::exchange(resetDoubleClickConsumed, false)) return;
    if (selectionGesture.finish(event)) return;
    if (std::exchange(resetHandlePressed, false))
    {
        repaintValueOverlay(*this);
        const auto point = event.getEventRelativeTo(this).getPosition();
        if (getResetHandleBounds().contains(point) && !event.mods.isPopupMenu()
            && !event.mods.isAnyModifierKeyDown())
        {
            const auto reset = onResetRequested;
            reset();
        }
        return;
    }
    if (std::exchange(momentaryDragging, false)) {
        juce::Component::beginDragAutoRepeat(0);
        setMouseCursor(momentaryDragCursor);
        const auto action = onMomentaryDrag;
        cancelMomentaryPress();
        if (action) action(event, true);
        return;
    }
    if (momentaryPressed)
    {
        const auto clicked = getValueBounds().contains(event.getEventRelativeTo(this).getPosition())
            && !event.mods.isPopupMenu() && interactionEnabled && isEnabled();
        const auto action = momentaryAction;
        cancelMomentaryPress();
        if (clicked && action != nullptr) action();
        return;
    }
    if (pressedBottomIndicator >= 0)
    {
        const auto index = std::exchange(pressedBottomIndicator, -1);
        repaint();
        if (bottomIndicatorAt(event.getEventRelativeTo(this).getPosition()) == index
            && canUseBottomIndicator(index))
        {
            auto& action = bottomIndicators[static_cast<size_t>(index)];
            action.toggle();
            repaintValueOverlay(*this);
        }
        return;
    }

    const auto bodyWasHeld = std::exchange(pointerDown, false);
    if (bodyWasHeld) repaintValueOverlay(*this);
    if (directIndicator->isActive())
    {
        const auto dragged = directIndicator->wasDragged();
        finishIndicatorDrag();
        if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>())
            scroll->finishScrollGesture();
        // Use the same release-to-step gesture as discrete controls: a plain
        // click advances one tile/row; Shift+click steps back. The callback
        // belongs only to viewport scroll tiles, not numeric controls.
        if (!dragged && bodyWasHeld && !event.mouseWasDraggedSinceMouseDown()
            && !event.mods.isPopupMenu() && !event.mods.isCtrlDown()
            && !event.mods.isAltDown() && canAdjustValue()
            && getValueBounds().contains(event.getEventRelativeTo(this).getPosition()))
        {
            if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>())
            {
                scroll->stepByClick(event.mods.isShiftDown() ? -1 : 1);
                return;
            }
        }
        if (dragged || !bodyWasHeld)
        {
            // In the fixed dock the rail covers much of the small tile.
            // A click without dragging must still open the native numeric
            // editor; dragging keeps the ordinary potentiometer behaviour.
            if (!dragged && !event.mouseWasDraggedSinceMouseDown()
                && !event.mods.isPopupMenu() && !event.mods.isCtrlDown()
                && !event.mods.isAltDown() && canAdjustValue()
                && choiceCount() == 0 && textInputEnabled)
                if (const auto* field = findParentComponentOfClass<ParameterField>();
                    field != nullptr && field->getProperties().contains("quickAccessSelectionKey"))
                    showEditor();
            return;
        }
    }
    if (!bodyWasHeld)
        return;

    // Discrete and toggle actions commit on mouse release inside the tile,
    // regardless of movement during the hold. Continuous drag stays handled
    // above by directIndicator and never reaches this branch when dragged.
    const auto clicked = getValueBounds().contains(event.getEventRelativeTo(this).getPosition())
        && !event.mods.isPopupMenu();

    setPressPreviewPosition(-1.0);

    // Both toggle-style controls and two-item discrete choices commit only
    // when released inside; a release outside cancels either kind of click.
    if (canAdjustValue() && isTwoPositionChoice() && clicked)
    {
        const auto selected = juce::roundToInt(RangeIndicator::rangePosition(slider));
        const auto next = 1 - selected;
        if (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(next))
        {
            juce::Slider::ScopedDragNotification gesture(slider);
            slider.setValue(slider.proportionOfLengthToValue(double(next)), juce::sendNotificationSync);
        }
        return;
    }

    if (clicked)
    {
        if (canAdjustValue() && choiceCount() > 1)
        {
            auto& source = slider;
            const auto count = choiceCount();
            const auto selected = juce::roundToInt(RangeIndicator::rangePosition(source) * (count - 1));
            const auto direction = event.mods.isShiftDown() && !event.mods.isCtrlDown()
                && !event.mods.isAltDown() ? -1 : 1;
            auto next = selected;
            for (int attempt = 0; attempt < count; ++attempt)
            {
                next = (next + direction + count) % count;
                if (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(next))
                    break;
            }
            if (next != selected && (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(next)))
            {
                juce::Slider::ScopedDragNotification gesture(source);
                source.setValue(source.proportionOfLengthToValue(double(next) / double(count - 1)), juce::sendNotificationSync);
            }
        }
        else if (interactionEnabled && choiceCount() == 0)
            showEditor();
    }
}

void ValueBoxComponent::updateDockInstanceHover(juce::Point<int> position)
{
    // The routing INSTANCE name replaces the badge and BP in place, but only
    // after 50 ms over the number. Moving away cancels the pending reveal.
    const auto* field = findParentComponentOfClass<ParameterField>();
    const bool isDockControl = field != nullptr
        && field->getProperties()["dockInstanceNumber"].toString().isNotEmpty();
    const auto badge = getBottomIndicatorBounds(
        RangeIndicator::boundsInside(*this, getValueBounds()), 0);
    const bool hovered = isDockControl && badge.contains(position);
    if (dockInstanceBadgeUnderPointer == hovered) return;
    dockInstanceBadgeUnderPointer = hovered;
    const auto generation = ++dockInstanceHoverGeneration;
    if (!hovered)
    {
        if (dockInstanceNameHovered)
        {
            dockInstanceNameHovered = false;
            dockNameMarqueeClock.reset();
            repaintValueOverlay(*this);
        }
        return;
    }
    juce::Timer::callAfterDelay(50,
        [safe = juce::Component::SafePointer<ValueBoxComponent>(this), generation]
        {
            if (safe == nullptr || !safe->dockInstanceBadgeUnderPointer
                || safe->dockInstanceHoverGeneration != generation) return;
            safe->dockInstanceNameHovered = true;
            repaintValueOverlay(*safe);
        });
}

bool ValueBoxComponent::updateResetHandleHover(juce::Point<int> position)
{
    const auto hovered = getResetHandleBounds().contains(position);
    if (hovered == resetHandleHovered) return false;
    resetHandleHovered = hovered;
    repaintValueOverlay(*this);
    return true;
}

void ValueBoxComponent::mouseExit(const juce::MouseEvent&)
{
    updateDockInstanceHover({ -1, -1 });
    const auto resetHoverChanged = updateResetHandleHover({ -1, -1 });
    if (valueVisible && !directIndicator->isActive())
        valueTransitionAt = juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
    else if (!valueVisible && !directIndicator->isActive() && !textInputActive)
    {
        valueTransitionAt = 0.0;
        valueFrame.stop();
    }
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else if (!resetHoverChanged) repaint();

    if (auto* parent = getParentComponent()) parent->repaint();
}

void ValueBoxComponent::modifierKeysChanged(const juce::ModifierKeys& modifiers)
{
    repaint();
    juce::Component::modifierKeysChanged(modifiers);
}

void ValueBoxComponent::mouseWheelMove(const juce::MouseEvent& event,
                                       const juce::MouseWheelDetails& wheel)
{
    // The scroll tiles already implement wheel and trackpad navigation.
    if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>(); scroll != nullptr)
    {
        scroll->mouseWheelMove(event.getEventRelativeTo(scroll), wheel);
        return;
    }

    // Choices and whole-step numeric fields accept pointer edits only.
    if (choiceCount() > 0 || slider.getInterval() >= 1.0) return;

    if (!canAdjustValue() || directIndicator->isActive()
        || momentaryAction != nullptr
        || event.mods.isCtrlDown() || event.mods.isAltDown() || event.mods.isCommandDown())
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    // Prefer the dominant axis for trackpads, while also accepting the
    // vertical wheel on an ordinary mouse. Wheel up increases the parameter,
    // matching an upward pointer drag (viewport scroll is intentionally reversed).
    const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY)
        ? wheel.deltaX : wheel.deltaY;
    if (delta == 0.0f) return;

    const auto rail = RangeIndicator::potentiometerBounds(*this, getValueBounds());
    const auto increment = RangeIndicator::normalizedWheelDelta(delta, *this, rail,
                                                                 event.mods.isShiftDown());
    if (increment == 0.0) return;

    const auto currentValue = slider.getValue();
    auto position = RangeIndicator::rangePosition(slider) + increment;
    if (stepWheelEnabled)
    {
        if (!juce::approximatelyEqual(lastWheelValue, currentValue)) wheelRemainder = 0.0;
        position += wheelRemainder;
        if (!wheel.isSmooth && !event.mods.isShiftDown())
        {
            wheelRemainder = 0.0;
            const auto next = currentValue + std::copysign(slider.getInterval(), double(delta));
            position = slider.valueToProportionOfLength(juce::jlimit(slider.getMinimum(), slider.getMaximum(), next));
        }
    }
    position = juce::jlimit(0.0, 1.0, position);
    auto value = RangeIndicator::valueAt(slider, position);
    if (stepWheelEnabled) value = slider.getNormalisableRange().snapToLegalValue(value);
    if (!juce::exactlyEqual(value, currentValue))
    {
        const juce::Slider::ScopedDragNotification gesture(slider);
        slider.setValue(value, juce::sendNotificationSync);
    }
    if (stepWheelEnabled)
    {
        lastWheelValue = slider.getValue();
        wheelRemainder = position - RangeIndicator::rangePosition(slider);
    }
}

void ValueBoxComponent::mouseMove(const juce::MouseEvent& event)
{
    updateDockInstanceHover(event.getPosition());
    const auto resetHoverChanged = updateResetHandleHover(event.getPosition());
    if (interactionEnabled && isEnabled() && !valueFrame.isRunning()) valueFrame.start();
    // The thumb is drawn in the editor's overlay, not in this component.
    // Refresh that overlay while hovering a manually marked control, even
    // when the cursor moves within the same ValueBox.
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else if (!resetHoverChanged) repaint();
}

void ValueBoxComponent::mouseEnter(const juce::MouseEvent& event)
{
    updateDockInstanceHover(event.getPosition());
    const auto resetHoverChanged = updateResetHandleHover(event.getPosition());
    if (interactionEnabled && isEnabled()
        && (numericControlEnabled || choiceCount() > 0 || momentaryAction != nullptr || textInputEnabled))
    {
        valueTransitionAt = valueVisible ? 0.0 : juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
        if (!valueFrame.isRunning()) valueFrame.start();
    }
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else if (!resetHoverChanged) repaint();
    if (auto* parent = getParentComponent()) parent->repaint();
}

void ValueBoxComponent::showEditor()
{
    if (!textInputEnabled || textInputActive || choiceCount() > 0) return;
    auto* owner = findParentComponentOfClass<AvaAudioProcessorEditor>();
    if (owner == nullptr) return;
    const auto editorText = editorTextProvider != nullptr ? editorTextProvider()
                                                          : slider.getTextFromValue(slider.getValue());
    auto safeThis = juce::Component::SafePointer<ValueBoxComponent>(this);
    const auto anchorBounds = owner->getLocalArea(this, getValueBounds());

    setTextInputActive(true);
    repaint();

    owner->showTextPrompt(editorText,
                          [safeThis] (const juce::String& enteredText)
                          {
                              if (safeThis == nullptr)
                                  return false;

                              return safeThis->applyEnteredText(enteredText);
                          },
                          anchorBounds,
                          [safeThis]
                          {
                              if (safeThis != nullptr)
                                  safeThis->setTextInputActive(false);
                          },
                          [safeThis]
                          {
                              if (safeThis != nullptr)
                                  safeThis->setTextInputActive(false);
                          }, true, numericControlEnabled ? &slider : nullptr, textToValueParser, editorTextProvider,
                          [safeThis]
                          {
                              if (safeThis != nullptr && safeThis->onResetRequested != nullptr) safeThis->onResetRequested();
                          }, this);
}

bool ValueBoxComponent::applyEnteredText(const juce::String& enteredText)
{
    if (textCommit != nullptr)
    {
        if (!textCommit(enteredText)) return false;
        revealValue();
        repaint();
        return true;
    }
    const auto enteredValue = textToValueParser != nullptr
        ? textToValueParser(enteredText)
        : slider.getValueFromText(enteredText);
    if (!std::isfinite(enteredValue)) return false;
    const auto clampedValue = juce::jlimit(static_cast<double>(slider.getMinimum()),
                                           static_cast<double>(slider.getMaximum()),
                                           enteredValue);

    applyValue(clampedValue);

    if (auto* parent = getParentComponent())
        parent->repaint();

    repaint();
    return true;
}

void ValueBoxComponent::applyValue(const double value)
{
    slider.setValue(value, juce::sendNotificationSync);
}

void ValueBoxComponent::requestDragRepaint()
{
    if (dragRepaintPending || !isShowing()) return;
    dragRepaintPending = true;
    ava::ui_frame::request(*this, [safe = juce::Component::SafePointer<ValueBoxComponent>(this)]
    {
        if (safe == nullptr) return;
        safe->dragRepaintPending = false;
        if (safe->isShowing() && safe->directIndicator->isActive()) repaintValueOverlay(*safe);
    });
}

void ValueBoxComponent::sliderValueChanged(juce::Slider*)
{
    if (pointerOnValue() || directIndicator->isActive() || textInputActive) revealValue();
    if (directIndicator->isActive()) requestDragRepaint();
    else repaintValueOverlay(*this);
}

