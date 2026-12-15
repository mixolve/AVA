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

juce::Rectangle<int> BoxTextButton::getBottomIndicatorBounds(int index) const
{
    const auto columns = juce::jmax(1, int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.end(), true)));
    const auto slot = int(std::count(bottomIndicatorVisible.begin(), bottomIndicatorVisible.begin() + index, true));
    return controlStripCell(getInternalControlStrip(*this, getLocalBounds()), slot, columns);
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
    return (controlDragActive || moveTargetAvailable) ? moveCursor : juce::TextButton::getMouseCursor();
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
        for (int index = 0; index < int(bottomIndicators.size()); ++index)
            if (bottomIndicatorVisible[static_cast<size_t>(index)])
            {
                const auto& indicator = bottomIndicators[static_cast<size_t>(index)];
                const auto bounds = getBottomIndicatorBounds(index);
                indicator.paint(graphics, bounds, isEnabled());
                const auto* region = index == 0 ? "box.bottom0" : index == 1 ? "box.bottom1" : "box.bottom2";
                RangeIndicator::paintHover(graphics, *this, *this, bounds,
                    isEnabled() && indicator.write != nullptr && indicator.state() >= 0,
                    pressedBottomIndicator == index, region, false,
                    indicator.write != nullptr && indicator.state() == 1);
                const auto canHover = isEnabled() && indicator.write != nullptr && indicator.state() >= 0;
                const auto inverted = pressedBottomIndicator != index
                    && isHoverInversionReady(*this, canHover && isMouseHovering(*this, bounds), region);
                const auto source = ava::ui_svg::controlFaceSource(
                    canHover && indicator.state() == 1, pressedBottomIndicator == index,
                    inverted, ava::ui_svg::ColourSource::state);
                const auto colour = ava::ui_svg::textColourFor(source);
                const auto& text = bottomIndicatorLabels[size_t(index)];
                if (drawEmbeddedButtonText(graphics, text, bounds, colour,
                                           bottomMarqueeClocks[size_t(index)].elapsedSeconds(text)))
                    scheduleMarqueeRepaint(*this, marqueeRepaintPending);
            }
}

void BoxTextButton::paintButton(juce::Graphics& graphics, const bool shouldDrawButtonAsHighlighted, const bool shouldDrawButtonAsDown)
{
    const auto active=hasActiveHighlight();
    const auto text = getButtonText();
    const auto elapsed = marqueeClock.elapsedSeconds(text);
    if (bool(getProperties().getWithDefault("routingPinnedTile", false)))
    {
        ControlAppearance tileAppearance;
        tileAppearance.frameColour = uiWhite;
        tileAppearance.fillColour = uiGreyDark;
        tileAppearance.paint(graphics, getLocalBounds(), this);

        const auto caption = getControlTextBounds(*this, getLocalBounds());
        const auto hover = isHoverInversionReady(*this,
            isEnabled() && isMouseHovering(*this, caption), "routing.pinned.caption");
        const bool moving = bool(getProperties().getWithDefault("routing.instance.dragging", false));
        juce::Colour captionColour;
        const auto face = paintControlTextButton(graphics, caption, hover, isEnabled() && active,
                               isEnabled() && (moving || pointerDown || shouldDrawButtonAsDown),
                               isEnabled() ? uiGreyLight : uiIndicatorDisabled,
                               isEnabled() && selectionHighlighted, false, &captionColour);
        if (drawSquareControlText(graphics, text, face, textJustification, elapsed, true, captionColour))
            scheduleMarqueeRepaint(*this, marqueeRepaintPending);
        paintBottomIndicators(graphics);
        return;
    }
    if (bool(getProperties().getWithDefault("routingCompensationButton", false)))
    {
        // C is a genuine internal-control face (13x13 in routing), not a
        // reduced BoxTextButton tile. No background or outer frame is painted.
        const bool pressed = isEnabled() && (pointerDown || shouldDrawButtonAsDown
            || confirmationFlashActive);
        const bool hovered = isHoverInversionReady(*this,
            isEnabled() && isMouseHovering(*this) && !pressed, "routing.compensation");
        const auto textColour = paintInternalControl(graphics, getLocalBounds(),
            isEnabled(), active, pressed, hovered, false, true);
        if (drawEmbeddedButtonText(graphics, text, getLocalBounds(), textColour, elapsed))
            scheduleMarqueeRepaint(*this, marqueeRepaintPending);
        return;
    }
    ControlAppearance style;
    juce::ignoreUnused(shouldDrawButtonAsHighlighted);
    style.fillColour=fillColour;
    style.paintBackground(graphics,getLocalBounds(), this);

    const auto drawOuterBorder = [&graphics, this]
    {
        paintBottomIndicators(graphics);
        paintOutline(graphics, getLocalBounds());
    };

    drawOuterBorder();

    const auto font = makeUiFont();
    const auto textBounds = getControlTextBounds(*this,getLocalBounds());
    const auto delayedHover = isHoverInversionReady(*this,
        isEnabled() && interactionOutlineEnabled && isMouseHovering(*this, textBounds), "box.body");

    const bool bodyHover = delayedHover
        || (isEnabled() && bool(getProperties().getWithDefault("osc.move.highlighted", false)));
    const bool bodyPressed = isEnabled() && (pointerDown || shouldDrawButtonAsDown || confirmationFlashActive
        || bool(getProperties().getWithDefault("routing.instance.dragging", false)));
    juce::Colour captionColour;
    const auto face = paintControlTextButton(graphics, textBounds, bodyHover, isEnabled() && active,
                                              bodyPressed, isEnabled() ? uiGreyLight : uiIndicatorDisabled,
                                              getToggleState(),
                                              bool(getProperties().getWithDefault("informationalReadout", false)), &captionColour);
    const auto textInkBounds = face.reduced(int(getProperties().getWithDefault("textContentInset", 0)), 0);
    graphics.setFont(font);
    bool scrolling = false;
    if (bool(getProperties().getWithDefault("threeLineStatusText", false)))
        drawMultilineStatusText(graphics, text, textInkBounds);
    else if (getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2)
    {
        const auto fixedFontHeight = static_cast<float>(double(
            getProperties().getWithDefault("compactFontHeight", double(uiFontSize))));
        scrolling = drawCompactControlText(graphics, text, textInkBounds,
                                           textJustification, fixedFontHeight, captionColour);
    }
    else if (bool(getProperties().getWithDefault("singleLineText", false)))
        scrolling = drawLoopingText(graphics, text, textInkBounds, font, textJustification, elapsed, 0.0f, false, true, captionColour);
    else if (bool(getProperties().getWithDefault("twoLineText", false))
             || std::abs(getHeight() - getSquareControlSize(*this)) <= 1)
        scrolling = drawSquareControlText(graphics, text, textInkBounds, textJustification, elapsed, true, captionColour);
    else
    {
        scrolling = drawLoopingText(graphics, text, textInkBounds, font, textJustification, elapsed, 0.0f, false, true, captionColour);
    }
    if (scrolling) scheduleMarqueeRepaint(*this, marqueeRepaintPending);
}
