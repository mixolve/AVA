#include "UnitPresets.h"

#include "Editor.h"
#include "EditorPreferences.h"
#include "EditorStateSchema.h"
#include "PresetSection.h"

#include <set>

namespace ava::unit_presets
{
namespace
{
constexpr auto presetStorageFolder = "AVA";

juce::File defaultDirectory()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(presetStorageFolder);
}

juce::File prepared(const juce::File& dir)
{
    dir.createDirectory();
    return dir;
}

juce::File fileFor(const juce::File& dir, const juce::String& name)
{
    return prepared(dir).getChildFile(juce::File::createLegalFileName(name.trim()).trim() + ".xml");
}

juce::File defaultFile(const juce::File& dir) { return prepared(dir).getChildFile("default.txt"); }
}

namespace
{
juce::MemoryBlock factorySnapshot;
juce::CriticalSection factoryLock;
}

juce::MemoryBlock factoryState()
{
    const juce::ScopedLock lock(factoryLock);
    return factorySnapshot;
}

namespace
{
// NONE is a real, empty preset: the state of a new unit. It is always in the folder.
void ensureNone(const juce::File& dir)
{
    const auto file = fileFor(dir, noneName);
    // Once per process the file is rewritten, so an edited copy is put right.
    static std::set<juce::String> verified;
    if (file.existsAsFile() && verified.count(file.getFullPathName()) > 0) return;
    const auto state = factoryState();
    if (state.isEmpty()) return;
    verified.insert(file.getFullPathName());
    if (const auto xml = AvaAudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize())))
        xml->writeTo(file);
}
}

void rememberFactoryState(AvaAudioProcessor& unit)
{
    {
        const juce::ScopedLock lock(factoryLock);
        if (factorySnapshot.getSize() == 0) unit.getStateInformationForABCompareSnapshot(factorySnapshot);
    }
    ensureNone(defaultDirectory());
}

juce::File folderOf(AvaAudioProcessor& unit)
{
    const auto chosen = unit.getValueTreeState().state.getProperty(shell_editor_ui::key(folderKey)).toString();
    return chosen.isNotEmpty() && juce::File(chosen).isDirectory() ? juce::File(chosen) : defaultDirectory();
}

void setFolderOf(AvaAudioProcessor& unit, const juce::File& dir)
{
    unit.getValueTreeState().state.setProperty(shell_editor_ui::key(folderKey),
        dir == defaultDirectory() ? juce::String() : dir.getFullPathName(), nullptr);
}

juce::StringArray names(const juce::File& dir)
{
    ensureNone(dir);
    juce::StringArray result;
    for (const auto& file : prepared(dir).findChildFiles(juce::File::findFiles, false, "*.xml"))
        if (!file.getFileNameWithoutExtension().equalsIgnoreCase(noneName))
            result.add(file.getFileNameWithoutExtension());
    result.sortNatural();
    result.insert(0, noneName);
    return result;
}

bool save(const juce::File& dir, const juce::String& name, AvaAudioProcessor& unit)
{
    if (name.trim().isEmpty() || name.trim().equalsIgnoreCase(noneName)) return false;
    juce::MemoryBlock state;
    unit.getStateInformationForABCompareSnapshot(state);
    const auto xml = AvaAudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
    return xml != nullptr && xml->writeTo(fileFor(dir, name));
}

juce::MemoryBlock load(const juce::File& dir, const juce::String& name)
{
    juce::MemoryBlock result;
    const auto file = fileFor(dir, name);
    if (file.existsAsFile())
        if (const auto xml = juce::parseXML(file))
            AvaAudioProcessor::copyXmlToBinary(*xml, result);
    return result;
}

bool rename(const juce::File& dir, const juce::String& from, const juce::String& to)
{
    const auto source = fileFor(dir, from), target = fileFor(dir, to);
    if (to.trim().isEmpty() || to.trim().equalsIgnoreCase(noneName) || from.trim().equalsIgnoreCase(noneName)
        || !source.existsAsFile()) return false;
    if (source != target && target.existsAsFile()) return false;
    const bool wasDefault = defaultName(dir).equalsIgnoreCase(from);
    if (!source.moveFileTo(target)) return false;
    if (wasDefault) setDefaultName(dir, to);
    return true;
}

bool remove(const juce::File& dir, const juce::String& name)
{
    if (name.trim().equalsIgnoreCase(noneName)) return false;
    if (defaultName(dir).equalsIgnoreCase(name)) setDefaultName(dir, noneName);
    return fileFor(dir, name).deleteFile();
}

