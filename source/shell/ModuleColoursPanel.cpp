#include "ViewportScrollControl.h"
#include "Controls.h"
#include "ModuleColourSettings.h"
#include "Prompt.h"
#include "TextControl.h"

namespace
{
class ModuleColoursPanel final : public juce::Component
{
public:
    ModuleColoursPanel(std::function<juce::ValueTree&()> getState, std::function<void()> onClose)
        : windowState(std::move(getState)),
          cycleEnabled("CYCLE", { "OFF", "ON" }, 1)
    {
        setName("colors-panel");
        getProperties().set("disableDockSelection", true);
        getProperties().set("emptyEditorBackground", true);
        getProperties().set("paintRangeLocally", true);
        viewport.setViewedComponent(&content, false);
        addAndMakeVisible(viewport);
        back.setComponentID("colors-back");
        back.getProperties().set("unitPageBack", true);
        back.onTrigger = std::move(onClose);
        addControl(*this, back, "BACK. RETURNS TO THE UNIT CONTROLS.");
        verticalScroll.setComponentID("colors-vertical-scroll");
        verticalScroll.getProperties().set("controlHelp", "VSCR. DRAG TO SCROLL THE COLOR PALETTE.");
        addAndMakeVisible(verticalScroll);
        verticalScroll.onValueChanged = [this]
        {
            viewport_scroll::scroll(viewport, verticalScroll, viewport_scroll::Axis::vertical);
        };
        viewport_scroll::enableClickSteps(verticalScroll, viewport, viewport_scroll::Axis::vertical);
        viewport.onViewChanged = [this] { syncScrollControl(); };

        addControl(*this, cycleEnabled, "CYCLE. ENABLES COLORS BY MODULE POSITION. CUSTOM MODULE COLORS TAKE PRIORITY. SIZE SETS THE CYCLE LENGTH.");
        cycleEnabled.setToggleAppearance(true);
        cycleLength = std::make_unique<LocalChoiceControl>("SIZE", cycleLengths(), int(module_colours::cycleSize) - 1);
        addControl(*this, *cycleLength, "SIZE. SETS HOW MANY COLORS REPEAT ALONG THE MODULE CHAIN.");
        cycleEnabled.onValueChanged = [this]
        {
            auto settings = module_colours::read(windowState());
            settings.cycleEnabled = cycleEnabled.getSelectedChoiceIndex() == 1;
            save(settings);
        };
        cycleLength->onValueChanged = [this]
        {
            auto settings = module_colours::read(windowState());
            settings.cycleLength = cycleLength->getSelectedChoiceIndex() + 1;
            save(settings);
        };

        for (size_t index = 0; index < groupTiles.size(); ++index)
        {
            const auto* label = module_colours::groupLabels[index];
            const auto defaultColour = index == module_colours::dockColourIndex
                ? module_colours::defaultDockColour : module_colours::defaultGroupColour(index);
            auto& tile = groupTiles[index];
            tile = addColourTile(label, module_colours::toHex(defaultColour),
                index == module_colours::dockColourIndex
                    ? "ENTER SIX HEX DIGITS FOR THE NAME COLOR OF PINNED CONTROLS. DEFAULT IS FFFFFF."
                    : "ENTER SIX HEX DIGITS FOR THIS ROW COLOR. ENTER DEFAULT TO RESET IT.");
            tile->onValueChanged = [this, index, defaultColour](const juce::String& text)
            {
                const auto colour = text.trim().equalsIgnoreCase("DEFAULT")
                    ? std::optional { defaultColour } : module_colours::parseHex(text);
                if (!colour) return false;
                auto settings = module_colours::read(windowState());
                if (index == module_colours::dockColourIndex) settings.dockColour = *colour;
                else settings.groups[index] = *colour;
                save(settings);
                return true;
            };
        }

        for (size_t index = 0; index < cycleTiles.size(); ++index)
        {
            const auto label = "CYCLE-" + juce::String(int(index + 1));
            auto& tile = cycleTiles[index];
            tile = addColourTile(label, module_colours::toHex(module_colours::defaultCycleColour(index)),
                "ENTER SIX HEX DIGITS FOR THIS CYCLE COLOR. ENTER DEFAULT TO RESET IT.");
            tile->onValueChanged = [this, index](const juce::String& text)
            {
                const auto colour = text.trim().equalsIgnoreCase("DEFAULT")
                    ? std::optional { module_colours::defaultCycleColour(index) } : module_colours::parseHex(text);
                if (!colour) return false;
                auto settings = module_colours::read(windowState());
                settings.cycle[index] = *colour;
                save(settings);
                return true;
            };
        }

        for (const auto type : module_order::defaultCatalogOrder)
        {
            const auto index = size_t(type);
            auto& tile = moduleTiles[index];
            tile = addColourTile(juce::String(module_order::descriptions[index].name).toUpperCase(), "AUTO",
                "ENTER SIX HEX DIGITS FOR A CUSTOM COLOR. ENTER AUTO TO USE THE CYCLE.");
            tile->onValueChanged = [this, index](const juce::String& text)
            {
                const auto colour = text.trim().equalsIgnoreCase("AUTO")
                    ? std::optional<juce::uint32> { 0 } : module_colours::parseHex(text);
                if (!colour) return false;
                auto settings = module_colours::read(windowState());
                settings.overrides[index] = *colour;
                save(settings);
                return true;
            };
        }
    }

