#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"

namespace
{
// MODULES embeds value controls inside a scrolling page. Drawing its moving
// thumb in the outer editor overlay introduces an extra buffered repaint.
bool paintsRangeLocally(const juce::Component& component)
{
    for (auto* parent = component.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        if (bool(parent->getProperties().getWithDefault("paintRangeLocally", false)))
            return true;
    return false;
}
}

ValueBoxComponent::ValueBoxComponent(juce::Slider& sliderToControl)
    : directIndicator(std::make_unique<RangeIndicator>()), slider(sliderToControl)
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::NormalCursor);
    slider.addListener(this);

}

ValueBoxComponent::~ValueBoxComponent()
{
    if (momentaryDragging) juce::Component::beginDragAutoRepeat(0);
    directIndicator->end();
    slider.removeListener(this);
}

bool ValueBoxComponent::isBottomIndicatorVisible(int index) const
{
    if (!juce::isPositiveAndBelow(index, 2)) return false;
    if (index == 0)
        if (const auto* field = findParentComponentOfClass<ParameterField>())
            if (field->getProperties()["dockInstanceNumber"].toString().isNotEmpty()) return true;
    // Visibility follows the actual bypass binding, independently of the
    // value representation (continuous, discrete, note or momentary).
    if (index == 1 && bottomIndicators[1].state() < 0) return false;
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field == nullptr || field->isBottomIndicatorVisible(index);
}

bool ValueBoxComponent::hasTopInternalControls() const noexcept
{
    return areRangeIndicatorsVisible() && (numericControlEnabled || choiceCount() > 0 || passiveRangeIndicator);
}

bool ValueBoxComponent::hasBottomInternalControls() const noexcept
{
    return isBottomIndicatorVisible(0) || isBottomIndicatorVisible(1);
}

bool ValueBoxComponent::canResetUsingHandle() const
{
    // Momentary/push actions do not represent a persistent value to reset.
    // A two-position choice (including ON/OFF and two-item lists) does not
    // expose a reset button either. Keep the same rule for painting, clicks
    // and the shared control-help hit testing.
    if (onResetRequested == nullptr || momentaryAction != nullptr || choiceCount() == 2
        || !interactionEnabled || !isEnabled() || !isShowing()
        || textInputActive || !hasTopInternalControls()) return false;
    // Some two-state ranged parameters are represented by a stepped slider
    // rather than by a ChoiceField / AudioParameterBool.
    const auto range = slider.getNormalisableRange();
    if (choiceCount() == 0 && range.interval > 0.0
        && range.end > range.start && range.end - range.start <= range.interval * (1.0 + 1.0e-6))
        return false;
    if (const auto* field = findParentComponentOfClass<ParameterField>())
        if (bool(field->getProperties().getWithDefault("readOnlyControl", false))) return false;
    return true;
}

juce::Rectangle<int> ValueBoxComponent::getResetHandleBounds() const
{
    if (!canResetUsingHandle()) return {};
    const auto area = RangeIndicator::potentiometerBounds(*this, getValueBounds());
    const auto position = getIndicatorPosition();
    return RangeIndicator::continuousMarker(area,
        position >= 0.0 ? position : RangeIndicator::rangePosition(slider))
        .getSmallestIntegerContainer();
}

bool ValueBoxComponent::areRangeIndicatorsVisible() const
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field == nullptr || field->areRangeIndicatorsVisible();
}

juce::Rectangle<int> ValueBoxComponent::getBottomIndicatorBounds(juce::Rectangle<int> bounds, int index) const
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    if (field != nullptr) return field->getBottomSideZone(bounds.expanded(RangeIndicator::edgeInset), index);
    const auto size = RangeIndicator::bottomControlSize(*this, getValueBounds(),
        field != nullptr ? field->getBottomIndicatorSize() : RangeIndicator::compactMarkerSize);
    return RangeIndicator::bottomMarker(bounds, index, size);
}

