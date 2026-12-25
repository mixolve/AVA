#pragma once
#include "SpecView.h"
#include "GraphColours.h"
#include "../../shell/AddCell.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/Editor.h"
#include <array>
#include <algorithm>
#include <utility>

namespace ava::modules::ana_module::snapshot_ui
{
// The SNAPS page: spectrum snapshots with their colour, gain and files.
class SnapshotsPanel final : public juce::Component
{
public:
    explicit SnapshotsPanel(AnaSpecView& view) : spec(view)
    {
        setName("ana-snaps-panel");
        getProperties().set("emptyEditorBackground", true);
        getProperties().set("paintRangeLocally", true);
        for (int cell = 0; cell < cellCount; ++cell) {
            freeCells[size_t(cell)] = std::make_unique<AddCell>([this](int chosen) { addSlot(chosen); refresh(); });
            freeCells[size_t(cell)]->setCell(cell, true, "Click to add a snapshot");
            addChildComponent(*freeCells[size_t(cell)]);
        }
        back.setComponentID("ana-snaps-back");
        back.getProperties().set("unitPageBack", true);
        back.getProperties().set("disableDockSelection", true); // only leaves this page
        back.onTrigger = [this] {
            if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>()) editor->closeAnaSnapshotsPage();
        };
        for (auto* field : settings()) attach(*field);
        for (auto* field : { &transferAll, &transferOne })
        {
            field->getProperties().set("pushPicksItem", true); // the second row belongs to the buttons
            field->getProperties().set("anaTile", true);
        }
        transferAll.setComponentID("ana-snaps-all");
        transferOne.setComponentID("ana-snaps-one");
        transferAll.getProperties().set("controlHelp", "Loads or saves all snapshots");
        transferAll.setTileButtons({
            { "IMP", [this] { chooseImport(true); }, {}, "Adds snapshots from files" },
            { "EXP", [this] { chooseExport(true); }, {}, "Saves every snapshot to a file" } });
        transferOne.getProperties().set("controlHelp", "Loads or saves the selected snapshot");
        transferOne.setTileButtons({
            { "IMP", [this] { chooseImport(false); }, {}, "Loads a file into the selected snapshot" },
            { "EXP", [this] { chooseExport(false); }, {}, "Saves the selected snapshot to a file" } });
        refresh();
    }
    static bool ownsTile(const juce::String& id) { return id.startsWith(tilePrefix) || id == "ana-snaps-all" || id == "ana-snaps-one"; }
    // The snapshot of a DOCK tile can be deleted, or missing in the loaded state.
    static bool tileExists(AnaSpecView& view, const juce::String& id)
    {
        if (!id.startsWith(tilePrefix)) return ownsTile(id);
        view.refreshSnapshots();
        return view.findSnapshot(idFromTile(id)) != invalid;
    }
    // Turns this page into a single DOCK tile.
    juce::Component* showOnlyTile(const juce::String& id)
    {
        if (!tileExists(spec, id)) return nullptr;
        soloTile = id;
        builtIds.clear();
        slots.clear();
        refresh();
        for (auto* field : settings()) field->setVisible(field->getComponentID() == id);
        for (auto& cell : freeCells) cell->setVisible(false);
        if (id == transferAll.getComponentID()) return &transferAll;
        if (id == transferOne.getComponentID()) return &transferOne;
        return slots.empty() ? nullptr : &slots.front()->tile;
    }
    void visibilityChanged() override { if (isVisible()) refresh(); }
    void resized() override
    {
        if (soloTile.isNotEmpty())
        {
            for (auto* child : getChildren()) child->setBounds(getLocalBounds());
            return;
        }
        back.setBounds(tileBounds(0, 0));
        transferOne.setBounds(tileBounds(columns - 2, 0));
        transferAll.setBounds(tileBounds(columns - 1, 0));
        for (int cell = 0; cell < cellCount; ++cell) freeCells[size_t(cell)]->setBounds(cellBounds(cell));
        placeTiles();
    }
    void refresh()
    {
        spec.refreshSnapshots();
        const auto count = spec.getSnapshotCount();
        const auto selected = selectedIndex();
        std::vector<int> ids;
        for (size_t i = 0; i < count; ++i) ids.push_back(spec.getSnapshotId(i));
        // The gain parameters go by the order of the snapshots.
        if (ids != builtIds) {
            builtIds = std::move(ids);
            slots.clear();
            syncGainParameters();
            for (size_t i = 0; i < count; ++i)
                if (soloTile.isEmpty() || soloTile == tileId(spec.getSnapshotId(i)))
                    slots.push_back(std::make_unique<Slot>(*this, i));
        }
        else if (seenRestores != spec.getSnapshotRestoreCount()) syncGainParameters();
        placeTiles();
        bool exportAvailable = false;
        for (size_t i = 0; i < count; ++i) exportAvailable |= spec.hasSnapshotData(i);
        for (auto& item : slots) {
            auto& slot = *item;
            const auto i = slot.index;
            slot.tile.setTitleText(spec.getSnapshotName(i));
            slot.tile.setSelectionHighlighted(i == selected);
            slot.tile.getActionButton("V")->repaint();
            slot.tile.setActionEnabled("D", count > 1);
            const auto value = spec.getSnapshotColour(i);
            for (size_t n = 0; n < ana::ui::graphColourOptions.size(); ++n)
                if (ana::ui::graphColour(int(n)) == value) { slot.colour.setSelectedChoiceIndex(int(n), false); break; }
        }
        const bool available = selected != invalid;
        transferOne.setActionEnabled("IMP", available);
        transferOne.setActionEnabled("EXP", available && spec.hasSnapshotData(selected));
        transferAll.setActionEnabled("IMP", count < size_t(cellCount));
        transferAll.setActionEnabled("EXP", exportAvailable);
    }
private:
    static constexpr size_t invalid = ana::spec::SnapshotStore::noSlot;
    static constexpr int cellCount = ana::spec::SnapshotStore::cellCount;
    static constexpr int columns = viewportControlColumns - 1; // beside the left column
    // Under the line of ALL and ONE.
    static_assert(columns * (editorRows - 1) == cellCount);
    static constexpr const char* tilePrefix = "ana-snapshot-";
    static juce::String tileId(int snapshotId) { return tilePrefix + juce::String(snapshotId); }
    static int idFromTile(const juce::String& id) { return id.fromFirstOccurrenceOf(tilePrefix, false, false).getIntValue(); }