    ~ModuleColoursPanel() override
    {
        viewport.onViewChanged = {};
        viewport.setViewedComponent(nullptr, false);
    }

    void visibilityChanged() override
    {
        if (isVisible()) refresh();
    }

    void resized() override
    {
        refresh();
        const auto side = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        auto bounds = getLocalBounds();
        const auto step = side + gap;
        const auto columns = juce::jmax(1, (bounds.getWidth() + gap) / step);
        const auto place = [columns, side, step](juce::Component& control, int index)
        {
            control.setBounds((index % columns) * step, (index / columns) * step, side, side);
        };
        verticalScroll.setBounds(juce::jmax(0, bounds.getWidth() - side), 0, side, side);
        place(back, 0);
        // Keep the last cell of the top row clear for the fixed scroll tile.
        const auto firstSetting = columns <= 2 ? columns : 1;
        const auto secondSetting = firstSetting == columns - 2 ? columns : firstSetting + 1;
        place(cycleEnabled, firstSetting);
        place(*cycleLength, secondSetting);
        bounds.removeFromTop(juce::jmin((secondSetting / columns + 1) * step, bounds.getHeight()));
        viewport.setBounds(bounds);

        const auto roundToNextRow = [columns](int count) { return (count + columns - 1) / columns * columns; };

        for (size_t i = 0; i < groupTiles.size(); ++i)
            place(*groupTiles[i], int(i));
        const auto cycleStart = roundToNextRow(int(groupTiles.size()));
        for (size_t i = 0; i < cycleTiles.size(); ++i)
            place(*cycleTiles[i], cycleStart + int(i));
        int index = roundToNextRow(cycleStart + int(cycleTiles.size()));
        for (const auto type : module_order::defaultCatalogOrder)
            place(*moduleTiles[size_t(type)], index++);
        content.setSize(bounds.getWidth(), roundToNextRow(index) / columns * step - gap);
        syncScrollControl();
    }

private:
    void syncScrollControl()
    {
        viewport_scroll::sync(verticalScroll, viewport, viewport_scroll::Axis::vertical);
    }

    void addControl(juce::Component& parent, ParameterField& control, const juce::String& help)
    {
        control.setBottomIndicatorsVisible(false, false);
        control.getProperties().set("controlHelp", help);
        parent.addAndMakeVisible(control);
    }

    std::unique_ptr<TextControl> addColourTile(const juce::String& label, const juce::String& initial,
                                              const juce::String& help)
    {
        auto tile = std::make_unique<TextControl>(label, initial);
        addControl(content, *tile, label.replaceCharacter('\n', ' ') + ". " + help);
        return tile;
    }

    static juce::StringArray cycleLengths()
    {
        juce::StringArray choices;
        for (size_t i = 0; i < module_colours::cycleSize; ++i)
            choices.add(juce::String(int(i + 1)));
        return choices;
    }

    static void updateTile(TextControl& tile, juce::uint32 colour)
    {
        const auto value = colour != 0 ? module_colours::toHex(colour) : juce::String("AUTO");
        tile.setValue(value);
        tile.showPassiveRangeIndicator(juce::Colour(colour));
    }

    void refresh()
    {
        const auto settings = module_colours::read(windowState());
        cycleEnabled.setSelectedChoiceIndex(settings.cycleEnabled ? 1 : 0, false);
        cycleLength->setSelectedChoiceIndex(settings.cycleLength - 1, false);
        for (size_t i = 0; i < groupTiles.size(); ++i)
            updateTile(*groupTiles[i], i == module_colours::dockColourIndex ? settings.dockColour : settings.groups[i]);
        for (size_t i = 0; i < cycleTiles.size(); ++i)
            updateTile(*cycleTiles[i], settings.cycle[i]);
        for (size_t i = 0; i < moduleTiles.size(); ++i)
            updateTile(*moduleTiles[i], settings.overrides[i]);
        content.repaint();
    }

    void save(const module_colours::Settings& settings)
    {
        windowState().setProperty(module_colours::stateKey, module_colours::encode(settings), nullptr);
        // The value editor finishes its commit after our callback returns.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModuleColoursPanel>(this)]
        {
            if (safe != nullptr) safe->refresh();
        });
    }

    std::function<juce::ValueTree&()> windowState;
    juce::Component content;
    UiScrollViewport viewport;
    PushControl back { "BACK" };
    LocalContinuousControl verticalScroll { "VSCR" };
    LocalChoiceControl cycleEnabled;
    std::unique_ptr<LocalChoiceControl> cycleLength;
    std::array<std::unique_ptr<TextControl>, module_colours::groupLabels.size()> groupTiles;
    std::array<std::unique_ptr<TextControl>, module_colours::cycleSize> cycleTiles;
    std::array<std::unique_ptr<TextControl>, module_order::descriptions.size()> moduleTiles;
};
}

std::unique_ptr<juce::Component> makeModuleColoursPanel(std::function<juce::ValueTree&()> getState,
                                                       std::function<void()> onClose)
{
    return std::make_unique<ModuleColoursPanel>(std::move(getState), std::move(onClose));
}
