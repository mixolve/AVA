#include "Controls.h"
#include "ValueEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

BoxTextButton::BoxTextButton()
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    (void) getMouseCursor();
}

void BoxTextButton::setSelectionHighlighted(const bool shouldBeActive)
{
    if (selectionHighlighted == shouldBeActive)
        return;

    selectionHighlighted = shouldBeActive;
    repaint();
}

bool BoxTextButton::hasActiveHighlight() const noexcept
{
    return isEnabled() && (selectionHighlighted || getToggleState());
}

void BoxTextButton::paintOutline(juce::Graphics& graphics,const juce::Rectangle<int> bounds) const
{
    ControlAppearance style;
    const juce::Graphics::ScopedSaveState saved(graphics);
    graphics.reduceClipRegion(bounds);
    style.paintFrame(graphics, bounds);
}

void BoxTextButton::setInteractionOutlineEnabled(const bool shouldEnable) noexcept
{
    interactionOutlineEnabled = shouldEnable;
}

void BoxTextButton::setFillColour(const juce::Colour colour) noexcept
{
    if (fillColour == colour)
        return;

    fillColour = colour;
    repaint();
}

void BoxTextButton::setBottomIndicator(int index, ValueBoxComponent::BottomIndicator indicator, juce::String label)
{
    jassert(juce::isPositiveAndBelow(index, int(bottomIndicators.size())));
    if (!juce::isPositiveAndBelow(index, int(bottomIndicators.size()))) return;
    if (label.isNotEmpty()) bottomIndicatorLabels[size_t(index)] = std::move(label);
    bottomIndicators[static_cast<size_t>(index)] = std::move(indicator);
    bottomIndicatorVisible[static_cast<size_t>(index)] = true;
    repaint();
}

void BoxTextButton::mirrorReadoutIndicators(BoxTextButton& source)
{
    auto safe = juce::Component::SafePointer<BoxTextButton>(&source);
    for (int index = 0; index < int(bottomIndicators.size()); ++index)
    {
        const auto slot = static_cast<size_t>(index);
        if (!source.bottomIndicatorVisible[slot]) continue;
        ValueBoxComponent::BottomIndicator indicator;
        indicator.read = [safe, slot] { return safe != nullptr ? safe->bottomIndicators[slot].state() : -1; };
        if (source.bottomIndicators[slot].write)
            indicator.write = [safe, slot](bool active)
            {
                if (safe != nullptr)
                    if (const auto action = safe->bottomIndicators[slot].write) action(active);
            };
        indicator.slotAssignment = [safe, slot] { return safe != nullptr && safe->bottomIndicators[slot].slotAssignment
            ? safe->bottomIndicators[slot].slotAssignment() : HostSlotGesture::Assignment{}; };
        setBottomIndicator(index, std::move(indicator), source.bottomIndicatorLabels[slot]);
    }
}

bool BoxTextButton::hasQuickButton() const
{
    return reservesInternalControlRow(*this, getLocalBounds());
}

bool BoxTextButton::isQuickIndicator(int index) const
{
    return juce::isPositiveAndBelow(index, int(bottomIndicators.size()))
        && bottomIndicatorVisible[size_t(index)] && bottomIndicators[size_t(index)].write != nullptr
        && !(index == 0 && bool(getProperties().getWithDefault("readoutFooterAction", false)));
}

bool BoxTextButton::hasQuickActions() const
{
    // This tile has only three indicator slots; four actions cannot occur.
    return false;
}

