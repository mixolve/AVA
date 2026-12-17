#pragma once

#include <JuceHeader.h>
#include "WindowSnap.h"

namespace window_geometry
{
bool canMoveNativeWindow(juce::Component& component);
juce::Rectangle<int> getBounds(juce::Component& component);
void setPosition(juce::Component& component, juce::Point<int> position);
// Work areas of every connected screen, in the same coordinates as getBounds.
std::vector<SnapTarget> getScreenSnapTargets();
inline SnapBounds toSnapBounds(juce::Rectangle<int> bounds) noexcept
{
    return { bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight() };
}
// Keep an independent auxiliary peer in the host editor's z-order group.
// Do not make it a native child: unpinned windows must be able to overlap either way.
void syncAuxiliaryWindow(juce::Component& window, juce::Component* owner,
                         bool pinned, bool raise);
// Return keyboard input to the existing host-attached editor without hiding
// the auxiliary graph or imposing a permanent native child relationship.
void returnAuxiliaryKeyboardFocus(juce::Component& window, juce::Component& owner,
                                  bool pinned);
// Fallback when the graph is restored without a host-attached AVA editor.
void returnAuxiliaryKeyboardFocusToHost(juce::Component& window, void* hostHandle,
                                        bool pinned);
}
