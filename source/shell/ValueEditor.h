#pragma once

#include "Controls.h"
#include "UiSvg.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

class RangeIndicator
{
public:
    static constexpr double stepsForFullRange = 20.0;
    // Shared drag sensitivity, also used by scroll wheel / trackpad gestures.
    static double normalizedDragDelta(double movementPixels, double travelPixels, bool fine)
    {
        return movementPixels * (fine ? 0.1 : 1.0)
            / (4.0 * juce::jmax(1.0, travelPixels));
    }
    // Shared wheel / trackpad scaling for viewport scroll tiles and normal
    // draggable parameters. The caller chooses the direction for its control.
    static double normalizedWheelDelta(float delta, const juce::Component& component,
                                       juce::Rectangle<int> rail, bool fine)
    {
        const auto travel = juce::jmax(1, rail.getWidth() - rail.getHeight());
        const auto dragPixels = double(delta) * double(getSquareControlSize(component)) / 4.0;
        return normalizedDragDelta(dragPixels, travel, fine);
    }
    static double move(double position, double steps, const juce::ModifierKeys& mods)
    {
        const auto step = (mods.isShiftDown() ? 0.1 : 1.0) / (2.0 * stepsForFullRange);
        return juce::jlimit(0.0, 1.0, position + steps * step);
    }
    static double rangePosition(juce::Slider& slider)
    {
        const auto range = slider.getNormalisableRange();
        if (range.end <= range.start) return 0.0;
        const auto value = juce::jlimit(range.start, range.end, slider.getValue());
        if (range.start > 0.0 && range.skew < 1.0 && !range.symmetricSkew)
            return juce::jlimit(0.0, 1.0, std::log(value / range.start) / std::log(range.end / range.start));
        return juce::jlimit(0.0, 1.0, slider.valueToProportionOfLength(value));
    }

    static constexpr int compactMarkerSize = 8;
    static constexpr int edgeInset = controlEdgeInset;
    static juce::Rectangle<int> boundsInside(const juce::Component&, juce::Rectangle<int> bounds)
    {
        return bounds.reduced(edgeInset);
    }
    static juce::Rectangle<int> potentiometerBounds(const juce::Component& component, juce::Rectangle<int> bounds)
    {
        const auto size = bottomControlSize(component, bounds);
        const auto text = getControlTextBounds(component, bounds);
        return { bounds.getX() + edgeInset, text.getY() - controlInnerGap - size,
                 juce::jmax(0, bounds.getWidth() - 2 * edgeInset), size };
    }
    static juce::Rectangle<float> continuousMarker(juce::Rectangle<int> bounds, double position)
    {
        // Keep the moving marker on the same integer-pixel grid as the rail.
        // Subpixel X positions produced antialiased edges during a drag.
        const auto travel = juce::jmax(0, bounds.getWidth() - bounds.getHeight());
        const auto x = bounds.getX() + juce::roundToInt(
            double(travel) * juce::jlimit(0.0, 1.0, position));
        return { static_cast<float>(x), static_cast<float>(bounds.getY()),
                 float(bounds.getHeight()), float(bounds.getHeight()) };
    }

    // Shrink only the R glyph by 2 px vertically. Keep its original hit target,
    // marker border and hover fill unchanged, and preserve optical centring.
    static void paintResetGlyph(juce::Graphics& g, juce::Rectangle<int> marker, juce::Colour colour)
    {
        if (marker.getHeight() < 5) return;
        drawEmbeddedButtonText(g, "R", marker.reduced(0, 1), colour);
    }

    // R uses the existing marker fill as its border. Hover/press affect only
    // the interior, so the module's accent colour remains visible around it.
    static void paintResetHoverInterior(juce::Graphics& g, juce::Rectangle<int> marker, bool held)
    {
        const auto inset = ControlAppearance::pixelThickness(g, 1.0f);
        const auto interior = marker.toFloat().reduced(inset);
        if (interior.isEmpty()) return;
        g.setColour(ava::ui_svg::paletteColour(held ? ava::ui_svg::Palette::pressedFill : ava::ui_svg::Palette::hoverFill));
        g.fillRect(interior);
    }

