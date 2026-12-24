#include "ChoiceControl.h"
#include "ClipboardTransfer.h"
#include "ModuleCatalog.h"
#include "ValueEditor.h"
#include "EqlCopyEditor.h"
#include "Editor.h"
#include "ControlMenu.h"
#include "PresetSection.h"
#include "EditorStateSchema.h"
#include "OscPanel.h"
#include "../routing/Panel.h"
#include "FilterSection.h"
#include "FilterOrderState.h"
#include "Metrics.h"
#include "../crossover/Editor.h"
#include "../crossover/ModuleBindings.h"
#include "../modules/dyn/Processor.h"
#include "../modules/ana/View.h"
#include <array>
#include <set>
#include "../crossover/RangePage.h"
#include "../modules/shared/BlockChainProcessor.h"

std::array<juce::Component*, 3> AvaAudioProcessorEditor::getHeaderRows() noexcept
{
    return {moduleCatalog.get(), &unitMainContent, &mainContent};
}

void AvaAudioProcessorEditor::layoutEqlModuleSections()
{
    const auto gap = getUiGap(*this);
    const auto viewportBounds = getMainContentBounds();
    // A taller window must not add fake scrollable space. JUCE may clamp the
    // current offset when the viewport grows; that is intentional when the
    // real content now fits. The exact content height is set below.
    const auto savedScrollY = filterViewport.getViewPositionY();
    filterViewport.setBounds(viewportBounds);
    filterViewport.setViewPosition(0, savedScrollY);
    filterViewport.setVisible(true);

    const auto width = juce::jmax(0, viewportBounds.getWidth() - 2 * gap);
    for (auto& section : filterSections)
        if (section != nullptr)
            section->body.setVisible(section->expanded && getFilterOrderPositionForIndex(section->filterIndex) >= 0);

    std::vector<juce::Component*> controls, headers;
    FilterSection* selectedFilter = nullptr;
    for (auto& section : filterSections)
        if (section != nullptr && section->expanded
            && getFilterOrderPositionForIndex(section->filterIndex) >= 0)
        {
            selectedFilter = section.get();
            break;
        }
    if (selectedFilter != nullptr)
        controls = {selectedFilter->typeControl.get(), selectedFilter->orderControl.get(),
            selectedFilter->frequencyControl.get(), selectedFilter->bandwidthControl.get(),
            selectedFilter->gainControl.get()};

    for (int position = 0; position < getActiveFilterCount(); ++position)
    {
        const auto index = getFilterIndexForOrderPosition(position);
        if (index >= 0 && filterSections[size_t(index)] != nullptr)
            headers.push_back(filterSections[size_t(index)]->header.get());
    }
    filterCells = shell_filter_order_state::fitCells(filterCells, getActiveFilterCount());

    const juce::Rectangle<int> gridBounds {0, 0, width, getSquareControlSize(*this)};
    eqlEmptyCells.available = audioProcessor.getEqlModuleProcessor() != nullptr
        ? EqlModuleProcessor::maxFilterCount - getActiveFilterCount() : 0;
    eqlEmptyCells.add = [this](int cell)
    {
        if (!addFilterButton || !addFilterButton->onTrigger) return;
        eqlAddCell = cell;
        addFilterButton->onTrigger();
        eqlAddCell = -1;
    };
    const auto moduleHeight = layoutEqlControlRows(eqlScrollRows, controls, headers, filterCells,
                                                   *sortFiltersButton, gridBounds, eqlEmptyCells);

    filterContent.setInterceptsMouseClicks(false, true);
    filterContent.setBounds(0, 0, width, moduleHeight);
    for (auto& section : filterSections)
        if (section != nullptr)
        {
            section->body.setInterceptsMouseClicks(false, true);
            section->body.setBounds(0, 0, width, moduleHeight);
        }

    eqlContent.setSize(width, moduleHeight);
    filterViewport.setViewPosition(0, filterViewport.getViewPositionY());
}

