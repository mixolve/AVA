#include "SquareControl.h"
#include "Controls.h"
#include "ValueRange.h"
#include "PointerInput.h"
#include "PopupFrame.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

AnaControlButton::AnaControlButton(juce::String text)
    : juce::Button(std::move(text))
{
    addChildComponent(slotIndicator);
    slotIndicator.onMark=[this] { if(onMark) onMark(); };
    setWantsKeyboardFocus(false);
}

void AnaControlButton::resized()
{
    const auto bounds = getLocalBounds();
    const bool showSlot = squareFooterActionCount() != 0;
    slotIndicator.layout(bounds, showSlot);
    if (showSlot && hasSquareRail()) slotIndicator.setBounds(ana::ui::square::footerCell(bounds, 0, 3));
}

int AnaControlButton::getPreferredWidth() const noexcept
{
    return ana::ui::textControlWidth(getButtonText());
}

// A top rail is a visual indicator only. Excluding it from hit testing
// prevents Button::mouseUp from toggling/triggering a push on the handle.
bool AnaControlButton::hitTest(int x, int y)
{
    return juce::Button::hitTest(x, y)
        && !(squareStyle && hasSquareRail()
             && ana::ui::square::rail(getLocalBounds(), squareFooterActionCount()).contains(x, y));
}

void AnaControlButton::mouseDown(const juce::MouseEvent& event)
{
    if (HostSlotGesture::matches(event.mods))
    {
        slotGesture.begin(*this, event, squareStyle ? squareCaptionBounds() : getLocalBounds(),
            interactionEnabled ? HostSlotAssignmentScope::forComponent(*this) : HostSlotGesture::Assignment{});
        return;
    }
    if (squareStyle && !squareCaptionBounds().contains(event.getPosition())
        && !ana::ui::square::nameBounds(getLocalBounds()).contains(event.getPosition())) return;
    if(squareStyle && onMark && event.mods.isCtrlDown() && !event.mods.isShiftDown()
       && !event.mods.isAltDown() && !event.mods.isCommandDown()
       && (event.mods.isLeftButtonDown() || event.mods.isRightButtonDown())) { marking=true; return; }
    marking=false;
    if (!interactionEnabled || (squareStyle && !squareCaptionBounds().contains(event.getPosition()))) return;
    if (isEnabled() && event.mods.isLeftButtonDown())
    {
        // Start one white flash on press, not a second one on release.
        // Hold the white fill for as long as the mouse button remains down.
        clickHeld = true;
        clickFlash = true;
        repaint();
        startTimer(100);
    }
    juce::Button::mouseDown(event);
}

void AnaControlButton::mouseDrag(const juce::MouseEvent& event)
{
    if (!slotGesture.isActive()) juce::Button::mouseDrag(event);
}

void AnaControlButton::mouseUp(const juce::MouseEvent& event)
{
    if (slotGesture.finish(*this, event)) return;
    if(std::exchange(marking,false))
    { if(!event.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains(event.getPosition()) && onMark) onMark(); repaint(); return; }
    if (!interactionEnabled) return;
    clickHeld = false;
    // The click callback may delete this button (e.g. when it closes a window).
    juce::Component::SafePointer<AnaControlButton> safeThis(this);
    juce::Button::mouseUp(event);
    if (safeThis != nullptr && ! safeThis->isTimerRunning())
    {
        safeThis->clickFlash = false;
        safeThis->repaint();
    }
}

void AnaControlButton::timerCallback()
{
    stopTimer();
    if (clickHeld)
        return;
    clickFlash = false;
    repaint();
}

