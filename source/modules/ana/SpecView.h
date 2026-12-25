#pragma once
#include "SpecRealtimeView.h"
#include "SpecOfflineView.h"
#include "SpecSnapshots.h"
#include "Processor.h"

class AnaSpecView final : public juce::Component, private juce::Timer
{
public:
    explicit AnaSpecView(AnaModuleProcessor& owner)
        : processor(owner),
          snapshots(&owner.getParameters().state),
          realtime(owner, snapshots.getSnapshots()),
          offline(owner, snapshots.getSnapshots())
    {
        addChildComponent(realtime);
        addChildComponent(offline);
        refreshMode();
        startTimerHz(20);
    }
    ~AnaSpecView() override { stopTimer(); }
    void refreshMode()
    {
        const auto isOffline = processor.isOfflineMode();
        realtime.setVisible(! isOffline);
        offline.setVisible(isOffline);
        resized();
    }
    void resized() override
    {
        const auto bounds = getLocalBounds();
        for (auto* child : std::array<juce::Component*, 2> { &realtime, &offline })
        {
            if (child->getBounds() == bounds)
                child->resized();
            else
                child->setBounds(bounds);
        }
    }
    AnaModuleProcessor& getProcessor() noexcept { return processor; }
    size_t getSnapshotCount() const noexcept { return snapshots.size(); }
    juce::String getSnapshotName(size_t i) const { return snapshots.getName(i); }
    void setSnapshotName(size_t i, const juce::String& name) { snapshots.setName(i, name); }
    // Changes when the snapshots were replaced from the saved state.
    unsigned getSnapshotRestoreCount() const noexcept { return snapshotRestores; }
    // The snapshot that ONE loads and saves, on the page and in DOCK.
    int selectedSnapshotId = 0;
    int getSnapshotId(size_t i) const noexcept { return snapshots.getSnapshotId(i); }
    size_t findSnapshot(int id) const noexcept { return snapshots.findSnapshot(id); }
    size_t addSnapshotSlot(int cell = -1) { return snapshots.addSnapshotSlot(cell); }
    int getSnapshotCell(size_t i) const noexcept { return snapshots.getSnapshotCell(i); }
    size_t findSnapshotInCell(int cell) const noexcept { return snapshots.findSnapshotInCell(cell); }
    bool removeSnapshotSlot(size_t i)
    {
        const auto removed = snapshots.removeSnapshotSlot(i);
        repaintSnapshots();
        return removed;
    }
    bool moveSnapshotToCell(size_t i, int cell) { return snapshots.moveSnapshotToCell(i, cell); }
    bool captureSnapshot(size_t i)
    {
        snapshots.synchroniseState();
        const auto captured = processor.isOfflineMode() ? offline.captureSnapshot(i) : realtime.captureSnapshot(i);
        if (captured) snapshots.persistState();
        repaintSnapshots();
        return captured;
    }
    void setSnapshotVisible(size_t i, bool value) { snapshots.setSnapshotVisible(i, value); repaintSnapshots(); }
    void setSnapshotColour(size_t i, juce::Colour value) { snapshots.setSnapshotColour(i, value); repaintSnapshots(); }
    void setSnapshotGain(size_t i, float value) { snapshots.setSnapshotGain(i, value); repaintSnapshots(); }
    bool writeSnapshot(size_t i, juce::OutputStream& output) const { return snapshots.writeSnapshot(i, output); }
    bool readSnapshot(size_t i, juce::InputStream& input)
    {
        const auto loaded = snapshots.readSnapshot(i, input);
        repaintSnapshots();
        return loaded;
    }
    bool hasSnapshotData(size_t i) const { return snapshots.hasSnapshotData(i); }
    bool isSnapshotVisible(size_t i) const { return snapshots.isSnapshotVisible(i); }
    juce::Colour getSnapshotColour(size_t i) const { return snapshots.getSnapshotColour(i); }
    float getSnapshotGain(size_t i) const { return snapshots.getSnapshotGain(i); }
    void refreshSnapshots(bool forceNotify = false)
    {
        if (snapshots.synchroniseState() || forceNotify)
        {
            ++snapshotRestores;
            repaintSnapshots();
        }
    }
private:
    void timerCallback() override { if (isShowing()) refreshSnapshots(); }
    void repaintSnapshots() { realtime.repaint(); offline.repaint(); }
    AnaModuleProcessor& processor;
    unsigned snapshotRestores = 0;
    ana::spec::SnapshotStore snapshots;
    AnaRealtimeSpecView realtime;
    AnaOfflineSpecView offline;
};
