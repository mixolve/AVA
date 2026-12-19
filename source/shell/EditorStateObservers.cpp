#include "EqlCopyEditor.h"
#include "Editor.h"
#include "EditorPreferences.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"
#include "FilterSection.h"
#include "PresetSection.h"
#include "EditorSetup.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dyn/Processor.h"
#include "../modules/ana/Processor.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/RangeBank.h"

void AvaAudioProcessorEditor::parameterChanged(const juce::String& parameterID, float)
{
    if (parameterID == AvaAudioProcessor::paramCrossoverActiveSplitCountId)
        scheduleModuleControlsRefresh(true);
    else if (parameterID.endsWith(".hidden"))
        scheduleModuleControlsRefresh(false);
    else if (parameterID.endsWith("_domain") || parameterID.endsWith("_mode"))
        scheduleModuleControlsRefresh(true);
    else if (parameterID.startsWith("filter-") && parameterID.endsWith("_phase"))
        scheduleModuleControlsRefresh(false);

    // Root APVTS parameters are exposed to the DAW (including host slots).
    // Their automation already creates a host Undo entry. Child-module
    // parameters remain chunk-only and still need state notifications.
    const bool hostParameter = !audioProcessor.isRoutingInstance()
        && valueTreeState.getParameter(parameterID) != nullptr;
    scheduleHistorySnapshot(!hostParameter);
}

void AvaAudioProcessorEditor::scheduleModuleControlsRefresh(const bool rebind)
{
    if (rebind)
        moduleControlsRebindPending.store(true, std::memory_order_release);
    if (moduleControlsRefreshPending.exchange(true, std::memory_order_acq_rel))
        return;

    const auto scheduled = juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            if (safe == nullptr || ! safe->moduleControlsRefreshPending.exchange(false, std::memory_order_acq_rel))
                return;
            if (safe->moduleControlsRebindPending.exchange(false, std::memory_order_acq_rel))
            {
                safe->rebindActiveModuleEditors();
                safe->restoreFilterDisplayOrderFromValueTree();
            }
            safe->updateSectionStates();
            safe->resized();
            safe->refreshSharedSearchMatches();
        });
    if (! scheduled)
        moduleControlsRefreshPending.store(false, std::memory_order_release);
}

void AvaAudioProcessorEditor::resyncEditorFromProcessorState()
{
    const juce::ScopedValueSetter<bool> restoreGuard(restoringEditorUiState, true);
    const auto restoredInstance = static_cast<int>(valueTreeState.state.getProperty(shell_editor_ui::key("active_instance"), 0));
    if (getNavigationHost() == this)
    {
        const auto expandedHeight = expandedHeightForRows(shell_editor_ui::editorRows(getWindowGeometryState()));
        applyDockWindowSize(getEditorWidth(*this),
            isDockOnly() ? getMinimumEditorHeight() : expandedHeight);
    }
    restoreEditorStateFromValueTree();
    refreshQuickAccessControls();
    refreshModuleStateListeners();
    updateSectionStates();
    resized();
    if (coloursPanel != nullptr && coloursPanel->isVisible()) coloursPanel->resized();
    repaint();
    if (routingInstanceId == 0)
    {
        if (restoredInstance != activeInstanceId || (activeInstanceProcessor != nullptr
            && audioProcessor.getRoutingInstanceHandle(restoredInstance) != activeInstanceProcessor))
        {
            closeRoutingInstance();
            openRoutingInstance(restoredInstance);
        }
        else if (activeInstanceEditor != nullptr)
            activeInstanceEditor->resyncEditorFromProcessorState();
    }
}

void AvaAudioProcessorEditor::scheduleProcessorStateResync()
{
    if (processorStateResyncPending.exchange(true))
        return;

    const auto scheduled = juce::MessageManager::callAsync(
        [safeEditor = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            if (safeEditor == nullptr || ! safeEditor->processorStateResyncPending.exchange(false))
                return;

            safeEditor->resyncEditorFromProcessorState();
        });

    if (! scheduled)
        processorStateResyncPending.store(false);
}

