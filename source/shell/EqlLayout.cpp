#include "ChoiceControl.h"
#include "ClipboardTransfer.h"
#include "ModuleCatalog.h"
#include "ValueEditor.h"
#include "EqlCopyEditor.h"
#include "Editor.h"
#include "EditorStateSchema.h"
#include "OscPanel.h"
#include "../routing/Panel.h"
#include "FilterSection.h"
#include "Metrics.h"
#include "PresetSection.h"
#include "../crossover/Editor.h"
#include "../crossover/ModuleBindings.h"
#include "../modules/dyn/Processor.h"
#include "../modules/ana/View.h"
#include <array>
#include <set>
#include "../crossover/RangePage.h"
#include "../modules/shared/BlockChainProcessor.h"

std::array<juce::Component*, 4> AvaAudioProcessorEditor::getHeaderRows() noexcept
{
    return {moduleCatalog.get(), &unitMainContent, &mainContent, &xoverMainContent};
}

void AvaAudioProcessorEditor::layoutEqlModuleSections(juce::Rectangle<int>& viewportBounds)
{
    const auto gap = getUiGap(*this);
    viewportBounds = viewportBounds.withX(0).withWidth(getWidth());
    if (getSharedSearchPanel() != nullptr)
    {
        const auto top = getMainViewportTop();
        // Fill the available space down to the pinned dock. A fixed-height
        // viewport would clip module rows while leaving a large empty gap.
        const auto bottom = quickAccessStrip.getY();
        viewportBounds = {viewportBounds.getX(), top, viewportBounds.getWidth(),
                          juce::jmax(0, bottom - top)};
    }
    else
        viewportBounds = viewportBounds.withY(0).withHeight(getHeight());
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

    std::array<std::vector<juce::Component*>, eqlScrollLabels.size()> rows;
    FilterSection* selectedFilter = nullptr;
    for (auto& section : filterSections)
        if (section != nullptr && section->expanded
            && getFilterOrderPositionForIndex(section->filterIndex) >= 0)
        {
            selectedFilter = section.get();
            break;
        }
    if (selectedFilter != nullptr)
        rows[0] = {selectedFilter->typeControl.get(), selectedFilter->orderControl.get(),
            selectedFilter->frequencyControl.get(), selectedFilter->bandwidthControl.get(),
            selectedFilter->gainControl.get()};

    for (int position = 0; position < getActiveFilterCount(); ++position)
    {
        const auto index = getFilterIndexForOrderPosition(position);
        if (index >= 0 && filterSections[size_t(index)] != nullptr)
        {
            auto* header = filterSections[size_t(index)]->header.get();
            header->setVisible(true);
            rows[1].push_back(header);
        }
    }

    const juce::Rectangle<int> gridBounds {0, 0, width, getSquareControlSize(*this)};
    const auto moduleHeight = layoutEqlControlRows(eqlScrollRows, rows, gridBounds);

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
    const EqlScrollRows& scrollRows,
    std::array<std::vector<juce::Component*>, eqlScrollLabels.size()>& rows,
    juce::Rectangle<int> grid)
{
    if (scrollRows.back() == nullptr) return 0;

    const auto& owner = scrollRows.back()->content;
    const auto gap = getUiRowGap(owner);
    const auto tileViewportWidth = juce::jmax(0, grid.getWidth() - grid.getHeight() - getUiGap(owner));
    auto& filters = rows.back();
    const auto fittingSlots = scrollRows.back()->content.countFittingSlots(tileViewportWidth);
    filters.resize(juce::jmax(filters.size(), size_t(fittingSlots)), nullptr);

    for (size_t index = 0; index < rows.size(); ++index)
    {
        for (auto* control : rows[index])
            if (control != nullptr) control->setVisible(true);
        std::vector<int> spans;
        spans.reserve(rows[index].size());
        for (auto* control : rows[index])
            if (const auto* field = dynamic_cast<const ParameterField*>(control))
                spans.push_back(field->getLayoutCellSpan());
            else spans.push_back(1);
        scrollRows[index]->layoutInline(grid, rows[index], true, spans);
        grid.translate(0, grid.getHeight() + gap);
    }
    return grid.getY() - gap;
}

