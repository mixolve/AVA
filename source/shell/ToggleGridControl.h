#pragma once

#include "Controls.h"
#include "ParameterControl.h"
#include "ValueEditor.h"

// One tile with a caption and up to two rows of buttons.
// Each button stays an independent parameter for host slots and DOCK.
class ToggleGridControl final : public juce::Component
{
public:
    struct Item { const char* label; juce::String parameterId; };

    ToggleGridControl(juce::AudioProcessorValueTreeState& state, const juce::String& title,
                      const juce::String& help, std::initializer_list<Item> items)
        : ToggleGridControl(title, help, 2)
    {
        for (const auto& item : items)
            add(std::make_unique<AccessoryButton>(item.label)).bindParameter(state, item.parameterId);
    }

    ToggleGridControl(const juce::String& title, const juce::String& help, int upperCountIn)
        : upperCount(upperCountIn)
    {
        addAndMakeVisible(tile);
        tile.setButtonText(title);
        tile.getProperties().set("informationalReadout", true);
        tile.getProperties().set("rowReadout", true);
        tile.getProperties().set("disableDockSelection", true);
        tile.getProperties().set("controlHelp", help);
        tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
        tile.setInteractionOutlineEnabled(false);
    }

    AccessoryButton& add(std::unique_ptr<AccessoryButton> button)
    {
        addAndMakeVisible(*button);
        buttons.push_back(std::move(button));
        return *buttons.back();
    }

    // Docks as a whole tile under this name.
    void setDockTile(const juce::String& id)
    {
        setComponentID("custom-" + id);
        getProperties().set("customTile", id);
        getProperties().set("customBand", -1);
    }

    void resized() override
    {
        // In the name only column the buttons are in the menu cell.
        const bool nameOnly = int(getProperties().getWithDefault("tileRows", 3)) == 1;
        const bool twoRows = int(getProperties().getWithDefault("tileRows", 3)) == 2;
        tile.getProperties().set("tileRows", nameOnly ? 1 : twoRows ? 2 : 3);
        tile.getProperties().set("nameRowOnly", twoRows);
        for (auto& button : buttons) button->setVisible(!nameOnly);
        tile.setBounds(getLocalBounds());
        if (nameOnly) return;
        if (twoRows)
        {
            auto area = getLocalBounds().reduced(controlEdgeInset);
            const auto row = area.removeFromBottom(controlContentRowHeight(getHeight()));
            const int total = int(buttons.size());
            for (int i = 0; i < total; ++i) buttons[size_t(i)]->setBounds(controlStripCell(row, i, total));
            return;
        }
        auto text = getControlTextBounds(tile, getLocalBounds());
        const std::array<juce::Rectangle<int>, 2> rows {
            text.removeFromBottom(controlContentRowHeight(getHeight())),
            getInternalControlStrip(tile, getLocalBounds()) };
        const int count = int(buttons.size()), upper = juce::jmin(upperCount, count);
        for (int i = 0; i < count; ++i)
            buttons[size_t(i)]->setBounds(i < upper ? controlStripCell(rows[0], i, upper)
                                                    : controlStripCell(rows[1], i - upper, count - upper));
    }

    const std::vector<std::unique_ptr<AccessoryButton>>& getButtons() const noexcept { return buttons; }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        for (const auto& button : buttons)
            if (button->isVisible() && button->isEnabled())
                RangeIndicator::paintHover(graphics, *button, *this, button->getBounds(), true);
    }

private:
    const int upperCount;
    BoxTextButton tile;
    std::vector<std::unique_ptr<AccessoryButton>> buttons;
};
