#pragma once

#include "ControlAppearance.h"

// A free cell of a page: a click on it adds an item.
class AddCell final : public juce::Component
{
public:
    explicit AddCell(std::function<void(int)> actionIn) : action(std::move(actionIn))
    {
        getProperties().set("emptyModuleCell", true);
    }
    void setCell(int index, bool canAdd, const juce::String& help)
    {
        cell = index;
        getProperties().set("controlHelp", canAdd ? help : juce::String());
        setMouseCursor(canAdd ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void paint(juce::Graphics& graphics) override
    {
        const ControlAppearance style;
        style.paintBackground(graphics, getLocalBounds(), this);
        style.paintFrame(graphics, getLocalBounds());
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (action && !event.mods.isPopupMenu() && getLocalBounds().contains(event.getPosition())) action(cell);
    }

private:
    std::function<void(int)> action;
    int cell = 0;
};
