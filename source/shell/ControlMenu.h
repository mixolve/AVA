#pragma once

#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "ToggleGridControl.h"

#include <algorithm>

// MENU: the top left cell. A click on a control's name shows that control's
// extra buttons here; the control itself keeps them on its MENU button too.
class ControlMenu final : public juce::Component, private juce::Timer
{
public:
    ControlMenu() { getProperties().set("disableDockSelection", true); }
    ~ControlMenu() override { juce::Desktop::getInstance().removeGlobalMouseListener(this); }

    void show(juce::Component& control, std::function<juce::Component*()> findAgain = {})
    {
        mark(false);
        source = &control;
        again = std::move(findAgain);
        mark(true);
        rebuild();
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
        juce::Desktop::getInstance().addGlobalMouseListener(this);
        startTimerHz(20);
    }

    bool isShowingMenu() const noexcept { return !values.empty() || !buttons.empty(); }
    std::function<void()> onChanged;

    void clear()
    {
        mark(false);
        source = nullptr;
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
        stopTimer();
        rebuild();
    }

    // A press on empty space drops the chosen control and its menu.
    void mouseDown(const juce::MouseEvent& event) override
    {
        auto* pressed = event.eventComponent;
        if (source == nullptr || pressed == nullptr || pressed->getTopLevelComponent() != getTopLevelComponent()) return;
        if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>();
            editor != nullptr && editor->hasActiveTextPrompt()) return;
        // An empty module cell is a button, but still empty space.
        if (bool(pressed->getProperties().getWithDefault("emptyModuleCell", false))) { clear(); return; }
        for (auto* item = pressed; item != nullptr; item = item->getParentComponent())
            if (item == this || dynamic_cast<ParameterField*>(item) != nullptr
                || dynamic_cast<juce::Button*>(item) != nullptr || dynamic_cast<juce::TextEditor*>(item) != nullptr
                || dynamic_cast<SquareTextLabel*>(item) != nullptr
                || dynamic_cast<MenuSource*>(item) != nullptr)
                return;
        clear();
    }

    void paint(juce::Graphics& g) override
    {
        ControlAppearance().paint(g, getLocalBounds(), this);
    }

    void resized() override
    {
        // The three rows of an ordinary tile.
        auto area = getLocalBounds().reduced(controlEdgeInset);
        const auto menuRowHeight = controlContentRowHeight(getHeight());
        const auto nextRow = [&area, menuRowHeight]
        {
            const auto row = area.removeFromTop(menuRowHeight);
            area.removeFromTop(juce::jmin(controlInnerGap, area.getHeight()));
            return row;
        };
        const auto count = int(buttons.size());
        // The buttons share the line of the first value, to leave a line for the second.
        if (auto* chosen = source.getComponent(); chosen != nullptr && !values.empty() && count > 0
            && bool(chosen->getProperties().getWithDefault("menuButtonsBesideFirst", false)))
        {
            const auto top = nextRow();
            values.front()->setBounds(controlStripCell(top, 0, 2));
            const auto right = controlStripCell(top, 1, 2);
            for (int index = 0; index < count; ++index) buttons[size_t(index)]->setBounds(controlStripCell(right, index, count));
            for (size_t index = 1; index < values.size(); ++index) values[index]->setBounds(nextRow());
            return;
        }
        for (auto& value : values) value->setBounds(nextRow());
        // Two buttons alone take a line each. Under a value there is one line for both.
        auto* field = source.getComponent();
        const bool stacked = field != nullptr
            && (bool(field->getProperties().getWithDefault("menuStackedRows", false))
                || (count == 2 && values.empty()
                    && !bool(field->getProperties().getWithDefault("menuOneRow", false))));
        const int firstRow = field != nullptr ? int(field->getProperties().getWithDefault("menuFirstRow", 0)) : 0;
        const auto first = firstRow > 0 ? juce::jmin(firstRow, count)
            : !values.empty() || count <= 3 ? count : (count + 1) / 2;
        // A bypass with a line to itself is named in full.
        for (int index = 0; index < count && index < int(shown.size()); ++index)
            if (shown[size_t(index)].caption == "BP")
            {
                const bool alone = stacked || (index < first ? first == 1 : count - first == 1);
                buttons[size_t(index)]->setButtonText(alone ? "BYPASS" : "BP");
            }
        if (stacked)
        {
            for (auto& button : buttons) button->setBounds(nextRow());
            return;
        }
        const auto top = nextRow();
        // SAT: of two buttons on a line SOLO takes two parts, the other one.
        const auto has = [field](const char* name)
        { return field != nullptr && bool(field->getProperties().getWithDefault(name, false)); };
        const bool wideSecond = first == 2 && has("menuWideSecond");
        const bool wideFirst = first == 2 && has("menuWideFirst");
        for (int index = 0; index < first; ++index)
        {
            auto bounds = controlStripCell(top, index, first);
            if (wideSecond)
                bounds = index == 0 ? controlStripCell(top, 0, 3)
                    : controlStripCell(top, 1, 3).getUnion(controlStripCell(top, 2, 3));
            else if (wideFirst)
                bounds = index == 1 ? controlStripCell(top, 2, 3)
                    : controlStripCell(top, 0, 3).getUnion(controlStripCell(top, 1, 3));
            buttons[size_t(index)]->setBounds(bounds);
        }
        const auto bottom = count > first ? nextRow() : juce::Rectangle<int>();
        for (int index = first; index < count; ++index)
            buttons[size_t(index)]->setBounds(controlStripCell(bottom, index - first, count - first));
    }

