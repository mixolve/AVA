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
        return rangePosition(slider, slider.getValue());
    }

    static double rangePosition(juce::Slider& slider, double plainValue)
    {
        const auto range = slider.getNormalisableRange();
        if (range.end <= range.start) return 0.0;
        const auto value = juce::jlimit(range.start, range.end, plainValue);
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
    static juce::Rectangle<int> valueGestureBounds(const juce::Component& component, juce::Rectangle<int> bounds)
    {
        // Preserve the pre-layout-change gesture travel. The old 11px
        // reference is no longer the height of any full-size internal strip.
        const bool embeddedValue = bool(component.getProperties().getWithDefault("embeddedValueRow", false));
        const auto size = !embeddedValue && bounds.getHeight() <= getCompactControlSize(component) + 2
            ? compactMarkerSize
            : juce::jmax(1, (getSquareControlSize(component) - standardControlTextZoneHeight) / 2
                              - edgeInset - controlInnerGap);
        // Keep the original gesture travel, independent of the visible layout.
        const auto inset = embeddedValue ? 0 : edgeInset;
        return { bounds.getX() + inset, bounds.getY(),
                 juce::jmax(0, bounds.getWidth() - 2 * inset), size };
    }
    template <typename Coordinate>
    static bool paintHover(juce::Graphics& g, const juce::Component& source,
                           const juce::Component& canvas, juce::Rectangle<Coordinate> bounds, bool enabled,
                           bool held = false, const char* region = "indicator", bool latched = false)
    {
        if (bool(source.getProperties().getWithDefault("embeddedControlButton", false))) return false;
        const bool hovering = enabled && isMouseHovering(source,
            source.getLocalArea(&canvas, bounds.toFloat()).getSmallestIntegerContainer());
        const auto ready = isHoverInversionReady(const_cast<juce::Component&>(source), hovering, region);
        if (!enabled || (!held && !ready)) return false;
        const auto faceSource = ava::ui_svg::controlFaceSource(latched, held, true);
        paintInternalControlShape(g, bounds.toFloat(), uiGreyLight, false, faceSource, latched);
        return true;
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
        return juce::jmax(1, controlContentRowHeight(bounds.getHeight()));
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
        position = juce::jlimit(0.0, 1.0, position + increment);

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
        return juce::jlimit(0, count - 1, index);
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
    ~ValueEditor() override
    {
        if (target != nullptr) target->removeListener(this);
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

private:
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
};
