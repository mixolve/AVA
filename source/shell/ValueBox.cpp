#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "UiPaintCache.h"
#include <tuple>
#include <type_traits>

namespace
{
constexpr int rangeActivityThickness = 4;
constexpr int rangeActivityFrameGap = 2;
constexpr int rangeActivityMinimumWidth = 4;
constexpr int linkBarThickness = 2;

juce::Component* anaRangeActivityTile(const ValueBoxComponent& value)
{
    for (auto* parent = value.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        if (bool(parent->getProperties().getWithDefault("anaRangeActivityTile", false)))
            return parent;
    return nullptr;
}

juce::Rectangle<int> rangeActivityBounds(const ValueBoxComponent& tile, juce::Rectangle<int> bounds)
{
    auto caption = getControlTextBounds(tile, bounds);
    if (auto* group = anaRangeActivityTile(tile))
    {
        const auto groupBounds = tile.getLocalArea(group, group->getLocalBounds());
        bounds = groupBounds.translated(bounds.getX(), bounds.getY());
        caption = getControlTextBounds(*group, bounds);
    }
    // The actual outer frame is inset by one pixel (ControlAppearance).
    return {caption.getX(), bounds.getY() + 1 - rangeActivityFrameGap - rangeActivityThickness,
            caption.getWidth(), rangeActivityThickness};
}

void repaintRangeActivity(ValueBoxComponent& tile)
{
    if (auto* editor = tile.findParentComponentOfClass<AvaAudioProcessorEditor>())
        editor->repaint(editor->getLocalArea(&tile, rangeActivityBounds(tile, tile.getValueBounds())).expanded(1));
}

// Keep the existing caption spelling rules, but do not wrap a split tile's
// name into the row reserved for its value.
juce::String singleLineCaption(const juce::String& source)
{
    if (source.equalsIgnoreCase("DYNA\nMICS")
        || source.equalsIgnoreCase("OVER\nSAMPLE") || source.equalsIgnoreCase("HARM\nONICS"))
        return source.removeCharacters("\r\n");
    return visibleControlCaption(source).replaceCharacter('\n', ' ');
}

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
    rangeActivityFrame.stop();
    if (momentaryDragging) juce::Component::beginDragAutoRepeat(0);
    directIndicator->end();
    slider.removeListener(this);
}

bool ValueBoxComponent::isBottomIndicatorVisible(int index) const
{
    if (!juce::isPositiveAndBelow(index, 2)) return false;
    if (index == 0) return false;
    // Visibility follows the actual bypass binding, independently of the
    // value representation (continuous, discrete, note or momentary).
    if (index == 1 && bottomIndicators[1].state() < 0) return false;
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field == nullptr || field->isBottomIndicatorVisible(index);
}

bool ValueBoxComponent::hasBottomInternalControls() const noexcept
{
    return isBottomIndicatorVisible(0) || isBottomIndicatorVisible(1);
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
    if (!hasSeparateValueZone() && !reservesInternalControlRow(*this, getValueBounds()))
        return RangeIndicator::bottomMarker(strip, index, RangeIndicator::bottomControlSize(*this, getValueBounds()));
    const auto left = isBottomIndicatorVisible(0);
    const auto right = isBottomIndicatorVisible(1);
    return controlStripCell(strip, index == 0 ? 0 : int(left), juce::jmax(1, int(left) + int(right)));
}

namespace
{
// Word-wraps into the upper line; the remainder stays on the lower line and
// scrolls there if it is still too long.
bool drawTwoRowText(juce::Graphics& g, const juce::String& source, juce::Rectangle<int> area, juce::Colour colour)
{
    const auto text = uppercaseText(source).trim();
    const auto font = makeUiFont();
    const auto width = area.getWidth() - 2 * ava::manual_text::textInset;
    if (getTextPixelWidth(font, text) <= width)
        return drawScrollableText(g, text, area, font, juce::Justification::centred, 0.0f, colour);
    int count = 1;
    while (count < text.length() && getTextPixelWidth(font, text.substring(0, count + 1)) <= width) ++count;
    const auto space = text.substring(0, count + 1).lastIndexOfChar(' ');
    if (space > 0) count = space;
    const auto upper = area.removeFromTop(area.getHeight() / 2);
    drawScrollableText(g, text.substring(0, count).trimEnd(), upper, font, juce::Justification::centred, 0.0f, colour);
    return drawScrollableText(g, text.substring(count).trimStart(), area, font, juce::Justification::centred, 0.0f, colour);
}
}

void ValueBoxComponent::enablementChanged()
{
    if (!isEnabled())
    {
        resetClickPending = false;
        reverseStepClickPending = false;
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

bool ValueBoxComponent::quickActionsOpen() const
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field != nullptr && field->quickActionsOpen();
}

bool ValueBoxComponent::quickActionsHidden() const
{
    const auto* field = findParentComponentOfClass<ParameterField>();
    return field != nullptr && field->hasQuickActions() && !field->quickActionsOpen()
        && !field->keepsIndicatorsInFooter();
}

bool ValueBoxComponent::hasSeparateValueZone() const
{
    if (idleTextProvider == nullptr)
        return false;
    if (bool(getProperties().getWithDefault("embeddedValueRow", false))) return true;

    if (momentaryAction != nullptr || bool(getProperties().getWithDefault("persistentToggle", false))
        || findParentComponentOfClass<LocalContinuousControl>() != nullptr)
        return reservesInternalControlRow(*this, getValueBounds());

    // Compact tiles retain their existing shared caption. Full-size value
    // controls keep separate name and value faces independently of any rail.
    const bool valueBearing = choiceCount() > 0 || numericControlEnabled || displayTextProvider != nullptr;
    return valueBearing && reservesInternalControlRow(*this, getValueBounds());
}

bool ValueBoxComponent::valueInFooter() const
{
    const auto* owner = getParentComponent();
    return owner != nullptr && bool(owner->getProperties().getWithDefault("valueInFooter", false));
}

juce::Rectangle<int> ValueBoxComponent::getValueEditBounds() const
{
    if (valueInFooter()) return getInternalControlStrip(*this, getValueBounds());
    return getMiddleRowBounds();
}

juce::Rectangle<int> ValueBoxComponent::getLeadingReadoutBounds() const
{
    const auto* owner = getParentComponent();
    if (owner == nullptr || !bool(owner->getProperties().getWithDefault("leadingReadout", false))) return {};
    // The right third of the name row; the name keeps the other two thirds.
    auto name = getControlTextBounds(*this, getValueBounds());
    name.setBottom(getMiddleRowBounds().getY() - controlInnerGap);
    return name.removeFromRight((name.getWidth() - controlInnerGap) / 3);
}

juce::Rectangle<int> ValueBoxComponent::getMiddleRowBounds() const
{
    auto area = getControlTextBounds(*this, getValueBounds());
    if (bool(getProperties().getWithDefault("embeddedValueOnly", false))) return area;
    if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr && field->getBottomValue() != nullptr)
        area = field->primaryTextBounds(getValueBounds());
    if (hasSeparateValueZone())
    {
        // The value always occupies the middle row of a standard tile.
        // The bottom row remains reserved even without internal controls.
        const auto available = juce::jmax(0, area.getHeight() - controlInnerGap);
        const auto contentRow = controlContentRowHeight(getHeight());
        const auto row = bool(getProperties().getWithDefault("embeddedValueRow", false)) ? available / 2
            : bool(getProperties().getWithDefault("twoRowValue", false)) ? 2 * contentRow + controlInnerGap
            : contentRow;
        area = area.removeFromBottom(juce::jmin(available, row));
    }
    if (const auto* field = findParentComponentOfClass<ParameterField>();
        field != nullptr && bool(field->getProperties().getWithDefault("compactMiddleAction", false)))
    {
        const auto count = field->getMiddleActionCount();
        const auto usable = juce::jmax(0, area.getWidth() - count * controlInnerGap);
        const auto width = juce::jmin(area.getHeight(), usable / (count + 1));
        area.removeFromRight(count * (width + controlInnerGap));
    }
    return area;
}

bool ValueBoxComponent::selectsByName() const
{
    const auto* owner = getParentComponent();
    return momentaryAction != nullptr && hasSeparateValueZone() && owner != nullptr
        && bool(owner->getProperties().getWithDefault("pushPicksItem", false));
}

juce::Rectangle<int> ValueBoxComponent::getSelectionNameBounds() const
{
    auto name = getControlTextBounds(*this, getValueBounds());
    name.setBottom(getMiddleRowBounds().getY() - controlInnerGap);
    if (const auto readout = getLeadingReadoutBounds(); !readout.isEmpty())
        name.setRight(readout.getX() - controlInnerGap);
    return name;
}

bool ValueBoxComponent::isValueInteractionAt(juce::Point<int> point) const
{
    if (quickActionsOpen()) return false;
    if (selectsByName()) return getSelectionNameBounds().contains(point);
    if (hasSeparateValueZone() || reservesInternalControlRow(*this, getValueBounds()))
        return getValueEditBounds().contains(point);
    return getValueBounds().contains(point);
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
        resetClickPending = false;
        reverseStepClickPending = false;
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
    if (auto* field = findParentComponentOfClass<ParameterField>()) field->setQuickEditing(shouldBeActive);
    if (shouldBeActive)
    {
        reverseStepClickPending = false;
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
    return isMouseHovering(*this, selectsByName() ? getSelectionNameBounds() : getValueEditBounds());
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

    // Host-slot assignment (SL) is independent of parameter availability.
    // An inactive parameter must still be assignable to an automation slot.
    // BP and the main parameter retain their normal interaction policy.
    if (index != 0 && !interactionEnabled) return false;
    const auto& indicator = bottomIndicators[static_cast<size_t>(index)];
    return indicator.write != nullptr && indicator.state() >= 0;
}

bool ValueBoxComponent::canAdjustValue(bool allowTextInput) const noexcept
{
    // Read-only metering controls (CLIP) can still receive a Ctrl+click
    // selection gesture, but are not writable from the viewport or dock.
    if (const auto* field = findParentComponentOfClass<ParameterField>();
        field != nullptr && bool(field->getProperties().getWithDefault("readOnlyControl", false)))
        return false;
    return interactionEnabled && isEnabled() && (numericControlEnabled || choiceCount() > 1 || momentaryAction != nullptr)
        && (allowTextInput || !textInputActive) && isShowing();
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
    if (bool(getProperties().getWithDefault("embeddedValueRow", false))) return;
    // Childless tiles with an external indicator overlay are painted together
    // in paintOverChildren; module pages keep the original ordering.
    if (ava::manual_text::hasNoContentChildren(*this) && !paintsRangeLocally(*this)) return;
    ControlAppearance style;
    style.paintBackground(g, getValueBounds(), this);
}

void ValueBoxComponent::paintValueFrame(juce::Graphics& g, juce::Rectangle<int> bounds, bool overlayOnly)
{
    ControlAppearance style;
    style.frameColour = uiGreyLight;
    style.frameVisible = !overlayOnly;
    style.paintFrame(g, bounds);
}

// The frame belongs to the whole tile, even when this value is a second one embedded in it.
juce::Rectangle<int> ValueBoxComponent::getLinkFrame(juce::Rectangle<int> tileBounds) const
{
    auto* outer = const_cast<ValueBoxComponent*>(this)->rangeActivityTarget();
    auto frame = outer != nullptr && outer != this ? getLocalArea(outer, outer->getValueBounds()) : getValueBounds();
    frame.translate(tileBounds.getX() - getValueBounds().getX(), tileBounds.getY() - getValueBounds().getY());
    return frame;
}

juce::Rectangle<int> ValueBoxComponent::getLinkRow(juce::Rectangle<int> tileBounds) const
{
    auto row = getValueEditBounds();
    row.translate(tileBounds.getX() - getValueBounds().getX(), tileBounds.getY() - getValueBounds().getY());
    return row;
}

juce::Rectangle<int> ValueBoxComponent::getLinkTipBounds(juce::Rectangle<int> tileBounds) const
{
    const auto direction = controlLinkDirection(*this);
    if (direction == 0) return {};
    const auto frame = getLinkFrame(tileBounds);
    const auto row = getLinkRow(tileBounds);
    const auto depth = getUiGap(*this) / 2;
    return { direction > 0 ? frame.getRight() - 1 - linkBarThickness : frame.getX() + 1 - depth,
             row.getY(), depth + linkBarThickness, row.getHeight() };
}

void ValueBoxComponent::paintLinkTip(juce::Graphics& g, juce::Rectangle<int> tileBounds) const
{
    const auto area = getLinkTipBounds(tileBounds);
    if (area.isEmpty()) return;
    const auto direction = controlLinkDirection(*this);
    // A solid bar on the frame edge, then a point continuing it into the gap.
    const auto base = float(direction > 0 ? area.getRight() - getUiGap(*this) / 2 : area.getX() + getUiGap(*this) / 2);
    const auto tip = float(direction > 0 ? area.getRight() : area.getX());
    const auto middle = float(area.getY()) + float(area.getHeight()) / 2.0f;
    g.setColour(uiWhite);
    g.fillRect(direction > 0 ? area.withWidth(linkBarThickness) : area.withTrimmedLeft(getUiGap(*this) / 2).withWidth(linkBarThickness));
    juce::Path path;
    path.addTriangle(base, float(area.getY()), tip, middle, base, float(area.getBottom()));
    g.fillPath(path);
}

ValueBoxComponent* ValueBoxComponent::rangeActivityTarget()
{
    if (!bool(getProperties().getWithDefault("embeddedValueRow", false))) return this;
    // An embedded value owns its range but not the outer tile frame.
    auto* field = findParentComponentOfClass<ParameterField>();
    auto* owner = field != nullptr ? field->findParentComponentOfClass<ParameterField>() : nullptr;
    if (owner != nullptr && owner->getBottomValue() == field)
        for (auto* child : owner->getChildren())
            if (auto* box = dynamic_cast<ValueBoxComponent*>(child);
                box != nullptr && !bool(box->getProperties().getWithDefault("embeddedValueRow", false)))
                return box;
    return anaRangeActivityTile(*this) != nullptr ? this : nullptr;
}

void ValueBoxComponent::showRangeActivity(bool committedInput)
{
    if (!canAdjustValue(committedInput) || momentaryAction != nullptr
        || bool(getProperties().getWithDefault("persistentToggle", false))
        || (!numericControlEnabled && choiceCount() < 2)) return;
    if (auto* tile = rangeActivityTarget())
    {
        if (auto* group = anaRangeActivityTile(*tile))
        {
            const auto clearOther = [&](const auto& self, juce::Component& item) -> void
            {
                if (auto* box = dynamic_cast<ValueBoxComponent*>(&item); box != nullptr && box != tile)
                {
                    box->rangeActivityFrame.stop();
                    box->rangeActivitySource = nullptr;
                    box->rangeActivityUntil = 0.0;
                }
                for (auto* child : item.getChildren()) self(self, *child);
            };
            clearOther(clearOther, *group);
        }
        tile->rangeActivitySource = this;
        tile->rangeActivityUntil = juce::Time::getMillisecondCounterHiRes() + 1000.0;
        if (!tile->rangeActivityFrame.isRunning()) tile->rangeActivityFrame.start();
        // The transient edge is drawn outside the static tile image cache.
        tile->repaint();
        repaintRangeActivity(*tile);
    }
}

void ValueBoxComponent::updateRangeActivity()
{
    if (!isShowing() || rangeActivitySource == nullptr
        || juce::Time::getMillisecondCounterHiRes() >= rangeActivityUntil)
    {
        rangeActivityFrame.stop();
        rangeActivitySource = nullptr;
        rangeActivityUntil = 0.0;
        repaintRangeActivity(*this);
    }
}

void ValueBoxComponent::paintRangeActivity(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    auto* source = rangeActivitySource.getComponent();
    if (source == nullptr || !source->isShowing() || !source->isEnabled() || !source->interactionEnabled
        || source->momentaryAction != nullptr
        || bool(source->getProperties().getWithDefault("persistentToggle", false))
        || juce::Time::getMillisecondCounterHiRes() >= rangeActivityUntil) return;
    const auto edge = rangeActivityBounds(*this, bounds);
    if (edge.isEmpty()) return;

    auto& rangeSlider = source->slider;
    if (rangeSlider.getMaximum() <= rangeSlider.getMinimum()) return;
    const auto preview = source->getVisualPosition();
    const auto position = juce::jlimit(0.0, 1.0,
        preview >= 0.0 ? preview : RangeIndicator::rangePosition(rangeSlider));

    // Bipolar values grow away from their neutral zero, not the left edge.
    // Use the existing presentation so semitone-mapped rate controls also
    // start from their displayed zero (a plain rate of 1.0).
    double origin = 0.0;
    if (source->choiceCount() == 0)
    {
        const auto minimum = rangeSlider.getMinimum();
        const auto maximum = rangeSlider.getMaximum();
        double zero = 0.0;
        if (const auto* parameter = source->findParentComponentOfClass<ParameterControl>())
        {
            const auto& presentation = parameter->getValuePresentation();
            const auto first = presentation.toDisplay(minimum);
            const auto last = presentation.toDisplay(maximum);
            if (juce::jmin(first, last) < 0.0 && juce::jmax(first, last) > 0.0)
                zero = presentation.toPlain(0.0);
            else
                zero = minimum;
        }
        if (std::isfinite(zero) && minimum < zero && zero < maximum)
            origin = RangeIndicator::rangePosition(rangeSlider, zero);
    }

    const auto width = edge.getWidth();
    const auto start = juce::roundToInt(width * origin);
    const auto end = juce::roundToInt(width * position);
    const auto minimumWidth = juce::jmin(rangeActivityMinimumWidth, width);
    const auto fillWidth = juce::jmax(minimumWidth, std::abs(end - start));
    // The minimum mark stays centred on a bipolar zero, and inside the
    // caption span at either limit. Short non-zero fills grow directionally.
    const auto anchor = end < start ? start - fillWidth
        : end > start ? start : start - fillWidth / 2;
    const auto left = juce::jlimit(0, width - fillWidth, anchor);
    g.setColour(uiWhite);
    g.fillRect(edge.withX(edge.getX() + left).withWidth(fillWidth));
}

void ValueBoxComponent::paintRangeActivityOverlays(juce::Graphics& g, juce::Component& root,
    const std::function<bool(const juce::Component&)>& include)
{
    // Paint at editor level: a tile's own graphics clip cannot contain a
    // strip above its bounds. Unlike the internal indicators, this overlay
    // must also be allowed into the gap immediately above a viewport row.
    const auto dirty = g.getClipBounds();
    const auto foreground = getForegroundOccluders(root);
    std::vector<std::pair<const juce::Component*, juce::Rectangle<int>>> popupMasks;
    const auto collectPopups = [&](const auto& self, juce::Component& item, bool inPrompt) -> void
    {
        if (!item.isVisible()) return;
        inPrompt = inPrompt || dynamic_cast<PromptComponent*>(&item) != nullptr;
        if (inPrompt && (item.isOpaque() || dynamic_cast<ValueBoxComponent*>(&item) != nullptr
                         || dynamic_cast<BoxTextButton*>(&item) != nullptr))
        {
            popupMasks.emplace_back(&item, getVisibleControlBounds(item, root));
            return;
        }
        for (auto* child : item.getChildren()) self(self, *child, inPrompt);
    };
    collectPopups(collectPopups, root, false);
    const auto visit = [&](const auto& self, juce::Component& item) -> void
    {
        if (!item.isVisible() || (include && !include(item))) return;
        auto visible = getVisibleControlBounds(item, root);
        if (auto* value = dynamic_cast<ValueBoxComponent*>(&item))
            if (auto* group = anaRangeActivityTile(*value))
                visible = getVisibleControlBounds(*group, root);
        if (visible.isEmpty()) return;
        auto activityVisible = visible;
        for (auto* parent = item.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
            if (bool(parent->getProperties().getWithDefault("anaRangeActivityTile", false)))
            {
                activityVisible = getVisibleControlBounds(*parent, root);
                break;
            }
        if (!dirty.intersects(activityVisible.expanded(getUiGap(item), rangeActivityThickness + rangeActivityFrameGap + 1))) return;
        if (auto* value = dynamic_cast<ValueBoxComponent*>(&item))
        {
            if (value->quickActionsOpen()) return;
            const auto bounds = root.getLocalArea(value, value->getValueBounds());
            if (const auto tip = value->getLinkTipBounds(bounds); !tip.isEmpty())
            {
                // The tip lies in the gap beside the tile, so it is painted at editor level.
                auto tipClip = tip.expanded(1, 1).getIntersection(root.getLocalBounds().reduced(2));
                tipClip = tipClip.getIntersection({ tipClip.getX(), visible.getY(), tipClip.getWidth(), visible.getHeight() });
                const juce::Graphics::ScopedSaveState tipSaved(g);
                if (!tipClip.isEmpty() && g.reduceClipRegion(tipClip))
                {
                    for (const auto* cover : foreground)
                        if (cover != value && !cover->isParentOf(value))
                            g.excludeClipRegion(getVisibleControlBounds(*cover, root));
                    for (const auto& mask : popupMasks)
                        if (mask.first != value && !mask.first->isParentOf(value))
                            g.excludeClipRegion(mask.second);
                    ava::ui_pixel_context::applyScrollOverlayCorrection(g, *value, root);
                    value->paintLinkTip(g, bounds);
                }
            }
            if (value->rangeActivitySource == nullptr) return;
            // Do not show a floating strip for a row whose upper edge has
            // already scrolled out of view. Clip horizontally as usual.
            if (visible.getY() > bounds.getY() + 1) return;
            const auto edge = rangeActivityBounds(*value, bounds);
            auto clip = edge.withX(juce::jmax(edge.getX(), visible.getX()));
            clip.setRight(juce::jmin(edge.getRight(), visible.getRight()));
            // Leave room for the existing fractional scroll correction.
            clip = clip.expanded(0, 1).getIntersection(root.getLocalBounds().reduced(2));
            if (clip.isEmpty()) return;
            const juce::Graphics::ScopedSaveState saved(g);
            if (!g.reduceClipRegion(clip)) return;
            for (const auto* cover : foreground)
                if (cover != value && !cover->isParentOf(value))
                    g.excludeClipRegion(getVisibleControlBounds(*cover, root));
            for (const auto& mask : popupMasks)
                if (mask.first != value && !mask.first->isParentOf(value))
                    g.excludeClipRegion(mask.second);
            ava::ui_pixel_context::applyScrollOverlayCorrection(g, *value, root);
            value->paintRangeActivity(g, bounds);
            return;
        }
        for (auto* child : item.getChildren()) self(self, *child);
    };
    visit(visit, root);
}

void ValueBoxComponent::paintOverChildren(juce::Graphics& g)
{
    ava::manual_text::Scope manualText(*this, {}, false, ava::manual_text::isInsideSingleCell(*this));
    if (quickActionsOpen())
    {
        ControlAppearance style;
        style.paintBackground(g, getValueBounds(), this);
        paintValueFrame(g, getValueBounds());
        return;
    }
    if (bool(getProperties().getWithDefault("embeddedValueRow", false)))
    {
        const bool enabled = isEnabled() && interactionEnabled;
        auto nameBounds = getLocalBounds();
        const auto valueBounds = getValueEditBounds();
        nameBounds.setBottom(valueBounds.getY() - controlInnerGap);
        juce::Colour nameInk, valueInk;
        const auto* tabOwner = getParentComponent();
        const bool tabbed = tabOwner != nullptr
            && bool(tabOwner->getProperties().getWithDefault("middleActionsInName", false));
        if (!tabbed && !bool(getProperties().getWithDefault("embeddedValueOnly", false)))
        {
            const auto nameFace = paintControlTextButton(g, nameBounds,
                enabled && (onNameClick || onNameDrag) && isMouseHovering(*this, nameBounds), false,
                enabled && nameClickDown,
                enabled ? uiGreyLight : uiIndicatorDisabled, false, false, &nameInk, controlNameAccent(*this));
            const auto name = idleTextProvider ? singleLineCaption(idleTextProvider()) : juce::String();
            drawScrollableText(g, name, nameFace, makeUiFont(), juce::Justification::centred, 0.0f, nameInk);
        }
        const bool toggle = bool(getProperties().getWithDefault("persistentToggle", false));
        const bool active = (toggle && getDisplayedValue() >= 0.5) || (momentaryAction != nullptr && momentaryRestingState);
        const auto face = paintControlTextButton(g, valueBounds, enabled && valueVisible,
            enabled && active, enabled && (pointerDown || textInputActive), enabled ? uiGreyLight : uiIndicatorDisabled,
            toggle && active, !toggle, &valueInk);
        if (!textInputActive)
        {
            const auto text = displayTextProvider ? displayTextProvider() : slider.getTextFromValue(getDisplayedValue());
            const auto prefix = getParentComponent() != nullptr
                ? getParentComponent()->getProperties()["valueDisplayPrefix"].toString() : juce::String();
            const bool namedToggle = toggle && prefix.isNotEmpty() && (text.equalsIgnoreCase("ON") || text.equalsIgnoreCase("OFF"));
            drawScrollableText(g, namedToggle ? prefix.trimEnd() : text, face, makeUiFont(), juce::Justification::centred, 0.0f, valueInk);
        }
        return;
    }
    const auto* nameTabOwner = getParentComponent();
    const bool nameTabs = nameTabOwner != nullptr
        && bool(nameTabOwner->getProperties().getWithDefault("middleActionsInName", false));
    const bool composeTile = ava::manual_text::hasNoContentChildren(*this) && !paintsRangeLocally(*this);
    if (!composeTile) paintValueFrame(g, getValueBounds());
    const auto fittedText = bool(getProperties().getWithDefault("fittedText", false));
    const bool splitValue = hasSeparateValueZone();
    const bool pushRow = splitValue && momentaryAction != nullptr;
    const bool toggleRow = splitValue && momentaryAction == nullptr
        && bool(getProperties().getWithDefault("persistentToggle", false));
    const bool actionRow = pushRow || toggleRow;
    const auto valueBounds = getValueEditBounds();
    auto captionBounds = getControlTextBounds(*this, getValueBounds());
    if (const auto* field = findParentComponentOfClass<ParameterField>(); field != nullptr && field->getBottomValue() != nullptr
        && !bool(field->getProperties().getWithDefault("sharedValueTitle", false)))
        captionBounds = field->primaryTextBounds(getValueBounds());
    if (splitValue) captionBounds.setBottom(getMiddleRowBounds().getY() - controlInnerGap);
    if (const auto readout = getLeadingReadoutBounds(); splitValue && !readout.isEmpty())
        captionBounds.setRight(readout.getX() - controlInnerGap);
    const auto base = getParentComponent() != nullptr
        ? getParentComponent()->getProperties().getWithDefault("textButtonBaseColour", juce::int64(0xffbbbbbb))
        : juce::var(juce::int64(0xffbbbbbb));
    const auto compactButton = getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2;
    const auto compactOn = compactButton && momentaryAction == nullptr
        && (selectionHighlighted || (isBinaryToggle() && getDisplayedValue() >= 0.5));
    const auto arrangementDragging = getParentComponent() != nullptr
        && bool(getParentComponent()->getProperties().getWithDefault("arrangementDragging", false));
    const bool arrangementHover = getParentComponent() != nullptr
        && bool(getParentComponent()->getProperties().getWithDefault("arrangementHover", false));
    const bool captionActive = isEnabled() && (interactionEnabled
        || bool(getProperties().getWithDefault("keepScrollCaptionActive", false)));
    // Scroll tiles with nothing to scroll look like an idle VSCR, even when
    // their name still accepts clicks and drags.
    const bool captionFilled = captionActive && !bool(getProperties().getWithDefault("scrollHandleDisabled", false));
    // An idle scroll tile keeps readable text, but has no hover/press
    // feedback unless its viewport can actually be scrolled.
    const auto bodyHeld = pointerDown && canAdjustValue();
    const bool latchedToggleOn = momentaryAction == nullptr
        && bool(getProperties().getWithDefault("persistentToggle", false))
        && getDisplayedValue() >= 0.5;
    const auto* owningField = findParentComponentOfClass<ParameterField>();
    const bool informationalReadout = owningField != nullptr
        && bool(owningField->getProperties().getWithDefault("readOnlyControl", false));
    const bool captionHovered = !informationalReadout && interactionEnabled && captionActive
        && (valueVisible || dragTargetHighlighted);
    // Editing replaces only the editable face, not the surrounding tile.
    // Keep the underlying face in the SAME selected/recessed state as the
    // mouse-down preview. The floating editor draws this exact face as well;
    // there is no grey/raised frame flash when the pointer is released.
    const bool sortableCaption = onMomentaryDrag != nullptr || selectsByName() || onNameClick || onNameDrag;
    const bool sortNameHover = captionActive && sortableCaption && !momentaryDragging
        && (isMouseHovering(*this, captionBounds) || dragTargetHighlighted);
    const bool sortNamePressed = captionActive && sortableCaption
        && (momentaryDragging || sortNamePointerDown || nameClickDown);
    const bool captionPressed = arrangementDragging || bodyHeld || textInputActive
        || (interactionEnabled && isEnabled() && pressPreviewPosition >= 0.0);
    const bool editingNumeric = textInputActive && choiceCount() == 0;
    // Split controls always show both strings. Shared faces keep
    // their normal hover behaviour without a global inversion preference.
    const auto valueText = !editingNumeric && (splitValue || valueVisible || idleTextProvider == nullptr)
        ? displayTextProvider ? displayTextProvider() : slider.getTextFromValue(getDisplayedValue()) : juce::String();
    const auto* actionOwner = getParentComponent();
    const bool pickRow = selectsByName();
    // Selection is still visible when the only available item cannot be changed.
    // In particular BAND-1 stays selected at XOVERS=0 without enabling SOLO/SL.
    const bool selectedName = selectionHighlighted && isEnabled() && (pickRow
        || (actionOwner != nullptr && bool(actionOwner->getProperties().getWithDefault("namePicked", false))));
    const bool opensWindow = pushRow && actionOwner != nullptr
        && bool(actionOwner->getProperties().getWithDefault("pushOpensWindow", false));
    const bool windowOpen = opensWindow && momentaryRestingState;
    const auto customActionLabel = actionOwner != nullptr
        ? actionOwner->getProperties()["pushActionLabel"].toString() : juce::String();
    const auto actionLabel = customActionLabel.isNotEmpty() ? customActionLabel
        : juce::String(opensWindow ? (windowOpen ? "CLOSE" : "OPEN")
        : actionOwner != nullptr && bool(actionOwner->getProperties().getWithDefault("pageCornerArrow", false)) ? "OPEN" : "PUSH");
    const auto singleLineValue = pushRow ? juce::String(actionLabel)
        : toggleRow ? juce::String(latchedToggleOn ? "ON" : "OFF")
        : splitValue ? (actionOwner != nullptr ? actionOwner->getProperties()["valueDisplayPrefix"].toString() : juce::String())
            + valueText.replaceCharacters("\r\n", "  ").trim() : juce::String();
    const auto binaryStateText = (isBinaryToggle() || momentaryAction != nullptr)
        && (valueText.equalsIgnoreCase("OFF") || valueText.equalsIgnoreCase("ON"));
    const auto showIdleContent = (!valueVisible || binaryStateText)
        && !textInputActive;
    auto text = splitValue ? singleLineCaption(idleTextProvider())
        : editingNumeric ? juce::String() : idleTextProvider != nullptr && showIdleContent ? idleTextProvider() : valueText;
    // Preserve the existing LOAD WEIGHTS status without replacing the action label.
    if (pushRow && valueText.isNotEmpty() && !valueText.equalsIgnoreCase("ON")
        && !valueText.equalsIgnoreCase("OFF"))
        text = (text + " " + valueText.replaceCharacters("\r\n", "  ").trim()).trim();
    const bool compact = getHeight() <= getCompactControlSize(*this) + 2
        && getWidth() <= getCompactControlSize(*this) + 2;
    const bool squareCaption = std::abs(getHeight() - getSquareControlSize(*this)) <= 1;
    const bool dockMarked = isManualControlSelected(*this);
    const bool plainActionRows = actionOwner != nullptr && bool(actionOwner->getProperties().getWithDefault("plainActionRows", false));
    const auto nameAccent = informationalReadout && !splitValue && !dockMarked ? juce::Colours::transparentBlack : controlNameAccent(*this);
    const auto drawCaption = [&](juce::Graphics& target) -> bool
    {
        juce::Colour captionColour;
        const auto textBounds = nameTabs ? juce::Rectangle<int>() : paintControlTextButton(target, captionBounds,
            (!splitValue && captionHovered) || sortNameHover || arrangementHover,
            selectedName || (interactionEnabled && isEnabled()
                && (!actionRow ? (compactOn || latchedToggleOn) : pushRow && selectionHighlighted)),
            (!splitValue && captionPressed) || sortNamePressed || arrangementDragging,
            informationalReadout && splitValue ? uiGreyLight
                : (captionFilled || customActionLabel.isNotEmpty()) && !informationalReadout
                    ? (plainActionRows ? uiGreyLight : juce::Colour(juce::uint32(juce::int64(base)))) : uiIndicatorDisabled,
            selectedName || (!actionRow && latchedToggleOn), informationalReadout && !splitValue, &captionColour,
            (dockMarked || (!plainActionRows && (splitValue || (idleTextProvider != nullptr && showIdleContent)))) ? nameAccent : juce::Colours::transparentBlack,
            dockMarked);
        const auto cacheColour = std::optional<juce::Colour>{captionColour};
        if (splitValue)
        {
            // Both rows use the existing font and SVG control face.
            // Only the lower face changes state or gets replaced by TextPrompt.
            const bool captionScrolling = !nameTabs && drawScrollableText(target, text, textBounds,
                makeUiFont(), juce::Justification::centred, 0.0f, cacheColour);
            if (pickRow) return captionScrolling;
            juce::Colour valueColour;
            const auto valueTextBounds = paintControlTextButton(target, valueBounds,
                captionHovered, windowOpen || (toggleRow && captionActive && latchedToggleOn),
                actionRow ? (captionActive && (pushRow ? (momentaryPressed && pressPreviewPosition >= 0.0) || momentaryDragging : bodyHeld)) : captionPressed,
                captionFilled && !informationalReadout ? (actionRow ? uiGreyLight : juce::Colour(juce::uint32(juce::int64(base)))) : uiIndicatorDisabled,
                windowOpen || (toggleRow && latchedToggleOn), !actionRow, &valueColour);
            if (editingNumeric) return captionScrolling;
            if (fittedText)
            {
                return drawCompactControlText(target, singleLineValue,
                    valueTextBounds.reduced(getUiGap(*this), 0),
                    juce::Justification::centred, valueColour) || captionScrolling;
            }
            if (bool(getProperties().getWithDefault("twoRowValue", false)))
                return drawTwoRowText(target, singleLineValue, valueTextBounds, valueColour) || captionScrolling;
            const bool valueScrolling = drawScrollableText(target, singleLineValue, valueTextBounds,
                makeUiFont(), juce::Justification::centred, 0.0f, valueColour);
            return captionScrolling || valueScrolling;
        }
        if (editingNumeric) return false;
        if (fittedText || compact)
        {
            // Use the existing glyph-fit renderer so normal HOST addresses don't
            // auto-scroll or get cut off by the standard narrow text window.
            return drawCompactControlText(target, text, fittedText ? textBounds.reduced(getUiGap(*this), 0) : textBounds,
                                   juce::Justification::centred, cacheColour);
        }
        if (squareCaption)
            return drawSquareControlText(target, text, textBounds, juce::Justification::centred,
                                         idleTextProvider != nullptr && showIdleContent, cacheColour);
        bool scrolling = false;
        {
            const juce::Graphics::ScopedSaveState saved(target);
            target.reduceClipRegion(getValueBounds());
            target.setFont(makeUiFont());
            scrolling = drawScrollableText(target, text, textBounds, makeUiFont(), juce::Justification::centred, 0.0f, cacheColour);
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
    // Bottom indicators still paint in their existing overlay. Long scrolling
    // captions use the exact original path (negative cache entry, no frozen text).
    const auto bounds = getValueBounds();
    const auto size = ava::ui_paint_cache::physicalSize(g, bounds);
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto revision = ava::ui_svg::getControlTextureRasterRevision();
    if (composeTile && !editingNumeric && !ava::manual_text::needsCellPan(text)
        && !ava::manual_text::needsCellPan(singleLineValue) && text.length() <= 256 && singleLineValue.length() <= 256 && revision != 0
        && !g.getInternalContext().isVectorDevice() && size.usable()
        && (size.snapped || (std::abs(double(size.width) - bounds.getWidth() * double(scale)) < 0.01
        && std::abs(double(size.height) - bounds.getHeight() * double(scale)) < 0.01)))
    {
        const auto sample = resolveControlTextureIndex(bounds.reduced(1), this);
        const auto key = std::make_tuple(revision, sample, bounds.getWidth(), bounds.getHeight(),
            size.key(), scale, captionBounds.getX(), captionBounds.getY(),
            captionBounds.getWidth(), captionBounds.getHeight(), juce::int64(base), nameAccent.getARGB(),
            isManualControlSelected(*this), captionHovered, interactionEnabled && isEnabled() && (compactOn || latchedToggleOn),
            captionPressed, sortNameHover, sortNamePressed, arrangementDragging, arrangementHover, captionActive, captionFilled, latchedToggleOn, informationalReadout,
            pushRow, toggleRow, pickRow, selectionHighlighted, selectedName, windowOpen, momentaryPressed, momentaryDragging,
            pressPreviewPosition >= 0.0, bodyHeld,
            fittedText, compact, squareCaption, getUiGap(*this), idleTextProvider != nullptr && showIdleContent,
            splitValue, nameTabs, valueBounds.getY(), valueBounds.getHeight(), ava::manual_text::limitCellLines, text, singleLineValue);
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
    drawTile(g);
}

int ValueBoxComponent::bottomIndicatorAt(juce::Point<int> point) const
{
    if (quickActionsHidden()) return -1;
    for (int index = 0; index < 2; ++index)
    {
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
                                bool latched = false)
    {
        const bool hovered = enabled && (&value == hoveredControl)
            && marker.toFloat().contains(pointerPosition);
        if (!held && !isHoverInversionReady(value, hovered, region)) return false;
        if (!enabled) return false;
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
            if (bool(value->getProperties().getWithDefault("embeddedValueRow", false))) return;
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
            const auto scale = juce::jmax(0.01f, g.getInternalContext().getPhysicalPixelScaleFactor());
            const auto* field = value->findParentComponentOfClass<ParameterField>();
            const bool actionsHidden = value->quickActionsHidden();
            const auto indicatorShown = [&](int index)
            {
                if (!value->isBottomIndicatorVisible(index)) return false;
                if (field == nullptr || !field->hasQuickButton()) return true;
                return !actionsHidden && field->isQuickIndicator(index)
                    && !value->getBottomIndicatorBounds(RangeIndicator::boundsInside(*value, value->getValueBounds()), index).isEmpty();
            };
            if (actionsHidden) return;
            const std::array<bool, 2> passive {
                value->bottomIndicators[0].write == nullptr,
                value->bottomIndicators[1].write == nullptr
            };
            std::array<int, 2> bottomStates;
            for (int index = 0; index < 2; ++index)
                bottomStates[static_cast<size_t>(index)] = indicatorShown(index)
                    ? value->bottomIndicators[static_cast<size_t>(index)].state() : -2;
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
                + ":" + juce::String(enabled ? 1 : 0)
                + ":" + juce::String(bottomStates[0]) + ":" + juce::String(bottomStates[1])
                + ":" + juce::String(int(passive[0]) + 2 * int(passive[1]))
                + ":" + juce::String(int(value->quickActionsOpen())) + ":" + juce::String(int(actionsHidden))
                + ":" + value->getBottomIndicatorBounds(indicatorBounds, 0).toString()
                + ":" + value->getBottomIndicatorBounds(indicatorBounds, 1).toString();
            if (layer->key != key || !layer->image.isValid())
            {
                layer->image = juce::Image(juce::Image::ARGB,
                    juce::jmax(1, int(std::ceil(double(value->getWidth()) * double(scale)))),
                    juce::jmax(1, int(std::ceil(double(value->getHeight()) * double(scale)))), true);
                juce::Graphics ink(layer->image);
                ink.addTransform(juce::AffineTransform::scale(scale));
                const auto localBounds = RangeIndicator::boundsInside(*value, value->getValueBounds());
                for (int index = 0; index < 2; ++index)
                    if (indicatorShown(index))
                    {
                        const auto state = bottomStates[static_cast<size_t>(index)];
                        // SL remains visually active even when the value control
                        // is disabled by a domain, mode or module policy.
                        const bool indicatorEnabled = index == 0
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
                    }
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
                // keep its existing cached ink.
                indicatorTransform = indicatorTransform.translated(
                    (std::round(indicatorSize.phaseX) - indicatorSize.phaseX) / scale,
                    (std::round(indicatorSize.phaseY) - indicatorSize.phaseY) / scale);
            }
            g.drawImageTransformed(layer->image, indicatorTransform);
            for (int index = 0; index < 2; ++index)
            {
                if (!indicatorShown(index)) continue;
                const auto marker = value->getBottomIndicatorBounds(indicatorBounds, index);
                auto textColour = juce::Colour(0xff222222);
                const auto state = bottomStates[static_cast<size_t>(index)];
                bool depressed = passive[static_cast<size_t>(index)]
                    || ((index == 0 ? value->isEnabled() : enabled) && state == 1);
                if (paintHover(*value, index == 0 ? "value.bottom0" : "value.bottom1", marker,
                    value->canUseBottomIndicator(index)
                        && (value == hoveredControl || value->pressedBottomIndicator == index),
                    value->pressedBottomIndicator == index,
                    value->bottomIndicators[static_cast<size_t>(index)].write != nullptr
                        && value->bottomIndicators[static_cast<size_t>(index)].state() == 1))
                {
                    const bool held = value->pressedBottomIndicator == index;
                    const bool active = value->bottomIndicators[static_cast<size_t>(index)].write != nullptr
                        && value->bottomIndicators[static_cast<size_t>(index)].state() == 1;
                    const auto source = ava::ui_svg::controlFaceSource(active, held, true);
                    textColour = ava::ui_svg::textColourFor(source);
                    depressed = depressed || ava::ui_svg::isWhiteControlFace(source);
                }
                const auto label = juce::String(index == 0 ? "SL" : "BP");
                drawEmbeddedButtonText(g, label, controlFaceTextBounds(marker.toNearestInt(), depressed), textColour);
            }
            value->paintValueFrame(g, bounds, true);
            return;
        }
        for (auto* child : component.getChildren())
            if (child->isVisible()) self(self, *child, inPrompt);
    };
    visit(visit, root, false);
}