juce::String defaultName(const juce::File& dir)
{
    const auto name = defaultFile(dir).loadFileAsString().trim();
    return name.isNotEmpty() && fileFor(dir, name).existsAsFile() ? name : juce::String(noneName);
}

bool setDefaultName(const juce::File& dir, const juce::String& name) { return defaultFile(dir).replaceWithText(name.trim()); }

void applyDefault(AvaAudioProcessor& unit)
{
    const auto dir = defaultDirectory();
    const auto name = defaultName(dir);
    if (name.equalsIgnoreCase(noneName)) return;
    const auto state = load(dir, name);
    if (!state.isEmpty() && unit.applyHistoryStateInformation(state.getData(), int(state.getSize())))
    {
        setFolderOf(unit, dir); // a new unit starts in the default folder, whatever the preset stored
        unit.getValueTreeState().state.setProperty(shell_editor_ui::key("unit_preset"), name, nullptr);
    }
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

void AvaAudioProcessorEditor::showPinnedTab(bool units)
{
    if (getNavigationHost() != this || pinnedRoutingDragSourceId != 0) return;
    if (units != unitNavigation) toggleUnitNavigation();
    updatePinnedSearchPosition();
    repaint();
}

void AvaAudioProcessorEditor::ensureUnitPresets()
{
    if (unitPresets != nullptr) return;
    unitPresets = std::make_unique<PresetsSection>();
    auto& tile = unitPresets->presetChoice;
    tile.getProperties().set("disableDockSelection", true);
    tile.getProperties().set("controlHelp", "Loads a saved state of the whole unit");
    presetContent.addAndMakeVisible(tile);

    unitPresets->addButton->onClick = [this] { storeUnitPreset(nextPresetName(ava::unit_presets::names(presetFolder()))); };
    unitPresets->saveButton->onClick = [this]
    {
        const auto name = unitPresets->getSelectedPresetName();
        storeUnitPreset(name.isEmpty() || name == ava::unit_presets::noneName
            ? nextPresetName(ava::unit_presets::names(presetFolder())) : name);
    };
    unitPresets->renameButton->onClick = [this]
    {
        const auto name = unitPresets->getSelectedPresetName();
        // The field opens over the value of the tile, which shows the name.
        ValueBoxComponent* value = nullptr;
        for (auto* child : unitPresets->presetChoice.getChildren())
            if ((value = dynamic_cast<ValueBoxComponent*>(child)) != nullptr) break;
        if (value == nullptr) return;
        showTextPrompt(name,
            [this, name](const juce::String& renamed)
            {
                if (!ava::unit_presets::rename(presetFolder(), name, renamed)) return false;
                setUnitPresetName(renamed.trim());
                return true;
            },
            getLocalArea(value, value->getLocalBounds()), {}, {}, true, nullptr, {}, {}, {}, value);
    };
    unitPresets->defaultButton->onClick = [this]
    {
        ava::unit_presets::setDefaultName(presetFolder(), unitPresets->getSelectedPresetName());
        refreshUnitPresetList();
    };
    unitPresets->folderButton->onClick = [this]
    {
        presetFolderChooser = std::make_shared<juce::FileChooser>("Preset folder", presetFolder());
        presetFolderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)](const juce::FileChooser& chooser)
            {
                const auto chosen = chooser.getResult();
                if (safe == nullptr || !chosen.isDirectory()) return;
                ava::unit_presets::setFolderOf(safe->getDisplayedUnitView()->audioProcessor, chosen);
                safe->setUnitPresetName(ava::unit_presets::noneName);
            });
    };
    unitPresets->deleteButton->onClick = [this]
    {
        ava::unit_presets::remove(presetFolder(), unitPresets->getSelectedPresetName());
        setUnitPresetName(ava::unit_presets::noneName);
    };
    unitPresets->onPresetSelected = [this]
    {
        if (presetLoadPending) return;
        presetLoadPending = true;
        // Loading rebinds the editors, so it runs after the control's callback.
        juce::MessageManager::callAsync(
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
            { if (safe != nullptr) safe->loadChosenPreset(); });
    };
}

void AvaAudioProcessorEditor::openPresets()
{
    closeViewportPage();
    if (presetsOpen) return; // a second click keeps them open
    presetsOpen = true;
    splitsOpen = false;
    pendingModuleCell = -1;
    mainHeaderPage = MainHeaderPage::unit;
    filterViewport.setViewPosition(0, 0);
    resized();
}

void AvaAudioProcessorEditor::closePresets()
{
    presetsOpen = false;
    filterViewport.setViewPosition(0, 0);
    resized();
}

