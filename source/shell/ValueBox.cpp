#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "UiPaintCache.h"
#include <tuple>
#include <type_traits>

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
    valueFrame.stop();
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
    if (index == 0 && bool(getProperties().getWithDefault("hostSlotUnavailable", false))) return false;
    // Visibility follows the actual bypass binding, independently of the
    // value representation (continuous, discrete, note or momentary).
    if (index == 1 && bottomIndicators[1].state() < 0) return false;
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field == nullptr || field->isBottomIndicatorVisible(index);
}

bool ValueBoxComponent::hasTopInternalControls() const noexcept
{
    // A toggle or a momentary (push) control has no potentiometer. Keep the
    // range indicator for continuous parameters and discrete choice controls.
    // All local/overlay painting, caption layout and rail hit-testing use this
    // function, so no hidden rail can intercept clicks on a switch.
    if (momentaryAction != nullptr
        || bool(getProperties().getWithDefault("persistentToggle", false)))
        return false;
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
    const auto controlBounds = bounds.expanded(RangeIndicator::edgeInset);
    if (const auto* field = findParentComponentOfClass<ParameterField>())
        return field->getBottomSideZone(controlBounds, index);
    const auto strip = getInternalControlStrip(*this, controlBounds);
    const auto size = RangeIndicator::bottomControlSize(*this, getValueBounds());
    return RangeIndicator::bottomMarker(strip, index, size);
}

void ValueBoxComponent::enablementChanged()
{
    if (!isEnabled())
    {
        directIndicator->end();
        pointerDown = false;
        cancelMomentaryPress();
        setPressPreviewPosition(-1.0);
        setTextInputActive(false);
        valueVisible = false;
        valueTransitionAt = 0.0;
        valueFrame.stop();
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
        cancelMomentaryPress();
        pointerDown = false;
        setPressPreviewPosition(-1.0);
        directIndicator->end();
        valueVisible = false;
        valueTransitionAt = 0.0;
        valueFrame.stop();
    }

    repaintValueOverlay(*this);
}

void ValueBoxComponent::setTextInputActive(const bool shouldBeActive)
{
    if (textInputActive == shouldBeActive)
        return;

    textInputActive = shouldBeActive;
    marqueeClock.reset();
    if (shouldBeActive)
    {
        // A click that opened text editing may have left the mouse press
        // preview latched. It would turn the entire control body white while
        // its texture is supposed to remain visible around the input face.
        pointerDown = false;
        setPressPreviewPosition(-1.0);
    }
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
        if (valueVisible) valueFrame.start();
        else valueFrame.stop();
    }

    repaintValueOverlay(*this);
}

