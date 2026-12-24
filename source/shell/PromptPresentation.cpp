#include "PinnedRoutingOrder.h"
#include "EqlCopyEditor.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "Style.h"
#include "Prompt.h"
#include "ModuleCatalog.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../crossover/Editor.h"
#include "../crossover/ParameterIds.h"

#include <array>
#include <algorithm>
#include <utility>

void AvaAudioProcessorEditor::showTextPrompt(const juce::String& currentText,
                                             std::function<bool(const juce::String&)> onCommit,
                                             juce::Rectangle<int> anchorBounds,
                                             std::function<void()> onClose,
                                             std::function<void()> onDismiss,
                                             const bool uppercaseInput,
                                             juce::Slider* numericControl,
                                             std::function<double(const juce::String&)> textToValue,
                                             std::function<juce::String()> valueToText,
                                             std::function<void()> resetAction,
                                             juce::Component* anchorComponent)
{
    prepareChildPrompt();

    const auto preservedFilterScrollY = filterViewport.getViewPositionY();

    const auto freeform = anchorComponent != nullptr
        && bool(anchorComponent->getProperties().getWithDefault("freeformTextPrompt", false));
    auto prompt = makeTextPrompt(currentText,
                                 std::move(onCommit),
                                 anchorBounds,
                                 std::move(onDismiss),
                                 makeScrollPreservingPromptClose(*this, std::move(onClose)),
                                 uppercaseInput && !freeform, freeform, numericControl, std::move(textToValue),
                                 std::move(valueToText), freeform);
    prompt->setResetAction(std::move(resetAction));
    if (!suspendedPromptOverlays.empty())
        for (const auto* property : { "hidesModuleContent", "paintControlIndicators" })
            prompt->getProperties().set(property,
                suspendedPromptOverlays.back()->getProperties().getWithDefault(property, false));
    auto* promptComponent = prompt.get();
    textPromptOverlay = std::move(prompt);
    addAndMakeVisible(*textPromptOverlay);
    const bool anchoredNumericEdit = anchorComponent != nullptr && numericControl != nullptr
        && !bool(textPromptOverlay->getProperties().getWithDefault("hidesModuleContent", false));
    if (anchoredNumericEdit)
    {
        // The numeric prompt overlays an existing control; opening it must not
        // reflow MODULES and reparent its live parameter-bound rows mid-click.
        textPromptOverlay->setBounds(getLocalBounds());
        promptComponent->followAnchor(*anchorComponent);
    }
    else
    {
        if (anchorComponent != nullptr) promptComponent->followAnchor(*anchorComponent);
        resized();
    }

    // Without a reflow the viewport is already at its original position.
    if (!anchoredNumericEdit && filterViewport.isVisible())
    {
        const auto maxOffset = juce::jmax(0, getActiveFilterContentHeight() - filterViewport.getHeight());
        filterViewport.setViewPosition(0, juce::jlimit(0, maxOffset, preservedFilterScrollY));
    }

    juce::MessageManager::callAsync([safePrompt = juce::Component::SafePointer<PromptComponent>(promptComponent)]
                                    {
                                        if (safePrompt != nullptr)
                                        {
                                            safePrompt->toFront(false);
                                            safePrompt->focusEditor();
                                        }
                                    });

    juce::Timer::callAfterDelay(25, [safePrompt = juce::Component::SafePointer<PromptComponent>(promptComponent)]
                                    {
                                        if (safePrompt != nullptr)
                                            safePrompt->focusEditor();
                                    });
}

void AvaAudioProcessorEditor::prepareChildPrompt()
{
    if (textPromptOverlay != nullptr
        && bool(textPromptOverlay->getProperties().getWithDefault("allowsChildPrompts", false)))
        suspendedPromptOverlays.push_back(std::move(textPromptOverlay));
    else
        dismissTextPrompt();
}

void AvaAudioProcessorEditor::closeTextPrompt()
{
    if (textPromptOverlay == nullptr) return;
    const auto restoreModuleContent = bool(textPromptOverlay->getProperties().getWithDefault("hidesModuleContent", false));
    removeChildComponent(textPromptOverlay.get());
    textPromptOverlay.reset();
    if (!suspendedPromptOverlays.empty())
    {
        textPromptOverlay = std::move(suspendedPromptOverlays.back());
        suspendedPromptOverlays.pop_back();
    }
    if (restoreModuleContent) resized();
    clearKeyboardFocus(*this);
    if (auto* prompt = dynamic_cast<PromptComponent*>(textPromptOverlay.get())) prompt->focusEditor();
    repaint();
}

