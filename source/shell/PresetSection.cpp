#include "Editor.h"
#include "PresetSection.h"

AvaAudioProcessorEditor::PresetsSection::PresetsSection(const juce::String& identityPrefix)
{
    presetChoice.setBottomIndicatorsVisible(false, false);
    presetChoice.setPermanentFooterActions(true);
    presetChoice.setName("preset-list");
    presetChoice.getProperties().set("captionWeightedMenu", true);
    presetChoice.setIdleLabelVisible(true);
    // Five cells wide: the buttons stay in the third row instead of behind MENU.
    presetChoice.getProperties().set("layoutCellSpan", 5);
    presetChoice.setBottomActions({{"ADD", {}}, {"SAV", {}}, {"REN", {}}, {"DEF", {}}, {"DEL", {}}, {"FLD", {}}});

    // ParameterField owns and lays out these six standard internal buttons.
    // Keep non-owning references so both EQL editors can bind their existing actions.
    const auto bind = [this](const juce::String& label, const juce::String& identity)
    {
        for (auto* child : presetChoice.getChildren())
            if (auto* button = dynamic_cast<InternalControlButton*>(child);
                button != nullptr && button->getButtonText() == label)
            {
                button->setComponentID(identity);
                return button;
            }
        jassertfalse;
        return static_cast<InternalControlButton*>(nullptr);
    };
    addButton = bind("ADD", identityPrefix + "add");
    saveButton = bind("SAV", identityPrefix + "save");
    renameButton = bind("REN", identityPrefix + "rename");
    defaultButton = bind("DEF", identityPrefix + "default");
    deleteButton = bind("DEL", identityPrefix + "delete");
    folderButton = bind("FLD", identityPrefix + "folder");

    presetChoice.onValueChanged = [this]
    {
        if (ignorePresetCallbacks) return;
        const auto selectedIndex = presetChoice.getSelectedChoiceIndex();
        selectedPresetName = juce::isPositiveAndBelow(selectedIndex, presetNames.size())
            ? presetNames[selectedIndex] : juce::String {};
        if (onPresetSelected) onPresetSelected();
    };
}

void AvaAudioProcessorEditor::PresetsSection::beginRename()
{
    if (selectedPresetName.isEmpty() || onRenameRequested == nullptr)
        return;

    onRenameRequested(selectedPresetName);
}

juce::String AvaAudioProcessorEditor::PresetsSection::getSelectedPresetName() const
{
    return selectedPresetName;
}

void AvaAudioProcessorEditor::PresetsSection::setPresetNames(const juce::StringArray& names,
                                                             const juce::String& preferredSelection)
{
    const juce::ScopedValueSetter<bool> scopedIgnore(ignorePresetCallbacks, true);
    presetNames = names;
    juce::StringArray choices;
    for (const auto& name : names) choices.add(name.toUpperCase());
    presetChoice.setChoices(choices);
    presetChoice.setInteractionEnabled(!names.isEmpty());
    auto selectedIndex = -1;

    if (preferredSelection.isNotEmpty())
    {
        for (int index = 0; index < names.size(); ++index)
        {
            if (names[index].equalsIgnoreCase(preferredSelection))
            {
                selectedIndex = index;
                break;
            }
        }
    }

    if (selectedIndex >= 0) presetChoice.setSelectedChoiceIndex(selectedIndex, false);
    else
    {
        presetChoice.setChoices({});
        presetChoice.setInteractionEnabled(false);
    }
    selectedPresetName = juce::isPositiveAndBelow(selectedIndex, names.size())
        ? names[selectedIndex]
        : juce::String {};
}