void AnaControlButton::paintButton(juce::Graphics& graphics,
                                 const bool,
                                 const bool)
{
    ava::manual_text::Scope manualText(*this, {}, false, squareStyle && ava::manual_text::isSingleCell(*this));
    const auto bounds = getLocalBounds();
    if(squareStyle)
    {
        ana::ui::square::paintBody(graphics,bounds,*this);
        const auto marked = isMarked && isMarked();
        if(marked) { graphics.setColour(ana::ui::white); graphics.drawRect(bounds,1); }
        const auto enabled = isEnabled() && interactionEnabled;
        const auto held = clickHeld;
        const auto hasRail = hasSquareRail();
        if (hasRail)
        {
            const auto position = (held ? !getToggleState() : getToggleState()) ? 1.0 : 0.0;
            ana::ui::square::paintRail(graphics, bounds, position, enabled, held, marked, squareFooterActionCount());
        }
        const auto textArea = squareCaptionBounds();
        const auto nameArea = ana::ui::square::nameBounds(bounds);
        const auto hovered = squareHover->ready(textArea, enabled);
        ana::ui::square::paintTextButton(graphics, nameArea, bool(getProperties()["arrangementHover"]),
            bool(getProperties()["arrangementDragging"]), enabled);
        ana::ui::square::drawCaption(graphics, getButtonText(), nameArea, 0.0);
        ana::ui::square::paintTextButton(graphics,textArea,hovered, enabled && held, enabled);
        const auto caption = valueTextProvider != nullptr ? valueTextProvider()
            : getClickingTogglesState() ? juce::String(getToggleState() ? "ON" : "OFF") : juce::String("PUSH");
        if(ana::ui::square::drawCaption(graphics,caption,textArea,captionClock.elapsed(caption)))
            ana::ui::scheduleMarqueeRepaint(*this,marqueePending);
        return;
    }
    const auto hovered = isEnabled() && interactionEnabled && ana::ui::isMouseHovering(*this);
    const auto active = (isEnabled() && interactionEnabled) && getToggleState();
    const auto amount = hoverAnimation.amount(hovered);
    AnaControlAppearance style(active, amount);
    style.normalFrameVisible = drawBorder;
    style.paint(graphics, bounds);
    if (clickFlash && (isEnabled() && interactionEnabled))
    {
        graphics.setColour(juce::Colour(0xffffffff));
        graphics.fillRect(bounds);
    }
    const bool passiveIndicator = bool(getProperties()["passiveStatusIndicator"]);
    const auto foreground = (isEnabled() && (interactionEnabled || passiveIndicator))
        ? (clickFlash ? juce::Colour(0xff222222) : style.contentColour())
        : ana::ui::light;
    graphics.setColour(foreground);
    const auto font = ana::ui::makeFont();
    graphics.setFont(font);
    const auto text = ana_uppercaseText(getButtonText());
    const auto textBounds = getLocalBounds().reduced(textHorizontalInset, 1);
    if (ana::ui::drawLoopingText(graphics, text, textBounds, font))
        ana::ui::scheduleMarqueeRepaint(*this, marqueePending);
}

AnaChoicePopup::AnaChoicePopup(juce::Rectangle<int> anchorBoundsIn,
                                 juce::StringArray choicesIn,
                                 std::vector<bool> enabledChoices,
                                 const int selectedIndexIn,
                                 std::function<void(int)> selectCallback,
                                 std::function<void()> closeCallback)
    : anchorBounds(anchorBoundsIn),
      choices(std::move(choicesIn)),
      onSelect(std::move(selectCallback)),
      onClose(std::move(closeCallback))
{
    setOpaque(false);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setInterceptsMouseClicks(true, true);
    selectedIndex = selectedIndexIn;
    getProperties().set("preserveUnderlyingHover", true);
    choiceViewport.setViewedComponent(&choiceContent, false);
    choiceViewport.setScrollBarThickness(0);
    choiceViewport.onWheel = [this](const juce::MouseEvent& e, const juce::MouseWheelDetails& w) { mouseWheelMove(e, w); };
    choiceViewport.setScrollBarsShown(false, false);
    choiceViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    choiceViewport.setWantsKeyboardFocus(false);
    choiceViewport.setMouseClickGrabsKeyboardFocus(false);
    revealClip.getProperties().set("rangeIndicatorOccluder",true);
    revealClip.addAndMakeVisible(choiceViewport);
    revealClip.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(revealClip);
    reveal.onUpdate = [this]
    {
        updateReveal();
        repaint();
        if (closing && !reveal.isRunning()) completeClose();
    };
    choiceButtons.reserve(static_cast<size_t>(choices.size()));

    for (int index = 0; index < choices.size(); ++index)
    {
        auto button = std::make_unique<AnaControlButton>(choices[index]);
        button->setDrawBorder(false);
        const auto enabled = enabledChoices.empty()
            || (static_cast<size_t>(index) < enabledChoices.size()
                && enabledChoices[static_cast<size_t>(index)]);
        button->setToggleState(index == selectedIndex,
                               juce::dontSendNotification);
        button->setEnabled(enabled);
        button->onClick = [this, index] { choose(index); };
        choiceContent.addAndMakeVisible(*button);
        choiceButtons.push_back(std::move(button));
    }
}

