#include "Controls.h"

#include <utility>

void BoxTextButton::enablementChanged()
{
    if (! isEnabled())
    {
        pointerDown = false;
        dragActive = false;
        pressedBottomIndicator = -1;
    }

    repaint();
}

void BoxTextButton::mouseDown(const juce::MouseEvent& event)
{
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    if (!hasBottomInternalControls() && reservesInternalControlRow(*this, getLocalBounds())
        && getInternalControlStrip(*this, getLocalBounds()).contains(event.getPosition())) return;
    if (!bool(getProperties().getWithDefault("preserveCtrlClick", false)) && selectionGesture.begin(*this, event))
    {
        pointerDown = false;
        return;
    }
    if (!bool(getProperties().getWithDefault("preserveCtrlClick", false)) && hasActionRow()
        && event.mods.isCtrlDown() && !event.mods.isAltDown()
        && !event.mods.isShiftDown() && !event.mods.isCommandDown()
        && !getDockNameBounds().contains(event.getPosition())) return;
    if (!isEnabled()) return;
    const auto bottom = bottomIndicatorAt(event.getPosition());
    if (bottom >= 0 && event.mods.isLeftButtonDown())
    {
        const auto& indicator = bottomIndicators[static_cast<size_t>(bottom)];
        if (indicator.write == nullptr || indicator.state() < 0) return;
        pressedBottomIndicator = bottom;
        if (bottom == dragHandleBottomIndicator && onControlDrag != nullptr)
        {
            clickModifiers = event.mods;
            controlDragActive = false;
            pointerDown = true;
            dragActive = false;
        }
        repaint();
        return;
    }

    if (bool(getProperties().getWithDefault("rowReadout", false)))
    {
        if (!bool(getProperties().getWithDefault("rowReadoutDrag", false))
            || !getActionBounds().contains(event.getPosition())) return;
    }
    else if (bool(getProperties().getWithDefault("informationalReadout", false))) return;

    if (hasActionRow() && !getActionBounds().contains(event.getPosition()))
    {
        // Module captions no longer act as drag handles. Keep the existing
        // ACT Ctrl-click permanent removal shortcut on the caption.
        if (!bool(getProperties().getWithDefault("moduleChainTile", false))
            || !event.mods.isCtrlDown()
            || !getControlTextBounds(*this, getLocalBounds()).contains(event.getPosition())) return;
    }

    const auto modifiedClick = (onShiftClick != nullptr && event.mods.isShiftDown())
        || (onModifiedClick != nullptr
        && (event.mods.isAltDown() || event.mods.isCtrlDown()))
        || (onControlDrag != nullptr && event.mods.isCtrlDown() && ! event.mods.isAltDown());
    if (! event.mods.isLeftButtonDown() || (event.mods.isPopupMenu() && ! modifiedClick))
        return;

    clickModifiers = event.mods;
    controlDragActive = false;
    pointerDown = true;
    dragActive = false;
    repaint();
}

void BoxTextButton::mouseDrag(const juce::MouseEvent& event)
{
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    if (selectionGesture.isActive()) return;
    if (! isEnabled())
        return;

    if (pressedBottomIndicator >= 0 && pressedBottomIndicator != dragHandleBottomIndicator)
        return;

    // In CAT, only SORT starts a reorder; ADD remains a click action.
    if (dragHandleBottomIndicator >= 0 && pressedBottomIndicator != dragHandleBottomIndicator)
        return;

    if (! pointerDown)
        return;

    const auto dragGesture = dragRequiresControl
        ? clickModifiers.isCtrlDown() && !clickModifiers.isAltDown()
        : !clickModifiers.isAnyModifierKeyDown();
    if (onControlDrag != nullptr && dragGesture
        && (controlDragActive || event.getDistanceFromDragStart() >= 4))
    {
        const auto starting = ! controlDragActive;
        controlDragActive = true;
        dragActive = true;
        repaint();
        if (starting && onControlDragStarted != nullptr)
            onControlDragStarted();
        if(starting){auto input=event.source;input.forceMouseCursorUpdate();}
        const auto action = onControlDrag;
        action(event, false);
        return;
    }

    // Movement alone is not a drag. A non-drag click is committed when the
    // mouse is released inside this button, even after a long press or a
    // temporary excursion outside. dragActive is set only by onControlDrag.
}

void BoxTextButton::mouseUp(const juce::MouseEvent& event)
{
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    if (selectionGesture.finish(event)) return;
    if (pressedBottomIndicator >= 0)
    {
        const auto index = std::exchange(pressedBottomIndicator, -1);
        repaint();
        if (index == dragHandleBottomIndicator)
        {
            // A drag release must reach the normal controlDragActive branch.
            // A simple SORT click has no effect on the order or ADD action.
            if (!controlDragActive)
            {
                pointerDown = false;
                dragActive = false;
                return;
            }
        }
        else
        {
            if (isEnabled() && bottomIndicatorAt(event.getPosition()) == index)
            {
                const auto indicator = bottomIndicators[static_cast<size_t>(index)];
                indicator.toggle();
            }
            return;
        }
    }

    if (! isEnabled())
        return;

    if (controlDragActive)
    {
        controlDragActive = false;
        pointerDown = false;
        dragActive = false;
        repaint();
        const auto action = onControlDrag;
        if (action != nullptr)
            action(event, true);
        auto input=event.source;input.forceMouseCursorUpdate();
        return;
    }

    // The release position is authoritative for clicks; only an actual
    // onControlDrag gesture suppresses the click.
    const auto actCtrlClick = bool(getProperties().getWithDefault("moduleChainTile", false))
        && clickModifiers.isCtrlDown()
        && getControlTextBounds(*this, getLocalBounds()).contains(event.getPosition())
        && getControlTextBounds(*this, getLocalBounds()).contains(event.getMouseDownPosition());
    const auto shouldClick = pointerDown && !dragActive
        && contains(event.getPosition())
        && (!hasActionRow() || actCtrlClick || (getActionBounds().contains(event.getPosition())
            && getActionBounds().contains(event.getMouseDownPosition())))
        && !(reservesInternalControlRow(*this, getLocalBounds())
             && getInternalControlStrip(*this, getLocalBounds()).contains(event.getPosition()));
    pointerDown = false;
    dragActive = false;
    repaint();

    if (! shouldClick)
        return;

    if (onShiftClick && clickModifiers.isShiftDown() && !clickModifiers.isCtrlDown() && !clickModifiers.isAltDown())
    {
        const auto action = onShiftClick;
        action();
        return;
    }

    if (onModifiedClick != nullptr && (clickModifiers.isAltDown() || clickModifiers.isCtrlDown()))
    {
        const auto action = onModifiedClick;
        action(clickModifiers);
        return;
    }

    if (clickOnRelease == ClickOnRelease::withoutFlash) internalClickCallback(clickModifiers);
    else if (clickOnRelease == ClickOnRelease::withFlash) triggerClick();
}

void BoxTextButton::mouseExit(const juce::MouseEvent&)
{
    if (isEnabled()) repaint();
}

void BoxTextButton::mouseEnter(const juce::MouseEvent&)
{
    if (isEnabled()) repaint();
}