void ValueBoxComponent::enablementChanged()
{
    if (!isEnabled())
    {
        directIndicator->end();
        wheelGestureActive = false;
        pointerDown = false;
        cancelMomentaryPress();
        setPressPreviewPosition(-1.0);
        setTextInputActive(false);
        valueVisible = false;
        valueTransitionAt = 0.0;
        stopTimer();
    }
    repaint();
}

void ValueBoxComponent::setNumericControlEnabled(bool enabled)
{
    numericControlEnabled = enabled;
    if (!enabled) directIndicator->end();
    repaint();
}

juce::Rectangle<int> ValueBoxComponent::getValueBounds() const
{
    return getLocalBounds();
}

bool ValueBoxComponent::hitTest(int x, int y)
{
    return getLocalBounds().contains(x, y);
}

void ValueBoxComponent::setInteractionEnabled(const bool shouldEnable)
{
    if (interactionEnabled == shouldEnable)
        return;

    interactionEnabled = shouldEnable;
    if (!interactionEnabled)
    {
        wheelGestureActive = false;
        cancelMomentaryPress();
        pointerDown = false;
        setPressPreviewPosition(-1.0);
        directIndicator->end();
        valueVisible = false;
        valueTransitionAt = 0.0;
        stopTimer();
    }

    repaintValueOverlay(*this);
}

void ValueBoxComponent::setTextInputActive(const bool shouldBeActive)
{
    if (textInputActive == shouldBeActive)
        return;

    textInputActive = shouldBeActive;
    if (shouldBeActive) wheelGestureActive = false;
    marqueeClock.reset();
    // Keep the active dock tile alive while its floating value editor owns
    // the attachment. A layout refresh may otherwise recreate it mid-edit.
    if (auto* field = findParentComponentOfClass<ParameterField>())
        if (field->getProperties().contains("quickAccessSelectionKey"))
            field->getProperties().set("dockValueEditing", shouldBeActive);

    if (! shouldBeActive)
    {
        pointerDown = false;
        setPressPreviewPosition(-1.0);
        valueVisible = interactionEnabled && isEnabled() && pointerOnValue();
        valueTransitionAt = 0.0;
        if (valueVisible) startTimer(10);
        else stopTimer();
    }

    repaintValueOverlay(*this);
}

void ValueBoxComponent::setDiscreteChoiceIndicator(int count, int selected)
{
    count = juce::jmax(0, count);
    if (discreteChoiceCount == count && discreteChoiceIndex == selected) return;
    if (discreteChoiceCount != count)
    {
        wheelGestureActive = false;
        directIndicator->end();
        setPressPreviewPosition(-1.0);
    }
    discreteChoiceCount = count;
    discreteChoiceIndex = selected;
    repaintValueOverlay(*this);
}

void ValueBoxComponent::setIdleTextProvider(std::function<juce::String()> provider)
{
    idleTextProvider = std::move(provider);
    valueVisible = false;
    valueTransitionAt = 0.0;
    if (!wheelGestureActive) stopTimer();
    repaint();
}

int ValueBoxComponent::wheelGestureChoiceIndex() const
{
    if (!wheelGestureActive || choiceCount() <= 2) return -1;
    int available = 0;
    for (int choice = 0; choice < choiceCount(); ++choice)
        if (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(choice)) ++available;
    if (available == 0) return -1;
    if (available == 1)
    {
        for (int choice = 0; choice < choiceCount(); ++choice)
            if (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(choice)) return choice;
        return -1;
    }

    // Match RangeIndicator's discrete drag: one additional interval wraps
    // from the last option back to the first option.
    const auto index = juce::roundToInt(wheelGesturePosition * double(available - 1)) % available;
    int rank = (index + available) % available;
    for (int choice = 0; choice < choiceCount(); ++choice)
        if (isDiscreteChoiceEnabled == nullptr || isDiscreteChoiceEnabled(choice))
        {
            if (rank-- == 0) return choice;
        }
    return -1;
}

