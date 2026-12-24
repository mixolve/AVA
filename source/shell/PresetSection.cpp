#include "Editor.h"
#include "PresetSection.h"

AvaAudioProcessorEditor::PresetsSection::PresetsSection()
{
    presetChoice.setBypassIndicatorVisible(false);
    presetChoice.setName("preset-list");
    presetChoice.setIdleLabelVisible(true);
    // Name and value on the tile; the buttons are in the menu.
    presetChoice.getProperties().set("layoutCellSpan", 6);
    presetChoice.getProperties().set("tileRows", 2);
    presetChoice.getProperties().set("menuOnlyFooter", true);
    presetChoice.setActions({{"AD", {}, {}, "Add: saves the unit as a new preset"},
                             {"SV", {}, {}, "Save: overwrites the selected preset"},
                             {"RN", {}, {}, "Rename the selected preset"},
                             {"DF", {}, {}, "Preset that new plugin instances start with"},
                             {"DL", {}, {}, "Delete the selected preset"},
                             {"FD", {}, {}, "Set folder: where this unit reads and saves presets"}});
    // The tile owns the buttons; the editor binds their actions.
    addButton = presetChoice.getActionButton("AD");
    saveButton = presetChoice.getActionButton("SV");
    renameButton = presetChoice.getActionButton("RN");
    defaultButton = presetChoice.getActionButton("DF");
    deleteButton = presetChoice.getActionButton("DL");
    folderButton = presetChoice.getActionButton("FD");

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
