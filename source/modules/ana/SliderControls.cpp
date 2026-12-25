#include "Controls.h"
#include "Theme.h"
#include "ValueRange.h"
#include "PointerInput.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int sliderGripLength = 8;
}

juce::Slider::SliderLayout AnaSliderLookAndFeel::getSliderLayout(juce::Slider& slider)
{
    if (slider.getSliderStyle() == juce::Slider::LinearBarVertical)
        return { slider.getLocalBounds(), {} };

    return juce::LookAndFeel_V4::getSliderLayout(slider);
}

void AnaSliderLookAndFeel::drawLinearSlider(juce::Graphics& graphics,
                                            const int x, const int y, const int width, const int height,
                                            const float sliderPosition,
                                            const float minimumSliderPosition,
                                            const float maximumSliderPosition,
                                            const juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearBarVertical)
    {
        juce::LookAndFeel_V4::drawLinearSlider(graphics, x, y, width, height,
                                               sliderPosition, minimumSliderPosition, maximumSliderPosition,
                                               style, slider);
        return;
    }

    const juce::Rectangle<int> bounds(x, y, width, height);
    const ana::ui::ZoomTrack track(graphics, bounds);
    const auto marker = juce::jlimit(bounds.getY(), bounds.getBottom(), juce::roundToInt(sliderPosition));
    const auto neutral = juce::roundToInt(juce::jmap(static_cast<float>(slider.valueToProportionOfLength(0.0)),
                                                     static_cast<float>(bounds.getBottom()), static_cast<float>(bounds.getY())));
    const auto inner = bounds.reduced(ava::ui_svg::controlBevelDepth, 0);
    if (slider.isEnabled())
    {
        graphics.setColour(ana::ui::light);
        graphics.fillRect(inner.withTop(std::min(marker, neutral)).withBottom(std::max(marker, neutral)));
        graphics.fillRect(inner.withTop(neutral).withHeight(1));
    }
    track.paintGrip(bounds.withHeight(sliderGripLength).withY(juce::jlimit(
        bounds.getY(), std::max(bounds.getY(), bounds.getBottom() - sliderGripLength),
        marker - sliderGripLength / 2)), slider.isEnabled());
}

void AnaClickArmedSlider::mouseDown(const juce::MouseEvent& event)
{
    wheelArmed = event.mods.isLeftButtonDown();
    juce::Slider::mouseDown(event);
}

void AnaClickArmedSlider::mouseExit(const juce::MouseEvent& event)
{
    wheelArmed = false;
    juce::Slider::mouseExit(event);
}

void AnaClickArmedSlider::mouseWheelMove(const juce::MouseEvent& event,
                                      const juce::MouseWheelDetails& wheel)
{
    if (wheelArmed)
    {
        if (AnaValueRange::wheelMovement(wheel)==0.0) return;
        juce::Slider::ScopedDragNotification gesture(*this);
        AnaValueRange::applyWheel(*this,event,wheel,wheelRemainder,lastWheelValue,10.0);
    }
    else
        juce::Component::mouseWheelMove(event, wheel);
}

void AnaRangeSlider::paint(juce::Graphics& graphics)
{
    const auto bounds = getLocalBounds();
    if (bounds.reduced(1).isEmpty())
        return;

    const ana::ui::ZoomTrack track(graphics, bounds);
    const bool horizontal = orientation == Orientation::horizontal;
    const auto length = horizontal ? bounds.getWidth() : bounds.getHeight();
    const auto start = juce::roundToInt(rangeStart * static_cast<float>(length));
    const auto end = juce::roundToInt(rangeEnd * static_cast<float>(length));
    const auto part = [&] (const int from, const int to)
    {
        return horizontal ? bounds.withLeft(from).withRight(to) : bounds.withTop(from).withBottom(to);
    };
    const auto paintHandle = [&] (const int centre)
    {
        const auto from = juce::jlimit(0, std::max(0, length - sliderGripLength), centre - sliderGripLength / 2);
        track.paintGrip(part(from, std::min(length, from + sliderGripLength)));
    };
    if (end > start)
        track.paintRange(part(start, end));
    paintHandle(start);
    paintHandle(end);
}

