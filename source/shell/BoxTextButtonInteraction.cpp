#include "Controls.h"

#include <utility>

void BoxTextButton::enablementChanged()
{
    if (! isEnabled())
    {
        pointerDown = false;
        quickPointerDown = false;
        renameClickPending = false;
        dragActive = false;
        pressedBottomIndicator = -1;
    }

    repaint();
}

void BoxTextButton::mouseDown(const juce::MouseEvent& event)
{
    if (HostSlotGesture::matches(event.mods))
    {
        juce::Rectangle<int> region;
        HostSlotGesture::Assignment assignment;
        const int index = bottomIndicatorAt(event.getPosition());
        if (index >= 0)
        {
            const auto& indicator = bottomIndicators[size_t(index)];
            if (indicator.write && indicator.state() >= 0 && indicator.slotAssignment)
            {
                region = getBottomIndicatorBounds(index);
                assignment = indicator.slotAssignment();
            }
        }
        slotGesture.begin(*this, event, region, std::move(assignment));
        return;
    }
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    renameClickPending = false;
    captionPointerDown = false;
    quickPointerDown = false;
    if (isQuickActionButtonAt(event.getPosition()))
    {
        if (isEnabled() && hasQuickActions() && event.mods.isLeftButtonDown() && !event.mods.isAnyModifierKeyDown())
            quickPointerDown = true;
        repaint();
        return;
    }
    if (quickActionsOpen && bottomIndicatorAt(event.getPosition()) < 0) return;
    if (reservesInternalControlRow(*this, getLocalBounds())
        && getInternalControlStrip(*this, getLocalBounds()).contains(event.getPosition())
        && bottomIndicatorAt(event.getPosition()) < 0) return;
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

    if (bool(getProperties().getWithDefault("moduleChainTile", false))
        && !getDockNameBounds().contains(event.getPosition())) return;

    if (bool(getProperties().getWithDefault("rowReadout", false)))
    {
        if (!bool(getProperties().getWithDefault("rowReadoutDrag", false))
            || !getActionBounds().contains(event.getPosition())) return;
    }
    else if (bool(getProperties().getWithDefault("informationalReadout", false))) return;

    // The routing rename gesture belongs to the caption, never to OPEN.
    if (onShiftClick != nullptr && event.mods.isLeftButtonDown()
        && !event.mods.isPopupMenu() && event.mods.isShiftDown()
        && !event.mods.isCtrlDown() && !event.mods.isAltDown() && !event.mods.isCommandDown())
    {
        renameClickPending = getDockNameBounds().contains(event.getPosition());
        pointerDown = false;
        return;
    }

    if (selectsByName() && !getDockNameBounds().contains(event.getPosition())) return;
    if (hasActionRow() && !getActionBounds().contains(event.getPosition()))
    {
        // Pinned navigation tiles drag from the caption, not the action row.
        const bool captionDrag = dragFromNameOnly && onControlDrag != nullptr
            && getDockNameBounds().contains(event.getPosition());
        // Keep the existing Ctrl-click permanent removal shortcut on the name.
        const bool moduleRemove = bool(getProperties().getWithDefault("moduleChainTile", false))
            && event.mods.isCtrlDown()
            && getDockNameBounds().contains(event.getPosition());
        if (!captionDrag && !moduleRemove && !selectsByName()) return;
    }

    const auto modifiedClick = (onModifiedClick != nullptr
        && (event.mods.isAltDown() || event.mods.isCtrlDown()))
        || (onControlDrag != nullptr && event.mods.isCtrlDown() && ! event.mods.isAltDown());
    if (! event.mods.isLeftButtonDown() || (event.mods.isPopupMenu() && ! modifiedClick))
        return;

    clickModifiers = event.mods;
    captionPointerDown = (dragFromNameOnly || selectsByName()) && getDockNameBounds().contains(event.getPosition());
    controlDragActive = false;
    pointerDown = true;
    dragActive = false;
    repaint();
    if (bool(getProperties().getWithDefault("moduleCatalogTile", false))) updateMouseCursor();
}

void BoxTextButton::mouseDrag(const juce::MouseEvent& event)
{
    if (slotGesture.isActive()) return;
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    if (quickPointerDown || quickActionsOpen || renameClickPending || selectionGesture.isActive()) return;
    if (! isEnabled())
        return;

    if (pressedBottomIndicator >= 0 && pressedBottomIndicator != dragHandleBottomIndicator)
        return;

    // Legacy dedicated drag handles, if configured, remain isolated.
    if (dragHandleBottomIndicator >= 0 && pressedBottomIndicator != dragHandleBottomIndicator)
        return;

    if (! pointerDown)
        return;

    const auto dragGesture = dragRequiresControl
        ? clickModifiers.isCtrlDown() && !clickModifiers.isAltDown()
        : !clickModifiers.isAnyModifierKeyDown();
    if (onControlDrag != nullptr && dragGesture
        && (controlDragActive || ((!dragFromNameOnly || captionPointerDown)
                                  && event.getDistanceFromDragStart() >= 4)))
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
    if (slotGesture.finish(*this, event)) return;
    if(bool(getProperties().getWithDefault("passiveIndicator",false)))return;
    if (std::exchange(quickPointerDown, false))
    {
        if (isEnabled() && hasQuickActions() && isQuickActionButtonAt(event.getPosition()) && !event.mouseWasDraggedSinceMouseDown())
        {
            quickActionsOpen = !quickActionsOpen;
            resized();
        }
        repaint();
        return;
    }
    if (selectionGesture.finish(event)) return;
    if (std::exchange(renameClickPending, false))
    {
        if (isEnabled() && !event.mouseWasDraggedSinceMouseDown()
            && getDockNameBounds().contains(event.getPosition())
            && getDockNameBounds().contains(event.getMouseDownPosition()))
        {
            const auto action = onShiftClick;
            if (action != nullptr) action();
        }
        return;
    }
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

    if (! isEnabled() || quickActionsOpen)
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
        && getDockNameBounds().contains(event.getPosition())
        && getDockNameBounds().contains(event.getMouseDownPosition());
    const auto shouldClick = pointerDown && !dragActive
        && contains(event.getPosition())
        && (selectsByName() ? !event.mouseWasDraggedSinceMouseDown()
            && getDockNameBounds().contains(event.getPosition())
            && getDockNameBounds().contains(event.getMouseDownPosition())
            : (!hasActionRow() || actCtrlClick || (getActionBounds().contains(event.getPosition())
                && getActionBounds().contains(event.getMouseDownPosition()))))
        && !(reservesInternalControlRow(*this, getLocalBounds())
             && getInternalControlStrip(*this, getLocalBounds()).contains(event.getPosition()));
    pointerDown = false;
    dragActive = false;
    repaint();
    if (bool(getProperties().getWithDefault("moduleCatalogTile", false))) updateMouseCursor();

    if (! shouldClick)
        return;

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
