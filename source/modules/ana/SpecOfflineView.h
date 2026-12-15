#pragma once
#include "../../shell/UiFrameClock.h"
#include "SpecSnapshots.h"
#include "Controls.h"
#include "ParameterControl.h"
#include "SpecMonitorMode.h"
#include "SpecViewMode.h"

#include <cstddef>
#include <cstdint>
#include <JuceHeader.h>

#include <array>
#include <functional>
#include <memory>
#include <limits>
#include <vector>

#include "Processor.h"

class AnaOfflineSpecView final : public juce::Component
{
public:
    explicit AnaOfflineSpecView(AnaModuleProcessor& processorRef,
                              std::vector<ana::spec::SpectrumSnapshot>& snapshotData);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;

    bool captureSnapshot(size_t snapshotIndex);

private:
    using ViewMode = ana::spec::ViewMode;

    void updateFrame();
    void syncRangeSliders();
    void updateFrequencyRangeFromSlider();
    void updateVerticalRangeFromSlider();
    void updateMapTimeRangeFromSlider();
    void updateMapTimeReadouts();
    void refreshControls();
    void setViewMode(ViewMode nextViewMode);
    void updateCursorReadouts();
    void rebuildOfflineSpectrogramImage();
    void scheduleMapImageRebuild() noexcept;
    juce::Rectangle<float> getPlotBounds() const noexcept;
    size_t getOfflineMapColumnCount() const noexcept;
    size_t getOfflineMapRowCount() const noexcept;

    AnaModuleProcessor& processor;
    AnaParameterControl frequencyLowControl;
    AnaParameterControl frequencyHighControl;
    AnaParameterControl rangeLowControl;
    AnaParameterControl rangeHighControl;
    AnaEllipsisLabel cursorReadoutLabel;
    AnaEllipsisLabel cursorNoteReadoutLabel;
    AnaEllipsisLabel cursorVerticalReadoutLabel;
    AnaEllipsisLabel mapTimeStartReadoutLabel;
    AnaEllipsisLabel mapTimeEndReadoutLabel;
    AnaRangeSlider frequencyRangeSlider;
    AnaRangeSlider mapTimeRangeSlider;
    AnaRangeSlider verticalRangeSlider { AnaRangeSlider::Orientation::vertical };
    std::vector<float> primarySpec;
    std::vector<float> secondarySpec;
    std::vector<ana::spec::SpectrumSnapshot>& snapshots;
    juce::Image offlineSpectrogramImage;
    ViewMode viewMode = ViewMode::frequency;
    uint64_t displayedOfflineRevision = 0;
    int displayedFirstGraphType = -1;
    bool synchronisingRanges = false;
    juce::Point<float> cursorPosition;
    bool cursorInside = false;
    float lastCursorFrequency = 0.0f;
    float mapTimeRangeStart = 0.0f;
    float mapTimeRangeEnd = 1.0f;
    float renderedMapRangeLow = std::numeric_limits<float>::quiet_NaN();
    float renderedMapRangeHigh = std::numeric_limits<float>::quiet_NaN();
    float renderedMapSlope = std::numeric_limits<float>::quiet_NaN();
    int renderedMapHighQuality = -1;
    int renderedMapLeftToRight = -1;
    int renderedMapFrequencyScale = -1;
    int renderedMapColourMap = -1;
    bool mapImageRebuildPending = false;
    int renderedOfflineMonitorMode = -1;
    bool renderedOfflineSplitView = false;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };
};
