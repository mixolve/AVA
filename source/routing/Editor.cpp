#include "../shell/Editor.h"
#include "../shell/Controls.h"
#include "../shell/ChoiceControl.h"
#include "../shell/EditorStateSchema.h"

void AvaAudioProcessorEditor::setReturnToRoutingAction(std::function<void()> action)
{
    returnToRoutingAction = std::move(action);
}

void AvaAudioProcessorEditor::openRoutingInstance(const int instanceId)
{
    if (audioProcessor.isRoutingInstance())
        return;

    if (activeInstanceId == instanceId && activeInstanceEditor != nullptr)
        return;

    auto instance = audioProcessor.getRoutingInstanceHandle(instanceId);
    if (instance == nullptr)
        return;

    auto replacement = std::make_unique<AvaAudioProcessorEditor>(*instance, instanceId, this);
    replacement->setReturnToRoutingAction(
        [safeEditor = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            juce::MessageManager::callAsync([safeEditor]
            {
                if (safeEditor != nullptr)
                    safeEditor->closeRoutingInstance();
            });
        });

    addChildComponent(*replacement);
    replacement->setBounds(getLocalBounds());

    auto previousEditor = std::move(activeInstanceEditor);
    auto previousProcessor = std::move(activeInstanceProcessor);
    activeInstanceProcessor = std::move(instance);
    activeInstanceId = instanceId;
    activeInstanceEditor = std::move(replacement);
    if (canStoreEditorUiState())
        valueTreeState.state.setProperty(shell_editor_ui::key("active_instance"), activeInstanceId, nullptr);

    if (previousEditor != nullptr)
        previousEditor->setVisible(false);
    activeInstanceEditor->setVisible(true);
    activeInstanceEditor->toFront(false);

    previousEditor.reset();
    previousProcessor.reset();
    updateSectionStates();
    resized();
    if (getNavigationHost()->getDisplayedUnitView() == this) getNavigationHost()->refreshNavigationView();
}

void AvaAudioProcessorEditor::closeRoutingInstance()
{
    activeInstanceEditor.reset();
    activeInstanceProcessor.reset();
    activeInstanceId = 0;
    if (canStoreEditorUiState())
        valueTreeState.state.setProperty(shell_editor_ui::key("active_instance"), 0, nullptr);
    updateSectionStates();
    resized();
    if (getNavigationHost()->getDisplayedUnitView() == this) getNavigationHost()->refreshNavigationView();
}
