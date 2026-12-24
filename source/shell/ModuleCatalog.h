#pragma once

#include "Editor.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"

// M: fixed cells in signal order, and the module picker displayed in the main viewport.
class ModuleCatalog final : public juce::Component
{
public:
    struct Actions
    {
        std::function<void(int cell)> openCell;
        std::function<void(int type)> insert;
        std::function<void(int uid, int cell)> move;
        std::function<void(HeaderControlRow&)> addHeaderTabs;
    };

    explicit ModuleCatalog(Actions actionsIn)
        : actions(std::move(actionsIn))
    {
        getProperties().set("disableDockSelection", true);
        picker.getProperties().set("disableDockSelection", true);
        picker.getProperties().set("modulePicker", true);
        addAndMakeVisible(block);
        row.attach("modules-catalog");
        row.setScrollLabel("MODULES");
        actions.addHeaderTabs(row);
        for (const auto& description : module_order::descriptions)
        {
            auto tile = makeButton(description.name);
            tile->setComponentID("module-type-" + juce::String(description.id));
            tile->getProperties().set("controlHelp", "Add this module to the selected empty cell");
            tile->onClick = [this, type = description.id] { actions.insert(type); };
            picker.addAndMakeVisible(*tile);
            pickerTiles[size_t(description.id)] = std::move(tile);
        }
    }

    bool containsTarget(const juce::Component* target) const { return row.containsTarget(target); }
    juce::Component& getPicker() noexcept { return picker; }
    LocalContinuousControl* getHeader() const noexcept { return row.getScrollControl(); }
    LocalContinuousControl* getModuleHeader(int uid) const
    {
        const auto found = headers.find(uid);
        return found != headers.end() ? found->second.getComponent() : nullptr;
    }


    void updateSlots(const ava::module_stack::Order& order, int selectedUid, int pendingCell,
                     const std::map<int, LocalContinuousControl*>& moduleHeaders)
    {
        slots = order;
        selected = selectedUid;
        pending = pendingCell;
        headers.clear();
        for (const auto& [uid, header] : moduleHeaders)
            if (header != nullptr) headers.emplace(uid, header);
        layoutCells();
    }

    // The host can bypass a module without a new layout.
    template <typename IsBypassed>
    void refreshBypassedNames(IsBypassed&& isBypassed)
    {
        for (auto& [uid, header] : headers)
        {
            if (header == nullptr) continue;
            const bool bypassed = isBypassed(uid);
            if (bool(header->getProperties().getWithDefault("moduleBypassed", false)) == bypassed) continue;
            header->getProperties().set("moduleBypassed", bypassed);
            for (auto* child : header->getChildren()) child->repaint();
        }
    }

    int layoutPicker(int width, int visibleHeight)
    {
        const auto square = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        const auto horizontalStep = square + gap;
        const auto height = controlContentRowHeight(square) + 2 * controlEdgeInset;
        const auto verticalStep = height + gap;
        int rows = 0;
        for (size_t column = 0; column < module_order::pickerColumns.size(); ++column)
        {
            int used = 0;
            for (const auto type : module_order::pickerColumns[column])
                if (type >= 0)
                    if (auto* tile = pickerTiles[size_t(type)].get())
                        tile->setBounds(int(column) * horizontalStep, used++ * verticalStep, square, height);
            rows = juce::jmax(rows, used);
        }
        const int bottom = juce::jmax(visibleHeight - height, rows * verticalStep);
        const auto lastColumn = juce::jmax(int(module_order::pickerColumns.size()),
                                           (width + gap) / horizontalStep - 1);
        if (auto* tile = pickerTiles[size_t(module_order::ana)].get())
            tile->setBounds(0, bottom, square, height);
        if (auto* tile = pickerTiles[size_t(module_order::declick)].get())
            tile->setBounds(lastColumn * horizontalStep, 0, square, height);
        return bottom + height;
    }

    void revealModule(int uid)
    {
        if (const auto* slot = ava::module_stack::find(slots, uid); slot != nullptr && slot->shown)
        {
            // Show the page that holds the module.
            const auto stride = tileHeightForRows(1) + sidebarGap;
            const auto page = juce::jmax(1, (row.viewport.getHeight() + sidebarGap) / stride) * stride;
            row.viewport.setViewPosition(0, slot->cell * stride / page * page);
        }
    }

    void dragToCell(int uid, const juce::MouseEvent& event, bool released)
    {
        const auto point = row.viewport.getLocalPoint(event.eventComponent, event.getPosition());
        const bool inside = row.viewport.isShowing() && row.viewport.getLocalBounds().contains(point);
        const auto gap = getUiGap(*this);
        if (inside && !released) row.viewport.autoScroll(point.x, point.y, 2 * gap, gap);
        const auto local = row.content.getLocalPoint(&row.viewport, point);
        const auto target = inside ? local.y / (tileHeightForRows(1) + sidebarGap) : -1;
        for (int index = 0; index < int(cells.size()); ++index)
        {
            const bool highlight = !released && target == index && cells[size_t(index)].uid != uid;
            auto& cell = cells[size_t(index)];
            if (cell.module != nullptr) cell.module->setDropHighlighted(highlight);
            if (cell.empty != nullptr) cell.empty->setHighlighted(highlight || pending == index);
        }
        if (!released) return;
        if (juce::isPositiveAndBelow(target, int(cells.size()))
            && cells[size_t(target)].empty != nullptr
            && cells[size_t(target)].uid != uid)
            actions.move(uid, target);
    }

