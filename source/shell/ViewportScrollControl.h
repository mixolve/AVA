#pragma once

#include "ChoiceControl.h"

namespace viewport_scroll
{
enum class Axis { horizontal, vertical };

inline int extent(const UiScrollViewport& viewport, Axis axis)
{
    const auto* content = viewport.getViewedComponent();
    if (content == nullptr) return 0;

    return juce::jmax(0, axis == Axis::vertical ? content->getHeight() - viewport.getHeight()
                                               : content->getWidth() - viewport.getWidth());
}

inline void sync(LocalContinuousControl& control, const UiScrollViewport& viewport, Axis axis)
{
    const auto maximum = extent(viewport, axis);
    const auto offset = axis == Axis::vertical ? viewport.getViewPositionY() : viewport.getViewPositionX();
    const auto position = juce::jlimit(0, maximum, offset);
    control.setValue(maximum > 0 ? double(position) / double(maximum) : 0.0, false);
    control.setInteractionEnabled(control.isVisible() && viewport.isVisible() && maximum > 0);
}

inline void scroll(UiScrollViewport& viewport, const LocalContinuousControl& control, Axis axis)
{
    auto position = viewport.getViewPosition();
    const auto offset = juce::roundToInt(control.getValue() * extent(viewport, axis));
    if (axis == Axis::vertical) position.y = offset;
    else position.x = offset;
    viewport.setViewPosition(position);
}

// One discrete click moves one square control plus its gap. Use viewport
// pixels, not a percentage of the scroll range: the step stays constant
// when the content length or visible window size changes.
inline void step(UiScrollViewport& viewport, Axis axis, int direction,
                 const juce::Component& control)
{
    if (direction == 0) return;
    const auto end = extent(viewport, axis);
    if (end <= 0) return;

    const auto pixels = juce::jmax(1, getSquareControlSize(control) + getUiGap(control));
    auto position = viewport.getViewPosition();
    if (axis == Axis::vertical)
    {
        // Like horizontal navigation, a click first snaps to the next
        // whole row in the chosen direction, then advances by whole rows.
        // Keep the bottom reachable when content ends in a partial row.
        const auto current = juce::jlimit(0, end, position.y);
        position.y = direction > 0
            ? juce::jmin(end, (current / pixels + 1) * pixels)
            : (current > 0 ? ((current - 1) / pixels) * pixels : 0);
    }
    else
    {
        // A click must land on a *whole* column, not add a column width to
        // an arbitrary position left behind by a drag or the mouse wheel.
        const auto current = position.x;
        const auto alignedLast = (end / pixels) * pixels;
        if (direction > 0)
        {
            const auto candidate = (current / pixels + 1) * pixels;
            position.x = candidate <= alignedLast ? candidate
                                                  : (current % pixels != 0 ? alignedLast : current);
        }
        else
        {
            position.x = current > 0 ? ((current - 1) / pixels) * pixels : 0;
            position.x = juce::jmin(position.x, alignedLast);
        }
    }
    viewport.setViewPosition(position);
}

inline void enableClickSteps(LocalContinuousControl& control, UiScrollViewport& viewport, Axis axis)
{
    control.onStepRequested = [&control, &viewport, axis] (int direction)
    {
        step(viewport, axis, direction, control);
    };
}
}
