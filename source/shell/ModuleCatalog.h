#pragma once

#include "Editor.h"
#include "EditorStateSchema.h"

// MODULES: the header row that adds modules to the chain.
class ModuleCatalog final : public juce::Component
{
public:
    struct Actions
    {
        std::function<void(int type)> insert;
        std::function<void()> nextRow;
    };

    ModuleCatalog(Actions actionsIn, juce::AudioProcessorValueTreeState& state)
        : actions(std::move(actionsIn)), viewState(state.state),
          catalogOrder(shell_editor_ui::inactiveModulesOrder(viewState))
    {
        getProperties().set("disableDockSelection", true);
        addAndMakeVisible(block);
        row.attach("modules-catalog");
        row.setScrollLabel("MODULES");
        row.setNameAction([this] { actions.nextRow(); });
        for (const auto typeId : module_order::defaultCatalogOrder)
        {
            const auto& type = module_order::descriptions[size_t(typeId)];
            auto& tile = catalogTiles[size_t(type.id)];
            tile = makeTile(type.id, type.name);
            catalogGrid.addAndMakeVisible(*tile);
        }
    }

    ~ModuleCatalog() override
    {
        if (dragging) juce::Component::beginDragAutoRepeat(0);
    }

    bool containsTarget(const juce::Component* target) const { return row.containsTarget(target); }

    void refreshIfChanged()
    {
        if (dragging) return;
        const auto saved = shell_editor_ui::inactiveModulesOrder(viewState);
        if (saved == catalogOrder) return;
        catalogOrder = saved;
        layoutCatalog();
    }

    void setNameAccent(juce::Colour accent) { ControlAppearance::setGroupNameAccent(block, accent); }

    void resized() override { layoutCatalog(); }

private:
    std::unique_ptr<BoxTextButton> makeTile(int id, const juce::String& name)
    {
        auto tile = std::make_unique<BoxTextButton>();
        tile->setButtonText(name);
        tile->setTextJustification(juce::Justification::centred);
        tile->setDragRequiresControl(false);
        tile->setDragFromNameOnly(true);
        tile->setComponentID("module-type-" + juce::String(id));
        tile->getProperties().set("moduleCatalogTile", true);
        tile->getProperties().set("singleLineText", true);
        tile->getProperties().set("embeddedValueRow", true);
        ControlAppearance::setGroupNameAccent(*tile, juce::Colours::transparentBlack);
        tile->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
        tile->onClick = [this, id, button = tile.get()]
        {
            if (dragging) return;
            button->flashConfirmation();
            const auto insert = actions.insert;
            insert(id);
        };
        tile->onControlDragStarted = [this, button = tile.get()]
        {
            dragging = true;
            catalogBeforeDrag = catalogOrder;
            button->getProperties().set("routing.instance.dragging", true);
            button->repaint();
            juce::Component::beginDragAutoRepeat(40);
        };
        tile->onControlDrag = [this, id, button = tile.get()](const juce::MouseEvent& event, bool released)
        {
            handleDrag(id, *button, event, released);
        };
        return tile;
    }

    void layoutCatalog()
    {
        const auto square = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        const auto step = square + gap;
        const std::array<juce::Component*, 1> grid { &catalogGrid };
        const int fitting = juce::jlimit(0, int(catalogOrder.size() / 6), (getWidth() - square) / step);
        // Never move tiles to fit the window: the row scrolls instead.
        const auto last = std::find_if(catalogOrder.rbegin(), catalogOrder.rend(), [](int type) { return type >= 0; });
        const int used = int((std::distance(last, catalogOrder.rend()) + 5) / 6);
        const int columns = juce::jmax(used, fitting);
        const size_t visibleCells = size_t(columns * 6);
        catalogVisibleCells = visibleCells;
        const std::array<int, 1> spans { columns };
        block.setBounds(0, 0, getWidth(), square);
        row.layoutInline(block.getLocalBounds(), grid, true, spans);
        const int catalogRowHeight = controlContentRowHeight(square);
        const int width = (square - 2 * controlEdgeInset - controlInnerGap) / 2;
        std::vector<juce::Rectangle<int>> frames;
        for (size_t index = 0; index < catalogVisibleCells; ++index)
        {
            const juce::Rectangle<int> cell(int(index / 6) * step + controlEdgeInset
                + int(index % 6 / 3) * (width + controlInnerGap),
                controlEdgeInset + int(index % 3) * (catalogRowHeight + controlInnerGap), width, catalogRowHeight);
            const int type = catalogOrder[index];
            if (type < 0) frames.push_back(cell);
            else catalogTiles[size_t(type)]->setBounds(cell);
        }
        catalogGrid.setEmptySlots(std::move(frames));
    }

    void previewCatalogMove(int id, juce::Point<int> point)
    {
        const int step = getSquareControlSize(*this) + getUiGap(*this);
        const int catalogRowHeight = controlContentRowHeight(getSquareControlSize(*this));
        const int row = juce::jlimit(0, 2, (point.y - controlEdgeInset) / (catalogRowHeight + controlInnerGap));
        const int x = juce::jmax(0, point.x);
        const int column = (x % step >= getSquareControlSize(*this) / 2) ? 1 : 0;
        const int target = 6 * (x / step) + 3 * column + row;
        if (!juce::isPositiveAndBelow(target, int(catalogVisibleCells))) return;

        // Preview against the original dense order, preserving all modules.
        auto next = catalogBeforeDrag;
        const auto source = std::find(next.begin(), next.end(), id);
        if (source == next.end()) return;
        std::swap(*source, next[size_t(target)]);
        if (next == catalogOrder) return;
        catalogOrder = next;
        layoutCatalog();
    }

    void handleDrag(int id, BoxTextButton& button, const juce::MouseEvent& event, bool released)
    {
        if (!dragging) return;
        const auto point = row.viewport.getLocalPoint(event.eventComponent, event.getPosition());
        const bool inside = row.viewport.isShowing() && row.viewport.getLocalBounds().contains(point);
        const auto gap = getUiGap(*this);
        if (inside && !released) row.viewport.autoScroll(point.x, point.y, 2 * gap, gap);
        if (inside) previewCatalogMove(id, catalogGrid.getLocalPoint(&row.viewport, point));
        if (!released) return;

        button.getProperties().set("routing.instance.dragging", false);
        button.repaint();
        juce::Component::beginDragAutoRepeat(0);
        dragging = false;
        if (!inside) catalogOrder = catalogBeforeDrag;
        layoutCatalog();
        if (catalogOrder != catalogBeforeDrag)
            viewState.setProperty(shell_editor_ui::inactiveModulesOrderKey,
                                  shell_editor_ui::serialiseCatalogLayout(catalogOrder), nullptr);
    }

    const Actions actions;
    juce::ValueTree& viewState;
    shell_editor_ui::CatalogLayout catalogOrder, catalogBeforeDrag {};
    BackgroundClickComponent block;
    HeaderControlRow row {block};
    DockSlotContent catalogGrid;
    std::array<std::unique_ptr<BoxTextButton>, module_order::descriptions.size()> catalogTiles;
    size_t catalogVisibleCells = 0;
    bool dragging = false;
};