void AnaRangeSlider::mouseDown(const juce::MouseEvent& event)
{
    wheelArmed = event.mods.isLeftButtonDown();
    constexpr float handleHitRadius = 8.0f;
    const auto length = static_cast<float>(std::max(1, orientation == Orientation::horizontal
        ? getWidth() - 1 : getHeight() - 1));
    const auto start = rangeStart * length;
    const auto end = rangeEnd * length;
    const auto mouse = static_cast<float>(orientation == Orientation::horizontal ? event.x : event.y);

    dragStartRangeStart = rangeStart;
    dragStartRangeEnd = rangeEnd;

    if (std::abs(mouse - start) <= handleHitRadius)
        dragMode = DragMode::start;
    else if (std::abs(mouse - end) <= handleHitRadius)
        dragMode = DragMode::end;
    else if (mouse > start && mouse < end)
        dragMode = DragMode::range;
    else
        dragMode = DragMode::none;
}

void AnaRangeSlider::mouseDrag(const juce::MouseEvent& event)
{
    constexpr float minimumRange = 0.01f;
    const auto delta = static_cast<float>(orientation == Orientation::horizontal
        ? event.getDistanceFromDragStartX() : event.getDistanceFromDragStartY())
        / static_cast<float>(std::max(1, orientation == Orientation::horizontal
            ? getWidth() - 1 : getHeight() - 1));

    switch (dragMode)
    {
        case DragMode::start:
            updateRange(juce::jlimit(0.0f, dragStartRangeEnd - minimumRange,
                                     dragStartRangeStart + delta),
                        dragStartRangeEnd);
            break;
        case DragMode::end:
            updateRange(dragStartRangeStart,
                        juce::jlimit(dragStartRangeStart + minimumRange, 1.0f,
                                     dragStartRangeEnd + delta));
            break;
        case DragMode::range:
        {
            const auto rangeWidth = dragStartRangeEnd - dragStartRangeStart;
            const auto newStart = juce::jlimit(0.0f, 1.0f - rangeWidth,
                                               dragStartRangeStart + delta);
            updateRange(newStart, newStart + rangeWidth);
            break;
        }
        case DragMode::none:
            break;
    }
}

void AnaRangeSlider::mouseUp(const juce::MouseEvent&)
{
    const auto wasDragging = dragMode != DragMode::none;
    dragMode = DragMode::none;

    if (wasDragging && onDragEnded)
        onDragEnded();
}

void AnaRangeSlider::mouseExit(const juce::MouseEvent&)
{
    wheelArmed = false;
}

void AnaRangeSlider::mouseWheelMove(const juce::MouseEvent& event,
                                 const juce::MouseWheelDetails& wheel)
{
    if (! wheelArmed || wheel.deltaY == 0.0f)
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    const auto currentWidth = rangeEnd - rangeStart;
    if (currentWidth >= 1.0f - 1.0e-6f)
        return;

    const auto delta = -wheel.deltaY * std::max(0.002f, currentWidth * 0.1f);
    const auto nextStart = juce::jlimit(0.0f, 1.0f - currentWidth, rangeStart + delta);
    if (std::abs(nextStart - rangeStart) > 1.0e-6f)
    {
        updateRange(nextStart, nextStart + currentWidth);
        if (onDragEnded)
            onDragEnded();
    }
}

void AnaRangeSlider::setRange(const float newStart, const float newEnd)
{
    // UI controls periodically sync from host parameters. During a drag those
    // values may be rounded independently, and feeding them back into the
    // thumb positions makes the entire range jump or temporarily change size.
    // Keep the mouse-controlled range authoritative until mouseUp; the next
    // regular sync will pick up the final host parameter values.
    if (isDragging())
        return;

    const auto start = juce::jlimit(0.0f, 1.0f, std::min(newStart, newEnd));
    const auto end = juce::jlimit(0.0f, 1.0f, std::max(newStart, newEnd));
    updateRange(start, end);
}

void AnaRangeSlider::updateRange(const float newStart, const float newEnd)
{
    if (std::abs(rangeStart - newStart) <= 1.0e-6f
        && std::abs(rangeEnd - newEnd) <= 1.0e-6f)
        return;

    rangeStart = newStart;
    rangeEnd = newEnd;
    repaint();

    if (onRangeChanged)
        onRangeChanged();
}
