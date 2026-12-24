#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"

void ValueBoxComponent::mouseDown(const juce::MouseEvent& event)
{
    const auto point = event.getEventRelativeTo(this).getPosition();
    if (HostSlotGesture::matches(event.mods))
    {
        juce::Rectangle<int> region;
        HostSlotGesture::Assignment assignment;
        if (isBypassIndicatorAt(point) && canUseBypassIndicator())
        {
            region = getBypassIndicatorBounds(RangeIndicator::boundsInside(*this, getValueBounds()));
            if (bypassIndicator.slotAssignment) assignment = bypassIndicator.slotAssignment();
        }
        else if (!quickActionsOpen() && !selectsByName() && canAdjustValue()
                 && getValueEditBounds().contains(point) && isValueInteractionAt(point))
        {
            region = getValueEditBounds();
            if (slotAssignment) assignment = slotAssignment();
        }
        slotGesture.begin(*this, event, region, std::move(assignment));
        return;
    }
    resetClickPending = false;
    linkClickPending = false;
    reverseStepClickPending = false;
    sortNamePointerDown = false;
    nameClickDown = false;
    // Where the press on the name already acts, the menu opens alongside it.
    if (opensControlMenu() && selectsByName() && event.originalComponent == this
        && event.mods.isLeftButtonDown() && !event.mods.isAnyModifierKeyDown()
        && !event.mods.isPopupMenu() && getSelectionNameBounds().contains(point))
        showControlMenu();
    const bool opensMenu = opensControlMenu() && !selectsByName();
    // A control that is off can still be picked into the menu cell.
    if ((opensMenu || ((onNameClick || onNameDrag) && isEnabled())) && !textInputActive && !quickActionsOpen()
        && event.originalComponent == this && event.mods.isLeftButtonDown()
        && !event.mods.isAnyModifierKeyDown() && !event.mods.isPopupMenu()
        && getSelectionNameBounds().contains(point))
    {
        nameClickDown = true;
        repaintValueOverlay(*this);
        return;
    }
    if (quickActionsOpen())
    {
        pointerDown = false;
        if (isBypassIndicatorAt(point) && canUseBypassIndicator() && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
        {
            bypassPressed = true;
            repaintValueOverlay(*this);
        }
        return;
    }
    const bool ctrlClick = (event.mods.isLeftButtonDown() || event.mods.isRightButtonDown())
        && event.mods.isCtrlDown() && !event.mods.isShiftDown()
        && !event.mods.isAltDown() && !event.mods.isCommandDown();
    const bool embedded = bool(getProperties().getWithDefault("embeddedValueRow", false));
    if (ctrlClick && (hasSeparateValueZone() || embedded))
    {
        pointerDown = false;
        const auto* linkEditor = findParentComponentOfClass<AvaAudioProcessorEditor>();
        const bool linking = linkEditor != nullptr && linkEditor->isParameterLinkMode();
        if (getValueEditBounds().contains(point))
        {
            // In PLK Ctrl+click on a value adds it to the group instead of resetting it.
            if (linking) linkClickPending = momentaryAction == nullptr;
            else resetClickPending = onResetRequested != nullptr && momentaryAction == nullptr;
            return;
        }
        if (linking) return;
        // Only the name row can start a dock selection. Gaps and the internal
        // control row are not alternative reset or dock targets.
        auto name = getControlTextBounds(*this, getValueBounds());
        name.setBottom(getMiddleRowBounds().getY() - controlInnerGap);
        if (!name.contains(point)) return;
        if (!embedded) selectionGesture.begin(*this, event);
        // A named value inside a composite ANA tile pins that whole tile.
        else if (!bool(getProperties().getWithDefault("embeddedValueOnly", false)))
            for (auto* parent = getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
                if (parent->getProperties().contains("anaTile"))
                {
                    selectionGesture.begin(*parent, event);
                    break;
                }
        return;
    }
    const auto* fieldForStrip = findParentComponentOfClass<ParameterField>();
    const auto emptyStrip = !hasBottomInternalControls()
        && (fieldForStrip == nullptr || fieldForStrip->getBottomComponentCount() == 0);
    const bool inFooter = !valueInFooter() && reservesInternalControlRow(*this, getValueBounds())
        && !(getParentComponent() != nullptr
             && bool(getParentComponent()->getProperties().getWithDefault("menuOnlyFooter", false)))
        && getInternalControlStrip(*this, getValueBounds()).contains(point);
    if (inFooter && (emptyStrip || (fieldForStrip != nullptr && fieldForStrip->hasQuickButton()))
        && !isBypassIndicatorAt(point)) return;
    if (selectionGesture.begin(*this, event))
    {
        pointerDown = false;
        setPressPreviewPosition(-1.0);
        return;
    }
    if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr
        && bool(field->getProperties().getWithDefault("readOnlyControl", false))) return;
    if (isBypassIndicatorAt(point) && canUseBypassIndicator() && event.mods.isLeftButtonDown())
    {
        bypassPressed = true;
        repaintValueOverlay(*this);
        return;
    }
    if (inFooter) return;
    // A physical secondary click on the value face steps a discrete list
    // or a viewport scroll backwards. Keep Ctrl-click reset/docking and
    // text popup gestures intact; do not start a continuous drag.
    if (event.mods.isRightButtonDown() && !event.mods.isLeftButtonDown()
        && !event.mods.isCtrlDown() && !event.mods.isAltDown() && !event.mods.isCommandDown())
    {
        const auto* scroll = findParentComponentOfClass<LocalContinuousControl>();
        const bool hasSteps = choiceCount() > 1 || (scroll != nullptr && scroll->onStepRequested)
            || (stepsByClick && stepsByClick());
        reverseStepClickPending = event.originalComponent == this
            && momentaryAction == nullptr && hasSteps && canAdjustValue()
            && getValueEditBounds().contains(point) && isValueInteractionAt(point);
        return;
    }
    if ((onMomentaryDrag != nullptr || selectsByName()) && momentaryAction != nullptr && canAdjustValue()
        && hasSeparateValueZone() && event.originalComponent == this && event.mods.isLeftButtonDown()
        && !event.mods.isAnyModifierKeyDown() && !event.mods.isPopupMenu())
    {
        auto name = getControlTextBounds(*this, getValueBounds());
        name.setBottom(getMiddleRowBounds().getY() - controlInnerGap);
        if (name.contains(point))
        {
            sortNamePointerDown = pointerDown = momentaryPressed = true;
            repaintValueOverlay(*this);
            return;
        }
    }
    if (selectsByName()) return;
    if (!event.mods.isLeftButtonDown() || event.originalComponent != this
        || !isValueInteractionAt(point))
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
            RangeIndicator::valueGestureBounds(*this, getValueBounds()),
            slider, choiceCount(), hideCursorOnDrag, isDiscreteChoiceEnabled, isScroll);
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
    sortNamePointerDown = false;
    if (!momentaryPressed) return;
    momentaryPressed = pointerDown = false;
    slider.setValue(momentaryRestingState ? slider.getMaximum() : slider.getMinimum(), juce::sendNotificationSync);
    setPressPreviewPosition(-1.0);
}

void ValueBoxComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (slotGesture.isActive()) return;
    if (nameClickDown)
    {
        if (onNameDrag && (nameDragging || event.getDistanceFromDragStart() >= 4))
        {
            if (!std::exchange(nameDragging, true))
            {
                setMouseCursor(juce::MouseCursor::DraggingHandCursor);
                juce::Component::beginDragAutoRepeat(40);
            }
            const auto action = onNameDrag;
            action(event, false);
            return;
        }
        repaintValueOverlay(*this);
        return;
    }
    if (quickActionsOpen() || resetClickPending || linkClickPending || reverseStepClickPending || selectionGesture.isActive()) return;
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
        const auto inside = isValueInteractionAt(event.getEventRelativeTo(this).getPosition());
        setPressPreviewPosition(inside ? 1.0 : -1.0);
    }

    if (directIndicator->isActive())
    {
        directIndicator->drag(event);
        if (directIndicator->wasDragged())
        {
            revealValue();
            showRangeActivity();
        }
        requestDragRepaint();
        return;
    }

}

bool ValueBoxComponent::opensControlMenu() const
{
    return findParentComponentOfClass<ParameterField>() != nullptr
        && !bool(getProperties().getWithDefault("embeddedValueRow", false));
}

void ValueBoxComponent::showControlMenu()
{
    if (auto* field = findParentComponentOfClass<ParameterField>())
        if (auto* editor = field->findParentComponentOfClass<AvaAudioProcessorEditor>())
            editor->showControlMenu(*field);
}