void AvaAudioProcessorEditor::dismissTextPrompt()
{
    while (textPromptOverlay != nullptr) closeTextPrompt();
}

std::function<void()> AvaAudioProcessorEditor::makeScrollPreservingPromptClose(AvaAudioProcessorEditor& editor,
                                                                               std::function<void()> closeHandler)
{
    return [safeEditor = juce::Component::SafePointer<AvaAudioProcessorEditor>(&editor),
            closeCallback = std::move(closeHandler)]
    {
        if (safeEditor == nullptr)
            return;

        const auto closePreservedFilterScrollY = safeEditor->filterViewport.getViewPositionY();
        safeEditor->closeTextPrompt();

        if (safeEditor->filterViewport.isVisible())
        {
            const auto maxOffset = juce::jmax(0, safeEditor->getActiveFilterContentHeight() - safeEditor->filterViewport.getHeight());
            safeEditor->filterViewport.setViewPosition(0, juce::jlimit(0, maxOffset, closePreservedFilterScrollY));
        }

        if (closeCallback)
            closeCallback();
    };
}

void AvaAudioProcessorEditor::ensureModuleCatalog()
{
    if (moduleCatalog != nullptr) return;
    const auto safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this);
    ModuleCatalog::Actions actions;
    actions.openCell = [safe](int cell)
    {
        juce::MessageManager::callAsync([safe, cell] { if (safe != nullptr) safe->openModuleCell(cell); });
    };
    actions.insert = [safe](int type)
    {
        juce::MessageManager::callAsync([safe, type] { if (safe != nullptr) safe->insertModuleInCell(type); });
    };
    actions.move = [safe](int uid, int cell)
    {
        if (safe == nullptr) return;
        const auto band = safe->audioProcessor.getSelectedCrossoverRange();
        juce::MessageManager::callAsync([safe, band, uid, cell]
            { if (safe != nullptr) safe->moveModuleToCell(band, uid, cell); });
    };
    actions.addHeaderTabs = [this](HeaderControlRow& row) { addMainHeaderTabs(row); };
    moduleCatalog = std::make_unique<ModuleCatalog>(std::move(actions));
    addChildComponent(*moduleCatalog, 0);
    moduleContent.addChildComponent(moduleCatalog->getPicker());
    updateMainHeaderVisibility();
}

int AvaAudioProcessorEditor::getSelectedModuleUid(const ava::module_stack::Order& slots) const
{
    const auto key = shell_editor_ui::moduleSelectionKey(audioProcessor.getSelectedCrossoverRange());
    if (valueTreeState.state.hasProperty(key))
    {
        const auto uid = int(valueTreeState.state.getProperty(key));
        if (uid == -1) return -1;
        if (const auto* slot = ava::module_stack::find(slots, uid); slot != nullptr && slot->shown) return uid;
    }
    for (const auto& slot : slots)
        if (slot.shown) return slot.uid;
    return -1;
}

void AvaAudioProcessorEditor::selectModule(int uid)
{
    const auto band = audioProcessor.getSelectedCrossoverRange();
    if (uid != -1)
    {
        const auto slots = audioProcessor.getModuleStackForRange(band);
        const auto* slot = ava::module_stack::find(slots, uid);
        if (slot == nullptr || !slot->shown) return;
    }
    pendingModuleCell = -1;
    splitsOpen = false;
    presetsOpen = false;
    valueTreeState.state.setProperty(shell_editor_ui::moduleSelectionKey(band), uid, nullptr);
    filterViewport.setViewPosition(0, 0);
    resized();
    if (moduleCatalog != nullptr && uid != -1) moduleCatalog->revealModule(uid);
    refreshSharedSearchMatches();
}

void AvaAudioProcessorEditor::openModuleCell(int cell)
{
    if (hasViewportPage()) pendingModuleCell = -1;
    closeViewportPage();
    const auto band = audioProcessor.getSelectedCrossoverRange();
    if (pendingModuleBand == band && pendingModuleCell == cell)
    {
        closeModulePicker();
        return;
    }
    const auto slots = audioProcessor.getModuleStackForRange(band);
    if (std::any_of(slots.begin(), slots.end(), [cell](const auto& slot) { return slot.shown && slot.cell == cell; })) return;
    splitsOpen = false;
    presetsOpen = false;
    pendingModuleBand = band;
    pendingModuleCell = cell;
    filterViewport.setViewPosition(0, 0);
    resized();
    refreshSharedSearchMatches();
}