void AvaAudioProcessorEditor::handleEqlBackgroundClick(const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

namespace
{
juce::String collapsedModuleToken(size_t range, int uid, int created)
{
    return juce::String(int(range)) + ":" + juce::String(uid) + ":" + juce::String(created);
}
}

bool AvaAudioProcessorEditor::isModuleCollapsed(size_t range, int uid, int created) const
{
    return juce::StringArray::fromTokens(valueTreeState.state
        .getProperty(shell_editor_ui::key("modules_collapsed")).toString(), "|", "")
        .contains(collapsedModuleToken(range, uid, created));
}

void AvaAudioProcessorEditor::setModuleCollapsed(size_t range, int uid, int created, bool collapsed)
{
    auto tokens = juce::StringArray::fromTokens(valueTreeState.state
        .getProperty(shell_editor_ui::key("modules_collapsed")).toString(), "|", "");
    const auto token = collapsedModuleToken(range, uid, created);
    if (collapsed) tokens.addIfNotAlreadyThere(token);
    else tokens.removeString(token);
    valueTreeState.state.setProperty(shell_editor_ui::key("modules_collapsed"), tokens.joinIntoString("|"), nullptr);
    audioProcessor.notifyHostOfStateChange();
    resized();
}

bool AvaAudioProcessorEditor::areAllModulesCollapsed(size_t range) const
{
    bool any = false;
    for (const auto& slot : audioProcessor.getModuleStackForRange(range))
    {
        if (!slot.shown) continue;
        if (!isModuleCollapsed(range, slot.uid, slot.created)) return false;
        any = true;
    }
    return any;
}

void AvaAudioProcessorEditor::toggleAllModulesCollapsed(size_t range)
{
    const bool collapse = !areAllModulesCollapsed(range);
    auto tokens = juce::StringArray::fromTokens(valueTreeState.state
        .getProperty(shell_editor_ui::key("modules_collapsed")).toString(), "|", "");
    for (const auto& slot : audioProcessor.getModuleStackForRange(range))
    {
        if (!slot.shown) continue;
        const auto token = collapsedModuleToken(range, slot.uid, slot.created);
        if (collapse) tokens.addIfNotAlreadyThere(token);
        else tokens.removeString(token);
    }
    valueTreeState.state.setProperty(shell_editor_ui::key("modules_collapsed"), tokens.joinIntoString("|"), nullptr);
    audioProcessor.notifyHostOfStateChange();
    resized();
}

void AvaAudioProcessorEditor::layoutUnifiedBlocks(juce::Rectangle<int>& bounds)
{
    const auto scroll = filterViewport.getViewPositionY();
    const auto palette = module_colours::read(getRootWindowState());
    using module_colours::Group;
    ControlAppearance::setGroupNameAccent(unitMainContent, palette.groupAccent(Group::unit));
    ControlAppearance::setGroupNameAccent(mainContent, palette.groupAccent(Group::instance));
    ControlAppearance::setGroupNameAccent(xoverMainContent, palette.groupAccent(Group::instance));
    layoutEqlModuleSections(bounds);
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
    // UNIT, INSTANCE and XOVER share one row but retain separate horizontal viewports.
    std::vector<juce::Component*> unitControls {
        opens1Control.get(), historyControl.get(),
        abControl.get(), globalBypassButton.get(),
        unitZoomControl.get(), unitHeightControl.get(), unitDockSizeControl.get(),
        unitSampleRateLabel.get(), clipCountControl.get()
    };
    // The header row stays put while modules scroll; its last cell belongs to VSCR.
    const auto headerWidth = juce::jmax(0, innerBlockWidth - squareSize - unitGap);
    const auto headerTop = getHeaderRowTop();
    const juce::Rectangle<int> headerBounds {instanceInset, headerTop, headerWidth, squareSize};
    unitMainContent.setBounds(headerBounds);
    unitMainRow.layoutInline({0, 0, headerWidth, squareSize},
                             unitControls, true);

    std::vector<juce::Component*> instanceControls {
        linkInstanceControl.get(), settings.secondary[0], sync[0], sync[1], instanceClipCountControl.get()
    };
    std::erase(instanceControls, nullptr);
    mainContent.setBounds(headerBounds);
    instanceMainRow.layoutInline(mainContent.getLocalBounds(), instanceControls);

    // SPLIT (with XOVERS in its third row) first, then BAND-CH and BAND-SS.
    std::vector<juce::Component*> xoverControls { settings.split };
    xoverControls.insert(xoverControls.end(), bands.begin(), bands.end());
    xoverControls.insert(xoverControls.end(), settings.actions.begin(), settings.actions.end());
    std::erase(xoverControls, nullptr);
    xoverMainContent.setBounds(headerBounds);
    xoverMainRow.layoutInline(xoverMainContent.getLocalBounds(), xoverControls);

    // MODULES, UNIT, INSTANCE and XOVER share the header row; modules start below it.
    ensureModuleCatalog();
    moduleCatalog->setNameAccent(palette.groupAccent(Group::modules));
    if (moduleCatalog->getBounds() == headerBounds) moduleCatalog->resized();
    else moduleCatalog->setBounds(headerBounds);
    updateMainHeaderVisibility();
    instanceContent.setBounds(0, 0, blockWidth, squareSize);
    const auto activeBand = audioProcessor.getSelectedCrossoverRange();
    const auto slots = audioProcessor.getModuleStackForRange(activeBand);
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
        if (found != copiedModuleEditors.end() && slot.type == module_order::dyn)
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

    eqlContent.setVisible(false);
    if (auto* editor = originals[size_t(module_order::dyn)])
        editor->setVisible(false);

    // OFF is a true per-slot DSP bypass (see AudioProcessing.cpp). Apply the
    // same flag here so disabled copies disappear from ALL rather than leaving
    // stale EQL / CHAIN / DYN headers visible.
    std::array<int, ava::module_stack::typeCount> shownCounts {}, shownOrdinals {};
    for (const auto& slot : slots)
        if (slot.shown) ++shownCounts[size_t(slot.type)];
    size_t chainPosition = 0;
    int y = 0;
    moduleBlocks.clear();
    std::set<int> foldedTiles;
    // Right edge of the folded run in the current row, or -1 after an open module.
    int foldedRight = -1;
    for (const auto& slot : slots)
    {
        const auto accent = palette.accent(slot.type, chainPosition);
        if (slot.shown) ++chainPosition;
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
        if (!slot.shown)
        {
            block->setVisible(false);
            block->setBounds({});
            continue;
        }
        ControlAppearance::setGroupNameAccent(*block, accent);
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
        const auto ownerCreated = slot.created;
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
        if (isModuleCollapsed(ownerBand, ownerUid, ownerCreated))
        {
            block->setVisible(false);
            block->setBounds({});
            auto& tile = collapsedModuleTiles[ownerUid];
            if (tile == nullptr)
            {
                tile = std::make_unique<BoxTextButton>();
                tile->setTextJustification(juce::Justification::centred);
                tile->getProperties().set("singleLineText", true);
                tile->getProperties().set("disableDockSelection", true);
                tile->getProperties().set("controlHelp", "Click to unfold, drag to move");
                tile->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
                tile->setDragRequiresControl(false);
                instanceContent.addAndMakeVisible(*tile);
            }
            tile->setButtonText(caption);
            ControlAppearance::setGroupNameAccent(*tile, accent);
            tile->onClick = [safe, ownerBand, ownerUid, ownerCreated]
            {
                juce::MessageManager::callAsync([safe, ownerBand, ownerUid, ownerCreated]
                    { if (safe != nullptr) safe->setModuleCollapsed(ownerBand, ownerUid, ownerCreated, false); });
            };
            tile->onControlDrag = moduleActions.drag;
            const auto side = getSquareControlSize(*this);
            const auto height = controlContentRowHeight(side) + 2 * controlEdgeInset;
            // Neighbouring folded modules share a row until it is full.
            auto x = foldedRight + getUiGap(*this);
            if (foldedRight < 0 || x + side > instanceInset + innerBlockWidth)
            {
                x = instanceInset;
                if (y > 0) y += getUiGap(*this);
                y += height;
            }
            tile->setBounds(x, y - height, side, height);
            tile->setVisible(true);
            foldedRight = tile->getRight();
            foldedTiles.insert(ownerUid);
            moduleBlocks.emplace_back(ownerUid, tile.get());
            continue;
        }
        moduleActions.collapse = [safe, ownerBand, ownerUid, ownerCreated]
        {
            // Folding hides the tile being clicked, so it runs after mouseUp returns.
            juce::MessageManager::callAsync([safe, ownerBand, ownerUid, ownerCreated]
                { if (safe != nullptr) safe->setModuleCollapsed(ownerBand, ownerUid, ownerCreated, true); });
        };
        foldedRight = -1;
        moduleBlocks.emplace_back(ownerUid, block);
        if (slot.type == module_order::eql)
        {
            if (auto* copy = dynamic_cast<EqlCopyEditor*>(block))
                copy->configureScrollTile(caption, moduleActions);
            else
            {
                eqlScrollRows.front()->setScrollLabel(caption);
                moduleActions.copy = [safe] { if (safe != nullptr) safe->copyAllEqlFilters(); };
                moduleActions.paste = [safe] { if (safe != nullptr) safe->pasteAllEqlFilters(); };
                eqlScrollRows.front()->setModuleActions(moduleActions, "ALL\nCOPY", "ALL\nPASTE");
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
                ana->configure(caption, moduleActions);
            else if (auto* dyn = dynamic_cast<CrossoverModuleComponent*>(block))
                dyn->configureModuleScrollTile(caption, moduleActions);
            else
                CrossoverRangePage::configureModuleScrollTile(*block, caption, moduleActions);
        }
        if (y > 0) y += getUiGap(*this);
        block->setVisible(true);
        block->setTopLeftPosition(instanceInset, y);
        y = block->getBottom();
    }
    if (auto* host = getNavigationHost(); host->getVisibleEditor() == this && host->pinnedVerticalScrollControl != nullptr)
        host->pinnedVerticalScrollControl->setBottomActionEnabled("CA", !moduleBlocks.empty());
    std::erase_if(collapsedModuleTiles, [&](const auto& entry) { return !foldedTiles.contains(entry.first); });
    instanceContent.setBounds(0, 0, blockWidth, y);
    updateInstanceScrollLabel();
    // The scrollable canvas ends at the last real control, without FIX-mode padding.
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
        if (unitPresets != nullptr) unitPresets->presetChoice.setVisible(false);
    }
    if (pinnedVerticalScrollControl != nullptr)
    {
        pinnedVerticalScrollControl->setVisible(showRootRouting);
        if (!showRootRouting) pinnedVerticalScrollControl->setBounds({});
    }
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
    const auto tileHeight = getSquareControlSize(*this);
    const auto scrollStep = tileHeight + gap;
    const auto headerTop = getHeaderRowTop();
    for (auto* row : getHeaderRows())
        if (row != nullptr) row->setTopLeftPosition(x, headerTop);
    // VSCR occupies the last cell of the header row on every page of that row.
    if (showRootRouting && pinnedVerticalScrollControl != nullptr)
    {
        pinnedVerticalScrollControl->setBounds(
            x + unitWidth - tileHeight, headerTop, tileHeight, tileHeight);
        syncVerticalScrollControl();
    }
    if (showRootRouting)
        search->getResultsZone().setBounds(x, routingTop, unitWidth, tileHeight);
    if (showRootRouting)
    {
        const auto scrollX = x;
        pinnedRoutingScrollControl->setBounds(scrollX, routingTop, tileHeight, tileHeight);
        pinnedRoutingScrollControl->setVisible(true);
        pinnedRoutingViewport.setBounds(scrollX + scrollStep, routingTop,
            juce::jmax(0, unitWidth - scrollStep), tileHeight);
        pinnedRoutingViewport.setVisible(true);
        pinnedRoutingContent.layoutTrailingSlots(int(pinnedRoutingButtons.size()), pinnedRoutingViewport.getWidth());
        if (pinnedRoutingContent.getWidth() <= pinnedRoutingViewport.getWidth())
            pinnedRoutingViewport.setViewPosition(0, 0);
        syncPinnedRoutingScrollControl();
        if (presetNavigation) pinnedRoutingViewport.setVisible(false);
        if (unitPresets != nullptr)
        {
            // Five cells wide, or all the room there is.
            unitPresets->presetChoice.setBounds(scrollX + scrollStep, routingTop,
                juce::jmin(5 * tileHeight + 4 * gap, juce::jmax(0, unitWidth - scrollStep)), tileHeight);
            unitPresets->presetChoice.setVisible(presetNavigation && !search->hasShownResults());
        }
        // SEARCH is the third row of the INSTS/UNITS tile.
        search->setBounds(getInternalControlStrip(*pinnedRoutingScrollControl, {0, 0, tileHeight, tileHeight})
                              .translated(scrollX, routingTop));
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
    const auto top = getMainViewportTop();
    // Fill the area above the dock, but don't extend the virtual content to
    // preserve an offset that lies past the last real row.
    const auto bottom = quickAccessStrip.getY();
    const juce::Rectangle<int> visibleBounds{0, top, width, juce::jmax(0, bottom - top)};
    if (filterViewport.getBounds() != visibleBounds)
    {
        const auto savedScrollY = filterViewport.getViewPositionY();
        filterViewport.setBounds(visibleBounds);
        const int maxScrollY = getVerticalScrollMaximum();
        filterViewport.setViewPosition(0, juce::jlimit(0, maxScrollY, savedScrollY));
    }
    if (getNavigationHost() == this) syncVerticalScrollControl();
}