void ValueBoxComponent::finishWheelGesture()
{
    if (!wheelGestureActive) return;
    const auto next = wheelGestureChoiceIndex();
    wheelGestureActive = false;
    const auto current = juce::roundToInt(
        RangeIndicator::rangePosition(slider) * double(choiceCount() - 1));
    if (next < 0 || next == current)
    {
        repaintValueOverlay(*this); // Snap without sending an unnecessary value change.
        return;
    }
    const juce::Slider::ScopedDragNotification gesture(slider);
    slider.setValue(slider.proportionOfLengthToValue(double(next) / double(choiceCount() - 1)),
                    juce::sendNotificationSync);
    // setValue can notify clients that rebuild this control. No member use below.
}

double ValueBoxComponent::getVisualPosition() const
{
    if (pressPreviewPosition >= 0.0) return pressPreviewPosition;
    const auto drag = directIndicator->visualPosition();
    if (drag >= 0.0) return drag;
    const auto wheelChoice = wheelGestureChoiceIndex();
    return wheelChoice >= 0 ? double(wheelChoice) / double(choiceCount() - 1) : -1.0;
}

double ValueBoxComponent::getIndicatorPosition() const
{
    const auto preview = getVisualPosition();
    const auto count = choiceCount();
    const auto* field = getParentComponent();
    const auto compactAvailable = count > 1 && isDiscreteChoiceEnabled && field != nullptr
        && bool(field->getProperties().getWithDefault("indicatorFollowsAvailableChoices", false));

    // The drag gesture has a continuous fractional position even when the
    // committed choice (and its displayed caption) is discrete.
    const auto dragPosition = directIndicator->dragHandlePosition(compactAvailable);
    if (dragPosition >= 0.0) return dragPosition;

    // A wheel gesture uses the same fractional coordinate system as drag:
    // the options are equally spaced in available-choice order, regardless
    // of how sparse their original parameter indices are.
    if (wheelGestureActive && count > 2)
    {
        const auto fraction = juce::jlimit(0.0, 1.0, wheelGesturePosition);
        if (compactAvailable || isDiscreteChoiceEnabled == nullptr) return fraction;
        int available = 0;
        for (int choice = 0; choice < count; ++choice)
            if (isDiscreteChoiceEnabled(choice)) ++available;
        if (available <= 1)
        {
            const auto selected = wheelGestureChoiceIndex();
            return selected >= 0 ? double(selected) / double(count - 1) : 0.0;
        }
        const auto scaled = fraction * double(available - 1);
        const auto lower = juce::jlimit(0, available - 1, int(std::floor(scaled)));
        const auto upper = juce::jmin(available - 1, lower + 1);
        int rank = 0, first = -1, second = -1;
        for (int choice = 0; choice < count; ++choice)
            if (isDiscreteChoiceEnabled(choice))
            {
                if (rank == lower) first = choice;
                if (rank == upper) { second = choice; break; }
                ++rank;
            }
        return (double(first) + double(second - first) * (scaled - double(lower)))
            / double(count - 1);
    }

    const auto position = preview >= 0.0 ? preview : RangeIndicator::rangePosition(slider);
    if (!compactAvailable) return position;

    // Compact rails draw only the currently enabled choices.
    const auto selected = juce::roundToInt(position * double(count - 1));
    int available = 0, nearestRank = 0, nearestDistance = count;
    for (int choice = 0; choice < count; ++choice)
        if (isDiscreteChoiceEnabled(choice))
        {
            const auto distance = std::abs(choice - selected);
            if (distance < nearestDistance)
            {
                nearestRank = available;
                nearestDistance = distance;
            }
            ++available;
        }
    if (available <= 1) return 0.0;
    return double(nearestRank) / double(available - 1);
}

double ValueBoxComponent::getDisplayedValue() const
{
    auto& source = slider;
    const auto position = getVisualPosition();
    if (position >= 0.0 && choiceCount() > 0)
        return RangeIndicator::discreteValueAt(source, position, choiceCount());
    return position >= 0.0 ? source.getNormalisableRange().snapToLegalValue(RangeIndicator::valueAt(source, position))
                           : source.getValue();
}

bool ValueBoxComponent::pointerOnValue() const
{
    const auto bounds = getValueBounds();
    const auto text = getControlTextBounds(*this, bounds);
    return isMouseHovering(*this, text);
}

