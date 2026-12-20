#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

// Operations offered by a module's name tile: its MENU page and name drag.
struct ModuleActions
{
    std::function<bool()> isBypassed;
    std::function<void()> toggleBypass, copy, paste, remove, collapse;
    std::function<void(int)> move; // -1 earlier, +1 later in processing order.
    std::function<bool(int)> canMove;
    std::function<void(const juce::MouseEvent&, bool released)> drag;
};