    template <typename Coordinate>
    static bool paintHover(juce::Graphics& g, const juce::Component& source,
                           const juce::Component& canvas, juce::Rectangle<Coordinate> bounds, bool enabled,
                           bool held = false, const char* region = "indicator", bool insideBorder = false)
    {
        if (bool(source.getProperties().getWithDefault("embeddedControlButton", false))) return false;
        const bool hovering = enabled && isMouseHovering(source,
            source.getLocalArea(&canvas, bounds.toFloat()).getSmallestIntegerContainer());
        const auto ready = isHoverInversionReady(const_cast<juce::Component&>(source), hovering, region);
        if (!enabled || (!held && !ready)) return false;
        if (insideBorder)
            paintResetHoverInterior(g, bounds.toFloat().getSmallestIntegerContainer(), held);
        else
            paintInternalControlShape(g, bounds.toFloat(), held ? uiWhite : juce::Colour(0xff666666),
                                      false, held ? ava::ui_svg::ColourSource::pressed : ava::ui_svg::ColourSource::hover);
        return true;
    }

    static void paint(juce::Graphics& g, juce::Rectangle<int> bounds,
                      juce::Slider& slider, juce::Colour accent,
                      double visualPosition = -1.0, const juce::Component* source = nullptr)
    {
        if (bounds.getWidth() < bounds.getHeight() || slider.getMaximum() <= slider.getMinimum()) return;
        const auto thickness = ControlAppearance::pixelThickness(g, 1.0f);
        const juce::Rectangle<float> rail(static_cast<float>(bounds.getX()),
            static_cast<float>(bounds.getY()) + float(bounds.getHeight()) * 0.5f - thickness * 0.5f,
            static_cast<float>(bounds.getWidth()), thickness);
        const auto marker = continuousMarker(bounds, visualPosition >= 0.0 ? visualPosition : rangePosition(slider));
        const bool manuallySelected = source != nullptr && isManualControlSelected(*source);
        const auto track = manuallySelected
            ? juce::Rectangle<int>(bounds.getX(), bounds.getY() + bounds.getHeight() / 2 - 1,
                                  bounds.getWidth(), 2).toFloat() : rail;
        const auto trackColour = manuallySelected ? uiWhite : accent.isTransparent() ? uiGreyLight : accent;
        ava::ui_svg::fill(g, ava::ui_svg::Element::rangeTrack, track, trackColour,
                          manuallySelected ? ava::ui_svg::ColourSource::state : ava::ui_svg::ColourSource::artwork);
        const auto markerColour = accent.isTransparent() ? uiIndicatorActive : accent;
        const auto scrollHandleDisabled = source != nullptr
            && bool(source->getProperties().getWithDefault("scrollHandleDisabled", false));
        ava::ui_svg::fill(g, ava::ui_svg::Element::rangeThumb, marker,
                          scrollHandleDisabled ? uiDisabledColour() : manuallySelected ? uiWhite : markerColour,
                          scrollHandleDisabled || manuallySelected
                              ? ava::ui_svg::ColourSource::state : ava::ui_svg::ColourSource::artwork);
        // This shared painter is used for locally painted sliders and the
        // editor's cached overlay. The reset glyph must be present in both.
        if (const auto* value = dynamic_cast<const ValueBoxComponent*>(source);
            value != nullptr && value->canResetUsingHandle())
            paintResetGlyph(g, marker.getSmallestIntegerContainer(),
                            ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    }

    static double discreteValueAt(juce::Slider& slider, double position, int count)
    {
        return count > 1 ? slider.proportionOfLengthToValue(double(discreteIndexAt(position, count)) / double(count - 1))
                         : slider.getMinimum();
    }

    static int bottomControlSize(const juce::Component& component, juce::Rectangle<int> bounds,
                                 int fallback = compactMarkerSize)
    {
        if (bounds.getHeight() <= getCompactControlSize(component) + 2) return fallback;
        return juce::jmax(1, (getSquareControlSize(component) - standardControlTextZoneHeight) / 2 - edgeInset - controlInnerGap);
    }

    static juce::Rectangle<int> bottomMarker(juce::Rectangle<int> bounds, int index, int size = compactMarkerSize)
    {
        return { index == 0 ? bounds.getX() : bounds.getRight() - size,
                 bounds.getBottom() - size, size, size };
    }

    static double valueAt(juce::Slider& slider, double position)
    {
        position = juce::jlimit(0.0, 1.0, position);
        const auto range = slider.getNormalisableRange();
        if (range.start > 0.0 && range.skew < 1.0 && !range.symmetricSkew)
        {
            if (position <= 0.0) return range.start;
            if (position >= 1.0) return range.end;
            return range.start * std::exp(position * std::log(range.end / range.start));
        }
        return slider.proportionOfLengthToValue(position);
    }

    bool beginFromValue(const juce::MouseEvent& event, juce::Rectangle<int> bounds, juce::Slider& slider,
                        int choices = 0, bool liveDiscrete = false, bool hideCursor = false,
                        const std::function<bool(int)>& isChoiceEnabled = {}, bool reverseContinuousDrag = false)
    {
        if (!event.mods.isLeftButtonDown()) return false;
        enabledChoices.clear();
        if (choices > 1 && isChoiceEnabled)
        {
            for (int choice = 0; choice < choices; ++choice)
                if (isChoiceEnabled(choice)) enabledChoices.push_back(choice);
            if (enabledChoices.empty()) return false;
            if (int(enabledChoices.size()) == choices) enabledChoices.clear();
        }
        target = &slider;
        moved = false;
        discreteChoices = choices;
        liveDiscreteDrag = liveDiscrete && choices > 1;
        hideCursorOnDrag = hideCursor;
        reversedContinuousDirection = reverseContinuousDrag;
        position = rangePosition(slider);
        if (!enabledChoices.empty())
        {
            const auto selected = discreteIndexAt(position, choices);
            const auto nearest = std::min_element(enabledChoices.begin(), enabledChoices.end(),
                [selected](int left, int right) { return std::abs(left - selected) < std::abs(right - selected); });
            position = double(std::distance(enabledChoices.begin(), nearest)) / double(juce::jmax(1, gestureChoiceCount() - 1));
        }
        // Work in the original component's drag coordinate system. JUCE can
        // extend these coordinates beyond the screen while dragging; converting
        // them back to physical screen coordinates discards that continuity.
        lastDragDistance = 0.0;
        dragAxis = DragAxis::unlocked;
        travel = juce::jmax(1, bounds.getWidth() - bounds.getHeight());
        return true;
    }

    bool isActive() const { return target != nullptr; }
    bool wasDragged() const { return moved; }
    bool isDragging() const { return isActive() && moved; }
    // Continuous and opt-in live discrete controls apply on each drag event.
    // Other discrete controls keep their existing release-to-commit behaviour.
    double visualPosition() const
    {
        if (!isDragging() || discreteChoices <= 1) return -1.0;
        const auto step = discreteIndexAt(position, gestureChoiceCount());
        const auto choice = enabledChoices.empty() ? step : enabledChoices[size_t(step)];
        return double(choice) / double(discreteChoices - 1);
    }

    // Paint the handle at the accumulated fractional drag position without
    // committing a fractional parameter value. The existing visualPosition()
    // still supplies the discrete preview caption and release-to-commit value.
    // When the indicator has a compact rail for available options, draw in
    // that compact coordinate system; otherwise interpolate between the
    // actual indices of the enabled choices.
    double dragHandlePosition(bool compactAvailableChoices) const
    {
        if (!isDragging() || discreteChoices <= 2) return -1.0;
        const auto fraction = juce::jlimit(0.0, 1.0, position);
        // One available choice cannot be dragged to another position.
        if (enabledChoices.size() == 1)
            return compactAvailableChoices ? 0.0
                : double(enabledChoices.front()) / double(discreteChoices - 1);
        if (compactAvailableChoices || enabledChoices.empty()) return fraction;

        const auto segments = int(enabledChoices.size()) - 1;
        const auto scaled = fraction * double(segments);
        const auto lower = juce::jlimit(0, segments, int(std::floor(scaled)));
        const auto upper = juce::jmin(segments, lower + 1);
        const auto first = double(enabledChoices[size_t(lower)]);
        const auto second = double(enabledChoices[size_t(upper)]);
        return (first + (second - first) * (scaled - double(lower))) / double(discreteChoices - 1);
    }
    void drag(const juce::MouseEvent& event)
    {
        if (target == nullptr || (!moved && !event.mouseWasDraggedSinceMouseDown())) return;

        // The mouse-down position is transformed along with this MouseEvent,
        // so this difference stays meaningful even during JUCE's unbounded
        // virtual-cursor movement on macOS (and on other platforms).
        const auto offset = event.position - event.mouseDownPosition;
        if (dragAxis == DragAxis::unlocked)
        {
            if (std::max(std::abs(offset.x), std::abs(offset.y)) < 3.0f)
                return;
            dragAxis = std::abs(offset.x) >= std::abs(offset.y)
                ? DragAxis::horizontal : DragAxis::vertical;
            // The initial movement only selects the drag axis. Applying it as
            // a value delta makes the thumb jump on the first drag event.
            lastDragDistance = dragAxis == DragAxis::horizontal
                ? double(offset.x) : -double(offset.y);
        }

        // Only one fixed axis contributes for the whole gesture. An absolute
        // displacement also avoids accumulating errors from intermediate mouse
        // events (including those generated when the cursor is hidden).
        const auto distance = dragAxis == DragAxis::horizontal
            ? double(offset.x) : -double(offset.y);
        const auto delta = distance - lastDragDistance;
        lastDragDistance = distance;

        if (!moved)
        {
            // Reuse the standard DragCursor lifecycle (including native macOS
            // cursor hiding and a deferred reveal) for all discrete lists.
            // This keeps the pointer hidden until the return warp has settled.
            const bool hideAndDefer = discreteChoices > 1 || hideCursorOnDrag;
            cursor.hold(event, true, hideAndDefer);
            if (hideAndDefer)
                cursor.setReturnPosition(event.getMouseDownScreenPosition().toFloat());
            moved = true;
            if (gesture == nullptr)
                gesture = std::make_unique<juce::Slider::ScopedDragNotification>(*target);
        }
        if (delta == 0.0) return;

        // Only SCROLL controls reverse their drag direction; ordinary sliders
        // and discrete choices retain the established direction.
        const auto movement = reversedContinuousDirection && discreteChoices == 0 ? -delta : delta;
        const auto increment = normalizedDragDelta(movement, travel, event.mods.isShiftDown());
        if (discreteChoices > 1)
        {
            const auto count = gestureChoiceCount();
            if (count > 2)
            {
                const auto period = double(count) / double(count - 1);
                position = std::fmod(position + increment, period);
                if (position < 0.0) position += period;
            }
            else position = juce::jlimit(0.0, 1.0, position + increment);
        }
        else position = juce::jlimit(0.0, 1.0, position + increment);

        if (discreteChoices == 0)
            target->setValue(valueAt(*target, position), juce::sendNotificationSync);
        else if (liveDiscreteDrag)
            target->setValue(target->proportionOfLengthToValue(visualPosition()), juce::sendNotificationSync);
    }

    void end(bool commit = false)
    {
        cursor.end();
        if (commit && discreteChoices > 0 && !liveDiscreteDrag && moved && target != nullptr)
            target->setValue(discreteValueAt(*target, visualPosition(), discreteChoices), juce::sendNotificationSync);
        gesture.reset();
        target = nullptr;
        liveDiscreteDrag = false;
        hideCursorOnDrag = false;
        reversedContinuousDirection = false;
        dragAxis = DragAxis::unlocked;
    }

private:
    static int discreteIndexAt(double position, int count)
    {
        const auto index = juce::roundToInt(position * double(count - 1));
        return count > 2 ? (index % count + count) % count : juce::jlimit(0, count - 1, index);
    }

    int gestureChoiceCount() const
    {
        return enabledChoices.empty() ? discreteChoices : int(enabledChoices.size());
    }

    std::vector<int> enabledChoices;
    enum class DragAxis { unlocked, horizontal, vertical };
    DragAxis dragAxis = DragAxis::unlocked;
    double lastDragDistance = 0.0;
    DragCursor cursor;
    juce::Component::SafePointer<juce::Slider> target;
    std::unique_ptr<juce::Slider::ScopedDragNotification> gesture;
    double position = 0.0;
    int travel = 1;
    bool moved = false;
    int discreteChoices = 0;
    bool liveDiscreteDrag = false;
    bool hideCursorOnDrag = false;
    bool reversedContinuousDirection = false;
};

class ValueEditor final : public CopyPasteTextEditor, private juce::Slider::Listener
{
public:
    std::function<void()> onResetRequested;
    void setFrameVisible(bool visible) { frameVisible = visible; repaint(); }
    void paintOverChildren(juce::Graphics& g) override
    {
        if (frameVisible) CopyPasteTextEditor::paintOverChildren(g);
    }
    ~ValueEditor() override
    {
        if (target != nullptr) target->removeListener(this);
    }