void AvaAudioProcessorEditor::valueTreePropertyChanged(juce::ValueTree& treeWhosePropertyHasChanged,
                                                       const juce::Identifier& property)
{
    // Actual value edits arrive through parameterChanged. APVTS flushing its
    // PARAM nodes during serialization must not create another undo snapshot.
    if (treeWhosePropertyHasChanged.hasType("PARAM")) return;
    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property == juce::Identifier(AvaAudioProcessor::activeModuleStateKey)
        && ! suppressProcessorStateResync)
        scheduleProcessorStateResync();

    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property == juce::Identifier(AvaAudioProcessor::getEditorFilterDisplayOrderStateKey(
            audioProcessor.getSelectedCrossoverRange())) && !suppressProcessorStateResync)
        scheduleModuleControlsRefresh(true);

    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property == shell_editor_ui::key("active_instance") && routingInstanceId == 0
        && int(treeWhosePropertyHasChanged.getProperty(property, 0)) != activeInstanceId
        && !suppressProcessorStateResync)
        scheduleProcessorStateResync();

    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property == shell_editor_ui::controlTextureSeedKey)
        scheduleProcessorStateResync();

    if (property == juce::Identifier(EqlModuleProcessor::filterPresetSelectedStateKey))
        scheduleModuleControlsRefresh(true);

    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property.toString().startsWith("ava.block_hidden.band-"))
        scheduleModuleControlsRefresh(false);

    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property.toString().startsWith("ava.host_slot."))
    {
        refreshHostSlotButtons();
        if (activeInstanceEditor != nullptr) activeInstanceEditor->refreshHostSlotButtons();
    }
    if (treeWhosePropertyHasChanged == valueTreeState.state
        && property == shell_editor_ui::key("control_help_enabled"))
    {
        // Reflect help mode in the embedded ? indicator even after a state
        // restore or a change initiated outside the button itself.
        if (pinnedVerticalScrollControl != nullptr)
            for (auto* child : pinnedVerticalScrollControl->getChildren())
                if (child->getComponentID() == "vertical-scroll-help-toggle") child->repaint();
        updateControlHelp();
    }
    // Zoom and dock layout are presentation settings, not DAW undo events.
    if (property == shell_editor_ui::key("dock_count") || property == shell_editor_ui::key("dock_hidden")
        || property == module_colours::stateKey)
    {
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            if (safe == nullptr) return;
            safe->resized();
            safe->repaint();
            if (auto* visible = safe->getVisibleEditor(); visible != safe.getComponent())
            {
                visible->resized();
                visible->repaint();
            }
            if (safe->getNavigationHost() != safe.getComponent() &&
                safe->getNavigationHost()->getDisplayedUnitView() == safe->getUnitView())
                safe->getNavigationHost()->resized();
        });
    }
    if (!isEditorViewProperty(property)) scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::valueTreeRedirected(juce::ValueTree& treeWhichHasBeenChanged)
{
    if (treeWhichHasBeenChanged == valueTreeState.state && ! suppressProcessorStateResync)
        scheduleProcessorStateResync();

    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::registerParameterListeners()
{
    for (const auto parameterState : valueTreeState.state)
    {
        const auto parameterId = parameterState.getProperty("id").toString();

        if (parameterId.isNotEmpty())
            valueTreeState.addParameterListener(parameterId, this);
    }

    if (! shellStateListenerRegistered)
    {
        valueTreeState.state.addListener(this);
        shellStateListenerRegistered = true;
    }

    refreshModuleStateListeners();
}

void AvaAudioProcessorEditor::registerObservedModuleParameterListeners(juce::AudioProcessorValueTreeState& moduleValueTreeState)
{
    auto observedListeners = ObservedModuleParameterListeners {};
    observedListeners.valueTreeState = &moduleValueTreeState;
    observedListeners.parameterIds.reserve(static_cast<size_t>(moduleValueTreeState.state.getNumChildren()));

    for (const auto parameterState : moduleValueTreeState.state)
    {
        const auto parameterId = parameterState.getProperty("id").toString();

        if (parameterId.isEmpty())
            continue;

        moduleValueTreeState.addParameterListener(parameterId, this);
        observedListeners.parameterIds.push_back(parameterId);
    }

    observedModuleParameterListeners.push_back(std::move(observedListeners));
}

void AvaAudioProcessorEditor::unregisterParameterListeners()
{
    for (const auto parameterState : valueTreeState.state)
    {
        const auto parameterId = parameterState.getProperty("id").toString();

        if (parameterId.isNotEmpty())
            valueTreeState.removeParameterListener(parameterId, this);
    }

    if (shellStateListenerRegistered)
    {
        valueTreeState.state.removeListener(this);
        shellStateListenerRegistered = false;
    }

    clearModuleStateListeners();
}

void AvaAudioProcessorEditor::refreshModuleStateListeners()
{
    clearModuleStateListeners();

    const auto observeModule = [this](auto* processor) {
        if (processor == nullptr) return;
        auto& state = processor->getValueTreeState();
        registerObservedModuleParameterListeners(state);
        auto tree = state.state;
        tree.addListener(this);
        observedModuleStates.push_back(tree);
    };
    observeModule(audioProcessor.getBlockChainProcessor());
    observeModule(audioProcessor.getDynModuleProcessor());
    if (auto* bank = audioProcessor.getEqlProcessorBank())
        for (size_t band = 0; band < bank->getCreatedRangeCount(); ++band) observeModule(bank->getProcessor(band));

    for (size_t band = 0; band < ava::crossover::BufferRouter::numRanges; ++band)
        for (const auto& slot : audioProcessor.getModuleStackForRange(band))
            if (slot.type == module_order::ana)
                if (auto processor = audioProcessor.getAnaProcessor(band, slot.uid))
                {
                    auto& state = processor->getValueTreeState();
                    registerObservedModuleParameterListeners(state);
                    state.state.addListener(this);
                    observedAnaProcessors.push_back(std::move(processor));
                }

    // A copy has its own APVTS. The original three listeners do not observe
    // changes to the added instances, so ALL can retain stale controls even
    // when the MODULES stack is already updated.
    for (const auto& slot : audioProcessor.getModuleStackForRange(audioProcessor.getSelectedCrossoverRange()))
    {
        if (slot.uid < ava::module_stack::originalCount)
            continue;
        if (auto* chain = audioProcessor.getCopiedBlockChainProcessor(slot.uid))
            observeModule(chain);
        if (auto* dyn = audioProcessor.getCopiedDynProcessor(slot.uid))
            observeModule(dyn);
        if (slot.type == module_order::eql)
            observeModule(audioProcessor.getCopiedEqlProcessor(slot.uid,
                audioProcessor.getSelectedCrossoverRange()));
    }
}

void AvaAudioProcessorEditor::clearModuleStateListeners()
{
    for (auto& observedListeners : observedModuleParameterListeners)
    {
        if (observedListeners.valueTreeState == nullptr)
            continue;

        for (const auto& parameterId : observedListeners.parameterIds)
            observedListeners.valueTreeState->removeParameterListener(parameterId, this);
    }

    observedModuleParameterListeners.clear();

    for (auto& state : observedModuleStates)
        if (state.isValid())
            state.removeListener(this);

    observedModuleStates.clear();
    for (const auto& processor : observedAnaProcessors)
        processor->getValueTreeState().state.removeListener(this);
    observedAnaProcessors.clear();
}

void AvaAudioProcessorEditor::detachModuleEditorBindings()
{
    dismissTextPrompt();
    // DOCK mirrors can hold attachments into the same module processors.
    quickAccessContent.removeAllChildren();
    quickAccessItems.clear();
    quickAccessOrderCache.clear();
    clearModuleStateListeners();
    boundEqlState = nullptr;
    // Existing copied editors can still hold parameter attachments to the
    // previous processors. Destroy them before state restore replaces copies.
    copiedModuleEditors.clear();
    detachAnaSnapshotsPage(anaSnapshotsPanel.getComponent());
    anaModuleEditors.clear();
    eqlCopyEditors.clear();

    for (auto& section : filterSections)
        if (section != nullptr)
            section->detach();

    shell_setup_support::removeOwnedChild(*this, blockChainModuleEditor);
    shell_setup_support::removeOwnedChild(*this, dynModuleEditor);
}
