#pragma once

#include "Processor.h"

// A unit preset is the saved state of the whole unit: one XML file per preset.
namespace ava::unit_presets
{
inline constexpr auto noneName = "NONE";

// Every unit keeps its own preset folder in its state; by default it is Documents/AVA.
inline constexpr auto folderKey = "preset_folder";
juce::File folderOf(AvaAudioProcessor& unit);
void setFolderOf(AvaAudioProcessor& unit, const juce::File& dir);

juce::StringArray names(const juce::File& dir); // NONE first, then the saved presets
bool save(const juce::File& dir, const juce::String& name, AvaAudioProcessor& unit);
juce::MemoryBlock load(const juce::File& dir, const juce::String& name);
bool rename(const juce::File& dir, const juce::String& from, const juce::String& to);
bool remove(const juce::File& dir, const juce::String& name);
juce::String defaultName(const juce::File& dir); // NONE when new plugin instances start empty
bool setDefaultName(const juce::File& dir, const juce::String& name);
void applyDefault(AvaAudioProcessor& unit);
void rememberFactoryState(AvaAudioProcessor& unit); // the first new unit in the process is the reference
juce::MemoryBlock factoryState();                    // empty until a unit has been created
}