private:
    void mark(bool chosen)
    {
        auto* field = source.getComponent();
        if (field == nullptr) return;
        field->getProperties().set("menuSource", chosen);
        for (auto* child : field->getChildren()) child->repaint();
        field->repaint();
    }

    static std::vector<ParameterField::MenuItem> tileItems(BoxTextButton* tile)
    {
        std::vector<ParameterField::MenuItem> items;
        if (tile == nullptr) return items;
        const auto safe = juce::Component::SafePointer<BoxTextButton>(tile);
        for (int index = 0; index < 3; ++index)
        {
            const auto caption = tile->getMenuCaption(index);
            // MUTE and BYPASS stay on the tile itself.
            if (caption.isEmpty() || caption == "MUTE" || caption == "BYPASS") continue;
            const auto help = caption == "TOL" ? "Moves it one place to the left" : caption == "TOR" ? "Moves it one place to the right"
                : !tile->getComponentID().startsWith("routing.instance.") ? ""
                : caption == "MT" ? "Silences this instance; its sidechain still receives the signal"
                : caption == "BP" ? "Lets the signal pass through this instance unprocessed"
                : caption == "DL" ? "Deletes this instance" : "";
            items.push_back({caption, help,
                [safe, index] { if (safe != nullptr) safe->toggleMenuEntry(index); },
                [safe, index] { return safe != nullptr && safe->getMenuState(index) == 1; },
                [safe, index] { return safe != nullptr && safe->getMenuState(index) >= 0; }});
            items.back().slot = [safe, index]
            { return safe != nullptr ? safe->getMenuSlotAssignment(index) : HostSlotGesture::Assignment{}; };
        }
        return items;
    }

    // A copy of a control that stands nowhere else.
    void embedCopy(ParameterField* value)
    {
        const auto before = values.size();
        if (auto* parameter = dynamic_cast<ParameterControl*>(value)) embedParameter(*parameter);
        else if (auto* list = dynamic_cast<ChoiceField*>(value)) embedChoice(*list);
        if (values.size() == before) return;
        for (const auto* name : {"valueDisplayPrefix", "controlHelp", "anaHostSlotTarget"})
            if (const auto property = value->getProperties()[name]; !property.isVoid())
                values.back()->getProperties().set(name, property);
    }

    // The value of the source, as the first row of the menu.
    void embed(std::unique_ptr<ParameterField> field)
    {
        field->setRangeIndicatorsVisible(false);
        field->setBypassIndicatorVisible(false);
        field->getProperties().set("embeddedValueRow", true);
        for (auto* child : field->getChildren())
            if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
            {
                box->getProperties().set("embeddedValueRow", true);
                box->getProperties().set("embeddedValueOnly", true);
            }
        addAndMakeVisible(*field);
        values.push_back(std::move(field));
    }

    void embedParameter(ParameterControl& original)
    {
        auto* state = original.getBoundState();
        if (state == nullptr) return;
        auto copy = std::make_unique<ParameterControl>(*state, original.getParameterId(),
            original.getTitleText(), original.getEditorDecimals());
        copy->setValuePresentation(original.getValuePresentation());
        syncs.push_back([safe = juce::Component::SafePointer<ParameterControl>(&original), target = copy.get()]
        {
            if (safe != nullptr) target->setInteractionEnabled(safe->isInteractionEnabled());
        });
        embed(std::move(copy));
    }

    // A choice goes through its own tile, so the tile reacts as usual.
    void embedChoice(ChoiceField& original)
    {
        const auto index = [](ChoiceField& field)
        {
            if (auto* local = dynamic_cast<LocalChoiceControl*>(&field)) return local->getSelectedChoiceIndex();
            auto* bound = dynamic_cast<ChoiceControl*>(&field);
            return bound != nullptr ? bound->getSelectedChoiceIndex() : 0;
        };
        auto copy = std::make_unique<LocalChoiceControl>(original.getTitleText(), original.getChoiceItems(), index(original));
        const auto safe = juce::Component::SafePointer<ChoiceField>(&original);
        copy->onValueChanged = [safe, proxy = copy.get()]
        {
            if (auto* local = dynamic_cast<LocalChoiceControl*>(safe.getComponent()))
                local->setSelectedChoiceIndex(proxy->getSelectedChoiceIndex(), true);
            else if (auto* bound = dynamic_cast<ChoiceControl*>(safe.getComponent()))
                bound->setSelectedChoiceIndex(proxy->getSelectedChoiceIndex(), true);
        };
        syncs.push_back([safe, index, target = copy.get()]
        {
            if (safe == nullptr) return;
            for (int choice = 0; choice < target->getChoiceItems().size(); ++choice)
                target->setChoiceEnabled(choice, safe->isChoiceEnabled(choice));
            if (target->getSelectedChoiceIndex() != index(*safe)) target->setSelectedChoiceIndex(index(*safe), false);
            target->setInteractionEnabled(safe->isInteractionEnabled());
        });
        syncs.back()();
        embed(std::move(copy));
    }

    void addButtonItem(juce::Button& original)
    {
        const auto safe = juce::Component::SafePointer<juce::Button>(&original);
        shown.push_back({original.getButtonText(), original.getProperties()["controlHelp"].toString(),
            [safe] { if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick(); },
            [safe]
            {
                auto* internal = dynamic_cast<InternalControlButton*>(safe.getComponent());
                if (internal != nullptr && internal->readActive) return internal->readActive();
                auto* accessory = dynamic_cast<AccessoryButton*>(safe.getComponent());
                if (accessory != nullptr && accessory->activeProvider) return accessory->activeProvider();
                return safe != nullptr && safe->getToggleState();
            },
            [safe] { return safe != nullptr && safe->isEnabled(); }});
    }

    void rebuild()
    {
        buttons.clear();
        values.clear();
        syncs.clear();
        shown.clear();
        auto* field = source.getComponent();
        if (field == nullptr) { resized(); if (onChanged) onChanged(); return; }

        if (auto* parameterField = dynamic_cast<ParameterField*>(field))
        {
            // A name only tile of U or I keeps its value here; a module has none.
            const bool nameOnly = int(field->getProperties().getWithDefault("tileRows", 3)) == 1
                && !bool(field->getProperties().getWithDefault("moduleHeader", false));
            shown = parameterField->getMenuItems();
            if (nameOnly)
            {
                if (auto* push = dynamic_cast<PushControl*>(field))
                {
                    if (push->onTrigger && !push->hasNameAction())
                    {
                        const auto safe = juce::Component::SafePointer<PushControl>(push);
                        const auto label = push->getProperties().getWithDefault("pushActionLabel", "PUSH").toString();
                        shown.insert(shown.begin(), {label, {},
                            [safe] { if (safe != nullptr && safe->onTrigger) safe->onTrigger(); },
                            [] { return false; }, [safe] { return safe != nullptr; }});
                    }
                }
                else if (auto* choice = dynamic_cast<ChoiceField*>(field)) embedChoice(*choice);
                else if (auto* parameter = dynamic_cast<ParameterControl*>(field)) embedParameter(*parameter);
            }
            if (auto* hidden = dynamic_cast<ParameterControl*>(parameterField->getMenuField()))
                embedParameter(*hidden);
            else if (auto* list = dynamic_cast<ChoiceField*>(parameterField->getMenuField()))
                embedChoice(*list);
            for (const auto& value : parameterField->getLinkedMenuValues()) embedCopy(value.getComponent());
        }
        else if (auto* readout = dynamic_cast<SquareTextLabel*>(field))
        {
            // One row per line of the status value.
            if (readout->isNameOnly() || (readout->isTwoRows() && !readout->splitsValueRow()))
            {
                const auto lines = juce::StringArray::fromLines(readout->getStatusValue());
                for (int line = readout->isTwoRows() ? 1 : 0; line < lines.size(); ++line)
                {
                    auto text = std::make_unique<InternalControlButton>("value", InternalControlButton::Mode::indicator);
                    syncs.push_back([safe = juce::Component::SafePointer<SquareTextLabel>(readout),
                                     target = text.get(), line]
                    {
                        if (safe != nullptr)
                            target->setButtonText(juce::StringArray::fromLines(safe->getStatusValue())[line]);
                    });
                    syncs.back()();
                    addAndMakeVisible(*text);
                    values.push_back(std::move(text));
                }
            }
            if (auto* clear = readout->getClearButton()) addButtonItem(*clear);
        }
        else if (auto* composite = dynamic_cast<MenuSource*>(field))
        {
            for (auto* value : composite->getMenuFields()) embedCopy(value);
            for (auto* button : composite->getMenuButtons()) addButtonItem(*button);
        }
        else if (auto* tile = dynamic_cast<BoxTextButton*>(field))
        {
            shown = tileItems(tile);
            for (const auto& button : tile->getMenuButtons())
                if (button != nullptr) addButtonItem(*button);
            if (bool(tile->getProperties().getWithDefault("menuButtonsFirst", false)))
                std::rotate(shown.begin(), shown.end() - std::ptrdiff_t(tile->getMenuButtons().size()), shown.end());
            if (auto* provider = dynamic_cast<MenuSource*>(tile->getParentComponent()))
            {
                for (auto* button : provider->getMenuButtons()) addButtonItem(*button);
            }
            // A two row grid has all its buttons on the tile.
            if (auto* grid = dynamic_cast<ToggleGridControl*>(tile->getParentComponent());
                grid != nullptr && int(grid->getProperties().getWithDefault("tileRows", 3)) != 2)
                for (const auto& button : grid->getButtons()) addButtonItem(*button);
        }
        for (size_t index = 0; index < shown.size(); ++index)
        {
            auto button = std::make_unique<InternalControlButton>(shown[index].caption,
                shown[index].passive ? InternalControlButton::Mode::indicator : InternalControlButton::Mode::action);
            if (shown[index].drop)
            {
                button->onDrop = shown[index].drop;
                button->setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            }
            if (shown[index].slot) button->slotAssignment = shown[index].slot;
            button->setButtonText(shown[index].caption);
            button->getProperties().set("controlHelp", shown[index].help);
            button->onClick = [safe = juce::Component::SafePointer<ControlMenu>(this), index]
            {
                if (safe == nullptr || index >= safe->shown.size() || safe->source == nullptr) return;
                // An action may rebuild this menu and delete this very button:
                // nothing captured here is used after it.
                const auto menu = safe;
                const auto click = menu->shown[index].click;
                if (click) click();
                if (menu != nullptr) menu->refresh();
            };
            addAndMakeVisible(*button);
            buttons.push_back(std::move(button));
        }
        refresh();
        resized();
        if (onChanged) onChanged();
    }

    void refresh()
    {
        for (auto& sync : syncs) sync();
        for (size_t index = 0; index < buttons.size(); ++index)
        {
            auto& button = *buttons[index];
            button.setEnabled(shown[index].enabled());
            if (shown[index].title && shown[index].caption != "BP") // BP may read BYPASS here
                if (const auto text = shown[index].title(); text.isNotEmpty() && text != button.getButtonText())
                    button.setButtonText(text);
            const bool active = shown[index].active();
            if (button.getToggleState() != active) button.setActive(active);
        }
    }

    void timerCallback() override
    {
        if (source == nullptr)
        {
            if (auto* next = again != nullptr ? again() : nullptr)
            {
                source = next;
                rebuild();
            }
            else clear();
            return;
        }
        refresh();
    }

    juce::Component::SafePointer<juce::Component> source;
    std::function<juce::Component*()> again;
    std::vector<std::unique_ptr<juce::Component>> values;
    std::vector<std::function<void()>> syncs;
    std::vector<std::unique_ptr<InternalControlButton>> buttons;
    std::vector<ParameterField::MenuItem> shown;
};
