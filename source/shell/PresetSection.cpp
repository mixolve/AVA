#include "Editor.h"
#include "PresetSection.h"

AvaAudioProcessorEditor::PresetsSection::PresetsSection(const juce::String& identityPrefix)
{
    presetChoice.setBypassIndicatorVisible(false);
    presetChoice.setPermanentFooterActions(true);
    presetChoice.setName("preset-list");
    presetChoice.getProperties().set("captionWeightedMenu", true);
    presetChoice.setIdleLabelVisible(true);
    // Name and value on the tile; the buttons are in the menu.
    presetChoice.getProperties().set("layoutCellSpan", 6);
    presetChoice.getProperties().set("tileRows", 2);
    presetChoice.getProperties().set("menuOnlyFooter", true);
    presetChoice.setBottomActions({{"AD", {}}, {"SV", {}}, {"RN", {}}, {"DF", {}}, {"DL", {}}, {"FD", {}}});

    // ParameterField owns and lays out these six standard internal buttons.
    // Keep non-owning references so the editor can bind their actions.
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
    addButton = bind("AD", identityPrefix + "add");
    const auto describe = [](InternalControlButton* button, const char* help)
    { if (button != nullptr) button->getProperties().set("controlHelp", help); };
    saveButton = bind("SV", identityPrefix + "save");
    renameButton = bind("RN", identityPrefix + "rename");
    defaultButton = bind("DF", identityPrefix + "default");
    deleteButton = bind("DL", identityPrefix + "delete");
    folderButton = bind("FD", identityPrefix + "folder");
    describe(addButton, "Add: saves the unit as a new preset");
    describe(saveButton, "Save: overwrites the selected preset");
    describe(renameButton, "Rename the selected preset");
    describe(defaultButton, "Preset that new plugin instances start with");
    describe(deleteButton, "Delete the selected preset");
    describe(folderButton, "Set folder: where this unit reads and saves presets");

    presetChoice.onValueChanged = [this]
    {
        if (ignorePresetCallbacks) return;
        const auto selectedIndex = presetChoice.getSelectedChoiceIndex();
        selectedPresetName = juce::isPositiveAndBelow(selectedIndex, presetNames.size())
            ? presetNames[selectedIndex] : juce::String {};
        if (onPresetSelected) onPresetSelected();
    };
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
