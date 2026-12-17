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
        catalogRow.setScrollLabel("MODULES");
        addAndMakeVisible(activeBlock);
        chainRow.attach("modules-active");
        chainRow.setScrollLabel("MODULES");

        // Both views occupy one row. Their separate viewports remain alive,
        // preserving each horizontal position when CAT/ACT is switched.
        catalogRow.setScrollActions(
            {"CAT", "modules-view-cat", [this] { setActiveView(false); },
                [this] { return !activeView; }},
            {"ACT", "modules-view-act", [this] { setActiveView(true); },
                [this] { return activeView; }}, true);
        chainRow.setScrollActions(
            {"CAT", "modules-view-cat", [this] { setActiveView(false); },
                [this] { return !activeView; }},
            {"ACT", "modules-view-act", [this] { setActiveView(true); },
                [this] { return activeView; }}, true);
        for (const auto& type : module_order::descriptions)
        {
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

    void refreshItemsIfChanged(bool force = false)
    {
        if (dragging) return;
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

    void setRangeAccents(juce::Colour catalogAccent, juce::Colour activeAccent)
    {
        ControlAppearance::setGroupRangeAccent(inactiveBlock, catalogAccent);
        ControlAppearance::setGroupRangeAccent(activeBlock, activeAccent);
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
        updateViewVisibility();
        repaint();
    }

    void updateViewVisibility()
    {
        inactiveBlock.setVisible(!activeView);
        activeBlock.setVisible(activeView);
        // The selected CAT/ACT embedded button uses its existing active-state
        // renderer, so no new highlight style or widget is introduced.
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

    bool canMoveCatalogModule(int id, int direction) const
    {
        if (dragging) return false;
        const auto it = std::find(catalogOrder.begin(), catalogOrder.end(), id);
        return it != catalogOrder.end()
            && juce::isPositiveAndBelow(int(it - catalogOrder.begin()) + direction, int(catalogOrder.size()));
    }

    void requestCatalogMove(int id, int direction)
    {
        if (!canMoveCatalogModule(id, direction)) return;
        const auto from = int(std::find(catalogOrder.begin(), catalogOrder.end(), id) - catalogOrder.begin());
        if (!ava::pinned_routing::moveToIndex(catalogOrder, from, from + direction)) return;
        viewState.setProperty(shell_editor_ui::inactiveModulesOrderKey,
                              shell_editor_ui::serialiseCatalogLayout(catalogOrder), nullptr);
        layoutCatalog();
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
            tile->setBottomIndicator(0, {
                [this, id] { return canMoveCatalogModule(id, -1) ? 0 : -1; },
                [this, id](bool) { requestCatalogMove(id, -1); }
            }, "TOL");
            tile->setBottomIndicator(2, {
                [this, id] { return canMoveCatalogModule(id, 1) ? 0 : -1; },
                [this, id](bool) { requestCatalogMove(id, 1); }
            }, "TOR");
            tile->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
            tile->onClick = [this, id]
            {
                if (dragging) return;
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
        const std::array<int, 1> spans { int(catalogOrder.size()) };
        inactiveBlock.setBounds(0, 0, getWidth(), square);
        catalogRow.layoutInline(inactiveBlock.getLocalBounds(), grid, true, spans);
        for (size_t index = 0; index < catalogOrder.size(); ++index)
        {
            auto& tile = *catalogTiles[size_t(catalogOrder[index])];
            tile.setBounds(int(index) * step, 0, square, square);
            tile.refreshBottomIndicatorStates();
        }
        catalogGrid.setEmptySlots({});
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
        const int target = juce::jmax(0, point.x) / step;
        if (!juce::isPositiveAndBelow(target, int(catalogOrder.size()))) return;

        // Preview against the original dense order, preserving all modules.
        auto next = catalogBeforeDrag;
        const auto source = std::find(next.begin(), next.end(), id);
        if (source == next.end()) return;
        ava::pinned_routing::moveToIndex(next, int(source - next.begin()), target);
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
            if (inside && catalogOrder != catalogBeforeDrag)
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
    bool activeView = false;
    bool dragging = false;
};