    // One snapshot: its tile and the values the menu cell shows for it.
    struct Slot
    {
        Slot(SnapshotsPanel& panel, size_t i)
            : index(i), tile(panel.spec.getSnapshotName(i)),
              colour("COLOUR", ana::ui::graphColourNames(), ana::ui::defaultGraphColourIndex),
              gain(panel.spec.getProcessor().getParameters(), gainId(i), "GAIN", 2)
        {
            tile.getProperties().set("pushPicksItem", true);
            tile.setComponentID(tileId(panel.spec.getSnapshotId(i)));
            tile.getProperties().set("anaTile", true);
            tile.onTrigger = [&panel, i] { panel.select(i); panel.refresh(); };
            tile.setTileButtons({
                { "M", [&panel, i] { panel.spec.captureSnapshot(i); panel.refresh(); }, {},
                    "Stores the current spectrum in this snapshot" },
                { "V", [&panel, i] { panel.spec.setSnapshotVisible(i, !panel.spec.isSnapshotVisible(i)); panel.refresh(); },
                    [&panel, i] { return panel.spec.isSnapshotVisible(i); }, "Shows or hides this snapshot" },
                { "R", [&panel, i] { panel.renameSlot(i); }, {}, "Renames this snapshot" },
                { "D", [&panel, i] {
                    // Deleting rebuilds the tiles, this button included.
                    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<SnapshotsPanel>(&panel), i] {
                        if (safe) safe->deleteSlot(i);
                    });
                }, {}, "Deletes this snapshot" } });
            // A DOCK tile is moved in the dock itself.
            if (panel.soloTile.isEmpty()) tile.setDragAction([&panel, i](const juce::MouseEvent& event, bool released) { panel.dragSlot(i, event, released); },
                [&panel] { for (auto& slot : panel.slots) slot->tile.setDragTargetHighlighted(false); });
            colour.getProperties().set("controlHelp", "Colour of this snapshot");
            colour.onValueChanged = [this, &panel, i] {
                panel.spec.setSnapshotColour(i, ana::ui::graphColour(colour.getSelectedChoiceIndex()));
            };
            gain.getProperties().set("controlHelp", "Level of this snapshot, in dB");
            gain.onValueChanged = [this, &panel, i] {
                if (!panel.updatingGain) panel.spec.setSnapshotGain(i, static_cast<float>(gain.getValue()));
            };
            tile.addMenuValue(colour);
            tile.addMenuValue(gain);
            panel.attach(tile);
        }
        const size_t index;
        PushControl tile;
        LocalChoiceControl colour;
        ParameterControl gain;
    };

    static constexpr int fileMagic = 0x414e4153, fileVersion = 3, maxNameLength = 256;
    static constexpr const char* extension = ".anasnapshot";
    // The first snapshot is selected until another one is clicked.
    size_t selectedIndex() const {
        const auto found = spec.findSnapshot(spec.selectedSnapshotId);
        return found != invalid ? found : spec.getSnapshotCount() == 0 ? invalid : 0;
    }
    void select(size_t index) { spec.selectedSnapshotId = spec.getSnapshotId(index); }
    static juce::String gainId(size_t i) { return "snapshot_gain_" + juce::String(int(i + 1)); }
    juce::Rectangle<int> tileBounds(int column, int line) const {
        const int side = getSquareControlSize(*this), height = tileHeightForRows(2), gap = getUiGap(*this);
        return { column * (side + gap), line * (height + gap), side, height };
    }
    juce::Rectangle<int> cellBounds(int cell) const { return tileBounds(cell % columns, 1 + cell / columns); }
    void placeTiles() {
        if (soloTile.isNotEmpty()) { resized(); return; }
        for (auto& slot : slots) slot->tile.setBounds(cellBounds(spec.getSnapshotCell(slot->index)));
        for (int cell = 0; cell < cellCount; ++cell)
            freeCells[size_t(cell)]->setVisible(spec.findSnapshotInCell(cell) == invalid);
    }
    void dragSlot(size_t index, const juce::MouseEvent& event, bool released) {
        const auto point = getLocalPoint(nullptr, event.getScreenPosition());
        int target = -1;
        for (int cell = 0; cell < cellCount; ++cell)
            if (cellBounds(cell).contains(point)) target = cell;
        const auto over = target >= 0 ? spec.findSnapshotInCell(target) : invalid;
        for (size_t n = 0; n < slots.size(); ++n)
            slots[n]->tile.setDragTargetHighlighted(n == over && n != index && !released);
        if (released && target >= 0 && spec.moveSnapshotToCell(index, target)) { select(index); refresh(); }
    }
    void attach(ParameterField& field) {
        field.getProperties().set("tileRows", 2);
        field.getProperties().set("menuOnlyFooter", true);
        field.setBypassIndicatorVisible(false);
        addAndMakeVisible(field);
    }
    std::array<ParameterField*, 3> settings() {
        return { &back, &transferAll, &transferOne };
    }
    void deleteSlot(size_t index) {
        const auto selected = selectedIndex();
        if (spec.getSnapshotCount() <= 1 || !spec.removeSnapshotSlot(index)) return;
        // Without the selected one, the next in line is selected.
        if (selected == index) select(std::min(index, spec.getSnapshotCount() - 1));
        refresh();
    }
    void renameSlot(size_t index) {
        const auto slot = std::find_if(slots.begin(), slots.end(), [index](const auto& item) { return item->index == index; });
        if (slot == slots.end()) return;
        auto* owner = findParentComponentOfClass<AvaAudioProcessorEditor>();
        if (owner == nullptr) return;
        // Anchor the shared AVA TextPrompt to the actual name face of this
        // PushControl; the name and the buttons are left untouched.
        for (auto* child : (*slot)->tile.getChildren())
            if (auto* anchor = dynamic_cast<ValueBoxComponent*>(child)) {
                anchor->getProperties().set("editControlCaption", true);
                owner->showTextPrompt(spec.getSnapshotName(index),
                    [safe = juce::Component::SafePointer<SnapshotsPanel>(this),
                     tile = juce::Component::SafePointer<PushControl>(&(*slot)->tile), id = spec.getSnapshotId(index)]
                    (const juce::String& text) {
                        const auto renamed = safe == nullptr ? invalid : safe->spec.findSnapshot(id);
                        if (renamed == invalid || tile == nullptr
                            || text.trim().isEmpty() || text.length() > maxNameLength
                            || text.containsAnyOf("\r\n")) return false;
                        safe->spec.setSnapshotName(renamed, text);
                        safe->refresh();
                        return true;
                    }, owner->getLocalArea(anchor, anchor->getLocalBounds()),
                    {}, {}, false, nullptr, {}, {}, {}, anchor);
                return;
            }
    }
    // The host parameters follow the gains of the snapshots.
    void syncGainParameters() {
        const juce::ScopedValueSetter<bool> guard(updatingGain, true);
        for (size_t i = 0; i < spec.getSnapshotCount(); ++i)
            if (auto* parameter = spec.getProcessor().getParameters().getParameter(gainId(i)))
                if (const auto value = parameter->convertTo0to1(spec.getSnapshotGain(i)); !juce::approximatelyEqual(parameter->getValue(), value))
                    parameter->setValueNotifyingHost(value);
        seenRestores = spec.getSnapshotRestoreCount();
    }
    size_t addSlot(int cell = -1) {
        const auto i = spec.addSnapshotSlot(cell);
        if (i == invalid) return i;
        spec.setSnapshotColour(i, ana::ui::graphColour(ana::ui::defaultGraphColourIndex));
        select(i);
        return i;
    }
    bool importFile(size_t index, const juce::File& file) {
        juce::FileInputStream input(file);
        if (input.failedToOpen() || input.readInt() != fileMagic || input.readInt() != fileVersion) return false;
        auto imported = input.readString().trim();
        if (imported.length() > maxNameLength || !spec.readSnapshot(index, input)) return false;
        spec.setSnapshotName(index, ana::spec::normaliseSnapshotName(imported, index));
        return true;
    }
    bool exportFile(size_t index, const juce::File& path) {
        if (!spec.hasSnapshotData(index)) return false;
        const auto file = path.hasFileExtension("anasnapshot") ? path : path.withFileExtension(extension);
        juce::MemoryOutputStream stream;
        return stream.writeInt(fileMagic) && stream.writeInt(fileVersion) && stream.writeString(spec.getSnapshotName(index))
            && spec.writeSnapshot(index, stream) && file.replaceWithData(stream.getData(), stream.getDataSize());
    }
    juce::String fileStem(size_t i) const {
        const auto stem = juce::File::createLegalFileName(spec.getSnapshotName(i));
        return stem.isNotEmpty() ? stem : "snapshot";
    }
    void chooseImport(bool all) {
        const auto index = selectedIndex();
        if ((!all && index == invalid) || chooserActive) return;
        chooser = std::make_unique<juce::FileChooser>("IMPORT SNAPS", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.anasnapshot");
        chooserActive = true;
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                | (all ? juce::FileBrowserComponent::canSelectMultipleItems : 0),
            [safe = juce::Component::SafePointer<SnapshotsPanel>(this), all, index](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->chooserActive = false;
                for (const auto& file : dialog.getResults()) {
                    if (!file.existsAsFile()) continue;
                    const auto target = all ? safe->addSlot() : index;
                    if (target >= safe->spec.getSnapshotCount()) break; // every cell is taken
                    if (!safe->importFile(target, file) && all) safe->spec.removeSnapshotSlot(target);
                    if (!all) break;
                }
                safe->syncGainParameters(); safe->refresh();
            });
    }
    void chooseExport(bool all) {
        const auto index = selectedIndex();
        if ((!all && index == invalid) || chooserActive) return;
        const auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser>(all ? "EXPORT ALL SNAPSHOTS" : "EXPORT SNAPSHOT",
            all ? dir : dir.getChildFile(fileStem(index) + extension), all ? juce::String() : juce::String("*.anasnapshot"));
        chooserActive = true;
        chooser->launchAsync(all ? juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories
            : juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<SnapshotsPanel>(this), all, index](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->chooserActive = false;
                const auto file = dialog.getResult();
                if (file.getFullPathName().isEmpty()) return;
                int failed = 0;
                if (all && file.isDirectory()) {
                    for (size_t i = 0; i < safe->spec.getSnapshotCount(); ++i)
                        if (safe->spec.hasSnapshotData(i) && !safe->exportFile(i, file.getNonexistentChildFile(safe->fileStem(i), extension, false))) ++failed;
                } else if (!all && !safe->exportFile(index, file)) ++failed;
                if (failed != 0) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "EXPORT SNAPS", "Could not save " + juce::String(failed) + " snapshot(s).");
            });
    }
    AnaSpecView& spec;
    PushControl back { "BACK" }, transferAll { "ALL", false }, transferOne { "ONE", false };
    std::array<std::unique_ptr<AddCell>, size_t(cellCount)> freeCells;
    std::vector<std::unique_ptr<Slot>> slots;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<int> builtIds;
    juce::String soloTile; // the only tile, in DOCK
    unsigned seenRestores = 0;
    bool updatingGain = false, chooserActive = false;
};
}