void ValueBoxComponent::revealValue()
{
    if (!interactionEnabled || !isEnabled()) return;
    valueVisible = true;
    valueTransitionAt = 0.0;
    if (!isTimerRunning()) startTimer(10);
}

void ValueBoxComponent::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (wheelGestureActive && now - wheelGestureLastEventMs >= wheelGestureIdleMs)
    {
        finishWheelGesture();
        return; // A parameter notification may destroy or rebuild this control.
    }
    const auto showValue = interactionEnabled && isEnabled()
        && (pointerOnValue() || pressPreviewPosition >= 0.0 || momentaryPressed || directIndicator->isDragging() || textInputActive);
    if (showValue)
    {
        if (valueVisible) { valueTransitionAt = 0.0; return; }
        if (valueTransitionAt == 0.0) valueTransitionAt = now + valueTransitionDelayMs;
        if (now < valueTransitionAt) return;
        revealValue();
        repaint();
        return;
    }
    if (!valueVisible)
    {
        valueTransitionAt = 0.0;
        if (!wheelGestureActive) stopTimer();
        return;
    }
    if (valueTransitionAt == 0.0) valueTransitionAt = now + valueTransitionDelayMs;
    if (now < valueTransitionAt) return;
    if (!wheelGestureActive) stopTimer();
    valueVisible = false;
    valueTransitionAt = 0.0;
    repaint();
}

bool ValueBoxComponent::canUseBottomIndicator(const int index) const
{
    if (!juce::isPositiveAndBelow(index, 2) || !isShowing() || !isEnabled()
        || !isBottomIndicatorVisible(index)) return false;
    if (index == 0)
        if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr
            && field->getProperties()["dockInstanceNumber"].toString().isNotEmpty()) return false;

    // Host-slot assignment (SL) is independent of parameter availability.
    // An inactive parameter must still be assignable to an automation slot.
    // BP and the main parameter retain their normal interaction policy.
    if (index != 0 && !interactionEnabled) return false;
    const auto& indicator = bottomIndicators[static_cast<size_t>(index)];
    return indicator.write != nullptr && indicator.state() >= 0;
}

bool ValueBoxComponent::canAdjustValue() const noexcept
{
    // Read-only metering controls (CLIP) can still receive a Ctrl+click
    // selection gesture, but are not writable from the viewport or dock.
    if (const auto* field = findParentComponentOfClass<ParameterField>();
        field != nullptr && bool(field->getProperties().getWithDefault("readOnlyControl", false)))
        return false;
    return interactionEnabled && isEnabled() && (numericControlEnabled || choiceCount() > 1 || momentaryAction != nullptr)
        && !textInputActive && isShowing();
}

void ValueBoxComponent::finishIndicatorDrag()
{
    const bool moved = directIndicator->wasDragged();
    directIndicator->end(true);
    if (valueVisible && !pointerOnValue()) valueTransitionAt = juce::Time::getMillisecondCounterHiRes() + valueTransitionDelayMs;
    if (moved) repaintValueOverlay(*this);
}

void ValueBoxComponent::paint(juce::Graphics& g)
{
    ControlAppearance style;
    style.paintBackground(g,getValueBounds());

}

void ValueBoxComponent::paintValueFrame(juce::Graphics& g, juce::Rectangle<int> bounds, bool overlayOnly)
{
    ControlAppearance style;
    style.frameColour = isManualControlSelected(*this) ? uiWhite : uiGreyLight;
    style.frameVisible = !overlayOnly;
    style.paintFrame(g, bounds);
}