void ValueBoxComponent::mouseUp(const juce::MouseEvent& event)
{
    if (slotGesture.finish(*this, event)) return;
    if (std::exchange(nameClickDown, false))
    {
        if (std::exchange(nameDragging, false))
        {
            juce::Component::beginDragAutoRepeat(0);
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaintValueOverlay(*this);
            const auto drag = onNameDrag;
            if (drag) drag(event, true);
            return;
        }
        const auto action = onNameClick;
        const bool clicked = !event.mouseWasDraggedSinceMouseDown()
            && !event.mods.isPopupMenu() && !event.mods.isAnyModifierKeyDown()
            && getSelectionNameBounds().contains(event.getEventRelativeTo(this).getPosition());
        repaintValueOverlay(*this);
        if (!clicked) return;
        if (opensControlMenu()) showControlMenu();
        if (action && isEnabled()) action();
        return;
    }
    if (selectionGesture.finish(event)) return;
    if (std::exchange(reverseStepClickPending, false))
    {
        const auto point = event.getEventRelativeTo(this).getPosition();
        if (canAdjustValue() && momentaryAction == nullptr
            && !event.mouseWasDraggedSinceMouseDown()
            && getValueEditBounds().contains(point) && isValueInteractionAt(point))
        {
            if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>();
                scroll != nullptr && scroll->onStepRequested)
            {
                const auto safe = juce::Component::SafePointer<ValueBoxComponent>(this);
                scroll->stepByClick(-1);
                if (safe != nullptr) safe->showRangeActivity();
            }
            else if (choiceCount() > 1)
            {
                showRangeActivity();
                stepDiscreteChoice(-1);
            }
            else if (stepsByClick && stepsByClick())
            {
                showRangeActivity();
                onClickStep(-1);
            }
        }
        return;
    }
    if (std::exchange(linkClickPending, false))
    {
        if (!event.mouseWasDraggedSinceMouseDown()
            && getValueEditBounds().contains(event.getEventRelativeTo(this).getPosition()))
            if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
                editor->toggleControlManualSelection(*this);
        repaintValueOverlay(*this);
        return;
    }
    if (std::exchange(resetClickPending, false))
    {
        const auto* field = findParentComponentOfClass<ParameterField>();
        if (interactionEnabled && isEnabled() && !textInputActive
            && !event.mouseWasDraggedSinceMouseDown()
            && getValueEditBounds().contains(event.getEventRelativeTo(this).getPosition())
            && (field == nullptr || !bool(field->getProperties().getWithDefault("readOnlyControl", false))))
        {
            const auto reset = onResetRequested;
            if (reset != nullptr)
            {
                const auto safe = juce::Component::SafePointer<ValueBoxComponent>(this);
                reset();
                if (safe != nullptr) safe->showRangeActivity();
            }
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
        const auto clicked = (selectsByName() ? sortNamePointerDown && !event.mouseWasDraggedSinceMouseDown()
                                             : !sortNamePointerDown)
            && isValueInteractionAt(event.getEventRelativeTo(this).getPosition())
            && !event.mods.isPopupMenu() && interactionEnabled && isEnabled();
        const auto action = momentaryAction;
        cancelMomentaryPress();
        if (clicked && action != nullptr) action();
        return;
    }
    if (std::exchange(bypassPressed, false))
    {
        repaint();
        if (isBypassIndicatorAt(event.getEventRelativeTo(this).getPosition()) && canUseBypassIndicator())
        {
            bypassIndicator.toggle();
            repaintValueOverlay(*this);
        }
        return;
    }

    if (quickActionsOpen()) return;
    const auto bodyWasHeld = std::exchange(pointerDown, false);
    if (bodyWasHeld) repaintValueOverlay(*this);
    if (directIndicator->isActive())
    {
        const auto dragged = directIndicator->wasDragged();
        finishIndicatorDrag();
        if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>())
            scroll->finishScrollGesture();
        if (dragged) showRangeActivity();
        // Use the same release-to-step gesture as discrete controls: a plain
        // click advances one tile/row; Shift+click steps back. The callback
        // belongs only to viewport scroll tiles, not numeric controls.
        if (!dragged && bodyWasHeld && !event.mouseWasDraggedSinceMouseDown()
            && !event.mods.isPopupMenu() && !event.mods.isCtrlDown()
            && !event.mods.isAltDown() && canAdjustValue()
            && isValueInteractionAt(event.getEventRelativeTo(this).getPosition()))
        {
            if (auto* scroll = findParentComponentOfClass<LocalContinuousControl>())
            {
                const auto safe = juce::Component::SafePointer<ValueBoxComponent>(this);
                scroll->stepByClick(event.mods.isShiftDown() ? -1 : 1);
                if (safe != nullptr) safe->showRangeActivity();
                return;
            }
        }
        if (dragged || !bodyWasHeld)
        {
            // A compact dock click without dragging can open the native
            // numeric editor; dragging retains the value gesture.
            if (!hasSeparateValueZone() && !dragged && !event.mouseWasDraggedSinceMouseDown()
                && !event.mods.isPopupMenu() && !event.mods.isCtrlDown()
                && !event.mods.isAltDown() && canAdjustValue()
                && choiceCount() == 0 && textInputEnabled
                && !(stepsByClick && stepsByClick()))
                if (const auto* field = findParentComponentOfClass<ParameterField>();
                    field != nullptr && field->getProperties().contains("quickAccessSelectionKey"))
                {
                    showRangeActivity();
                    showEditor();
                }
            if (dragged || !(stepsByClick && stepsByClick()))
                return;
        }
    }
    if (!bodyWasHeld)
        return;

    // Discrete and toggle actions commit on mouse release inside their
    // interaction region. Continuous drag stays handled
    // above by directIndicator and never reaches this branch when dragged.
    const auto clicked = isValueInteractionAt(event.getEventRelativeTo(this).getPosition())
        && !event.mods.isPopupMenu();

    setPressPreviewPosition(-1.0);

    if (stepsByClick && stepsByClick())
    {
        if (!canAdjustValue() || !clicked || event.mouseWasDraggedSinceMouseDown()) return;
        showRangeActivity();
        onClickStep(event.mods.isShiftDown() && !event.mods.isCtrlDown()
            && !event.mods.isAltDown() ? -1 : 1);
        return;
    }

    // Both toggle-style controls and two-item discrete choices commit only
    // when released inside; a release outside cancels either kind of click.
    if (isTwoPositionChoice())
    {
        // Two-item lists and true toggles are click-only. A drag must not
        // commit a different option, even when released inside the value row.
        if (!canAdjustValue() || !clicked || event.mouseWasDraggedSinceMouseDown()) return;
        showRangeActivity();
        stepDiscreteChoice(event.mods.isShiftDown() && !event.mods.isCtrlDown()
            && !event.mods.isAltDown() ? -1 : 1);
        return;
    }

    if (clicked)
    {
        showRangeActivity();
        if (canAdjustValue() && choiceCount() > 1)
            stepDiscreteChoice(event.mods.isShiftDown() && !event.mods.isCtrlDown()
                && !event.mods.isAltDown() ? -1 : 1);
        else if (interactionEnabled && choiceCount() == 0)
            showEditor();
    }
}