void AvaAudioProcessorEditor::toggleSplits()
{
    if (hasViewportPage()) splitsOpen = false;
    closeViewportPage();
    pendingModuleCell = -1;
    splitsOpen = !splitsOpen;
    presetsOpen = false;
    if (splitsOpen) mainHeaderPage = MainHeaderPage::instance;
    filterViewport.setViewPosition(0, 0);
    resized();
    refreshSharedSearchMatches();
}

void AvaAudioProcessorEditor::closeModulePicker()
{
    if (pendingModuleCell < 0) return;
    pendingModuleCell = -1;
    filterViewport.setViewPosition(0, 0);
    resized();
    refreshSharedSearchMatches();
}

void AvaAudioProcessorEditor::insertModuleInCell(int type)
{
    const auto band = audioProcessor.getSelectedCrossoverRange();
    if (pendingModuleCell < 0 || pendingModuleBand != band) return;
    const auto uid = audioProcessor.insertModuleAt(band, type, pendingModuleCell);
    if (uid == -1) return;
    rebindModuleEditors();
    updateSectionStates();
    selectModule(uid);
    if (auto* header = moduleCatalog != nullptr ? moduleCatalog->getModuleHeader(uid) : nullptr)
        showControlMenu(*header);
    scheduleHistorySnapshot();
}

bool AvaAudioProcessorEditor::canMoveModule(size_t range, int uid, int direction) const
{
    std::vector<int> shown;
    for (const auto& slot : audioProcessor.getModuleStackForRange(range))
        if (slot.shown) shown.push_back(slot.uid);
    const auto found = std::find(shown.begin(), shown.end(), uid);
    return found != shown.end()
        && juce::isPositiveAndBelow(int(found - shown.begin()) + direction, int(shown.size()));
}

void AvaAudioProcessorEditor::moveModule(size_t range, int uid, int direction)
{
    if (!canMoveModule(range, uid, direction)) return;
    std::vector<int> order, shown;
    for (const auto& slot : audioProcessor.getModuleStackForRange(range))
    {
        order.push_back(slot.uid);
        if (slot.shown) shown.push_back(slot.uid);
    }
    const auto neighbour = *(std::find(shown.begin(), shown.end(), uid) + direction);
    std::iter_swap(std::find(order.begin(), order.end(), uid), std::find(order.begin(), order.end(), neighbour));
    if (!audioProcessor.moveModuleSlots(range, order)) return;
    resized();
    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::dragModule(size_t range, int uid, const juce::MouseEvent& event, bool released)
{
    if (moduleCatalog != nullptr && range == audioProcessor.getSelectedCrossoverRange())
        moduleCatalog->dragToCell(uid, event, released);
}

void AvaAudioProcessorEditor::moveModuleToCell(size_t range, int uid, int cell)
{
    if (!audioProcessor.moveModuleToCell(range, uid, cell)) return;
    resized();
    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::removeModule(size_t range, int uid)
{
    const auto stack = audioProcessor.getModuleStackForRange(range);
    const auto* slot = ava::module_stack::find(stack, uid);
    if (slot == nullptr || !slot->shown) return;
    if (!audioProcessor.deleteModuleSlot(range, uid)) return;
    rebindModuleEditors();
    resized();
    refreshSharedSearchMatches();
    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::configureReaperSidechainControl(ChoiceControl& control)
{
    const auto editor = juce::Component::SafePointer<AvaAudioProcessorEditor>(this);
    const auto field = juce::Component::SafePointer<ChoiceControl>(&control);
    control.displayFormatter = [editor](int index, const juce::String& channel)
    {
        if (editor != nullptr && juce::isPositiveAndBelow(index, editor->reaperSidechainLabels.size()))
            return editor->reaperSidechainLabels[index];
        return channel;
    };
    control.getProperties().set("indicatorFollowsAvailableChoices", true);
    reaperSidechainControls.push_back(field);
    refreshReaperSidechainControls();
}

void AvaAudioProcessorEditor::refreshReaperSidechainControls()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (lastReaperSidechainRefresh != 0 && now - lastReaperSidechainRefresh < 500) return;
    std::erase_if(reaperSidechainControls, [](const auto& field) { return field == nullptr; });
    if (reaperSidechainControls.empty()) return;
    lastReaperSidechainRefresh = now;
    auto labels = audioProcessor.getHostTrackContext().getSidechainLabels();
    const bool labelsChanged = labels != reaperSidechainLabels;
    if (labelsChanged) reaperSidechainLabels = std::move(labels);
    for (const auto& field : reaperSidechainControls)
    {
        for (int choice = 0; choice < ava::channels::choiceCount; ++choice)
            field->setChoiceEnabled(choice, audioProcessor.isProcessingInputAvailable(choice));
        if (labelsChanged) field->repaint();
    }
}