juce::Rectangle<int> BoxTextButton::getBottomIndicatorBounds(int index) const
{
    if (hasQuickButton())
    {
        // Two row strip tiles show only their switch; the arrows are in the menu.
        if (bool(getProperties().getWithDefault("menuOnlyFooter", false)))
            return bool(getProperties().getWithDefault("routingPinnedTile", false)) && index == 0
                ? getActionBounds() : juce::Rectangle<int>();
        if (bool(getProperties().getWithDefault("routingPinnedTile", false)))
            return index == 0 ? getActionBounds()
                : controlStripCell(getInternalControlStrip(*this, getLocalBounds()), index - 1, 2);
        if (bool(getProperties().getWithDefault("moduleCatalogTile", false)))
            return controlStripCell(getInternalControlStrip(*this, getLocalBounds()), index == 0 ? 0 : 1, 2);
        if (index == 0 && bool(getProperties().getWithDefault("readoutFooterAction", false)))
        {
            const auto strip = getInternalControlStrip(*this, getLocalBounds());
            return hasQuickActions() ? strip.withLeft(controlStripCell(strip, 1, 3).getX()) : strip;
        }
        if (hasQuickActions() && isQuickIndicator(index))
        {
            if (!quickActionsOpen) return {};
            int count = 0, slot = 0;
            for (int i = 0; i < int(bottomIndicators.size()); ++i)
                if (isQuickIndicator(i)) { ++count; if (i < index) ++slot; }
            auto area = getControlTextBounds(*this, getLocalBounds());
            auto top = area.removeFromTop(juce::jmax(0, (area.getHeight() - controlInnerGap) / 2));
            area.removeFromTop(juce::jmin(controlInnerGap, area.getHeight()));
            const auto first = (count + 1) / 2;
            return slot < first ? controlStripCell(top, slot, juce::jmax(1, first))
                : controlStripCell(area, slot - first, juce::jmax(1, count - first));
        }
        // Up to three actions/readouts share the entire footer.
        const auto columns = juce::jmax(1, int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.end(), true)));
        const auto slot = int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.begin() + index, true));
        return controlStripCell(getInternalControlStrip(*this, getLocalBounds()), slot, columns);
    }
    const auto columns = juce::jmax(1, int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.end(), true)));
    const auto slot = int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.begin() + index, true));
    return controlStripCell(getInternalControlStrip(*this, getLocalBounds()), slot, columns);
}

juce::Rectangle<int> BoxTextButton::getQuickActionBounds() const
{
    return controlStripCell(getInternalControlStrip(*this, getLocalBounds()), 0, 3);
}

int BoxTextButton::bottomIndicatorAt(juce::Point<int> point) const
{
    for (int index = 0; index < int(bottomIndicators.size()); ++index)
        if (bottomIndicatorVisible[static_cast<size_t>(index)] && getBottomIndicatorBounds(index).contains(point))
            return index;
    return -1;
}

void BoxTextButton::setTextJustification(const juce::Justification justification) noexcept
{
    textJustification = justification;
    repaint();
}

void BoxTextButton::flashConfirmation()
{
    confirmationFlashActive = true;
    repaint();
    juce::Timer::callAfterDelay(120, [safeThis = juce::Component::SafePointer<BoxTextButton>(this)]
    {
        if (safeThis == nullptr)
            return;
        safeThis->confirmationFlashActive = false;
        safeThis->repaint();
    });
}

juce::MouseCursor BoxTextButton::getMouseCursor()
{
    static const juce::MouseCursor moveCursor(juce::MouseCursor::DraggingHandCursor);
    const bool sortHover = isEnabled() && onControlDrag != nullptr && !quickActionsOpen
        && (!dragFromNameOnly || getDockNameBounds().contains(getMouseXYRelative()))
        && bottomIndicatorAt(getMouseXYRelative()) < 0 && !isQuickActionButtonAt(getMouseXYRelative());
    const bool targetHover = moveTargetAvailable
        && (!getProperties().contains("hostSlotTileTitle") || getDockNameBounds().contains(getMouseXYRelative()));
    if (bool(getProperties().getWithDefault("moduleCatalogTile", false)))
        return (controlDragActive || (pointerDown && captionPointerDown))
            ? moveCursor : juce::TextButton::getMouseCursor();
    return (controlDragActive || targetHover || sortHover) ? moveCursor : juce::TextButton::getMouseCursor();
}

void BoxTextButton::setMoveTargetAvailable(const bool available)
{
    if (moveTargetAvailable == available) return;
    moveTargetAvailable = available;
    // Target activation must not force a native cursor update for every row.
    if (isMouseHovering(*this)) updateMouseCursor();
}

void BoxTextButton::setDragTargetHighlighted(const bool shouldShow) noexcept
{
    if (dragTargetHighlighted == shouldShow)
        return;

    dragTargetHighlighted = shouldShow;
    repaint();
}

