#include "Editor.h"
#include "EditorPreferences.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/StateText.h"

#include <chrono>

void AvaAudioProcessorEditor::scheduleHistorySnapshot(const bool notifyHost)
{
    if (suppressHistorySnapshots)
        return;

    // Keep AVA's own Undo snapshots for automation, but don't tell the DAW
    // that the host-driven parameter change is also a chunk-state edit.
    if (notifyHost && !audioProcessor.isApplyingHostSlotValue())
        audioProcessor.notifyHostOfStateChange();
    pendingHistorySnapshot.store(true, std::memory_order_relaxed);
    lastHistoryChangeTimeMs.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
}

void AvaAudioProcessorEditor::commitPendingHistorySnapshot(const bool force)
{
    if (audioProcessor.isRoutingInstance()) return;
    if (!finishHistoryComparison(force)) return;
    if (! pendingHistorySnapshot.load(std::memory_order_relaxed) || suppressHistorySnapshots)
        return;

    constexpr juce::uint32 snapshotDebounceMs = 300;
    const auto now = juce::Time::getMillisecondCounter();
    const auto lastChange = lastHistoryChangeTimeMs.load(std::memory_order_relaxed);

    if (! force && now - lastChange < snapshotDebounceMs)
        return;

    auto& history = audioProcessor.getHistoryState();
    pendingHistorySnapshot.store(false, std::memory_order_relaxed);
    history.comparedRevision = audioProcessor.getStateRevision();
    audioProcessor.getStateInformationForABCompareSnapshot(history.compared);
    history.comparison = std::async(std::launch::async, [before = committedHistorySnapshot, after = history.compared]
    {
        AvaAudioProcessor::HistoryState::Comparison result;
        result.matches = historySnapshotsMatchIgnoringViews(after, before);
        result.filterPlacesDiffer = !result.matches && !before.isEmpty() && filterPlacesDiffer(before, after);
        return result;
    });
    if (force) finishHistoryComparison(true);
}

// False while the comparison still runs and is not waited for.
bool AvaAudioProcessorEditor::finishHistoryComparison(const bool wait)
{
    auto& history = audioProcessor.getHistoryState();
    if (!history.comparison.valid()) return true;
    if (!wait && history.comparison.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;

    const auto result = history.comparison.get();
    if (!result.matches)
    {
        if (! committedHistorySnapshot.isEmpty())
            addUndoStep({ committedHistorySnapshot, result.filterPlacesDiffer });
        redoHistory.clear();
    }
    committedHistorySnapshot = std::move(history.compared);
    history.compared.reset();
    history.committedRevision = history.comparedRevision;
    updateUndoRedoButtons();
    return true;
}

void AvaAudioProcessorEditor::addUndoStep(AvaAudioProcessor::HistoryState::Entry step)
{
    undoHistory.push_back(std::move(step));

    constexpr size_t maximumHistoryDepth = 128, maximumHistoryBytes = 64 * 1024 * 1024;
    size_t bytes = 0;
    for (const auto& item : undoHistory) bytes += item.getSize();
    while (undoHistory.size() > maximumHistoryDepth || (bytes > maximumHistoryBytes && undoHistory.size() > 1)) {
        bytes -= undoHistory.front().getSize();
        undoHistory.erase(undoHistory.begin());
    }
}

bool AvaAudioProcessorEditor::applyHistorySnapshot(const juce::MemoryBlock& snapshot, const bool restoreFilterPlaces)
{
    if (snapshot.isEmpty())
        return false;
    finishHistoryComparison(true);

    auto mergedStateXml = AvaAudioProcessor::getXmlFromBinary(snapshot.getData(), static_cast<int>(snapshot.getSize()));

    if (mergedStateXml == nullptr || ! mergedStateXml->hasTagName(valueTreeState.state.getType().toString()))
        return false;

    juce::MemoryBlock currentState;
    audioProcessor.getStateInformationForABCompareSnapshot(currentState);
    if (auto currentXml = AvaAudioProcessor::getXmlFromBinary(currentState.getData(), static_cast<int>(currentState.getSize())))
        preserveEditorViewState(*mergedStateXml, *currentXml, restoreFilterPlaces);
    preserveEditorWindowState(*mergedStateXml, valueTreeState.state);

    juce::MemoryBlock mergedSnapshot;
    ava::state_text::copyXmlToBinary(*mergedStateXml, mergedSnapshot);

    const auto preservedFilterScrollY = filterViewport.getViewPositionY();
    auto* bypassParameter = valueTreeState.getParameter(AvaAudioProcessor::paramGlobalBypassId);
    const auto preservedBypassValue = bypassParameter != nullptr ? bypassParameter->getValue() : 0.0f;

    const ScopedAtomicFlag suppressHistory(suppressHistorySnapshots, true);
    pendingHistorySnapshot.store(false, std::memory_order_relaxed);
    rebaseParameterLinks();

    // Restoring the owner's state reconstructs its routing processors. A child
    // editor must be destroyed *before* that happens, otherwise its parameter
    // attachments and references point to the old processor after Undo/Redo.
    const auto previouslyOpenInstance = activeInstanceId;
    if (activeInstanceEditor != nullptr)
    {
        activeInstanceEditor.reset();
        activeInstanceProcessor.reset();
        activeInstanceId = 0;
    }

    {
        // State replacement sends synchronous ValueTree callbacks before the old
        // module processor has been destroyed. Rebind only after the replacement
        // is complete, otherwise the editor can retain listeners to freed state.
        const juce::ScopedValueSetter<bool> suppressResync(suppressProcessorStateResync, true);
        detachModuleEditorBindings();

        if (! audioProcessor.applyHistoryStateInformation(mergedSnapshot.getData(),
                                                           static_cast<int>(mergedSnapshot.getSize())))
        {
            restoreEditorStateFromValueTree();
            updateSectionStates();
            resized();
            if (previouslyOpenInstance != 0)
                openRoutingInstance(previouslyOpenInstance);
            return false;
        }
    }

    if (bypassParameter != nullptr)
        bypassParameter->setValueNotifyingHost(preservedBypassValue);

    restoreEditorStateFromValueTree();

    storeEditorUiState();
    updateEditorResizeLimits();
    updateSectionStates();
    resized();

    const auto filterMaxOffset = juce::jmax(0, getActiveFilterContentHeight() - filterViewport.getHeight());
    filterViewport.setViewPosition(0, juce::jlimit(0, filterMaxOffset, preservedFilterScrollY));

    if (previouslyOpenInstance != 0)
        openRoutingInstance(previouslyOpenInstance);

    audioProcessor.getStateInformationForABCompareSnapshot(committedHistorySnapshot);
    audioProcessor.notifyHostOfStateChange();
    audioProcessor.getHistoryState().committedRevision = audioProcessor.getStateRevision();
    observedStateRevision = audioProcessor.getStateRevision();
    pendingHistorySnapshot.store(false, std::memory_order_relaxed);
    return true;
}

void AvaAudioProcessorEditor::updateUndoRedoButtons()
{
    if (historyControl != nullptr)
    {
        historyControl->setInteractionEnabled(!undoHistory.empty());
        historyControl->setActionEnabled("REDO", !redoHistory.empty());
    }

    refreshABCompareButton();
}
