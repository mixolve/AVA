#pragma once
#include "SpecView.h"
#include "GraphColours.h"
#include "../../shell/ViewportScrollControl.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/TextControl.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/Editor.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <utility>

namespace ava::modules::ana_module::snapshot_ui
{
// The SNAPS page: spectrum snapshots with their colour, gain and files.
class SnapshotsPanel final : public juce::Component
{
public:
    SnapshotsPanel(AnaSpecView& view, std::function<void()> onClose) : spec(view)
    {
        setName("ana-snaps-panel");
        getProperties().set("disableDockSelection", true);
        getProperties().set("emptyEditorBackground", true);
        getProperties().set("paintRangeLocally", true);
        viewport.setViewedComponent(&content, false);
        addAndMakeVisible(viewport);
        back.setComponentID("ana-snaps-back");
        back.getProperties().set("unitPageBack", true);
        back.onTrigger = std::move(onClose);
        attach(*this, back);
        verticalScroll.setComponentID("ana-snaps-vertical-scroll");
        addAndMakeVisible(verticalScroll);
        verticalScroll.onValueChanged = [this] { viewport_scroll::scroll(viewport, verticalScroll, viewport_scroll::Axis::vertical); };
        viewport_scroll::enableClickSteps(verticalScroll, viewport, viewport_scroll::Axis::vertical);
        viewport.onViewChanged = [this] { syncScroll(); };
        for (auto* field : firstRow()) attach(content, *field);
        for (auto* field : secondRow()) attach(content, *field);
        attach(content, gainText);
        colour.onValueChanged = [this] {
            if (hasSelection()) spec.setSnapshotColour(selected, ana::ui::graphColour(colour.getSelectedChoiceIndex()));
        };
        gain.onValueChanged = [this] {
            if (!updatingGain && hasSelection() && selected < 64)
                spec.setSnapshotGain(selected, static_cast<float>(gain.getValue()));
        };
        gainText.onValueChanged = [this](const juce::String& text) {
            if (!hasSelection() || !text.trim().containsOnly("0123456789.+-") || text.trim().isEmpty()) return false;
            const auto value = text.getDoubleValue();
            if (!std::isfinite(value) || value < AnaSpecView::snapshotGainMinimumDb || value > AnaSpecView::snapshotGainMaximumDb) return false;
            spec.setSnapshotGain(selected, static_cast<float>(value));
            return true;
        };
        slotActions.getProperties().set("pushActionLabel", "ADD");
        slotActions.getProperties().set("controlHelp", "Adds a snapshot");
        slotActions.onTrigger = [this] { addSlot(); refresh(); revealSelected(); };
        slotActions.setActions({ { "DEL", [this] {
            if (!hasSelection() || spec.getSnapshotCount() <= 1) return;
            if (spec.removeSnapshotSlot(selected)) {
                selected = std::min(selected, spec.getSnapshotCount() - 1);
                syncGainParameters(); refresh();
            }
        }, {}, "Deletes the selected snapshot" } });
        capture.getProperties().set("controlHelp", "Stores the current spectrum in the selected snapshot");
        capture.onTrigger = [this] { if (hasSelection()) { spec.captureSnapshot(selected); refresh(); } };
        transferAll.getProperties().set("pushActionLabel", "IMP-ALL");
        transferAll.getProperties().set("controlHelp", "Loads snapshots from files");
        transferAll.onTrigger = [this] { chooseImport(true); };
        transferAll.setActions({ { "EXP-ALL", [this] { chooseExport(true); }, {}, "Saves every snapshot to a file" } });
        transferOne.getProperties().set("pushActionLabel", "IMP-ONE");
        transferOne.getProperties().set("controlHelp", "Loads a file into the selected snapshot");
        transferOne.onTrigger = [this] { chooseImport(false); };
        transferOne.setActions({ { "EXP-ONE", [this] { chooseExport(false); }, {}, "Saves the selected snapshot to a file" } });
        spec.onSnapshotStateRestored = [this] { boundIndex = invalid; };
        refresh();
    }
    ~SnapshotsPanel() override
    {
        spec.onSnapshotStateRestored = nullptr;
        viewport.onViewChanged = {};
        viewport.setViewedComponent(nullptr, false);
    }
    void visibilityChanged() override { if (isVisible()) refresh(); }
    void resized() override
    {
        const int side = getSquareControlSize(*this), gap = getUiGap(*this), step = side + gap;
        auto bounds = getLocalBounds();
        const auto header = bounds.removeFromTop(juce::jmin(side, bounds.getHeight()));
        back.setBounds(header.withWidth(side));
        verticalScroll.setBounds(header.withX(juce::jmax(0, header.getRight() - side)).withWidth(side));
        bounds.removeFromTop(juce::jmin(gap, bounds.getHeight()));
        viewport.setBounds(bounds);
        columns = juce::jmax(1, (bounds.getWidth() + gap) / juce::jmax(1, step));
        const auto place = [this, side, step](juce::Component& c, int index) {
            c.setBounds((index % columns) * step, (index / columns) * step, side, side);
        };
        int index = 0;
        for (auto* field : firstRow()) place(*field, index++);
        // Start the selected-snapshot settings on a new row.
        index = ((index + columns - 1) / columns) * columns;
        for (auto* field : secondRow()) {
            place(*field, index);
            // Both native gain fields share a cell; only the appropriate one is visible.
            if (field == &gain) place(gainText, index);
            ++index;
        }
        index = ((index + columns - 1) / columns) * columns;
        for (auto& tile : tiles) place(*tile, index++);
        content.setSize(bounds.getWidth(), juce::jmax(0, ((index + columns - 1) / columns) * step - gap));
        syncScroll();
    }
    void refresh()
    {
        spec.refreshSnapshots();
        const auto count = spec.getSnapshotCount();
        if (selected >= count) selected = count == 0 ? invalid : 0;
        if (tiles.size() != count) {
            tiles.clear();
            for (size_t i = 0; i < count; ++i) {
                auto tile = std::make_unique<PushControl>(spec.getSnapshotName(i));
                tile->getProperties().set("pushPicksItem", true);
                tile->setComponentID("ana-snapshot-" + juce::String(int(i + 1)));
                tile->onTrigger = [this, i] { selected = i; refresh(); };
                tile->setActions({
                    { "REN", [this, i] { renameSlot(i); }, {}, "Renames this snapshot" },
                    { "VIS", [this, i] {
                        if (i < spec.getSnapshotCount()) {
                            spec.setSnapshotVisible(i, !spec.isSnapshotVisible(i));
                            refresh();
                        }
                    }, [this, i] { return spec.isSnapshotVisible(i); }, "Shows or hides this snapshot" }
                });
                tile->setDragAction([this, i](const juce::MouseEvent& event, bool released) {
                    const auto point = event.getScreenPosition();
                    size_t target = invalid;
                    for (size_t n = 0; n < tiles.size(); ++n) {
                        const bool over = viewport.getScreenBounds().contains(point) && tiles[n]->getScreenBounds().contains(point);
                        tiles[n]->setDragTargetHighlighted(over && n != i && !released);
                        if (over) target = n;
                    }
                    if (released && target != invalid && target != i)
                        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<SnapshotsPanel>(this), i, target] {
                            if (safe && safe->spec.moveSnapshotSlot(i, target)) {
                                safe->selected = target; safe->syncGainParameters(); safe->refresh();
                            }
                        });
                }, [this] { for (auto& item : tiles) item->setDragTargetHighlighted(false); });
                attach(content, *tile);
                tiles.push_back(std::move(tile));
            }
            resized();
        }
        bool exportAvailable = false;
        for (size_t i = 0; i < count; ++i) {
            tiles[i]->setTitleText(spec.getSnapshotName(i));
            tiles[i]->setSelectionHighlighted(i == selected);
            tiles[i]->getActionButton("VIS")->repaint();
            exportAvailable |= spec.hasSnapshotData(i);
        }
        const bool available = hasSelection();
        slotActions.setActionEnabled("DEL", available && count > 1);
        capture.setInteractionEnabled(available);
        transferOne.setInteractionEnabled(available);
        transferOne.setActionEnabled("EXP-ONE", available && spec.hasSnapshotData(selected));
        transferAll.setActionEnabled("EXP-ALL", exportAvailable);
        colour.setInteractionEnabled(available);
        const bool boundGain = available && selected < 64;
        gain.setVisible(!available || boundGain);
        gainText.setVisible(available && !boundGain);
        gain.setInteractionEnabled(boundGain);
        if (available) {
            const auto value = spec.getSnapshotColour(selected);
            for (size_t i = 0; i < ana::ui::graphColourOptions.size(); ++i)
                if (ana::ui::graphColour(int(i)) == value) { colour.setSelectedChoiceIndex(int(i), false); break; }
            if (boundGain && boundIndex != selected) {
                const juce::ScopedValueSetter<bool> guard(updatingGain, true);
                const auto id = gainId(selected);
                if (auto* parameter = spec.getProcessor().getParameters().getParameter(id))
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(spec.getSnapshotGain(selected)));
                gain.rebind(spec.getProcessor().getParameters(), id);
                boundIndex = selected;
            }
            if (!boundGain) { const auto text = juce::String(spec.getSnapshotGain(selected), 2); if (gainText.getValue() != text) gainText.setValue(text); }
        } else { boundIndex = invalid; }
    }