int AvaAudioProcessorEditor::layoutEqlControlRows(
    const EqlScrollRows& scrollRows, const std::vector<juce::Component*>& controls,
    const std::vector<juce::Component*>& filters, const std::vector<int>& cells,
    juce::Component& sort, juce::Rectangle<int> grid, EqlEmptyCells& empty)
{
    static_assert(shell_filter_order_state::cellCount == EqlModuleProcessor::maxFilterCount);
    auto* row = scrollRows.front().get();
    if (row == nullptr) return 0;
    const auto height = tileHeightForRows(2);
    const int count = juce::jmin(int(filters.size()), int(cells.size()));

    std::vector<ModuleControlItem> items;
    const auto add = [&](juce::Component* control, bool newRow = false)
    { items.push_back({control, 1, newRow, false, height}); };
    for (auto* control : controls) add(control);
    add(&sort); // follows GAIN
    empty.field.clear();
    for (int cell = 0, filter = 0, spare = 0; cell < shell_filter_order_state::cellCount; ++cell)
    {
        juce::Component* item = nullptr;
        if (filter < count && cells[size_t(filter)] == cell) item = filters[size_t(filter++)];
        else
        {
            if (spare >= int(empty.cells.size()))
                empty.cells.push_back(std::make_unique<EqlEmptyCell>(
                    [&empty](int index) { if (empty.available > 0 && empty.add) empty.add(index); }));
            auto& free = *empty.cells[size_t(spare++)];
            free.setCell(cell, empty.available > 0);
            item = &free;
        }
        empty.field.push_back(item);
        add(item, cell == 0); // the filters start a new line
    }
    return row->layoutModuleControls(grid, items);
}

