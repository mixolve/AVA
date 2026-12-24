#include "Editor.h"
#include "PresetSection.h"
#include "ValueEditor.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "EditorSetup.h"
#include "ChoiceControl.h"
#include "EqlEditor.h"
#include "EditorPreferences.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/shared/BlockParameters.h"
#include "../crossover/ParameterIds.h"
#include "../crossover/ModuleBindings.h"
#include "../modules/dyn/Processor.h"
#include "../routing/Panel.h"
#include "ParameterControl.h"
#include "TextControl.h"
#include <map>

void AvaAudioProcessorEditor::performHistoryStep(const HistoryAction action)
{
    if (audioProcessor.isRoutingInstance()) {
        if (auto* editor = getUnitView())
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(editor), action] {
                if (safe != nullptr) safe->performHistoryStep(action);
            });
        return;
    }
    commitPendingHistorySnapshot(true);

    auto& sourceHistory = action == HistoryAction::undo ? undoHistory : redoHistory;
    auto& destinationHistory = action == HistoryAction::undo ? redoHistory : undoHistory;

    if (sourceHistory.empty())
        return;

    const auto entry = sourceHistory.back();
    sourceHistory.pop_back();

    auto currentSnapshot = committedHistorySnapshot;
    if (entry.restoresPresetName) // the committed one may still have an earlier name
        audioProcessor.getStateInformationForABCompareSnapshot(currentSnapshot);
    if (applyHistorySnapshot(entry.snapshot, entry.restoresFilterPlaces))
    {
        destinationHistory.push_back({ currentSnapshot, entry.restoresFilterPlaces, entry.restoresPresetName });
        if (entry.restoresPresetName) restoreUnitPresetName(entry.snapshot);
    }
    else
        sourceHistory.push_back(entry);

    updateUndoRedoButtons();
}

void AvaAudioProcessorEditor::restoreEditorStateFromValueTree()
{
    cancelHostSlotMove();
    const juce::ScopedValueSetter<bool> restoreGuard(restoringEditorUiState, true);

    refreshHostSlotButtons();
    rebindModuleEditors();
    restoreEqlOrders();
    restoreEditorUiState();
}

void AvaAudioProcessorEditor::restoreEqlOrders()
{
    for (auto& [uid, editor] : eqlEditors) editor->restoreOrder();
}

bool AvaAudioProcessorEditor::canStoreEditorUiState() const noexcept
{
    // Applying a snapshot can queue layouts before its own final resync.
    // Those layouts still describe the old window and must not overwrite it.
    return !restoringEditorUiState && !processorStateResyncPending.load()
        && !audioProcessor.isRestoringState()
        && !audioProcessor.getRoutingOwner().isRestoringState();
}

void AvaAudioProcessorEditor::storeEditorUiState()
{
    if (!canStoreEditorUiState() || observedSelectedBand != audioProcessor.getSelectedCrossoverRange()) return;
    auto& state = valueTreeState.state;
    const auto put = [&state](const char* name, juce::var value) { state.setProperty(shell_editor_ui::key(name), value, nullptr); };
    put("about.expanded", unitPage == UnitPage::about);

    // Layout can temporarily clamp the viewport to zero while the page is
    // rebuilt; only a real scroll should replace the persisted position.
    if (!layingOutEditor)
        put("scroll.eql", filterViewport.getViewPositionY());
    for (auto& [uid, editor] : eqlEditors) editor->storeSelection();
}

void AvaAudioProcessorEditor::restoreEditorUiState()
{
    const juce::ScopedValueSetter<bool> restoreGuard(restoringEditorUiState, true);
    const auto& state = valueTreeState.state;
    const auto get = [&state](const char* name, juce::var fallback) { return state.getProperty(shell_editor_ui::key(name), fallback); };
    if (unitPage == UnitPage::main || unitPage == UnitPage::about)
        unitPage = bool(get("about.expanded", false)) ? UnitPage::about : UnitPage::main;
    if (routingPanel != nullptr) routingPanel->restoreUiState();

    for (auto& [uid, editor] : eqlEditors) editor->restoreSelection();
    updateSectionStates();
    resized();
    filterViewport.setViewPosition(0, static_cast<int>(get("scroll.eql", 0)));

}