void AnaChoicePopup::paintOverChildren(juce::Graphics& graphics)
{
    juce::Graphics::ScopedSaveState saved(graphics);
    graphics.reduceClipRegion(revealClip.getBounds());
    graphics.setColour(ana::ui::white.withMultipliedAlpha(static_cast<float>(reveal.value())));
    ana_popup_list::paintFrame(graphics,panelBounds.toFloat());
    for(size_t index=1;index<choiceButtons.size();++index) {
        const auto row=getLocalArea(&choiceContent,choiceButtons[index]->getBounds());
        if(!row.isEmpty()) ana_popup_list::fillLine(graphics,float(panelBounds.getX()),
            float(row.getY())-ana_popup_list::lineThickness,float(panelBounds.getRight()),float(row.getY()));
    }

}

void AnaChoicePopup::resized()
{
    constexpr int popupItemGap = 0;
    const auto itemCount = static_cast<int>(choiceButtons.size());
    const auto contentHeight = itemCount * ana::ui::controlHeight
        + std::max(0, itemCount - 1) * popupItemGap;
    const auto panelWidth = std::max(1, std::min(anchorBounds.getWidth(),
        getWidth() - ana::ui::gap.pixels() * 2));
    const auto visibleRows = std::min(itemCount, std::max(0,
        (getHeight() - ana::ui::gap.pixels() * 2) / ana::ui::controlHeight));
    const auto panelHeight = visibleRows * ana::ui::controlHeight;
    panelBounds = juce::Rectangle<int>(panelWidth, std::max(1, panelHeight));
    const auto selected = juce::jlimit(0, juce::jmax(0, itemCount - 1), selectedIndex);
    panelBounds.setPosition(anchorBounds.getX(), anchorBounds.getCentreY()
        - selected * ana::ui::controlHeight - ana::ui::controlHeight / 2);
    panelBounds = panelBounds.constrainedWithin(getLocalBounds().reduced(ana::ui::gap.pixels()));
    choiceContent.setSize(panelBounds.getWidth(), contentHeight);
    choiceViewport.setBounds(panelBounds.withPosition(0, 0));
    auto rows = choiceContent.getLocalBounds();
    for (auto& button : choiceButtons)
        button->setBounds(rows.removeFromTop(ana::ui::controlHeight));
    if (!animationStarted)
        choiceViewport.setViewPosition(0, juce::jlimit(0, juce::jmax(0, contentHeight - panelHeight),
            selected * ana::ui::controlHeight - std::max(0, visibleRows - 1) / 2 * ana::ui::controlHeight));

    if (!animationStarted && !panelBounds.isEmpty())
    {
        animationStarted = true;
        reveal.setExpanded(true);
    }
    updateReveal();
}

void AnaChoicePopup::updateReveal()
{
    revealClip.setBounds(panelBounds);
    revealClip.setAlpha(static_cast<float>(reveal.value()));
    choiceViewport.setBounds(panelBounds.withPosition(0, 0));
}

void AnaChoicePopup::mouseDown(const juce::MouseEvent& event)
{
    if (!revealClip.getBounds().contains(event.getPosition())) close();
}

void AnaChoicePopup::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (!panelBounds.contains(event.getEventRelativeTo(this).getPosition())) return;
    const auto delta = wheel.isReversed ? wheel.deltaY : -wheel.deltaY;
    scrollRemainder += delta * (wheel.isSmooth ? 220.0f : 48.0f) / ana::ui::controlHeight;
    const auto rows = static_cast<int>(scrollRemainder);
    if (rows == 0) return;
    scrollRemainder -= static_cast<float>(rows);
    const auto maximum = std::max(0, choiceContent.getHeight() - choiceViewport.getHeight());
    choiceViewport.setViewPosition(0, juce::jlimit(0, maximum,
        choiceViewport.getViewPositionY() / ana::ui::controlHeight * ana::ui::controlHeight
            + rows * ana::ui::controlHeight));
}

void AnaChoicePopup::choose(const int index)
{
    if (closing) return;
    pendingChoice = index;
    close();
}

void AnaChoicePopup::close()
{
    if (closing) return;
    closing = true;
    reveal.setExpanded(false);
    if (!reveal.isRunning()) completeClose();
}

void AnaChoicePopup::completeClose()
{
    if (closePosted) return;
    closePosted = true;
    auto selectCallback = std::move(onSelect);
    auto closeCallback = std::move(onClose);
    const auto index = pendingChoice;
    juce::MessageManager::callAsync([index, select = std::move(selectCallback),
                                     closePrompt = std::move(closeCallback)]() mutable
    {
        if (closePrompt) closePrompt();
        if (index >= 0 && select) select(index);
    });
}