    void paintIndicator(juce::Graphics& g, juce::Rectangle<int> bounds)
    {
        if (target == nullptr) return;
        const auto area = RangeIndicator::potentiometerBounds(*this, bounds);
        // Editing has an ordinary rail. The control's manual-selection state
        // remains saved and is drawn again when the value editor closes.
        RangeIndicator::paint(g, area, *target, ControlAppearance::inheritedRangeAccent(*this));
        const auto marker = getResetHandleBounds();
        if (!marker.isEmpty())
        {
            const auto painted = marker.translated(bounds.getX(), bounds.getY());
            RangeIndicator::paintResetGlyph(g, painted, juce::Colour(0xff222222));
            const auto hovered = isMouseHovering(*this, marker);
            const auto ready = isHoverInversionReady(*this, hovered, "value.reset");
            if (resetHandlePressed || ready)
            {
                // Preserve the marker's accent-coloured border on hover/press.
                // paintIndicator draws in the parent's translated coordinates.
                RangeIndicator::paintResetHoverInterior(g, painted, resetHandlePressed);
                RangeIndicator::paintResetGlyph(g, painted,
                                                ava::ui_svg::textColourFor(resetHandlePressed ? ava::ui_svg::ColourSource::pressed : ava::ui_svg::ColourSource::hover));
            }
        }
    }