void BoxTextButton::refreshBottomIndicatorStates()
{
    bool changed = false;
    for (size_t index = 0; index < bottomIndicators.size(); ++index)
    {
        const auto state = bottomIndicatorVisible[index] ? bottomIndicators[index].state() : -1;
        if (lastBottomIndicatorStates[index] != state)
        {
            lastBottomIndicatorStates[index] = state;
            changed = true;
        }
    }
    if (changed) repaint();
}

void BoxTextButton::paintBottomIndicators(juce::Graphics& graphics)
{
    if (hasQuickActions())
    {
        const auto q = getQuickActionBounds();
        const bool enabled = isEnabled() && hasQuickActions();
        const auto hover = enabled && isMouseHovering(*this, q);
        juce::Rectangle<int> face;
        const auto ink = paintInternalControl(graphics, q, enabled, enabled && quickActionsOpen,
            enabled && quickPointerDown, hover && !quickPointerDown, false, true, &face);
        drawEmbeddedButtonText(graphics, "MENU", face, ink);
    }
    for (int index = 0; index < int(bottomIndicators.size()); ++index)
            if (bottomIndicatorVisible[static_cast<size_t>(index)])
            {
                const auto& indicator = bottomIndicators[static_cast<size_t>(index)];
                const auto bounds = getBottomIndicatorBounds(index);
                if (bounds.isEmpty()) continue;
                indicator.paint(graphics, bounds, isEnabled());
                const auto* region = index == 0 ? "box.bottom0" : index == 1 ? "box.bottom1" : "box.bottom2";
                RangeIndicator::paintHover(graphics, *this, *this, bounds,
                    isEnabled() && indicator.write != nullptr && indicator.state() >= 0,
                    pressedBottomIndicator == index, region,
                    indicator.write != nullptr && indicator.state() == 1);
                const auto canHover = isEnabled() && indicator.write != nullptr && indicator.state() >= 0;
                const auto inverted = pressedBottomIndicator != index
                    && isHoverInversionReady(*this, canHover && isMouseHovering(*this, bounds), region);
                const auto source = ava::ui_svg::controlFaceSource(
                    canHover && indicator.state() == 1, pressedBottomIndicator == index,
                    inverted, ava::ui_svg::ColourSource::state);
                const auto colour = ava::ui_svg::textColourFor(source);
                const auto& text = bottomIndicatorLabels[size_t(index)];
                const bool depressed = indicator.write == nullptr || ava::ui_svg::isWhiteControlFace(source);
                drawEmbeddedButtonText(graphics, text, controlFaceTextBounds(bounds, depressed), colour);
            }
}

void BoxTextButton::setReadoutActionRow(juce::Component& row)
{
    if (auto* previous = readoutActionRow.getComponent(); previous != nullptr && previous != &row)
        removeChildComponent(previous);
    readoutActionRow = &row;
    getProperties().set("rowReadout", true);
    addAndMakeVisible(row);
    resized();
    repaint();
}

void BoxTextButton::setActionAccessory(const juce::String& label, std::function<void()> action,
                                       const juce::String& help)
{
    actionAccessory = std::make_unique<InternalControlButton>(label);
    actionAccessory->setButtonText(label);
    actionAccessory->getProperties().set("controlHelp", help);
    actionAccessory->onClick = std::move(action);
    addAndMakeVisible(*actionAccessory);
    resized();
    repaint();
}

void BoxTextButton::resized()
{
    if (actionAccessory != nullptr)
    {
        auto row = getControlTextBounds(*this, getLocalBounds());
        row = row.removeFromBottom(getActionBounds().getHeight());
        actionAccessory->setBounds(controlStripCell(row, 2, 3));
    }
    if (auto* row = readoutActionRow.getComponent())
    {
        row->setBounds(getActionBounds());
        row->setVisible(!quickActionsOpen || !hasQuickActions());
    }
}

bool BoxTextButton::selectsByName() const
{
    return bool(getProperties().getWithDefault("routingPinnedTile", false))
        || bool(getProperties().getWithDefault("pushPicksItem", false))
        || getProperties().contains("hostSlotTileTitle");
}

