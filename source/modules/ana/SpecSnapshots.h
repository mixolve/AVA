#pragma once
#include <JuceHeader.h>
#include <vector>
#include <cstddef>

namespace ana::spec
{
// Retain one-based snapshot numbering; use at least two digits.
inline juce::String defaultSnapshotName(size_t index)
{
    return "SNAP " + juce::String(static_cast<juce::int64>(index + 1)).paddedLeft('0', 2);
}

inline juce::String normaliseSnapshotName(const juce::String& name, size_t index)
{
    if (name.isEmpty()) return defaultSnapshotName(index);
    const auto suffix = name.fromFirstOccurrenceOf("SNAPS ", false, false);
    if (name.startsWith("SNAPS ") && suffix.isNotEmpty() && suffix.containsOnly("0123456789"))
        return "SNAP " + suffix.paddedLeft('0', 2);
    return name;
}

struct SpectrumSnapshot
{
    juce::String name;
    std::vector<float> primary;
    std::vector<float> secondary;
    int fftSize = 0;
    double sampleRate = 0.0;
    bool drawSecondGraph = false;
    juce::Colour colour { juce::Colours::white };
    float gainDb = 0.0f;
    bool visible = true;
    bool hasData = false;
    int cell = 0; // its place on the SNAPS page
    int id = 0; // never changes, DOCK finds the snapshot by it
};


class SnapshotStore
{
public:
    explicit SnapshotStore(juce::ValueTree* state = nullptr);
    bool synchroniseState();
    void persistState();
    size_t size() const noexcept { return snapshots.size(); }
    juce::String getName(size_t index) const;
    void setName(size_t index, const juce::String& name);
    static constexpr float snapshotGainMinimumDb = -48.0f;
    static constexpr float snapshotGainMaximumDb = 48.0f;
    // The SNAPS page has six columns and six rows, and no more snapshots than that.
    static constexpr int cellCount = 36;
    static constexpr size_t noSlot = static_cast<size_t>(-1);
    // Adds a snapshot in a free cell, or in the first free one; noSlot when there is none.
    size_t addSnapshotSlot(int cell = -1);
    bool removeSnapshotSlot(size_t snapshotIndex);
    // Into a free cell the snapshot moves; with another snapshot it changes places.
    bool moveSnapshotToCell(size_t snapshotIndex, int cell);
    int getSnapshotCell(size_t snapshotIndex) const noexcept;
    size_t findSnapshotInCell(int cell) const noexcept;
    int getSnapshotId(size_t snapshotIndex) const noexcept;
    size_t findSnapshot(int id) const noexcept;
    void setSnapshotVisible(size_t snapshotIndex, bool shouldBeVisible);
    void setSnapshotColour(size_t snapshotIndex, juce::Colour colour);
    void setSnapshotGain(size_t snapshotIndex, float gainDb);
    bool writeSnapshot(size_t snapshotIndex, juce::OutputStream& output) const;
    bool readSnapshot(size_t snapshotIndex, juce::InputStream& input);
    bool hasSnapshotData(size_t snapshotIndex) const noexcept;
    bool isSnapshotVisible(size_t snapshotIndex) const noexcept;
    juce::Colour getSnapshotColour(size_t snapshotIndex) const noexcept;
    float getSnapshotGain(size_t snapshotIndex) const noexcept;

    std::vector<SpectrumSnapshot>& getSnapshots() noexcept { return snapshots; }
private:
    bool loadState(const juce::var&);
    bool ensureDefaultSlot();
    int findFreeCell() const noexcept;
    int makeSnapshotId() const;
    std::vector<SpectrumSnapshot> snapshots;
    juce::ValueTree* state = nullptr;
    juce::var lastState;
    bool idsMade = false; // the loaded state had snapshots without an id
};
}