void ValueBoxComponent::stepDiscreteChoice(int direction)
{
    const auto count = choiceCount();
    if (count < 2 || momentaryAction != nullptr || !canAdjustValue()) return;
    if (isBinaryToggle() && onBinaryToggleRequested)
    {
        const auto action = onBinaryToggleRequested;
        action();
        return;
    }
    const auto selected = juce::roundToInt(RangeIndicator::rangePosition(slider) * (count - 1));
    auto next = isBinaryToggle() ? 1 - selected : selected + direction;
    while (juce::isPositiveAndBelow(next, count)
        && isDiscreteChoiceEnabled != nullptr && !isDiscreteChoiceEnabled(next))
    {
        if (count == 2) return;
        next += direction;
    }
    if (juce::isPositiveAndBelow(next, count))
    {
        juce::Slider::ScopedDragNotification gesture(slider);
        slider.setValue(slider.proportionOfLengthToValue(double(next) / double(count - 1)), juce::sendNotificationSync);
    }
}

void ValueBoxComponent::mouseExit(const juce::MouseEvent&)
{
    if (valueVisible && !directIndicator->isActive())
        valueTransitionAt = juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
    else if (!valueVisible && !directIndicator->isActive() && !textInputActive)
    {
        valueTransitionAt = 0.0;
        valueFrame.stop();
    }
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else repaint();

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
    const auto point = event.getEventRelativeTo(this).getPosition();
    if (quickActionsOpen() || !isValueInteractionAt(point)) return;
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

    const auto rail = RangeIndicator::valueGestureBounds(*this, getValueBounds());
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
    showRangeActivity();
    if (stepWheelEnabled)
    {
        lastWheelValue = slider.getValue();
        wheelRemainder = position - RangeIndicator::rangePosition(slider);
    }
}

void ValueBoxComponent::mouseMove(const juce::MouseEvent&)
{
    if (interactionEnabled && isEnabled() && !valueFrame.isRunning()) valueFrame.start();
    // The thumb is drawn in the editor's overlay, not in this component.
    // Refresh that overlay while hovering a manually marked control, even
    // when the cursor moves within the same ValueBox.
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else repaint();
}

void ValueBoxComponent::mouseEnter(const juce::MouseEvent&)
{
    if (interactionEnabled && isEnabled()
        && (numericControlEnabled || choiceCount() > 0 || momentaryAction != nullptr || textInputEnabled))
    {
        valueTransitionAt = valueVisible ? 0.0 : juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
        if (!valueFrame.isRunning()) valueFrame.start();
    }
    if (isManualControlSelected(*this)) repaintValueOverlay(*this);
    else repaint();
    if (auto* parent = getParentComponent()) parent->repaint();
}

void ValueBoxComponent::showEditor()
{
    if (!textInputEnabled || textInputActive || choiceCount() > 0
        || !interactionEnabled || !isEnabled()) return;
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
    // A successful numeric commit is a user gesture even while the inline
    // editor is still active; cancellation and invalid input never get here.
    showRangeActivity(true);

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