void ValueBoxComponent::paintOverChildren(juce::Graphics& g)
{
    paintValueFrame(g,getValueBounds());
    if (paintsRangeLocally(*this) && hasTopInternalControls() && (!textInputActive || passiveRangeIndicator))
    {
        const auto rail = RangeIndicator::potentiometerBounds(*this, getValueBounds());
        RangeIndicator::paint(g, rail, slider, ControlAppearance::inheritedRangeAccent(*this),
                              getIndicatorPosition(), this);
        const auto resetMarker = getResetHandleBounds();
        if (RangeIndicator::paintHover(g, *this, *this, resetMarker,
                                       !resetMarker.isEmpty(), resetHandlePressed, "value.reset", true))
            RangeIndicator::paintResetGlyph(g, resetMarker,
                                            resetHandlePressed ? juce::Colour(0xff222222) : uiWhite);
    }
    const auto fittedText = bool(getProperties().getWithDefault("fittedText", false));
    const auto textBounds = getControlTextBounds(*this, getValueBounds());
    const auto base = getParentComponent() != nullptr
        ? getParentComponent()->getProperties().getWithDefault("textButtonBaseColour", juce::int64(0xffbbbbbb))
        : juce::var(juce::int64(0xffbbbbbb));
    const auto compactButton = getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2;
    const auto compactOn = compactButton && momentaryAction == nullptr
        && (selectionHighlighted || (isBinaryToggle() && getDisplayedValue() >= 0.5));
    const auto arrangementDragging = getParentComponent() != nullptr
        && bool(getParentComponent()->getProperties().getWithDefault("arrangementDragging", false));
    const bool captionActive = isEnabled() && (interactionEnabled
        || bool(getProperties().getWithDefault("keepScrollCaptionActive", false)));
    // An idle scroll tile keeps readable text, but has no hover/press
    // feedback unless its viewport can actually be scrolled.
    paintControlTextButton(g, textBounds,
        interactionEnabled && captionActive && (valueVisible || dragTargetHighlighted),
        textInputActive || (interactionEnabled && isEnabled() && compactOn),
        arrangementDragging || (interactionEnabled && isEnabled() && pressPreviewPosition >= 0.0),
        captionActive ? juce::Colour(juce::uint32(juce::int64(base))) : uiIndicatorDisabled);
    if (textInputActive && choiceCount() == 0) return;
    // INVERT SHOW only changes value-bearing controls. Labels, momentary
    // buttons and binary toggles retain their established presentation.
    // Keep valueVisible as the existing hover state: reversing that state
    // here leaves all pointer gestures, indicators and timers untouched.
    const auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>();
    const bool invertShow = idleTextProvider != nullptr && momentaryAction == nullptr
        && !isBinaryToggle() && editor != nullptr
        && bool(editor->getRootWindowState().getProperty(shell_editor_ui::key("invert_show"), false));
    const bool showValue = invertShow ? !valueVisible : valueVisible;
    const auto valueText = showValue || idleTextProvider == nullptr
        ? displayTextProvider ? displayTextProvider() : slider.getTextFromValue(getDisplayedValue()) : juce::String();
    const auto binaryStateText = (isBinaryToggle() || momentaryAction != nullptr)
        && (valueText.equalsIgnoreCase("OFF") || valueText.equalsIgnoreCase("ON"));
    const auto showIdleContent = (invertShow ? valueVisible : (!valueVisible || binaryStateText))
        && !textInputActive;
    const auto text = idleTextProvider != nullptr && showIdleContent ? idleTextProvider() : valueText;
    const auto elapsed = marqueeClock.elapsedSeconds(text);
    const bool compact = getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2;
    if (fittedText || compact)
    {
        // Use the existing glyph-fit renderer so normal HOST addresses don't
        // auto-scroll or get cut off by the standard narrow text window.
        drawCompactControlText(g, text, fittedText ? textBounds.reduced(getUiGap(*this), 0) : textBounds);
        return;
    }
    if (std::abs(getHeight() - getSquareControlSize(*this)) <= 1)
    {
        if (drawSquareControlText(g, text, textBounds, juce::Justification::centred, elapsed))
            scheduleMarqueeRepaint(*this, marqueeRepaintPending);
        return;
    }
    bool scrolling = false;
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(getValueBounds());
        g.setFont(makeUiFont());
        scrolling = drawLoopingText(g, text, textBounds, makeUiFont(), juce::Justification::centred, elapsed);
    }
    if (scrolling) scheduleMarqueeRepaint(*this, marqueeRepaintPending);
}