    void resized() override { layoutCells(); }

private:
    class EmptyCell final : public juce::Button
    {
    public:
        EmptyCell() : juce::Button("empty-module-cell")
        {
            setWantsKeyboardFocus(false);
            setMouseClickGrabsKeyboardFocus(false);
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            getProperties().set("emptyModuleCell", true);
            getProperties().set("controlHelp", "Click to choose a module for this cell");
        }
        void setHighlighted(bool next)
        {
            if (highlighted == next) return;
            highlighted = next;
            repaint();
        }
        void paintButton(juce::Graphics& graphics, bool hovered, bool pressed) override
        {
            ControlAppearance style;
            if (highlighted || hovered || pressed) style.frameColour = uiWhite;
            style.paint(graphics, getLocalBounds(), this);
        }
    private:
        bool highlighted = false;
    };

    struct Cell
    {
        std::unique_ptr<EmptyCell> empty;
        juce::Component::SafePointer<LocalContinuousControl> module;
        int uid = -1;
    };

    static std::unique_ptr<BoxTextButton> makeButton(const juce::String& name)
    {
        auto tile = std::make_unique<BoxTextButton>();
        tile->setButtonText(name);
        tile->setTextJustification(juce::Justification::centred);
        tile->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
        tile->getProperties().set("pushPicksItem", true);
        tile->getProperties().set("singleLineText", true);
        return tile;
    }

    void ensureCell(int index)
    {
        auto& cell = cells[size_t(index)];
        if (cell.empty != nullptr) return;
        cell.empty = std::make_unique<EmptyCell>();
        cell.empty->onClick = [this, index] { actions.openCell(index); };
    }

    void layoutCells()
    {
        const auto height = tileHeightForRows(1);
        // Under the two-row M/U/I tile.
        int count = juce::jmax(1, (getHeight() - tileHeightForRows(2) - sidebarTopGap + sidebarGap)
                                      / (height + sidebarGap));
        row.setColumnGaps(sidebarTopGap, sidebarGap);
        for (const auto& slot : slots)
            if (slot.shown) count = juce::jmax(count, slot.cell + 2);
        count = juce::jlimit(1, ava::module_stack::maximumSlotsPerBand, count);
        std::vector<juce::Component*> controls(size_t(count), nullptr);
        std::array<const ava::module_stack::Slot*, ava::module_stack::maximumSlotsPerBand> filled {};
        std::array<int, ava::module_stack::maximumSlotsPerBand> orderIndices {};
        size_t chainIndex = 0;
        for (const auto& slot : slots)
            if (slot.shown && juce::isPositiveAndBelow(slot.cell, int(filled.size())))
            {
                filled[size_t(slot.cell)] = &slot;
                orderIndices[size_t(slot.cell)] = int(chainIndex++);
            }
        for (int index = 0; index < count; ++index)
        {
            ensureCell(index);
            auto& cell = cells[size_t(index)];
            const auto* slot = filled[size_t(index)];
            cell.uid = slot != nullptr ? slot->uid : -1;
            const auto found = headers.find(cell.uid);
            cell.module = found != headers.end() ? found->second.getComponent() : nullptr;
            cell.empty->setVisible(cell.module == nullptr);
            if (cell.module == nullptr)
            {
                cell.empty->setEnabled(slot == nullptr);
                cell.empty->setHighlighted(pending == index);
                controls[size_t(index)] = cell.empty.get();
                continue;
            }
            auto* header = cell.module.getComponent();
            header->setVisible(true);
            header->setSelectionHighlighted(slot->uid == selected && pending < 0);
            controls[size_t(index)] = header;
        }
        for (int index = count; index < int(cells.size()); ++index)
        {
            auto& cell = cells[size_t(index)];
            cell.uid = -1;
            cell.module = nullptr;
            if (cell.empty != nullptr) cell.empty->setVisible(false);
        }
        block.setBounds(getLocalBounds());
        const std::vector<int> heights(controls.size(), height);
        row.layoutInline(block.getLocalBounds(), controls, true, {}, heights);
    }

    const Actions actions;
    BackgroundClickComponent block;
    HeaderControlRow row {block, true};
    juce::Component picker;
    std::array<std::unique_ptr<BoxTextButton>, ava::module_stack::typeCount> pickerTiles;
    std::array<Cell, ava::module_stack::maximumSlotsPerBand> cells;
    ava::module_stack::Order slots;
    std::map<int, juce::Component::SafePointer<LocalContinuousControl>> headers;
    int selected = -1, pending = -1;
};