// A drag passes over many presets; only the one it ends on is loaded.
void AvaAudioProcessorEditor::loadChosenPreset()
{
    if (juce::Desktop::getInstance().getMainMouseSource().isDragging())
    {
        juce::Timer::callAfterDelay(30, [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
            { if (safe != nullptr) safe->loadChosenPreset(); });
        return;
    }
    presetLoadPending = false;
    if (unitPresets != nullptr) loadUnitPreset(unitPresets->getSelectedPresetName());
}

// The preset control: name and value, six cells wide.
int AvaAudioProcessorEditor::layoutPresets(int width)
{
    ensureUnitPresets();
    refreshUnitPresetList();
    const auto side = getSquareControlSize(*this);
    unitPresets->presetChoice.setBounds(0, 0, juce::jmin(width, 6 * side + 5 * getUiGap(*this)), tileHeightForRows(2));
    return tileHeightForRows(2);
}

juce::File AvaAudioProcessorEditor::presetFolder()
{
    return ava::unit_presets::folderOf(getDisplayedUnitView()->audioProcessor);
}

void AvaAudioProcessorEditor::refreshUnitPresetList()
{
    // A choice still being dragged is not to be overwritten.
    if (unitPresets == nullptr || presetLoadPending) return;
    const auto presetNames = ava::unit_presets::names(presetFolder());
    auto selected = getDisplayedUnitView()->audioProcessor.getValueTreeState().state
        .getProperty(shell_editor_ui::key("unit_preset")).toString();
    if (!presetNames.contains(selected, true)) selected = ava::unit_presets::noneName;
    unitPresets->setPresetNames(presetNames, selected);
    const bool saved = selected != ava::unit_presets::noneName;
    unitPresets->renameButton->setEnabled(saved);
    unitPresets->deleteButton->setEnabled(saved);
    unitPresets->defaultButton->setActive(selected.equalsIgnoreCase(ava::unit_presets::defaultName(presetFolder())));
}

void AvaAudioProcessorEditor::setUnitPresetName(const juce::String& name)
{
    auto& processor = getDisplayedUnitView()->audioProcessor;
    processor.getValueTreeState().state.setProperty(shell_editor_ui::key("unit_preset"), name, nullptr);
    processor.notifyHostOfStateChange();
    refreshUnitPresetList();
}

// UNDO and REDO of a loaded preset: the name goes back together with the sound.
void AvaAudioProcessorEditor::restoreUnitPresetName(const juce::MemoryBlock& snapshot)
{
    const auto xml = AvaAudioProcessor::getXmlFromBinary(snapshot.getData(), int(snapshot.getSize()));
    if (xml == nullptr) return;
    const auto key = shell_editor_ui::key("unit_preset");
    valueTreeState.state.setProperty(key, xml->getStringAttribute(key), nullptr);
    audioProcessor.notifyHostOfStateChange();
    getNavigationHost()->refreshUnitPresetList();
}

void AvaAudioProcessorEditor::storeUnitPreset(const juce::String& name)
{
    if (ava::unit_presets::save(presetFolder(), name, getDisplayedUnitView()->audioProcessor))
        setUnitPresetName(name);
}

void AvaAudioProcessorEditor::loadUnitPreset(const juce::String& name)
{
    auto* unit = getDisplayedUnitView();
    // NONE is the state of a new unit, not "keep what is there now".
    const auto none = name == ava::unit_presets::noneName;
    const auto dir = presetFolder();
    auto state = ava::unit_presets::load(dir, name);
    if (none && state.isEmpty()) state = ava::unit_presets::factoryState();
    if (none && state.isEmpty())
    {
        setUnitPresetName(name);
        return;
    }
    unit->commitPendingHistorySnapshot(true);
    juce::MemoryBlock previous; // taken now: moved filters and a new preset name are not edits of their own
    unit->audioProcessor.getStateInformationForABCompareSnapshot(previous);
    if (!unit->applyHistorySnapshot(state, true)) return;
    // Loading is one UNDO step, unless the preset is what is already there.
    const bool placesDiffer = filterPlacesDiffer(previous, unit->committedHistorySnapshot);
    if (placesDiffer || !historySnapshotsMatchIgnoringViews(previous, unit->committedHistorySnapshot))
    {
        unit->addUndoStep({ previous, placesDiffer, true });
        unit->redoHistory.clear();
        unit->updateUndoRedoButtons();
    }
    ava::unit_presets::setFolderOf(unit->audioProcessor, dir); // the folder belongs to the unit, not to the preset
    setUnitPresetName(name);
    unit->scheduleHistorySnapshot();
    resized();
}
