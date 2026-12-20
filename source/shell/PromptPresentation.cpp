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
    const auto band = int(audioProcessor.getSelectedCrossoverRange());
    if (moduleCatalog != nullptr && moduleCatalogBand == band) return;
    moduleCatalog.reset();
    moduleCatalogBand = band;
    const auto range = audioProcessor.getSelectedCrossoverRange();
    auto safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this);
    ModuleCatalog::Actions actions;
    actions.insert = [safe, range](int type)
    {
        if (safe == nullptr) return;
        const auto stack = safe->audioProcessor.getModuleStackForRange(range);
        const auto shown = std::count_if(stack.begin(), stack.end(), [](const auto& slot) { return slot.shown; });
        if (safe->audioProcessor.insertModuleAt(range, type, size_t(shown)) == -1) return;
        safe->rebindActiveModuleEditors();
        safe->updateSectionStates();
        safe->resized();
        safe->refreshSharedSearchMatches();
        safe->scheduleHistorySnapshot();
    };
    actions.addHeaderTabs = [this](HeaderControlRow& row) { addMainHeaderTabs(row); };
    moduleCatalog = std::make_unique<ModuleCatalog>(std::move(actions), valueTreeState);
    addChildComponent(*moduleCatalog, 0);
    updateMainHeaderVisibility();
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

namespace
{
LocalContinuousControl* findModuleHeader(juce::Component& component)
{
    if (!component.isVisible()) return nullptr;
    if (auto* header = dynamic_cast<LocalContinuousControl*>(&component);
        header != nullptr && bool(header->getProperties().getWithDefault("moduleHeader", false)))
        return header;
    for (auto* child : component.getChildren())
        if (auto* header = findModuleHeader(*child)) return header;
    return nullptr;
}
}

void AvaAudioProcessorEditor::dragModule(size_t range, int uid, const juce::MouseEvent& event, bool released)
{
    const auto viewPoint = filterViewport.getLocalPoint(event.eventComponent, event.getPosition());
    const auto gap = getUiGap(*this);
    if (!released) filterViewport.autoScroll(viewPoint.x, viewPoint.y, 3 * gap, gap);

    const auto point = instanceContent.getLocalPoint(event.eventComponent, event.getPosition());
    int target = -1;
    for (const auto& [blockUid, block] : moduleBlocks)
        if (block != nullptr && blockUid != uid && filterViewport.getLocalBounds().contains(viewPoint)
            && instanceContent.getLocalArea(block, block->getLocalBounds()).contains(point))
            target = blockUid;

    for (const auto& [blockUid, block] : moduleBlocks)
        if (block != nullptr)
        {
            const bool highlighted = !released && blockUid == target;
            // A folded module is its own name tile; an open one has a header.
            if (auto* tile = dynamic_cast<BoxTextButton*>(block.getComponent()))
                tile->setDragTargetHighlighted(highlighted);
            else if (auto* header = findModuleHeader(*block))
                header->setDropHighlighted(highlighted);
        }

    if (!released || target == -1) return;
    // The move relayouts the tile being dragged, so it runs after mouseUp returns.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), range, uid, target]
        { if (safe != nullptr) safe->moveModuleTo(range, uid, target); });
}

void AvaAudioProcessorEditor::moveModuleTo(size_t range, int uid, int targetUid)
{
    std::vector<int> order;
    for (const auto& slot : audioProcessor.getModuleStackForRange(range)) order.push_back(slot.uid);
    const auto from = std::find(order.begin(), order.end(), uid);
    const auto to = std::find(order.begin(), order.end(), targetUid);
    if (from == order.end() || to == order.end()) return;
    const auto fromIndex = int(from - order.begin()), toIndex = int(to - order.begin());
    if (!ava::pinned_routing::moveToIndex(order, fromIndex, toIndex)) return;
    if (!audioProcessor.moveModuleSlots(range, order)) return;
    resized();
    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::removeModule(size_t range, int uid)
{
    const auto stack = audioProcessor.getModuleStackForRange(range);
    const auto* slot = ava::module_stack::find(stack, uid);
    if (slot == nullptr || !slot->shown) return;
    const auto created = slot->created;
    if (!audioProcessor.deleteModuleSlot(range, uid)) return;
    if (isModuleCollapsed(range, uid, created)) setModuleCollapsed(range, uid, created, false);
    rebindActiveModuleEditors();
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