    void refreshPresentationFor(juce::Slider& control)
    {
        if (target == &control) refreshNumericTextPreservingSelection();
    }

    void setNumericControl(juce::Slider* control,
                           std::function<double(const juce::String&)> parser = {},
                           std::function<juce::String()> formatter = {})
    {
        if (target != nullptr) target->removeListener(this);
        target = control;
        if (target != nullptr) target->addListener(this);
        parseText = std::move(parser);
        formatText = std::move(formatter);
    }

    bool isRangeIndicatorAt(juce::Point<int> point) const
    {
        return target != nullptr
            && RangeIndicator::potentiometerBounds(*this, getLocalBounds()).contains(point);
    }

    juce::Rectangle<int> getResetHandleBounds() const
    {
        if (onResetRequested == nullptr || target == nullptr) return {};
        // Match ValueBox: a two-position stepped parameter has no R button,
        // including while its numeric text editor is temporarily open.
        const auto range = target->getNormalisableRange();
        if (range.interval > 0.0 && range.end > range.start
            && range.end - range.start <= range.interval * (1.0 + 1.0e-6))
            return {};
        const auto rail = RangeIndicator::potentiometerBounds(*this, getLocalBounds());
        return RangeIndicator::continuousMarker(rail, RangeIndicator::rangePosition(*target))
            .getSmallestIntegerContainer();
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        CopyPasteTextEditor::mouseMove(event);
        updateResetHover(event.getPosition());
    }

