#pragma once

#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"

struct AvaAudioProcessorEditor::PresetsSection
{
    explicit PresetsSection(const juce::String& identityPrefix);

    juce::String getSelectedPresetName() const;
    void setPresetNames(const juce::StringArray& names, const juce::String& preferredSelection);

    LocalChoiceControl presetChoice { "PRESETS", juce::StringArray { "DEFAULT" }, 0 };
    InternalControlButton* addButton = nullptr;
    InternalControlButton* saveButton = nullptr;
    InternalControlButton* renameButton = nullptr;
    InternalControlButton* defaultButton = nullptr;
    InternalControlButton* deleteButton = nullptr;
    InternalControlButton* folderButton = nullptr;
    bool ignorePresetCallbacks = false;
    juce::StringArray presetNames;
    juce::String selectedPresetName;
    std::function<void()> onPresetSelected;
};