bool BoxTextButton::hasActionRow() const
{
    if (!reservesInternalControlRow(*this, getLocalBounds())) return false;
    // Routing instance tiles are push controls. Host slot fields and NST
    // status/drag surfaces are not ordinary action buttons.
    return selectsByName()
        || bool(getProperties().getWithDefault("pageCornerArrow", false))
        || (onClick != nullptr && clickOnRelease != ClickOnRelease::none
            && !getComponentID().startsWith("host-slot-")
            && !bool(getProperties().getWithDefault("passiveIndicator", false)));
}

juce::Rectangle<int> BoxTextButton::getDockNameBounds() const
{
    if (getProperties().contains("hostSlotTileTitle"))
    {
        auto area = getLocalBounds().reduced(controlEdgeInset);
        return area.removeFromTop(juce::jmin(area.getHeight(), controlContentRowHeight(getHeight())));
    }
    auto area = getControlTextBounds(*this, getLocalBounds());
    if (int(getProperties().getWithDefault("tileRows", 3)) == 1) return area;
    if (hasActionRow() || bool(getProperties().getWithDefault("rowReadout", false)))
        area.setBottom(getActionBounds().getY() - controlInnerGap);
    return area;
}

juce::Rectangle<int> BoxTextButton::getActionBounds() const
{
    auto area = getControlTextBounds(*this, getLocalBounds());
    const auto row = area.removeFromBottom(juce::jmin(juce::jmax(0, area.getHeight() - controlInnerGap),
                                                      controlContentRowHeight(getHeight())));
    return actionAccessory == nullptr ? row
        : controlStripCell(row, 0, 3).getUnion(controlStripCell(row, 1, 3));
}

