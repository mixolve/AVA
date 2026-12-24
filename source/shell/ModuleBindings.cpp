#include "Editor.h"
#include "../crossover/ModuleBindings.h"
#include "../crossover/ParameterIds.h"
#include "../modules/dyn/Processor.h"
#include "EqlEditor.h"
#include "EditorSetup.h"
#include "ModuleOrder.h"
#include <set>

void AvaAudioProcessorEditor::rebindModuleEditors()
{
    using namespace crossover_configs;
    dockContent.removeAllChildren();
    dockItems.clear();
    dockOrderCache.clear();

    if (crossoverEditor == nullptr)
    {
        auto config = makeCrossoverConfig(audioProcessor);
        config.onSplitsRequested = [this] { toggleSplits(); };
        config.onPageChanged = [this]
        {
            storeEditorUiState();

            if (const auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get()))
                audioProcessor.setSelectedCrossoverRange(editor->getVisibleCrossoverRange());

            rebindModuleEditors();
            restoreEditorUiState();
            refreshHostSlotButtons();
            updateSectionStates();
            resized();
            refreshSharedSearchMatches();
        };
        crossoverEditor = std::make_unique<CrossoverModuleComponent>(std::move(config));
        addAndMakeVisible(*crossoverEditor);
    }

    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get()))
    {
        editor->refreshExternalState();
        // All windows of a UNIT edit the same selected band. A second view
        // must follow the processor instead of publishing its stale selection.
        const auto visibleRange = audioProcessor.getSelectedCrossoverRange();
        if (editor->getVisibleCrossoverRange() != visibleRange)
            editor->setExternalCrossoverRange(visibleRange);
    }

    auto rebindCrossoverEditor = [this] (const bool moduleLoaded,
                                         auto* processor,
                                         std::unique_ptr<juce::Component>& editor,
                                         auto makeConfig)
    {
        if (! moduleLoaded)
        {
            shell_setup_support::removeOwnedChild(*this, editor);
            return;
        }

        if (processor == nullptr)
            return;

        auto config = makeConfig(*processor);
        auto* currentEditor = dynamic_cast<CrossoverModuleComponent*>(editor.get());

        if (currentEditor == nullptr || currentEditor->getProcessorIdentity() != config.processorIdentity)
        {
            shell_setup_support::removeOwnedChild(*this, editor);
            editor = std::make_unique<CrossoverModuleComponent>(std::move(config));
            addAndMakeVisible(*editor);
        }
        else
        {
            currentEditor->refreshExternalState();
        }

        if (auto* crossoverModuleEditor = dynamic_cast<CrossoverModuleComponent*>(editor.get()))
        {
            const auto* crossover = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get());
            crossoverModuleEditor->setExternalCrossoverRange(crossover != nullptr ? crossover->getVisibleCrossoverRange() : 0);
        }

        const auto* crossover = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get());
        editor->setVisible(moduleLoaded && !hasUnitPage()
            && crossover != nullptr);
    };

    refreshModuleStateListeners();

    syncEqlEditors();
    rebindCrossoverEditor(audioProcessor.getBlockChainProcessor() != nullptr,
                          audioProcessor.getBlockChainProcessor(),
                          blockChainModuleEditor,
                          [] (auto& processor) { return makeBlockChainCrossoverConfig(processor); });
    rebindCrossoverEditor(audioProcessor.getDynModuleProcessor() != nullptr,
                          audioProcessor.getDynModuleProcessor(),
                          dynModuleEditor,
                          [this] (auto& processor) { return makeDynCrossoverConfig(processor, *this, audioProcessor.getSelectedCrossoverRange()); });
    refreshHostSlotButtons();
    observedEditorModelRevision = audioProcessor.getEditorModelRevision();
    observedSelectedBand = audioProcessor.getSelectedCrossoverRange();
}

// The band's own EQL and the added ones share one page class. A page edits the
// same module in every band: it is rebound, not rebuilt, when the band changes.
void AvaAudioProcessorEditor::syncEqlEditors()
{
    const auto band = audioProcessor.getSelectedCrossoverRange();
    std::set<int> required;
    for (const auto& slot : audioProcessor.getModuleStackForRange(band))
    {
        if (slot.type != module_order::eql || !slot.shown) continue;
        auto* processor = slot.uid < ava::module_stack::originalCount
            ? audioProcessor.getEqlModuleProcessor() : audioProcessor.getCopiedEqlProcessor(slot.uid, band);
        if (processor == nullptr) continue;
        required.insert(slot.uid);
        auto& editor = eqlEditors[slot.uid];
        if (editor == nullptr)
        {
            editor = std::make_unique<EqlEditor>(*this, slot.uid);
            instanceContent.addAndMakeVisible(*editor);
        }
        editor->bind(*processor, band);
    }
    std::erase_if(eqlEditors, [&](const auto& entry) { return !required.contains(entry.first); });
}