    void mouseExit(const juce::MouseEvent& event) override
    {
        updateResetHover({ -1, -1 });
        CopyPasteTextEditor::mouseExit(event);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        resetDoubleClickConsumed = false;
        resetHandlePressed = false;
        if (isRangeIndicatorAt(event.getPosition()))
        {
            if (onResetRequested != nullptr && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()
                && !event.mods.isAnyModifierKeyDown() && getResetHandleBounds().contains(event.getPosition()))
            {
                resetHandlePressed = true;
                repaintValueOverlay(*this);
            }
            return;
        }
        CopyPasteTextEditor::mouseDown(event);
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        CopyPasteTextEditor::mouseDoubleClick(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (resetHandlePressed)
        {
            if (event.getDistanceFromDragStart() >= 4 || event.mouseWasDraggedSinceMouseDown())
            {
                resetHandlePressed = false;
                repaintValueOverlay(*this);
            }
            return;
        }
        if (!resetDoubleClickConsumed) CopyPasteTextEditor::mouseDrag(event);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (std::exchange(resetDoubleClickConsumed, false)) return;
        if (std::exchange(resetHandlePressed, false))
        {
            repaintValueOverlay(*this);
            if (onResetRequested != nullptr && getResetHandleBounds().contains(event.getPosition())
                && !event.mouseWasDraggedSinceMouseDown() && !event.mods.isPopupMenu()
                && !event.mods.isAnyModifierKeyDown())
            {
                juce::Component::SafePointer<ValueEditor> safeThis(this);
                const auto reset = onResetRequested;
                reset();
                if (safeThis != nullptr && (formatText != nullptr || target != nullptr))
                    refreshNumericTextPreservingSelection();
            }
            return;
        }
        CopyPasteTextEditor::mouseUp(event);
    }

private:
    bool resetDoubleClickConsumed = false;
    bool resetHandlePressed = false;
    bool resetHandleHovered = false;

    void updateResetHover(juce::Point<int> point)
    {
        const auto hovering = getResetHandleBounds().contains(point);
        if (hovering == resetHandleHovered) return;
        resetHandleHovered = hovering;
        repaintValueOverlay(*this);
    }

    void refreshNumericTextPreservingSelection()
    {
        const auto next = formatText ? formatText() : target->getTextFromValue(target->getValue());
        if (next == getText()) return;
        const auto selection = getHighlightedRegion();
        const auto caret = getCaretPosition();
        setText(next, false);
        const auto length = getText().length();
        const auto start = juce::jlimit(0, length, selection.getStart());
        const auto end = juce::jlimit(start, length, selection.getEnd());
        if (selection.isEmpty()) setCaretPosition(juce::jlimit(0, length, caret));
        else
        {
            // Prime the opposite end so JUCE also restores selection direction.
            setCaretPosition(caret == selection.getStart() ? end : start);
            setHighlightedRegion({ start, end });
        }
    }

    void sliderValueChanged(juce::Slider*) override
    {
        if (auto* parent = getParentComponent()) parent->repaint(getBounds().expanded(0, 4));
        else repaint();
    }

    juce::Component::SafePointer<juce::Slider> target;
    std::function<double(const juce::String&)> parseText;
    std::function<juce::String()> formatText;
    bool frameVisible = true;
};
