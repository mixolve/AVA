#include "UnitPresets.h"

#include "Editor.h"
#include "EditorStateSchema.h"
#include "PresetSection.h"
#include "../modules/eql/PresetStorage.h"

namespace ava::unit_presets
{
namespace
{
juce::File directory()
{
    auto result = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                      .getChildFile(presetStorageVendorFolder)
                      .getChildFile(presetStorageProductFolder)
                      .getChildFile("unit")
                      .getChildFile(presetStorageRootFolder);
    result.createDirectory();
    return result;
}

juce::File fileFor(const juce::String& name)
{
    return directory().getChildFile(juce::File::createLegalFileName(name.trim()).trim() + ".xml");
}

juce::File defaultFile() { return directory().getChildFile("default.txt"); }
}

juce::StringArray names()
{
    juce::StringArray result;
    for (const auto& file : directory().findChildFiles(juce::File::findFiles, false, "*.xml"))
        result.add(file.getFileNameWithoutExtension());
    result.sortNatural();
    result.insert(0, noneName);
    return result;
}

bool save(const juce::String& name, AvaAudioProcessor& unit)
{
    if (name.trim().isEmpty() || name.trim().equalsIgnoreCase(noneName)) return false;
    juce::MemoryBlock state;
    unit.getStateInformationForABCompareSnapshot(state);
    const auto xml = AvaAudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
    return xml != nullptr && xml->writeTo(fileFor(name));
}

juce::MemoryBlock load(const juce::String& name)
{
    juce::MemoryBlock result;
    const auto file = fileFor(name);
    if (file.existsAsFile())
        if (const auto xml = juce::parseXML(file))
            AvaAudioProcessor::copyXmlToBinary(*xml, result);
    return result;
}

bool rename(const juce::String& from, const juce::String& to)
{
    const auto source = fileFor(from), target = fileFor(to);
    if (to.trim().isEmpty() || to.trim().equalsIgnoreCase(noneName) || !source.existsAsFile()) return false;
    if (source != target && target.existsAsFile()) return false;
    const bool wasDefault = defaultName().equalsIgnoreCase(from);
    if (!source.moveFileTo(target)) return false;
    if (wasDefault) setDefaultName(to);
    return true;
}

bool remove(const juce::String& name)
{
    if (defaultName().equalsIgnoreCase(name)) setDefaultName(noneName);
    return fileFor(name).deleteFile();
}

juce::String defaultName()
{
    const auto name = defaultFile().loadFileAsString().trim();
    return name.isNotEmpty() && fileFor(name).existsAsFile() ? name : juce::String(noneName);
}

bool setDefaultName(const juce::String& name) { return defaultFile().replaceWithText(name.trim()); }

void applyDefault(AvaAudioProcessor& unit)
{
    const auto name = defaultName();
    if (name.equalsIgnoreCase(noneName)) return;
    const auto state = load(name);
    if (!state.isEmpty() && unit.applyHistoryStateInformation(state.getData(), int(state.getSize())))
        unit.getValueTreeState().state.setProperty(shell_editor_ui::key("unit_preset"), name, nullptr);
}
}

namespace
{
juce::String nextPresetName(const juce::StringArray& existing)
{
    int number = 1;
    while (existing.contains("PRESET " + juce::String(number), true)) ++number;
    return "PRESET " + juce::String(number);
}
}

void AvaAudioProcessorEditor::showPinnedTab(bool presets, bool units)
{
    if (getNavigationHost() != this || pinnedRoutingDragSourceId != 0) return;
    if (!presets && units != unitNavigation) toggleUnitNavigation();
    presetNavigation = presets;
    if (presets)
    {
        ensureUnitPresets();
        refreshUnitPresetList();
    }
    updatePinnedSearchPosition();
    repaint();
}

void AvaAudioProcessorEditor::ensureUnitPresets()
{
    if (unitPresets != nullptr) return;
    unitPresets = std::make_unique<PresetsSection>("unit-preset-");
    auto& tile = unitPresets->presetChoice;
    tile.getProperties().set("disableDockSelection", true);
    tile.getProperties().set("foregroundOccluder", true);
    tile.getProperties().set("controlHelp", "Loads a saved state of the whole unit");
    addChildComponent(tile);

    unitPresets->addButton->onClick = [this] { storeUnitPreset(nextPresetName(ava::unit_presets::names())); };
    unitPresets->saveButton->onClick = [this]
    {
        const auto name = unitPresets->getSelectedPresetName();
        storeUnitPreset(name.isEmpty() || name == ava::unit_presets::noneName
            ? nextPresetName(ava::unit_presets::names()) : name);
    };
    unitPresets->renameButton->onClick = [this]
    {
        const auto name = unitPresets->getSelectedPresetName();
        showTextPrompt(name,
            [this, name](const juce::String& renamed)
            {
                if (!ava::unit_presets::rename(name, renamed)) return false;
                setUnitPresetName(renamed.trim());
                return true;
            },
            getLocalArea(&unitPresets->presetChoice, unitPresets->presetChoice.getLocalBounds()), {}, {}, true);
    };
    unitPresets->defaultButton->onClick = [this]
    {
        ava::unit_presets::setDefaultName(unitPresets->getSelectedPresetName());
        refreshUnitPresetList();
    };
    unitPresets->deleteButton->onClick = [this]
    {
        ava::unit_presets::remove(unitPresets->getSelectedPresetName());
        setUnitPresetName(ava::unit_presets::noneName);
    };
    unitPresets->onPresetSelected = [this]
    {
        // Loading rebinds the editors, so it runs after the control's callback.
        juce::MessageManager::callAsync(
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this),
             name = unitPresets->getSelectedPresetName()]
            { if (safe != nullptr) safe->loadUnitPreset(name); });
    };
}

void AvaAudioProcessorEditor::refreshUnitPresetList()
{
    if (unitPresets == nullptr) return;
    const auto presetNames = ava::unit_presets::names();
    auto selected = getDisplayedUnitView()->audioProcessor.getValueTreeState().state
        .getProperty(shell_editor_ui::key("unit_preset")).toString();
    if (!presetNames.contains(selected, true)) selected = ava::unit_presets::noneName;
    unitPresets->setPresetNames(presetNames, selected);
    const bool saved = selected != ava::unit_presets::noneName;
    unitPresets->renameButton->setEnabled(saved);
    unitPresets->deleteButton->setEnabled(saved);
    unitPresets->defaultButton->setActive(selected.equalsIgnoreCase(ava::unit_presets::defaultName()));
}

void AvaAudioProcessorEditor::setUnitPresetName(const juce::String& name)
{
    auto& processor = getDisplayedUnitView()->audioProcessor;
    processor.getValueTreeState().state.setProperty(shell_editor_ui::key("unit_preset"), name, nullptr);
    processor.notifyHostOfStateChange();
    refreshUnitPresetList();
}

void AvaAudioProcessorEditor::storeUnitPreset(const juce::String& name)
{
    if (ava::unit_presets::save(name, getDisplayedUnitView()->audioProcessor))
        setUnitPresetName(name);
}

void AvaAudioProcessorEditor::loadUnitPreset(const juce::String& name)
{
    if (name == ava::unit_presets::noneName)
    {
        setUnitPresetName(name);
        return;
    }
    auto* unit = getDisplayedUnitView();
    unit->commitPendingHistorySnapshot(true);
    if (!unit->applyHistorySnapshot(ava::unit_presets::load(name))) return;
    setUnitPresetName(name);
    unit->scheduleHistorySnapshot();
    resized();
}