private:
    static constexpr size_t invalid = static_cast<size_t>(-1);
    static constexpr int fileMagic = 0x414e4153, fileVersion = 3, maxNameLength = 256;
    static constexpr const char* extension = ".anasnapshot";
    bool hasSelection() const { return selected < spec.getSnapshotCount(); }
    static juce::String gainId(size_t i) { return "snapshot_gain_" + juce::String(int(i + 1)); }
    void attach(juce::Component& parent, ParameterField& field) {
        field.setBypassIndicatorVisible(false); parent.addAndMakeVisible(field);
    }
    std::array<ParameterField*, 3> firstRow() {
        return { &slotActions, &transferAll, &capture };
    }
    std::array<ParameterField*, 3> secondRow() {
        return { &colour, &transferOne, &gain };
    }
    void renameSlot(size_t index) {
        if (index >= tiles.size() || index >= spec.getSnapshotCount()) return;
        auto* owner = findParentComponentOfClass<AvaAudioProcessorEditor>();
        if (owner == nullptr) return;
        // Anchor the shared AVA TextPrompt to the actual name face of this
        // PushControl; the name and REN/VIS actions are left untouched.
        for (auto* child : tiles[index]->getChildren())
            if (auto* anchor = dynamic_cast<ValueBoxComponent*>(child)) {
                anchor->getProperties().set("editControlCaption", true);
                owner->showTextPrompt(spec.getSnapshotName(index),
                    [safe = juce::Component::SafePointer<SnapshotsPanel>(this),
                     tile = juce::Component::SafePointer<PushControl>(tiles[index].get()), index]
                    (const juce::String& text) {
                        if (safe == nullptr || tile == nullptr || index >= safe->tiles.size()
                            || safe->tiles[index].get() != tile.getComponent()
                            || index >= safe->spec.getSnapshotCount()
                            || text.trim().isEmpty() || text.length() > maxNameLength
                            || text.containsAnyOf("\r\n")) return false;
                        safe->spec.setSnapshotName(index, text);
                        safe->refresh();
                        return true;
                    }, owner->getLocalArea(anchor, anchor->getLocalBounds()),
                    {}, {}, false, nullptr, {}, {}, {}, anchor);
                return;
            }
    }
    void syncScroll() { viewport_scroll::sync(verticalScroll, viewport, viewport_scroll::Axis::vertical); }
    void revealSelected() {
        if (!hasSelection() || selected >= tiles.size()) return;
        const auto bounds = tiles[selected]->getBounds();
        if (bounds.getY() < viewport.getViewPositionY()) viewport.setViewPosition(0, bounds.getY());
        else if (bounds.getBottom() > viewport.getViewPositionY() + viewport.getHeight())
            viewport.setViewPosition(0, juce::jmax(0, bounds.getBottom() - viewport.getHeight()));
    }
    void syncGainParameters() {
        const juce::ScopedValueSetter<bool> guard(updatingGain, true);
        for (size_t i = 0; i < std::min(size_t(64), spec.getSnapshotCount()); ++i)
            if (auto* parameter = spec.getProcessor().getParameters().getParameter(gainId(i)))
                parameter->setValueNotifyingHost(parameter->convertTo0to1(spec.getSnapshotGain(i)));
        boundIndex = invalid;
    }
    size_t addSlot() {
        const auto i = spec.addSnapshotSlot();
        spec.setSnapshotColour(i, ana::ui::graphColour(ana::ui::defaultGraphColourIndex));
        selected = i; boundIndex = invalid;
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
        if ((!all && !hasSelection()) || chooserActive) return;
        const auto index = selected;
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
                    if (target >= safe->spec.getSnapshotCount()) continue;
                    if (!safe->importFile(target, file) && all) safe->spec.removeSnapshotSlot(target);
                    if (!all) break;
                }
                safe->syncGainParameters(); safe->refresh();
            });
    }
    void chooseExport(bool all) {
        if ((!all && !hasSelection()) || chooserActive) return;
        const auto index = selected;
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
    juce::Component content;
    UiScrollViewport viewport;
    PushControl back { "BACK" }, slotActions { "ACTIONS", false }, capture { "MAKE" };
    PushControl transferAll { "IMP/EXP", false }, transferOne { "IMP/EXP", false };
    LocalContinuousControl verticalScroll { "VSCR" };
    TextControl gainText { "GAIN", "0.00" };
    LocalChoiceControl colour { "COLOUR", ana::ui::graphColourNames(), ana::ui::defaultGraphColourIndex };
    ParameterControl gain { spec.getProcessor().getParameters(), gainId(0), "GAIN", 2 };
    std::vector<std::unique_ptr<PushControl>> tiles;
    std::unique_ptr<juce::FileChooser> chooser;
    size_t selected = invalid, boundIndex = invalid;
    int columns = 1;
    bool updatingGain = false, chooserActive = false;
};
}