void ValueBoxComponent::setDiscreteChoiceIndicator(int count, int selected)
{
    count = juce::jmax(0, count);
    if (discreteChoiceCount == count && discreteChoiceIndex == selected) return;
    if (discreteChoiceCount != count)
    {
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
    valueFrame.stop();
    repaint();
}

double ValueBoxComponent::getVisualPosition() const
{
    if (pressPreviewPosition >= 0.0) return pressPreviewPosition;
    return directIndicator->visualPosition();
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
    if (!valueFrame.isRunning()) valueFrame.start();
}

void ValueBoxComponent::updateValueVisibility()
{
    if (!isShowing())
    {
        valueFrame.stop();
        valueVisible = false;
        valueTransitionAt = 0.0;
        return;
    }
    const auto now = juce::Time::getMillisecondCounterHiRes();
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
        valueFrame.stop();
        return;
    }
    if (valueTransitionAt == 0.0) valueTransitionAt = now + valueTransitionDelayMs;
    if (now < valueTransitionAt) return;
    valueFrame.stop();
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
    // Childless tiles with an external indicator overlay are painted together
    // in paintOverChildren; locally painted rails keep the original ordering.
    if (getNumChildComponents() == 0 && !paintsRangeLocally(*this)) return;
    ControlAppearance style;
    style.paintBackground(g, getValueBounds(), this);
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
    const bool composeTile = getNumChildComponents() == 0 && !paintsRangeLocally(*this);
    if (!composeTile) paintValueFrame(g, getValueBounds());
    // The floating inline editor is clipped to the caption; preserve the
    // original top rail/slider instead of trying to redraw it in that clip.
    if (paintsRangeLocally(*this) && hasTopInternalControls())
    {
        const auto rail = RangeIndicator::potentiometerBounds(*this, getValueBounds());
        RangeIndicator::paint(g, rail, slider, ControlAppearance::inheritedRangeAccent(*this),
                              getIndicatorPosition(), this);
        const auto resetMarker = getResetHandleBounds();
        RangeIndicator::paintHover(g, *this, *this, resetMarker,
                                  !resetMarker.isEmpty(), resetHandlePressed, "value.reset", true);
    }
    const auto fittedText = bool(getProperties().getWithDefault("fittedText", false));
    const auto captionBounds = getControlTextBounds(*this, getValueBounds());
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
    const auto bodyHeld = pointerDown && canAdjustValue();
    const bool latchedToggleOn = momentaryAction == nullptr
        && bool(getProperties().getWithDefault("persistentToggle", false))
        && getDisplayedValue() >= 0.5;
    const auto* owningField = findParentComponentOfClass<ParameterField>();
    const bool informationalReadout = owningField != nullptr
        && bool(owningField->getProperties().getWithDefault("readOnlyControl", false));
    const bool captionHovered = interactionEnabled && captionActive
        && (valueVisible || dragTargetHighlighted);
    // Editing replaces only the caption, not the surrounding textured tile.
    // Keep the underlying caption in the SAME selected/recessed state as the
    // mouse-down preview. The floating editor draws this exact face as well;
    // there is no grey/raised frame flash when the pointer is released.
    const bool captionPressed = arrangementDragging || bodyHeld || textInputActive
        || (interactionEnabled && isEnabled() && pressPreviewPosition >= 0.0);
    // All arrows come from the single page-corner-arrow path in ui.svg.
    // Navigation remains at the upper-right (BACK at the lower-left).
    // In-place PushControls point upper-left and toggles point lower-right;
    // both use the same inset as the top-right page-opening arrow.
    const bool forwardPageArrow = owningField != nullptr
        && bool(owningField->getProperties().getWithDefault("pageCornerArrow", false));
    const bool backPageArrow = owningField != nullptr
        && bool(owningField->getProperties().getWithDefault("unitPageBack", false));
    const bool pushActionArrow = owningField != nullptr && momentaryAction != nullptr
        && dynamic_cast<const PushControl*>(owningField) != nullptr
        && !forwardPageArrow && !backPageArrow
        && !bool(owningField->getProperties().getWithDefault("pushOpensWindow", false));
    const bool toggleArrow = owningField != nullptr && momentaryAction == nullptr
        && bool(getProperties().getWithDefault("persistentToggle", false))
        && !forwardPageArrow && !backPageArrow;
    const bool hasInternalControls = owningField != nullptr
        ? owningField->hasTopInternalControls() || owningField->hasBottomInternalControls()
        : hasTopInternalControls() || hasBottomInternalControls();
    const bool editingNumeric = textInputActive && choiceCount() == 0;
    // INVERT SHOW only changes value-bearing controls. Labels, momentary
    // buttons and binary toggles retain their established presentation.
    // Keep valueVisible as the existing hover state: reversing that state
    // here leaves all pointer gestures, indicators and timers untouched.
    const auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>();
    const bool invertShow = idleTextProvider != nullptr && momentaryAction == nullptr
        && !isBinaryToggle() && editor != nullptr
        && bool(editor->getRootWindowState().getProperty(shell_editor_ui::key("invert_show"), false));
    const bool showValue = invertShow ? !valueVisible : valueVisible;
    const auto valueText = !editingNumeric && (showValue || idleTextProvider == nullptr)
        ? displayTextProvider ? displayTextProvider() : slider.getTextFromValue(getDisplayedValue()) : juce::String();
    const auto binaryStateText = (isBinaryToggle() || momentaryAction != nullptr)
        && (valueText.equalsIgnoreCase("OFF") || valueText.equalsIgnoreCase("ON"));
    const auto showIdleContent = (invertShow ? valueVisible : (!valueVisible || binaryStateText))
        && !textInputActive;
    const auto text = editingNumeric ? juce::String() : idleTextProvider != nullptr && showIdleContent ? idleTextProvider() : valueText;
    const auto elapsed = marqueeClock.elapsedSeconds(text);
    const bool compact = getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2;
    const bool squareCaption = std::abs(getHeight() - getSquareControlSize(*this)) <= 1;
    const auto drawCaption = [&](juce::Graphics& target) -> bool
    {
        juce::Colour captionColour;
        const auto textBounds = paintControlTextButton(target, captionBounds,
            captionHovered,
            interactionEnabled && isEnabled() && (compactOn || latchedToggleOn),
            captionPressed,
            captionActive ? juce::Colour(juce::uint32(juce::int64(base))) : uiIndicatorDisabled,
            latchedToggleOn, informationalReadout, &captionColour);
        if (forwardPageArrow || backPageArrow || pushActionArrow || toggleArrow)
        {
            const auto arrowColour = ava::ui_svg::textColourFor(
                ava::ui_svg::controlFaceSource(
                    interactionEnabled && isEnabled() && (compactOn || latchedToggleOn),
                    captionPressed, captionHovered, ava::ui_svg::ColourSource::state));
            const auto direction = backPageArrow ? ava::ui_svg::NavigationArrow::back
                : forwardPageArrow ? ava::ui_svg::NavigationArrow::forward
                : pushActionArrow ? ava::ui_svg::NavigationArrow::upLeft
                : ava::ui_svg::NavigationArrow::downRight;
            // Offset captions with embedded controls by one *screen* pixel.
            // A whole logical pixel becomes two screen pixels at 200% UI zoom,
            // so use the active graphics scale rather than expanded(1.0f).
            const auto physicalScale = juce::jmax(0.01f,
                target.getInternalContext().getPhysicalPixelScaleFactor());
            const auto oneScreenPixel = 1.0f / physicalScale;
            const auto arrowFaceBounds = hasInternalControls
                ? captionBounds.toFloat().expanded(oneScreenPixel)
                : captionBounds.toFloat();
            ava::ui_svg::paintNavigationArrow(target, arrowFaceBounds, arrowColour, direction);
        }
        const auto cacheColour = (forwardPageArrow || backPageArrow || pushActionArrow || toggleArrow)
            ? std::optional<juce::Colour>{} : std::optional<juce::Colour>{captionColour};
        if (editingNumeric) return false;
        if (fittedText || compact)
        {
            // Use the existing glyph-fit renderer so normal HOST addresses don't
            // auto-scroll or get cut off by the standard narrow text window.
            drawCompactControlText(target, text, fittedText ? textBounds.reduced(getUiGap(*this), 0) : textBounds,
                                   juce::Justification::centred, uiFontSize, cacheColour);
            return false;
        }
        if (squareCaption)
            return drawSquareControlText(target, text, textBounds, juce::Justification::centred, elapsed,
                                         idleTextProvider != nullptr && showIdleContent, cacheColour);
        bool scrolling = false;
        {
            const juce::Graphics::ScopedSaveState saved(target);
            target.reduceClipRegion(getValueBounds());
            target.setFont(makeUiFont());
            scrolling = drawLoopingText(target, text, textBounds, makeUiFont(), juce::Justification::centred, elapsed, 0.0f, false, true, cacheColour);
        }
        return scrolling;
    };
    const auto drawTile = [&](juce::Graphics& target) -> bool
    {
        if (composeTile)
        {
            ControlAppearance style;
            style.paintBackground(target, getValueBounds(), this);
            paintValueFrame(target, getValueBounds());
        }
        return drawCaption(target);
    };

    // Use one image for the texture, outer frame, caption face and static ink.
    // Range indicators still paint in their existing overlay. Long scrolling
    // captions use the exact original path (negative cache entry, no frozen text).
    const auto bounds = getValueBounds();
    const auto size = ava::ui_paint_cache::physicalSize(g, bounds);
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto revision = ava::ui_svg::getControlTextureRasterRevision();
    if (composeTile && !editingNumeric && text.length() <= 256 && revision != 0
        && !g.getInternalContext().isVectorDevice() && size.usable()
        && (size.snapped || (std::abs(double(size.width) - bounds.getWidth() * double(scale)) < 0.01
        && std::abs(double(size.height) - bounds.getHeight() * double(scale)) < 0.01)))
    {
        const auto sample = resolveControlTextureSample(bounds.reduced(1), this);
        const auto key = std::make_tuple(revision, sample.key(), bounds.getWidth(), bounds.getHeight(),
            size.key(), scale, captionBounds.getX(), captionBounds.getY(),
            captionBounds.getWidth(), captionBounds.getHeight(), juce::int64(base),
            isManualControlSelected(*this), captionHovered, interactionEnabled && isEnabled() && (compactOn || latchedToggleOn),
            captionPressed, captionActive, latchedToggleOn, informationalReadout,
            forwardPageArrow, backPageArrow, pushActionArrow, toggleArrow, hasInternalControls,
            fittedText, compact, squareCaption, getUiGap(*this), idleTextProvider != nullptr && showIdleContent, text);
        using Key = std::decay_t<decltype(key)>;
        static ava::ui_paint_cache::Cache<Key> cache(24u * 1024u * 1024u, 768);
        const auto image = cache.get(key, size.bytes(), [&]
        {
            bool scrolling = false;
            auto result = ava::ui_paint_cache::render(size, bounds, [&](juce::Graphics& target, juce::Rectangle<int>)
            {
                scrolling = drawTile(target);
            });
            return scrolling ? juce::Image() : result;
        });
        if (image.isValid())
        {
            ava::ui_paint_cache::draw(g, image, bounds, size);
            return;
        }
    }
    if (drawTile(g)) scheduleMarqueeRepaint(*this, marqueeRepaintPending);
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
                                bool insideBorder = false, bool latched = false)
    {
        const bool hovered = enabled && (&value == hoveredControl)
            && marker.toFloat().contains(pointerPosition);
        if (!held && !isHoverInversionReady(value, hovered, region)) return false;
        if (!enabled) return false;
        if (insideBorder)
            RangeIndicator::paintResetState(g, marker, held);
        else
        {
            const auto source = ava::ui_svg::controlFaceSource(latched, held, true);
            paintInternalControlShape(g, marker.toFloat(), uiGreyLight,
                                      false, source, latched);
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
            ava::ui_pixel_context::applyScrollOverlayCorrection(g, *value, root);
            const auto indicatorBounds = RangeIndicator::boundsInside(*value, bounds);
            const auto inactiveColour = uiIndicatorInactive;
            const auto enabled = value->interactionEnabled && value->isEnabled();
            const auto disabledColour = uiDisabledColour();
            // Editing now overlays only the caption; leave the original rail
            // and handle visible in the main frame-indicator paint pass.
            const auto rangeVisible = value->hasTopInternalControls();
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
            const std::array<bool, 2> passive {
                dockNumber.isNotEmpty() || value->bottomIndicators[0].write == nullptr,
                value->bottomIndicators[1].write == nullptr
            };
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
                + ":" + juce::String(int(passive[0]) + 2 * int(passive[1]))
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
                        const auto source = indicatorEnabled && state >= 0
                            ? ava::ui_svg::controlFaceSource(state == 1, false, false)
                            : ava::ui_svg::ColourSource::state;
                        paintInternalControlShape(ink, marker.toFloat(), colour,
                                                  passive[static_cast<size_t>(index)], source,
                                                  !passive[static_cast<size_t>(index)] && state == 1);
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
            auto indicatorTransform = juce::AffineTransform::scale(1.0f / scale)
                .translated(static_cast<float>(bounds.getX()), static_cast<float>(bounds.getY()));
            const auto indicatorSize = ava::ui_paint_cache::physicalSize(g, bounds);
            if (indicatorSize.snapped && std::abs(indicatorSize.scaleX - scale) < 0.000001f
                && std::abs(indicatorSize.scaleY - scale) < 0.000001f)
            {
                // This layer already uses nearest sampling and exact scale.
                // Round its destination origin to the nearest device pixel;
                // keep its existing cached ink, including the dynamic rail.
                indicatorTransform = indicatorTransform.translated(
                    (std::round(indicatorSize.phaseX) - indicatorSize.phaseX) / scale,
                    (std::round(indicatorSize.phaseY) - indicatorSize.phaseY) / scale);
            }
            g.drawImageTransformed(layer->image, indicatorTransform);
            // MODULES paints its rail locally; only the cached overlay rail
            // needs a second, uncached hover pass over the R handle.
            if (!paintsRangeLocally(*value))
            {
                const auto resetMarker = root.getLocalArea(value, value->getResetHandleBounds());
                paintHover(*value, "value.reset", resetMarker,
                           rangeVisible && value->canResetUsingHandle(), value->resetHandlePressed, true);
            }
            for (int index = 0; index < 2; ++index)
            {
                if (!value->isBottomIndicatorVisible(index)) continue;
                const auto marker = value->getBottomIndicatorBounds(indicatorBounds, index);
                if (paintHover(*value, index == 0 ? "value.bottom0" : "value.bottom1", marker,
                    value->canUseBottomIndicator(index)
                        && (value == hoveredControl || value->pressedBottomIndicator == index),
                    value->pressedBottomIndicator == index, false,
                    value->bottomIndicators[static_cast<size_t>(index)].write != nullptr
                        && value->bottomIndicators[static_cast<size_t>(index)].state() == 1))
                {
                    const bool held = value->pressedBottomIndicator == index;
                    const bool active = value->bottomIndicators[static_cast<size_t>(index)].write != nullptr
                        && value->bottomIndicators[static_cast<size_t>(index)].state() == 1;
                    const auto source = ava::ui_svg::controlFaceSource(active, held, true);
                    const auto colour = ava::ui_svg::textColourFor(source);
                    drawEmbeddedButtonText(g, index == 0 ? "SL" : "BP", marker, colour);
                }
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