int ValueBoxComponent::bottomIndicatorAt(juce::Point<int> point) const
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    const auto numbered = field != nullptr
        && field->getProperties()["dockInstanceNumber"].toString().isNotEmpty();
    for (int index = 0; index < 2; ++index)
    {
        if (index == 0 && numbered) continue;
        if (isBottomIndicatorVisible(index) && bottomIndicators[static_cast<size_t>(index)].state() >= 0
            && getBottomIndicatorBounds(RangeIndicator::boundsInside(*this, getValueBounds()), index).contains(point)) return index;
    }
    return -1;
}

void ValueBoxComponent::paintRangeIndicators(juce::Graphics& g, juce::Component& root,
    const std::function<bool(const juce::Component&)>& include)
{
    const juce::Graphics::ScopedSaveState restoreClip(g);
    // Resolve the control under the pointer once for the whole overlay. Testing
    // every marker separately repeats the component-tree hit test during scroll.
    ValueBoxComponent* hoveredControl = nullptr;
    juce::Point<float> pointerPosition;
    const auto& desktop = juce::Desktop::getInstance();
    for (const auto& source : desktop.getMouseSources())
    {
        // SL and BP share the value body's mouse target. During a press or
        // drag, only the indicator that received mouse-down may highlight.
        if (!source.isMouse() || source.isDragging()) continue;
        const auto point = root.getLocalPoint(nullptr, source.getScreenPosition());
        auto* target = root.getComponentAt(point.roundToInt());
        if (target == nullptr || (target != &root && !root.isParentOf(target))) continue;
        for (; target != nullptr && target != &root; target = target->getParentComponent())
            if (auto* value = dynamic_cast<ValueBoxComponent*>(target))
            {
                hoveredControl = value;
                pointerPosition = point;
                break;
            }
        if (hoveredControl != nullptr) break;
    }
    const auto paintHover = [&](ValueBoxComponent& value, const char* region,
                                const auto marker, bool enabled, bool held = false,
                                bool insideBorder = false)
    {
        const bool hovered = enabled && (&value == hoveredControl)
            && marker.toFloat().contains(pointerPosition);
        if (!held && !isHoverInversionReady(value, hovered, region)) return false;
        if (!enabled) return false;
        if (insideBorder)
            RangeIndicator::paintResetHoverInterior(g, marker, held);
        else
        {
            g.setColour(held ? uiWhite : juce::Colour(0xff666666));
            g.fillRect(marker);
        }
        return true;
    };
    std::vector<juce::Rectangle<int>> popupPanels;
    const auto foregroundOccluders = getForegroundOccluders(root);
    std::vector<juce::Rectangle<int>> occluderBounds;
    occluderBounds.reserve(foregroundOccluders.size());
    for (const auto* cover : foregroundOccluders)
        occluderBounds.push_back(getVisibleControlBounds(*cover, root));
    const auto excludePopups = [&](const auto& self, juce::Component& component, bool inPrompt) -> void
    {
        inPrompt = inPrompt || dynamic_cast<PromptComponent*>(&component) != nullptr;
        if (inPrompt && (component.isOpaque() || dynamic_cast<ValueBoxComponent*>(&component) != nullptr
            || dynamic_cast<BoxTextButton*>(&component) != nullptr))
        {
            auto panel = root.getLocalArea(&component, component.getLocalBounds());
            for (auto* parent = component.getParentComponent(); parent != nullptr && parent != &root;
                 parent = parent->getParentComponent())
                panel = panel.getIntersection(root.getLocalArea(parent, parent->getLocalBounds()));
            popupPanels.push_back(panel);
            return;
        }
        for (auto* child : component.getChildren())
            if (child->isVisible()) self(self, *child, inPrompt);
    };
    excludePopups(excludePopups, root, false);
    const auto visit = [&](const auto& self, juce::Component& component, bool inPrompt) -> void
    {
        if (include && !include(component)) return;
        const juce::Graphics::ScopedSaveState saved(g);
        inPrompt = inPrompt || dynamic_cast<PromptComponent*>(&component) != nullptr;
        if (&component != &root)
        {
            const auto bounds = root.getLocalArea(&component, component.getLocalBounds());
            if (bounds.isEmpty() || !g.reduceClipRegion(bounds)) return;
        }
        if (auto* value = dynamic_cast<ValueBoxComponent*>(&component))
        {
            const auto bounds = root.getLocalArea(value, value->getValueBounds());
            if (bounds.isEmpty()) return;
            if (!inPrompt)
            {
                for (const auto& panel : popupPanels) g.excludeClipRegion(panel);
                // Indicators are an overlay pass; respect the same fixed-button
                // occlusion as the control foregrounds painted underneath them.
                for (size_t index = 0; index < foregroundOccluders.size(); ++index)
                    if (auto* cover = foregroundOccluders[index]; cover != value && !cover->isParentOf(value))
                        g.excludeClipRegion(occluderBounds[index]);
            }
            const auto indicatorBounds = RangeIndicator::boundsInside(*value, bounds);
            const auto inactiveColour = uiIndicatorInactive;
            const auto enabled = value->interactionEnabled && value->isEnabled();
            const auto disabledColour = uiIndicatorDisabled;
            const auto rangeVisible = value->hasTopInternalControls()
                && (!value->textInputActive || value->passiveRangeIndicator);
            const auto rangeAccent = ControlAppearance::inheritedRangeAccent(*value);
            const auto manuallySelected = isManualControlSelected(*value);
            const auto count = value->choiceCount();
            const auto position = value->getIndicatorPosition();
            // The marker is pixel-aligned. Reusing its cached image until that
            // pixel changes avoids reallocating an image for every tiny drag step.
            const auto markerPixel = RangeIndicator::continuousMarker(
                RangeIndicator::potentiometerBounds(*value, value->getValueBounds()), position).getX();
            const auto scale = juce::jmax(0.01f, g.getInternalContext().getPhysicalPixelScaleFactor());
            const auto* field = value->findParentComponentOfClass<ParameterField>();
            const auto dockNumber = field != nullptr
                ? field->getProperties()["dockInstanceNumber"].toString() : juce::String();
            std::array<int, 2> bottomStates;
            for (int index = 0; index < 2; ++index)
                bottomStates[static_cast<size_t>(index)] = value->isBottomIndicatorVisible(index)
                    ? (index == 0 && dockNumber.isNotEmpty() ? 0
                        : value->bottomIndicators[static_cast<size_t>(index)].state()) : -2;
            struct IndicatorLayer final : juce::DynamicObject
            {
                juce::String key;
                juce::Image image;
            };
            auto& properties = value->getProperties();
            auto* layer = dynamic_cast<IndicatorLayer*>(properties["indicatorLayer"].getDynamicObject());
            if (layer == nullptr)
            {
                layer = new IndicatorLayer();
                properties.set("indicatorLayer", juce::var(layer));
            }
            const auto key = juce::String(value->getWidth()) + ":" + juce::String(value->getHeight())
                + ":" + juce::String(scale, 6) + ":" + juce::String(defaultUiCornerRadius)
                + ":" + juce::String(enabled ? 1 : 0) + ":" + juce::String(count)
                + ":" + juce::String(markerPixel)
                + ":" + juce::String(rangeAccent.getARGB())
                + ":" + juce::String(bottomStates[0]) + ":" + juce::String(bottomStates[1])
                + ":" + dockNumber
                + ":" + juce::String(rangeVisible ? 1 : 0)
                + ":" + juce::String(value->canResetUsingHandle() ? 1 : 0)
                + ":" + juce::String(manuallySelected ? 1 : 0)
                + ":" + juce::String(value->getBottomIndicatorBounds(indicatorBounds, 0).getWidth())
                + ":" + juce::String(value->getBottomIndicatorBounds(indicatorBounds, 0).getHeight());
            if (layer->key != key || !layer->image.isValid())
            {
                layer->image = juce::Image(juce::Image::ARGB,
                    juce::jmax(1, int(std::ceil(double(value->getWidth()) * double(scale)))),
                    juce::jmax(1, int(std::ceil(double(value->getHeight()) * double(scale)))), true);
                juce::Graphics ink(layer->image);
                ink.addTransform(juce::AffineTransform::scale(scale));
                const auto localBounds = RangeIndicator::boundsInside(*value, value->getValueBounds());
                for (int index = 0; index < 2; ++index)
                    if (value->isBottomIndicatorVisible(index))
                    {
                        const auto state = bottomStates[static_cast<size_t>(index)];
                        // SL remains visually active even when the value control
                        // is disabled by a domain, mode or module policy.
                        const bool indicatorEnabled = index == 0 && dockNumber.isEmpty()
                            ? value->isEnabled() : enabled;
                        const auto colour = !indicatorEnabled || state < 0 ? disabledColour
                                          : state == 1 ? uiWhite : inactiveColour;
                        const auto marker = value->getBottomIndicatorBounds(localBounds, index);
                        paintIndicator(ink, marker.toFloat(), colour, float(defaultUiCornerRadius));
                        drawEmbeddedButtonText(ink,
                            index == 0 && dockNumber.isNotEmpty() ? dockNumber
                                : juce::String(index == 0 ? "SL" : "BP"), marker);
                    }
                if (!paintsRangeLocally(*value) && rangeVisible)
                    RangeIndicator::paint(ink, RangeIndicator::potentiometerBounds(*value, value->getValueBounds()), value->slider,
                        rangeAccent, position, value);
                layer->key = key;
            }
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            g.drawImageTransformed(layer->image, juce::AffineTransform::scale(1.0f / scale)
                .translated(static_cast<float>(bounds.getX()), static_cast<float>(bounds.getY())));
            // MODULES paints its rail locally; only the cached overlay rail
            // needs a second, uncached hover pass over the R handle.
            if (!paintsRangeLocally(*value))
            {
                const auto resetMarker = root.getLocalArea(value, value->getResetHandleBounds());
                if (paintHover(*value, "value.reset", resetMarker,
                               rangeVisible && value->canResetUsingHandle(), value->resetHandlePressed, true))
                    RangeIndicator::paintResetGlyph(g, resetMarker,
                                                    value->resetHandlePressed ? juce::Colour(0xff222222) : uiWhite);
            }
            for (int index = 0; index < 2; ++index)
            {
                if (!value->isBottomIndicatorVisible(index)) continue;
                const auto marker = value->getBottomIndicatorBounds(indicatorBounds, index);
                if (paintHover(*value, index == 0 ? "value.bottom0" : "value.bottom1", marker,
                    value->canUseBottomIndicator(index)
                        && (value == hoveredControl || value->pressedBottomIndicator == index),
                    value->pressedBottomIndicator == index))
                    drawEmbeddedButtonText(g, index == 0 ? "SL" : "BP", marker, value->pressedBottomIndicator == index ? juce::Colour(0xff222222) : uiWhite);
            }
            // The badge hover occupies the *existing* bottom indicator row.
            // Cover both labels (number + BP), without a tooltip or popup.
            // In particular, hovering BP itself leaves its click behaviour and
            // its normal active-state indicator completely untouched.
            if (value->dockInstanceNameHovered && dockNumber.isNotEmpty())
            {
                const auto name = field->getProperties()["dockInstanceName"].toString();
                if (name.isNotEmpty())
                {
                    auto labelBounds = value->getBottomIndicatorBounds(indicatorBounds, 0);
                    const auto right = value->isBottomIndicatorVisible(1)
                        ? value->getBottomIndicatorBounds(indicatorBounds, 1).getRight()
                        : indicatorBounds.getRight() - RangeIndicator::edgeInset;
                    labelBounds.setRight(juce::jmax(labelBounds.getRight(), right));
                    g.setColour(enabled ? uiIndicatorInactive : disabledColour);
                    g.fillRect(labelBounds);
                    if (drawEmbeddedButtonText(g, name, labelBounds, juce::Colour(0xff222222),
                                               value->dockNameMarqueeClock.elapsedSeconds(name)))
                        scheduleMarqueeRepaint(*value, value->marqueeRepaintPending);
                }
            }
            value->paintValueFrame(g, bounds, true);
            return;
        }
        for (auto* child : component.getChildren())
            if (child->isVisible()) self(self, *child, inPrompt);
    };
    visit(visit, root, false);
}
