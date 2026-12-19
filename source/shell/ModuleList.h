#pragma once

#include "Editor.h"
#include "EditorStateSchema.h"
#include "PinnedRoutingOrder.h"

struct ModuleListItem
{
    int id;
    juce::String name;
    int serial;
    bool operator==(const ModuleListItem&) const = default;
};

class ModuleList final : public juce::Component
{
public:
    using Order = std::vector<int>;

    struct Actions
    {
        std::function<std::vector<ModuleListItem>()> readChain;
        std::function<void(const Order&)> reorder;
        std::function<void(int, size_t)> insert;
        std::function<void(int, bool permanently)> remove;
    };

    ModuleList(Actions actionsIn, juce::AudioProcessorValueTreeState& state)
        : actions(std::move(actionsIn)), viewState(state.state),
          catalogOrder(shell_editor_ui::inactiveModulesOrder(viewState))
    {
        getProperties().set("disableDockSelection", true);
        addAndMakeVisible(inactiveBlock);
        catalogRow.attach("modules-inactive");
        catalogRow.setScrollLabel("MOD-CAT");
        addAndMakeVisible(activeBlock);
        chainRow.attach("modules-active");
        chainRow.setScrollLabel("MOD-ACT");

        // Both views occupy one row. Their separate viewports remain alive,
        // preserving each horizontal position when CAT/ACT is switched.
        catalogRow.setNameAction([this] { setActiveView(true); });
        chainRow.setNameAction([this] { setActiveView(false); });
        for (const auto typeId : module_order::defaultCatalogOrder)
        {
            const auto& type = module_order::descriptions[size_t(typeId)];
            auto& tile = catalogTiles[size_t(type.id)];
            tile = makeTile(type.id, type.name, true);
            catalogGrid.addAndMakeVisible(*tile);
        }
        refreshItemsIfChanged();
        updateViewVisibility();
    }

    ~ModuleList() override
    {
        if (dragging) juce::Component::beginDragAutoRepeat(0);
    }

    void revealTarget(const juce::Component* target)
    {
        if (catalogRow.containsTarget(target)) setActiveView(false);
        else if (chainRow.containsTarget(target)) setActiveView(true);
    }

    void refreshItemsIfChanged(bool force = false)
    {
        if (dragging) return;
        const auto active = bool(viewState.getProperty(shell_editor_ui::key("modules_active_view"), false));
        if (activeView != active)
        {
            activeView = active;
            updateViewVisibility();
        }
        const auto savedCatalogOrder = shell_editor_ui::inactiveModulesOrder(viewState);
        if (savedCatalogOrder != catalogOrder)
        {
            catalogOrder = savedCatalogOrder;
            layoutCatalog();
        }
        auto items = actions.readChain();
        if (!force && items == chainItems) return;
        chainItems = std::move(items);
        chainTiles.clear();
        order.clear();
        for (const auto& item : chainItems)
        {
            order.push_back(item.id);
            auto tile = makeTile(item.id, item.name, false);
            chainTiles.push_back(std::move(tile));
        }
        layoutChain();
    }

    void setNameAccents(juce::Colour catalogAccent, juce::Colour activeAccent)
    {
        ControlAppearance::setGroupNameAccent(inactiveBlock, catalogAccent);
        ControlAppearance::setGroupNameAccent(activeBlock, activeAccent);
    }

    static int getContentHeight(const juce::Component& layout)
    {
        return getSquareControlSize(layout);
    }

    void resized() override
    {
        layoutCatalog();
        layoutChain();
        updateViewVisibility();
    }

private:
    void setActiveView(bool showActive)
    {
        if (dragging || activeView == showActive) return;
        activeView = showActive;
        viewState.setProperty(shell_editor_ui::key("modules_active_view"), activeView, nullptr);
        updateViewVisibility();
        repaint();
    }

    void updateViewVisibility()
    {
        inactiveBlock.setVisible(!activeView);
        activeBlock.setVisible(activeView);
        // The title switches view; the active chain and catalog retain independent offsets.
        catalogRow.viewport.repaint();
        chainRow.viewport.repaint();
    }
    bool canMoveChainModule(int id, int direction) const
    {
        if (dragging) return false;
        const auto it = std::find(order.begin(), order.end(), id);
        if (it == order.end()) return false;
        const auto target = int(it - order.begin()) + direction;
        return juce::isPositiveAndBelow(target, int(order.size()));
    }

