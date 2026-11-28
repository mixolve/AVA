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
}
