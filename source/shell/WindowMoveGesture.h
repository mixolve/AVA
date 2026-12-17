#pragma once

#include "DragCursor.h"
#include "WindowGeometry.h"
#include <functional>
#include <utility>

class WindowMoveGesture final : public juce::MouseListener
{
public:
    WindowMoveGesture(juce::Component& handleIn, juce::Component& editorIn,
                      std::function<bool()> shouldSnapIn = {},
                      std::function<void(juce::Point<int>)> moveFinishedIn = {})
        : handle(&handleIn), editor(&editorIn), shouldSnap(std::move(shouldSnapIn)),
          moveFinished(std::move(moveFinishedIn))
    {
        for (auto* parent = editorIn.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
            if (dynamic_cast<juce::AudioProcessorEditor*>(parent) != nullptr) editor = parent;
        handleIn.addMouseListener(this, true);
    }
    ~WindowMoveGesture() override
    {
        if (handle != nullptr)
        {
            handle->removeMouseListener(this);
        }
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        cursor.end();
        moving = false;
        if(event.originalComponent!=nullptr && bool(event.originalComponent->getProperties().getWithDefault("passiveIndicator",false))) {armed=false;return;}
        armed = editor != nullptr && event.mods.isLeftButtonDown()
            && !event.mods.isCtrlDown() && !event.mods.isShiftDown()
            && !event.mods.isAltDown() && !event.mods.isCommandDown();
        if (!armed || !window_geometry::canMoveNativeWindow(*editor))
        {
            armed = false;
            return;
        }
        start = event.source.getScreenPosition();
        windowStart = window_geometry::getBounds(*editor);
        snapTargets = shouldSnap && shouldSnap() ? window_geometry::getScreenSnapTargets()
                                                : std::vector<window_geometry::SnapTarget>{};
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!armed || editor == nullptr || (!moving && event.getDistanceFromDragStart() < 4)) return;
        moving = true;
        cursor.hold(event);
        const auto delta = (event.source.getScreenPosition() - start).roundToInt();
        const auto proposed = windowStart.translated(delta.x, delta.y);
        const auto snapped = window_geometry::snapPosition(window_geometry::toSnapBounds(proposed), snapTargets);
        window_geometry::setPosition(*editor, { snapped.x, snapped.y });
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        const bool didMove = moving;
        armed = moving = false;
        snapTargets.clear();
        cursor.end();
        // Optional native-window completion hook: do not rely on JUCE moved()
        // when the platform window was moved through SetWindowPos/AppKit.
        if (didMove && editor != nullptr && moveFinished)
            moveFinished(windowStart.getPosition());
    }
private:
    juce::Component::SafePointer<juce::Component> handle, editor;
    juce::Point<float> start;
    juce::Rectangle<int> windowStart;
    std::function<bool()> shouldSnap;
    std::function<void(juce::Point<int>)> moveFinished;
    std::vector<window_geometry::SnapTarget> snapTargets;
    bool armed = false, moving = false;
    DragCursor cursor;
};