void BoxTextButton::paintButton(juce::Graphics& graphics, const bool shouldDrawButtonAsHighlighted, const bool shouldDrawButtonAsDown)
{
    ava::manual_text::Scope manualText(*this, {}, false, ava::manual_text::isSingleCell(*this));
    if (!hasQuickActions() && quickActionsOpen)
    {
        quickActionsOpen = false;
        resized();
    }
    const auto active = hasActiveHighlight();
    juce::ignoreUnused(shouldDrawButtonAsHighlighted);
    const auto text = getButtonText();
    if (getProperties().contains("hostSlotTileTitle"))
    {
        ControlAppearance style;
        style.fillColour = fillColour;
        style.paint(graphics, getLocalBounds(), this);
        auto area = getLocalBounds().reduced(controlEdgeInset);
        const auto name = getDockNameBounds();
        area.setTop(name.getBottom());
        area.removeFromTop(juce::jmin(area.getHeight(), controlInnerGap));
        const bool hover = isEnabled() && (isMouseHovering(*this, name) || dragTargetHighlighted);
        const bool pressed = isEnabled() && (pointerDown || shouldDrawButtonAsDown || confirmationFlashActive);
        juce::Colour ink;
        const auto titleFace = paintControlTextButton(graphics, name, hover, active, pressed,
            uiGreyLight, false, false, &ink, controlNameAccent(*this));
        drawScrollableText(graphics, getProperties()["hostSlotTileTitle"].toString(), titleFace,
            makeUiFont(), juce::Justification::centred, 0.0f, ink);
        const auto instance = getProperties()["hostSlotInstanceName"].toString();
        if (text.isNotEmpty() || instance.isNotEmpty())
        {
            auto instanceRow = area.removeFromTop(juce::jmin(area.getHeight(), controlContentRowHeight(getHeight())));
            area.removeFromTop(juce::jmin(area.getHeight(), controlInnerGap));
            const auto drawRow = [&](const juce::String& value, juce::Rectangle<int> row)
            {
                if (row.isEmpty()) return;
                const auto face = paintControlTextButton(graphics, row, false, false, false,
                    uiGreyLight, false, true, &ink);
                drawScrollableText(graphics, value, face, makeUiFont(), juce::Justification::centred, 0.0f, ink);
            };
            drawRow(instance, instanceRow);
            drawRow(text, area);
        }
        return;
    }
    const bool pinned = bool(getProperties().getWithDefault("routingPinnedTile", false));
    if (hasActionRow())
    {
        const bool pick = selectsByName();
        ControlAppearance style;
        style.fillColour = pinned ? uiGreyDark : fillColour;
        if (pinned) style.frameColour = uiWhite;
        style.paint(graphics, getLocalBounds(), this);
        if (quickActionsOpen)
        {
            paintBottomIndicators(graphics);
            return;
        }
        auto caption = getControlTextBounds(*this, getLocalBounds());
        const auto action = getActionBounds();
        caption.setBottom(action.getY() - controlInnerGap);
        juce::Colour captionColour;
        const bool captionPressed = isEnabled() && (pick || dragFromNameOnly) && pressedBottomIndicator < 0
            && (controlDragActive || (pointerDown && captionPointerDown));
        const bool sortHover = isEnabled() && (pick || (dragFromNameOnly && onControlDrag != nullptr))
            && (isMouseHovering(*this, caption) || dragTargetHighlighted);
        const bool arrangeHover = bool(getProperties().getWithDefault("arrangementHover", false));
        const bool arrangePressed = bool(getProperties().getWithDefault("arrangementDragging", false));
        const auto face = paintControlTextButton(graphics, caption, (sortHover || arrangeHover) && !captionPressed, active, captionPressed || arrangePressed,
            isEnabled() ? uiGreyLight : uiIndicatorDisabled, active, false, &captionColour,
            !isManualControlSelected(*this) && !isEnabled() && bool(getProperties().getWithDefault("unitNavigationTile", false))
                ? juce::Colours::transparentBlack : controlNameAccent(*this), isManualControlSelected(*this));
        const auto name = visibleControlCaption(text).replaceCharacters("\r\n", "  ").trim();
        drawScrollableText(graphics, name, face, makeUiFont(), textJustification, 0.0f, captionColour);
        if (pick)
        {
            paintBottomIndicators(graphics);
            return;
        }
        const bool pressed = isEnabled() && pressedBottomIndicator < 0
            && !captionPressed
            && (pointerDown || shouldDrawButtonAsDown || confirmationFlashActive);
        const bool hovered = isHoverInversionReady(*this,
            isEnabled() && interactionOutlineEnabled && clickOnRelease != ClickOnRelease::none
                && isMouseHovering(*this, action), "box.body")
            || (isEnabled() && bool(getProperties().getWithDefault("osc.move.highlighted", false)));
        juce::Colour actionColour;
        const auto actionFace = paintControlTextButton(graphics, action, hovered, false, pressed,
            isEnabled() ? uiGreyLight : uiIndicatorDisabled, false, false, &actionColour);
        const auto label = bool(getProperties().getWithDefault("moduleCatalogTile", false)) ? "ADD"
            : bool(getProperties().getWithDefault("pageCornerArrow", false))
                || bool(getProperties().getWithDefault("pushOpensWindow", false)) ? "OPEN" : "PUSH";
        drawEmbeddedButtonText(graphics, label, actionFace, actionColour);
        paintBottomIndicators(graphics);
        return;
    }
    if (bool(getProperties().getWithDefault("rowReadout", false)))
    {
        ControlAppearance style;
        style.fillColour = fillColour;
        style.paint(graphics, getLocalBounds(), this);
        if (quickActionsOpen) { paintBottomIndicators(graphics); return; }
        const auto lines = juce::StringArray::fromLines(text);
        const auto middle = getActionBounds();
        const bool hasBottomValue = bool(getProperties().getWithDefault("rowReadoutBottomValue", false));
        // NST INFO: elapsed time fills the footer unless a Q action needs space.
        const auto strip = getInternalControlStrip(*this, getLocalBounds());
        const auto time = hasQuickActions() ? strip.withLeft(controlStripCell(strip, 1, 3).getX()) : strip;
        const std::array<juce::Rectangle<int>, 3> rows { getDockNameBounds(), middle, time };
        const bool nameOnly = int(getProperties().getWithDefault("tileRows", 3)) == 1;
        const int lineCount = nameOnly || readoutActionRow != nullptr
            || bool(getProperties().getWithDefault("nameRowOnly", false)) ? 1 : hasBottomValue ? 3 : 2;
        for (int i = 0; i < lineCount; ++i)
        {
            juce::Colour ink;
            // The name row answers the pointer like every other tile name.
            const bool nameHover = i == 0 && isEnabled() && isMouseHovering(*this, rows[0]);
            const bool chosen = i == 0 && bool(getProperties().getWithDefault("menuSource", false));
            const auto face = paintControlTextButton(graphics, rows[size_t(i)], nameHover, chosen,
                nameHover && isMouseButtonDown(),
                i == 0 ? uiGreyLight : uiIndicatorDisabled, chosen, i != 0, &ink,
                i == 0 ? controlNameAccent(*this) : juce::Colours::transparentBlack,
                i == 0 && isManualControlSelected(*this));
            const auto line = i < lines.size() ? lines[i] : juce::String();
            drawScrollableText(graphics, line, face, makeUiFont(), textJustification, 0.0f, ink);
        }
        paintBottomIndicators(graphics);
        return;
    }
    if (bool(getProperties().getWithDefault("routingCompensationButton", false))
        || bool(getProperties().getWithDefault("compactActionFace", false)))
    {
        // C is a genuine internal-control face, not a
        // reduced BoxTextButton tile. No background or outer frame is painted.
        const bool pressed = isEnabled() && (pointerDown || shouldDrawButtonAsDown
            || confirmationFlashActive);
        const bool hovered = isHoverInversionReady(*this,
            isEnabled() && isMouseHovering(*this) && !pressed, "routing.compensation");
        juce::Rectangle<int> face;
        const auto textColour = paintInternalControl(graphics, getLocalBounds(),
            isEnabled(), active, pressed, hovered, false, true, &face);
        drawEmbeddedButtonText(graphics, text, face, textColour);
        return;
    }
    ControlAppearance style;
    style.fillColour=fillColour;
    style.paintBackground(graphics,getLocalBounds(), this);

    const auto drawOuterBorder = [&graphics, this]
    {
        paintBottomIndicators(graphics);
        paintOutline(graphics, getLocalBounds());
    };

    drawOuterBorder();
    if (quickActionsOpen) return;

    const auto font = makeUiFont();
    const auto textBounds = getControlTextBounds(*this,getLocalBounds());
    const auto delayedHover = isHoverInversionReady(*this,
        isEnabled() && interactionOutlineEnabled && isMouseHovering(*this, textBounds), "box.body");

    const bool bodyHover = delayedHover || bool(getProperties().getWithDefault("arrangementHover", false))
        || (isEnabled() && onControlDrag != nullptr && isMouseHovering(*this, textBounds))
        || (isEnabled() && (dragTargetHighlighted || bool(getProperties().getWithDefault("osc.move.highlighted", false))));
    const bool bodyPressed = isEnabled() && (pointerDown || shouldDrawButtonAsDown || confirmationFlashActive
        || bool(getProperties().getWithDefault("arrangementDragging", false))
        || bool(getProperties().getWithDefault("routing.instance.dragging", false)));
    juce::Colour captionColour;
    const bool readout = bool(getProperties().getWithDefault("informationalReadout", false));
    const auto face = paintControlTextButton(graphics, textBounds, !readout && bodyHover, !readout && isEnabled() && active,
                                              !readout && bodyPressed, isEnabled() && !readout ? uiGreyLight : uiIndicatorDisabled,
                                              !readout && getToggleState(), readout, &captionColour,
                                              readout && !isManualControlSelected(*this) ? juce::Colours::transparentBlack : controlNameAccent(*this), isManualControlSelected(*this));
    const auto textInkBounds = face.reduced(int(getProperties().getWithDefault("textContentInset", 0)), 0);
    graphics.setFont(font);
    if (bool(getProperties().getWithDefault("threeLineStatusText", false)))
        drawMultilineStatusText(graphics, text, textInkBounds);
    else if (getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2)
    {
        drawCompactControlText(graphics, text, textInkBounds,
                                           textJustification, captionColour);
    }
    else if (bool(getProperties().getWithDefault("singleLineText", false)))
        drawScrollableText(graphics, text, textInkBounds, font, textJustification, 0.0f, captionColour);
    else if (bool(getProperties().getWithDefault("twoLineText", false))
             || std::abs(getHeight() - getSquareControlSize(*this)) <= 1)
        drawSquareControlText(graphics, text, textInkBounds, textJustification, true, captionColour);
    else
    {
        drawScrollableText(graphics, text, textInkBounds, font, textJustification, 0.0f, captionColour);
    }

}
