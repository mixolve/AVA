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

// Scroll tiles turn by whole pages. A page is as many whole cells as fit the view.
struct Cells { int stride = 0, gap = 0; };

inline int viewLength(const UiScrollViewport& viewport, Axis axis)
{ return axis == Axis::vertical ? viewport.getHeight() : viewport.getWidth(); }

inline int pageLength(const UiScrollViewport& viewport, Axis axis, const juce::Component& control, Cells cells)
{
    if (cells.stride <= 0) cells = { getSquareControlSize(control) + getUiGap(control), getUiGap(control) };
    return juce::jmax(1, (viewLength(viewport, axis) + cells.gap) / cells.stride) * cells.stride;
}

inline int pageCount(const UiScrollViewport& viewport, Axis axis, int page)
{ return (extent(viewport, axis) + page - 1) / page + 1; }

// The content is lengthened so that the last page starts where a page should.
inline void padToPages(const UiScrollViewport& viewport, Axis axis, int page)
{
    auto* content = viewport.getViewedComponent();
    if (content == nullptr || extent(viewport, axis) <= 0) return;
    const auto length = viewLength(viewport, axis) + (pageCount(viewport, axis, page) - 1) * page;
    if (axis == Axis::vertical) content->setSize(content->getWidth(), length);
    else content->setSize(length, content->getHeight());
}

inline void showPage(UiScrollViewport& viewport, Axis axis, int index, int page)
{
    auto position = viewport.getViewPosition();
    const auto offset = juce::jlimit(0, extent(viewport, axis), index * page);
    if (axis == Axis::vertical) position.y = offset;
    else position.x = offset;
    viewport.setViewPosition(position);
}

inline void sync(LocalContinuousControl& control, const UiScrollViewport& viewport, Axis axis, Cells cells = {})
{
    const auto page = pageLength(viewport, axis, control, cells);
    padToPages(viewport, axis, page);
    const auto last = pageCount(viewport, axis, page) - 1;
    const auto offset = axis == Axis::vertical ? viewport.getViewPositionY() : viewport.getViewPositionX();
    const auto index = juce::jlimit(0, last, (offset + page / 2) / page);
    const auto end = extent(viewport, axis);
    control.setValue(end > 0 ? double(juce::jlimit(0, end, offset)) / double(end) : 0.0, false);
    control.setInteractionEnabled(control.isVisible() && viewport.isVisible() && last > 0);
    control.setValueText(last > 0 ? juce::String(index + 1) + "/" + juce::String(last + 1)
                                  : juce::String("SCRL"));
}

// Dragging and the wheel move the view smoothly.
inline void scroll(UiScrollViewport& viewport, const LocalContinuousControl& control, Axis axis)
{
    auto position = viewport.getViewPosition();
    const auto offset = juce::roundToInt(control.getValue() * extent(viewport, axis));
    if (axis == Axis::vertical) position.y = offset;
    else position.x = offset;
    viewport.setViewPosition(position);
}

// One click: the whole next or previous page.
inline void step(UiScrollViewport& viewport, Axis axis, int direction,
                 const juce::Component& control, Cells cells = {})
{
    if (direction == 0 || extent(viewport, axis) <= 0) return;
    const auto page = pageLength(viewport, axis, control, cells);
    const auto current = axis == Axis::vertical ? viewport.getViewPositionY() : viewport.getViewPositionX();
    showPage(viewport, axis, direction > 0 ? current / page + 1 : juce::jmax(0, current - 1) / page, page);
}

inline void enableClickSteps(LocalContinuousControl& control, UiScrollViewport& viewport, Axis axis)
{
    control.onStepRequested = [&control, &viewport, axis] (int direction)
    {
        step(viewport, axis, direction, control);
    };
}
}