void AvaAudioProcessorEditor::handleEqlBackgroundClick(const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void AvaAudioProcessorEditor::layoutUnifiedBlocks()
{
    const auto scroll = filterViewport.getViewPositionY();
    layoutEqlModuleSections();
    const auto blockWidth = filterViewport.getWidth();
    const auto instanceInset = getUiGap(*this);
    const auto innerBlockWidth = juce::jmax(0, blockWidth - 2 * instanceInset);
    auto* crossover = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get());
    const auto bands = crossover != nullptr ? crossover->getMainControls() : std::vector<juce::Component*>{};
    const auto sync = crossover != nullptr ? crossover->getMainSyncControls()
        : std::array<juce::Component*, 2>{};
    const auto settings = crossover != nullptr ? crossover->getInstanceMainRows() : InstanceMainRows{};

    const auto unitGap = getUiGap(*this);
    const auto squareSize = getSquareControlSize(*this);
    // UNIT and INSTANCE share a fixed left column with MODULES.
    std::vector<juce::Component*> unitControls {
        presetsControl.get(), opens1Control.get(), connectControl.get(), historyControl.get(),
        abControl.get(), globalBypassButton.get(),
        unitZoomControl.get(), unitDockSizeControl.get(),
        unitSampleRateLabel.get(), clipCountControl.get()
    };
    const juce::Rectangle<int> headerBounds {unitGap, getHeaderRowTop(), squareSize,
                                               filterViewport.getHeight()};
    unitMainContent.setBounds(headerBounds);
    // U and I: every tile is its name alone; the rest is in the menu cell.
    const auto nameOnly = [](const std::vector<juce::Component*>& controls)
    {
        for (auto* control : controls)
            if (control != nullptr)
            {
                control->getProperties().set("tileRows", 1);
                control->getProperties().set("menuOnlyFooter", true);
            }
        return std::vector<int>(controls.size(), tileHeightForRows(1));
    };
    unitMainRow.setColumnGaps(sidebarTopGap, sidebarGap);
    instanceMainRow.setColumnGaps(sidebarTopGap, sidebarGap);
    const auto unitHeights = nameOnly(unitControls);
    unitMainRow.layoutInline(unitMainContent.getLocalBounds(), unitControls, true, {}, unitHeights);

    std::vector<juce::Component*> instanceControls {
        settings.secondary[0], sync[0], sync[1], instanceClipCountControl.get(), settings.split
    };
    instanceControls.insert(instanceControls.end(), bands.begin(), bands.end());
    instanceControls.insert(instanceControls.end(), settings.actions.begin(), settings.actions.end());
    std::erase(instanceControls, nullptr);
    mainContent.setBounds(headerBounds);
    const auto instanceHeights = nameOnly(instanceControls);
    instanceMainRow.layoutInline(mainContent.getLocalBounds(), instanceControls, true, {}, instanceHeights);

    if (auto* split = dynamic_cast<ParameterControl*>(settings.split)) split->setSelectionHighlighted(splitsOpen);
    int presetsHeight = 0;
    if (presetsOpen) presetsHeight = layoutPresets(innerBlockWidth);
    presetContent.setBounds(instanceInset, 0, innerBlockWidth, presetsHeight);
    const auto splitControls = crossover != nullptr ? crossover->getSplitControls() : std::vector<juce::Component*>{};
    const auto splitColumns = juce::jmax(1, (innerBlockWidth + unitGap) / (squareSize + unitGap));
    for (size_t index = 0; index < splitControls.size(); ++index)
    {
        auto* control = splitControls[index];
        if (control->getParentComponent() != &splitContent) splitContent.addAndMakeVisible(*control);
        control->getProperties().set("tileRows", 2);
        control->getProperties().set("menuOnlyFooter", true);
        control->setBounds(int(index) % splitColumns * (squareSize + unitGap),
                           int(index) / splitColumns * (tileHeightForRows(2) + unitGap),
                           squareSize, tileHeightForRows(2));
    }
    const auto splitRows = (int(splitControls.size()) + splitColumns - 1) / splitColumns;
    const auto splitHeight = splitRows > 0 ? splitRows * (tileHeightForRows(2) + unitGap) - unitGap : 0;
    splitContent.setBounds(instanceInset, 0, innerBlockWidth, splitHeight);

    ensureModuleCatalog();
    if (moduleCatalog->getBounds() == headerBounds) moduleCatalog->resized();
    else moduleCatalog->setBounds(headerBounds);
    updateMainHeaderVisibility();
    instanceContent.setBounds(0, 0, blockWidth, squareSize);
    const auto activeBand = audioProcessor.getSelectedCrossoverRange();
    const auto slots = audioProcessor.getModuleStackForRange(activeBand);
    if (pendingModuleCell >= 0 && (pendingModuleBand != activeBand
        || std::any_of(slots.begin(), slots.end(), [this](const auto& slot) { return slot.shown && slot.cell == pendingModuleCell; })))
        pendingModuleCell = -1;
    const auto selectedUid = getSelectedModuleUid(slots);
    const bool picking = pendingModuleCell >= 0;
    std::map<int, LocalContinuousControl*> moduleHeaders;
    std::array<juce::Component*, ava::module_stack::typeCount> originals {};
    std::map<int, juce::Component*> copies;
    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(blockChainModuleEditor.get()))
    {
        editor->setVisible(false);
        for (const auto& [id, component] : editor->independentBlocks(instanceContent, innerBlockWidth))
        {
            if (juce::isPositiveAndBelow(id, int(ava::modules::chain::blocks::count))) originals[size_t(module_order::fromChain(id))] = component;
            else { component->setVisible(false); component->setBounds({}); }
        }
    }
    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(dynModuleEditor.get()))
    {
        editor->getProperties().set("stackedModule", true);
        editor->getProperties().set("fillHeight", filterViewport.getHeight());
        if (editor->getParentComponent() != &instanceContent) instanceContent.addChildComponent(*editor);
        editor->setBounds(0, 0, innerBlockWidth, 1);
        editor->setSize(innerBlockWidth, editor->getPreferredHeight());
        originals[size_t(module_order::dyn)] = editor;
    }
    originals[size_t(module_order::eql)] = &eqlContent;

    // Tiles borrow the persistent ANA window session. Rebuilding or hiding
    // a tile must not destroy a saved native window or its screenset callback.
    std::set<int> requiredAnaEditors;
    for (const auto& slot : slots) {
        if (slot.type != module_order::ana || !slot.shown) continue;
        auto processor = audioProcessor.getAnaProcessor(activeBand, slot.uid);
        if (!processor) continue;
        requiredAnaEditors.insert(slot.uid);
        auto found = anaModuleEditors.find(slot.uid);
        if (found != anaModuleEditors.end() && static_cast<ava::modules::ana_module::View*>(found->second.get())->identity() != processor.get())
            found = anaModuleEditors.erase(found);
        if (found == anaModuleEditors.end()) {
            auto editor = std::make_unique<ava::modules::ana_module::View>(audioProcessor.getAnaWindowSession(activeBand, slot.uid, processor));
            instanceContent.addChildComponent(*editor);
            found = anaModuleEditors.emplace(slot.uid, std::move(editor)).first;
        }
        auto* editor = static_cast<ava::modules::ana_module::View*>(found->second.get());
        editor->setSize(innerBlockWidth, editor->preferredHeight(innerBlockWidth));
        if (slot.uid < ava::module_stack::originalCount) originals[size_t(module_order::ana)] = editor;
        else copies.emplace(slot.uid, editor);
    }
    std::erase_if(anaModuleEditors, [&](const auto& entry) { return !requiredAnaEditors.contains(entry.first); });
    // Reuse CrossoverModuleComponent, including parameter binding, for every
    // copied CHAIN/DYN instance. No surrogate controls or custom rendering.
    std::set<int> requiredEditors;
    for (const auto& slot : slots)
    {
        if (slot.uid < ava::module_stack::originalCount || slot.type == module_order::eql || slot.type == module_order::ana) continue;
        requiredEditors.insert(slot.uid);
        auto found = copiedModuleEditors.find(slot.uid);
        // DYN's controls depend on both its domain and processing mode.
        // Rebuild copies by the same identity used for the original editor.
        if (found != copiedModuleEditors.end() && module_order::isDyn(slot.type))
            if (auto* processor = audioProcessor.getCopiedDynProcessor(slot.uid))
                if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(found->second.get());
                    editor == nullptr || editor->getProcessorIdentity() != processor->getDomainEditorIdentity(activeBand))
                {
                    copiedModuleEditors.erase(found);
                    found = copiedModuleEditors.end();
                }
        if (found == copiedModuleEditors.end())
        {
            std::unique_ptr<juce::Component> newEditor;
            if (module_order::isChain(slot.type))
            {
                if (auto* processor = audioProcessor.getCopiedBlockChainProcessor(slot.uid))
                {
                    auto config = crossover_configs::makeBlockChainCrossoverConfig(*processor);
                    newEditor = std::make_unique<CrossoverModuleComponent>(std::move(config));
                }
            }
            else if (auto* processor = audioProcessor.getCopiedDynProcessor(slot.uid))
            {
                auto config = crossover_configs::makeDynCrossoverConfig(*processor, *this, activeBand);
                newEditor = std::make_unique<CrossoverModuleComponent>(std::move(config));
            }
            if (!newEditor) continue;
            newEditor->getProperties().set("moduleCopyUid", slot.uid);
            newEditor->getProperties().set("moduleCopyBand", static_cast<int>(activeBand));
            addChildComponent(*newEditor);
            found = copiedModuleEditors.emplace(slot.uid, std::move(newEditor)).first;
        }
        auto* editor = dynamic_cast<CrossoverModuleComponent*>(found->second.get());
        if (editor == nullptr) continue;
        editor->setExternalCrossoverRange(activeBand);
        if (module_order::isChain(slot.type))
        {
            editor->setVisible(false);
            for (const auto& [id, component] : editor->independentBlocks(instanceContent, innerBlockWidth))
            {
                if (module_order::fromChain(id) == slot.type)
                {
                    component->getProperties().set("moduleCopyUid", slot.uid);
                    component->getProperties().set("moduleCopyBand", static_cast<int>(activeBand));
                    copies.emplace(slot.uid, component);
                }
                else { component->setVisible(false); component->setBounds({}); }
            }
        }
        else
        {
            editor->getProperties().set("stackedModule", true);
            editor->getProperties().set("fillHeight", filterViewport.getHeight());
            if (editor->getParentComponent() != &instanceContent) instanceContent.addChildComponent(*editor);
            editor->setBounds(0, 0, innerBlockWidth, 1);
            editor->setSize(innerBlockWidth, editor->getPreferredHeight());
            copies.emplace(slot.uid, editor);
        }
    }
    for (auto it = copiedModuleEditors.begin(); it != copiedModuleEditors.end();)
    {
        if (!requiredEditors.contains(it->first)) it = copiedModuleEditors.erase(it);
        else ++it;
    }

    // Each copied EQL owns its own parameter-bound controls. All copies may be
    // expanded simultaneously; opening one never switches another editor.
    std::set<int> requiredEqlEditors;
    for (const auto& slot : slots)
    {
        if (slot.type != module_order::eql || slot.uid < ava::module_stack::originalCount)
            continue;
        requiredEqlEditors.insert(slot.uid);
        auto* processor = audioProcessor.getCopiedEqlProcessor(slot.uid, activeBand);
        if (processor == nullptr) continue;
        auto found = eqlCopyEditors.find(slot.uid);
        if (found != eqlCopyEditors.end()
            && (found->second->getProcessorIdentity() != processor
                || found->second->getBand() != int(activeBand)))
            found = eqlCopyEditors.erase(found);
        if (found == eqlCopyEditors.end())
        {
            auto editor = std::make_unique<EqlCopyEditor>(*this, *processor,
                slot.uid, int(activeBand));
            instanceContent.addAndMakeVisible(*editor);
            found = eqlCopyEditors.emplace(slot.uid, std::move(editor)).first;
        }
        found->second->updateLayout(innerBlockWidth);
        copies.emplace(slot.uid, found->second.get());
    }
    for (auto it = eqlCopyEditors.begin(); it != eqlCopyEditors.end();)
    {
        if (!requiredEqlEditors.contains(it->first)) it = eqlCopyEditors.erase(it);
        else ++it;
    }

    for (auto* block : originals)
        if (block != nullptr)
        {
            block->getProperties().set("moduleSlotShown", false);
            block->setVisible(false);
        }

    // Keep every active module editor bound for SEARCH and DOCK. Only the
    // selected module occupies the shared viewport.
    std::array<int, ava::module_stack::typeCount> shownCounts {}, shownOrdinals {};
    for (const auto& slot : slots)
        if (slot.shown) ++shownCounts[size_t(slot.type)];
    int y = 0;

    for (const auto& slot : slots)
    {
        juce::Component* block = nullptr;
        if (slot.uid < ava::module_stack::originalCount)
        {
            block = originals[size_t(slot.type)];
        }
        else if (const auto found = copies.find(slot.uid); found != copies.end())
            block = found->second;
        if (block == nullptr) continue;
        // Dock controls need the *module* instance ordinal (01, 02, ...),
        // not the routing node ID. Keep the slot identity on the owning
        // component so it is visible to nested parameter controls.
        block->getProperties().set("moduleSlotUid", slot.uid);
        block->getProperties().set("moduleSlotBand", int(activeBand));
        block->getProperties().set("moduleSlotCreated", slot.created);
        block->getProperties().set("moduleSlotShown", slot.shown);
        if (!slot.shown)
        {
            block->setVisible(false);
            block->setBounds({});
            continue;
        }
        const auto ownerBand = activeBand;
        const auto ownerUid = slot.uid;
        auto readBypass = [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this),
                           ownerBand, ownerUid] {
            return safe == nullptr || safe->audioProcessor.isModuleSlotBypassed(ownerBand, ownerUid);
        };
        auto toggleBypass = [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this),
                             ownerBand, ownerUid] {
            if (safe == nullptr) return;
            const bool bypassed = safe->audioProcessor.isModuleSlotBypassed(ownerBand, ownerUid);
            if (safe->audioProcessor.setModuleSlotEnabled(ownerBand, ownerUid, bypassed))
            {
                safe->scheduleHistorySnapshot();
                safe->resized();
            }
        };
        const auto type = size_t(slot.type);
        auto caption = juce::String(module_order::descriptions[type].name).toUpperCase();
        if (shownCounts[type] > 1)
            caption << ++shownOrdinals[type];
        block->getProperties().set("moduleSearchCaption", caption);
        const auto safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this);
        ModuleActions moduleActions;
        moduleActions.isBypassed = readBypass;
        moduleActions.toggleBypass = toggleBypass;
        // Both rebuild the tile being clicked, so they run after its mouseUp returns.
        moduleActions.move = [safe, ownerBand, ownerUid](int direction)
        {
            juce::MessageManager::callAsync([safe, ownerBand, ownerUid, direction]
                { if (safe != nullptr) safe->moveModule(ownerBand, ownerUid, direction); });
        };
        moduleActions.canMove = [safe, ownerBand, ownerUid](int direction)
        {
            return safe != nullptr && safe->canMoveModule(ownerBand, ownerUid, direction);
        };
        moduleActions.remove = [safe, ownerBand, ownerUid]
        {
            juce::MessageManager::callAsync([safe, ownerBand, ownerUid]
                { if (safe != nullptr) safe->removeModule(ownerBand, ownerUid); });
        };
        moduleActions.drag = [safe, ownerBand, ownerUid](const juce::MouseEvent& event, bool released)
        {
            if (safe != nullptr) safe->dragModule(ownerBand, ownerUid, event, released);
        };
        moduleActions.select = [safe, ownerBand, ownerUid]
        {
            juce::MessageManager::callAsync([safe, ownerBand, ownerUid]
            {
                if (safe != nullptr && safe->audioProcessor.getSelectedCrossoverRange() == ownerBand)
                    {
                    safe->closeViewportPage();
                    safe->selectModule(ownerUid);
                    }
            });
        };
        LocalContinuousControl* header = nullptr;
        if (slot.type == module_order::eql)
        {
            if (auto* copy = dynamic_cast<EqlCopyEditor*>(block))
                header = copy->configureScrollTile(caption, moduleActions);
            else
            {
                eqlScrollRows.front()->setScrollLabel(caption);
                moduleActions.copy = [safe] { if (safe != nullptr) safe->copyAllEqlFilters(); };
                moduleActions.paste = [safe] { if (safe != nullptr) safe->pasteAllEqlFilters(); };
                eqlScrollRows.front()->setModuleActions(moduleActions, "ALL\nCOPY", "ALL\nPASTE");
                header = eqlScrollRows.front()->getScrollControl();
            }
        }
        else
        {
            moduleActions.copy = [safe, ownerBand, ownerUid]
            {
                if (safe != nullptr) ava::clipboard::copyModule(safe->audioProcessor, ownerBand, ownerUid);
            };
            moduleActions.paste = [safe, ownerBand, ownerUid]
            {
                if (safe == nullptr || !ava::clipboard::pasteModule(safe->audioProcessor, ownerBand, ownerUid)) return;
                safe->scheduleModuleControlsRefresh(true);
                safe->scheduleHistorySnapshot();
                safe->audioProcessor.notifyHostOfStateChange();
            };
            if (auto* ana = dynamic_cast<ava::modules::ana_module::View*>(block))
                header = ana->configure(caption, moduleActions);
            else if (auto* dyn = dynamic_cast<CrossoverModuleComponent*>(block))
                header = dyn->configureModuleScrollTile(caption, moduleActions);
            else
                header = CrossoverRangePage::configureModuleScrollTile(*block, caption, moduleActions);
        }
        // The original header now lives in M. Preserve its identity for OSC,
        // host slot assignment, search and module-specific menu callbacks.
        if (header != nullptr)
        {
            header->getProperties().set("moduleSlotUid", ownerUid);
            header->getProperties().set("moduleSlotBand", int(ownerBand));
            header->getProperties().set("moduleSlotCreated", slot.created);
            header->getProperties().set("moduleSelectionUid", ownerUid);
            header->getProperties().set("controlHelp", "Click to select this module; drag to move it");
            moduleHeaders[ownerUid] = header;
        }
        block->setTopLeftPosition(instanceInset, 0);
        const bool show = !picking && !splitsOpen && !presetsOpen && slot.uid == selectedUid;
        block->setVisible(show);
        if (show) y = block->getBottom();
    }
    moduleCatalog->updateSlots(slots, selectedUid, pendingModuleCell, moduleHeaders);
    instanceContent.setBounds(0, 0, blockWidth, y);
    instanceContent.setVisible(!picking && !splitsOpen && !presetsOpen);
    presetContent.setVisible(presetsOpen);
    if (presetsOpen) y = presetsHeight;
    splitContent.setVisible(splitsOpen);
    if (splitsOpen) y = splitHeight;
    auto& picker = moduleCatalog->getPicker();
    picker.setVisible(picking);
    if (picking)
    {
        const auto height = moduleCatalog->layoutPicker(innerBlockWidth, filterViewport.getHeight());
        picker.setBounds(instanceInset, 0, innerBlockWidth, height);
        y = height;
    }
    updateInstanceScrollLabel();
    moduleContent.setSize(blockWidth, y);
    const int maxScrollY = getVerticalScrollMaximum();
    // Keep the absolute offset when possible, but clamp it if enlarging the
    // window or removing modules makes the previous position unreachable.
    filterViewport.setViewPosition(0, juce::jlimit(0, maxScrollY, scroll));
    updatePinnedSearchPosition();
    if (auto* host = getNavigationHost(); host != this && host->getVisibleEditor() == this)
        host->updatePinnedSearchPosition();
    refreshQuickAccessControls();
}

