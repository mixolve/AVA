#pragma once

#include "Processor.h"

// A unit preset is the saved state of the whole unit: one XML file per preset.
namespace ava::unit_presets
{
inline constexpr auto noneName = "NONE";

juce::StringArray names(); // NONE first, then the saved presets
bool save(const juce::String& name, AvaAudioProcessor& unit);
juce::MemoryBlock load(const juce::String& name);
bool rename(const juce::String& from, const juce::String& to);
bool remove(const juce::String& name);
juce::String defaultName(); // NONE when new plugin instances start empty
bool setDefaultName(const juce::String& name);
void applyDefault(AvaAudioProcessor& unit);
}