    void requestChainMove(int id, int direction)
    {
        // The reorder callback can rebuild this tile during editor layout.
        // Run it after the internal button's mouseUp has returned.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModuleList>(this), id, direction]
        {
            if (safe == nullptr || safe->dragging) return;
            const auto items = safe->actions.readChain();
            Order next;
            next.reserve(items.size());
            for (const auto& item : items) next.push_back(item.id);
            const auto it = std::find(next.begin(), next.end(), id);
            if (it == next.end()) return;
            const auto from = int(it - next.begin());
            if (!ava::pinned_routing::moveToIndex(next, from, from + direction)) return;
            const auto reorder = safe->actions.reorder;
            reorder(next);
            if (safe != nullptr) safe->refreshItemsIfChanged();
        });
    }

    std::unique_ptr<BoxTextButton> makeTile(int id, const juce::String& name, bool fromCatalog)
    {
        auto tile = std::make_unique<BoxTextButton>();
        tile->setButtonText(name);
        tile->setTextJustification(juce::Justification::centred);
        tile->setDragRequiresControl(false);
        tile->setDragFromNameOnly(true);
        tile->setComponentID(juce::String(fromCatalog ? "module-type-" : "module-slot-") + juce::String(id));
        if (fromCatalog)
        {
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
                const auto safe = juce::Component::SafePointer<ModuleList>(this);
                insert(id, order.size());
                if (safe != nullptr) safe->refreshItemsIfChanged();
            };
        }
        else
        {
            tile->getProperties().set("moduleChainTile", true);
            tile->setClickOnRelease(BoxTextButton::ClickOnRelease::none);
            tile->setBottomIndicator(0, {
                [this, id] { return canMoveChainModule(id, -1) ? 0 : -1; },
                [this, id](bool) { requestChainMove(id, -1); }
            }, "TOL");
            // Defer removal because it can destroy the tile handling mouseUp.
            tile->setBottomIndicator(1, {
                [] { return 0; },
                [this, id](bool)
                {
                    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModuleList>(this), id]
                    {
                        if (safe == nullptr || safe->dragging) return;
                        const auto remove = safe->actions.remove;
                        remove(id, false);
                        if (safe != nullptr) safe->refreshItemsIfChanged();
                    });
                }
            }, "DELETE");
            tile->setBottomIndicator(2, {
                [this, id] { return canMoveChainModule(id, 1) ? 0 : -1; },
                [this, id](bool) { requestChainMove(id, 1); }
            }, "TOR");
            tile->getProperties().set("preserveCtrlClick", true);
            tile->onModifiedClick = [this, id](juce::ModifierKeys modifiers)
            {
                if (!modifiers.isCtrlDown() || modifiers.isShiftDown() || modifiers.isAltDown()
                    || modifiers.isCommandDown()) return;
                juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModuleList>(this), id]
                {
                    if (safe == nullptr) return;
                    const auto remove = safe->actions.remove;
                    remove(id, true);
                    if (safe != nullptr) safe->refreshItemsIfChanged();
                });
            };
        }
        tile->onControlDragStarted = [this, fromCatalog, button = tile.get()]
        {
            dragging = true;
            if (fromCatalog) catalogBeforeDrag = catalogOrder;
            button->getProperties().set("routing.instance.dragging", true);
            button->repaint();
            juce::Component::beginDragAutoRepeat(40);
        };
        tile->onControlDrag = [this, id, fromCatalog, button = tile.get()](const juce::MouseEvent& event, bool released)
        {
            handleDrag(id, fromCatalog, *button, event, released);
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
        const int minimum = int((module_order::defaultCatalogOrder.size() + 5) / 6);
        const int columns = juce::jmax(minimum, fitting);
        const size_t visibleCells = size_t(columns * 6);
        if (!dragging && getWidth() > 0)
        {
            const auto previous = catalogOrder;
            for (size_t index = visibleCells; index < catalogOrder.size(); ++index)
            {
                if (catalogOrder[index] < 0) continue;
                const auto end = catalogOrder.begin() + visibleCells;
                const auto empty = std::find(catalogOrder.begin(), end, -1);
                if (empty != end) std::swap(*empty, catalogOrder[index]);
            }
            if (previous != catalogOrder)
                viewState.setProperty(shell_editor_ui::inactiveModulesOrderKey,
                                      shell_editor_ui::serialiseCatalogLayout(catalogOrder), nullptr);
        }
        catalogVisibleCells = visibleCells;
        const std::array<int, 1> spans { columns };
        inactiveBlock.setBounds(0, 0, getWidth(), square);
        catalogRow.layoutInline(inactiveBlock.getLocalBounds(), grid, true, spans);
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

    void layoutChain()
    {
        std::vector<juce::Component*> tiles;
        for (size_t index = 0; index < order.size(); ++index)
        {
            const auto item = std::find_if(chainItems.begin(), chainItems.end(), [uid = order[index]](const auto& entry)
            {
                return entry.id == uid;
            });
            auto& tile = *chainTiles[index];
            tile.setButtonText(item->serial == 0 ? item->name
                : item->name + " " + juce::String(item->serial).paddedLeft('0', 2));
            tile.refreshBottomIndicatorStates();
            tiles.push_back(&tile);
        }
        const auto side = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        // ACT replaces CAT in the same row; the original viewports retain
        // their own positions and only the selected one is visible.
        activeBlock.setBounds(0, 0, getWidth(), side);
        const auto tileWidth = juce::jmax(0, getWidth() - side - gap);
        tiles.resize(juce::jmax(tiles.size(), size_t(chainRow.content.countFittingSlots(tileWidth))), nullptr);
        chainRow.layoutInline(activeBlock.getLocalBounds(), tiles);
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

    void handleDrag(int id, bool fromCatalog, BoxTextButton& button, const juce::MouseEvent& event, bool released)
    {
        if (!dragging) return;
        auto& viewport = fromCatalog ? catalogRow.viewport : chainRow.viewport;
        const auto point = viewport.getLocalPoint(event.eventComponent, event.getPosition());
        const bool inside = viewport.isShowing() && viewport.getLocalBounds().contains(point);
        const auto gap = getUiGap(*this);
        if (inside && !released) viewport.autoScroll(point.x, point.y, 2 * gap, gap);

        if (fromCatalog && inside)
            previewCatalogMove(id, catalogGrid.getLocalPoint(&viewport, point));

        if (!released)
        {
            if (fromCatalog || !inside) return;
            const auto side = getSquareControlSize(*this);
            const auto index = (point.x + viewport.getViewPositionX() + side / 2) / (side + gap);
            const auto from = int(std::find(order.begin(), order.end(), id) - order.begin());
            const auto to = juce::jlimit(0, int(order.size()) - 1, index);
            if (!ava::pinned_routing::moveToIndex(order, from, to)) return;
            ava::pinned_routing::moveToIndex(chainTiles, from, to);
            layoutChain();
            return;
        }

        button.getProperties().set("routing.instance.dragging", false);
        button.repaint();
        juce::Component::beginDragAutoRepeat(0);
        if (fromCatalog)
        {
            dragging = false;
            if (!inside) catalogOrder = catalogBeforeDrag;
            layoutCatalog();
            if (catalogOrder != catalogBeforeDrag)
                viewState.setProperty(shell_editor_ui::inactiveModulesOrderKey,
                                      shell_editor_ui::serialiseCatalogLayout(catalogOrder), nullptr);
            refreshItemsIfChanged();
            return;
        }

        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ModuleList>(this), inside, next = order]
        {
            if (safe == nullptr) return;
            const auto reorder = safe->actions.reorder;
            if (inside) reorder(next);
            if (safe == nullptr) return;
            safe->dragging = false;
            safe->refreshItemsIfChanged(true);
        });
    }

    const Actions actions;
    juce::ValueTree& viewState;
    shell_editor_ui::CatalogLayout catalogOrder, catalogBeforeDrag {};
    BackgroundClickComponent inactiveBlock, activeBlock;
    HeaderControlRow catalogRow {inactiveBlock};
    HeaderControlRow chainRow {activeBlock};
    DockSlotContent catalogGrid;
    std::vector<std::unique_ptr<BoxTextButton>> chainTiles;
    std::array<std::unique_ptr<BoxTextButton>, module_order::descriptions.size()> catalogTiles;
    std::vector<ModuleListItem> chainItems;
    Order order;
    size_t catalogVisibleCells = 0;
    bool activeView = false;
    bool dragging = false;
};