ControlSearchPanel* AvaAudioProcessorEditor::getSharedSearchPanel() const noexcept
{
    return getNavigationHost()->controlSearchPanel.get();
}

void AvaAudioProcessorEditor::refreshSharedSearchMatches()
{
    auto* host = getNavigationHost();
    if (host->getVisibleEditor() == this && host->controlSearchPanel != nullptr)
        host->controlSearchPanel->refreshMatches(true);
}

void AvaAudioProcessorEditor::placeSearch()
{
    auto* search = getSharedSearchPanel();
    const auto* menu = dynamic_cast<const ControlMenu*>(controlMenu.get());
    if (search == nullptr || menu == nullptr || getNavigationHost() != this) return;
    // Emptied, not hidden, while the cell is taken: a focused field keeps its focus.
    const bool free = pinnedCorner.isVisible() && !menu->isShowingMenu() && !searchClipboardOpen;
    search->setBounds(free ? pinnedCorner.getBounds().reduced(controlEdgeInset) : juce::Rectangle<int>());
    if (search->isVisible()) raisePinnedControls();
}

void AvaAudioProcessorEditor::updatePinnedSearchPosition()
{
    auto* search = getSharedSearchPanel();
    if (search == nullptr || updatingPinnedSearchPosition) return;
    const juce::ScopedValueSetter<bool> guard(updatingPinnedSearchPosition, true);
    auto* visibleEditor = getVisibleEditor();
    const bool showingEditor = !isDockOnly() && !visibleEditor->hasUnitPage()
        && visibleEditor->filterViewport.isVisible();
    const bool showSearch = showingEditor && getNavigationHost() == this;
    if (getNavigationHost() == this) search->setVisible(showSearch);

    // Keep the permanent pinned INSTANCE strip on the root editor. Nested
    // editors reserve its height without painting a second strip.
    const bool showRootRouting = showingEditor && getNavigationHost() == this;
    if (!showRootRouting)
    {
        pinnedRoutingViewport.setVisible(false);
        if (pinnedRoutingScrollControl != nullptr) pinnedRoutingScrollControl->setVisible(false);
    }
    pinnedCorner.setVisible(showRootRouting);
    if (!showRootRouting) pinnedCorner.setBounds({});
    if (getNavigationHost() == this)
    {
        auto& zone = search->getResultsZone();
        const bool shown = showRootRouting && search->hasShownResults();
        // Shadows reach past the cells, so repaint them with the zone.
        if (zone.isVisible() != shown) repaint();
        zone.setVisible(shown);
    }
    updateMainHeaderVisibility();
    if (!showingEditor) return;

    const auto gap = getUiGap(*this);
    const auto width = getWidth();
    const auto x = gap;
    const auto unitWidth = juce::jmax(0, width - 2 * gap);
    const auto routingTop = gap;
    const auto tileWidth = getSquareControlSize(*this);
    const auto tileHeight = tileHeightForRows(2);
    const auto scrollStep = tileWidth + gap;
    // The first cell of the top strip stays empty.
    const auto stripX = x + scrollStep;
    const auto routingWidth = juce::jmax(0, unitWidth - scrollStep);
    if (showRootRouting)
    {
        pinnedCorner.setBounds(x, routingTop, tileWidth, tileHeight);
        pinnedCorner.setEmptySlots({{0, 0, tileWidth, tileHeight}});
        controlMenu->setBounds(pinnedCorner.getLocalBounds());
        const auto gapWidth = controlInnerGap;
        const auto cell = pinnedCorner.getLocalBounds().reduced(controlEdgeInset);
        const auto width0 = (cell.getWidth() - gapWidth) / 2;
        for (int index = 0; index < 2; ++index)
            if (auto& button = searchClipboardButtons[size_t(index)]; button != nullptr)
                button->setBounds(cell.getX() + index * (width0 + gapWidth), cell.getY(), width0, cell.getHeight());
    }
    if (showRootRouting)
        search->getResultsZone().setBounds(stripX, routingTop, routingWidth, tileHeight);
    if (showRootRouting)
    {
        const auto scrollX = stripX;
        pinnedRoutingScrollControl->setBounds(scrollX, routingTop, tileWidth, tileHeight);
        pinnedRoutingScrollControl->setVisible(true);
        pinnedRoutingViewport.setBounds(scrollX + scrollStep, routingTop,
            juce::jmax(0, routingWidth - scrollStep), tileHeight);
        pinnedRoutingViewport.setVisible(true);
        pinnedRoutingContent.layoutTrailingSlots(int(pinnedRoutingButtons.size()), pinnedRoutingViewport.getWidth(),
            0, false, tileHeight);
        if (pinnedRoutingContent.getWidth() <= pinnedRoutingViewport.getWidth())
            pinnedRoutingViewport.setViewPosition(0, 0);
        syncPinnedRoutingScrollControl();
        placeSearch();
        if (search->hasShownResults())
        {
            pinnedRoutingViewport.setVisible(false);
            pinnedRoutingScrollControl->setVisible(false);
        }
    }
    else
    {
        pinnedRoutingViewport.setBounds({});
        pinnedRoutingViewport.setVisible(false);
        pinnedRoutingScrollControl->setBounds({});
        pinnedRoutingScrollControl->setVisible(false);
    }
    if (!layingOutEditor) raisePinnedControls();
    if (visibleEditor != this)
    {
        visibleEditor->updatePinnedSearchPosition();
        return;
    }
    const auto visibleBounds = getMainContentBounds();
    if (filterViewport.getBounds() != visibleBounds)
    {
        const auto savedScrollY = filterViewport.getViewPositionY();
        filterViewport.setBounds(visibleBounds);
        const int maxScrollY = getVerticalScrollMaximum();
        filterViewport.setViewPosition(0, juce::jlimit(0, maxScrollY, savedScrollY));
    }
}
