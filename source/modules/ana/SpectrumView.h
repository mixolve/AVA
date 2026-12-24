#pragma once
#include "../../shell/UiFrameClock.h"
#include "SpecSnapshots.h"
#include "Controls.h"
#include "ParameterControl.h"
#include "SpecMonitorMode.h"
#include "SpecViewMode.h"
#include "SpecDisplay.h"
#include "Processor.h"

#include <JuceHeader.h>
#include <limits>
#include <memory>
#include <vector>

// FREQ and MAP of the analyzer. The realtime and the offline view differ in
// where the spectra come from and in how the spectrogram image is made.
class AnaSpectrumView : public juce::Component
{
public:
    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;

    bool captureSnapshot(size_t snapshotIndex);

protected:
    using ViewMode = ana::spec::ViewMode;
    enum class Source { realtime, offline };

    AnaSpectrumView(AnaModuleProcessor& processorRef, Source sourceIn,
                    std::vector<ana::spec::SpectrumSnapshot>& snapshotData);

    virtual void updateFrame() = 0;
    // The image no longer matches the settings of the map.
    virtual void invalidateMap() = 0;
    virtual void viewModeChanged() = 0;
    virtual void mapResized() = 0;
    // Empty when there is nothing to read the time from.
    virtual juce::String getCursorTimeText(double normalisedX) const = 0;
    virtual void refreshControls();
    virtual void syncRangeSliders();

    struct Spectra
    {
        std::shared_ptr<const void> owner; // keeps an offline result alive
        const ana::spec::SpecProcessor* spectrum = nullptr;
        double sampleRate = 0.0;
    };
    Spectra getSpectra() const;
    bool isSplit(ana::spec::MonitorMode mode, bool map) const noexcept;
    bool isEnabled(const char* parameterId, bool fallback = true) const noexcept;
    using juce::Component::isEnabled;

    // The part of a frame that both views do before they look for new data.
    void updateCursorAndMode();
    struct MapChanges { bool any = false, geometry = false; };
    MapChanges updateMapSettings();
    void storeRenderedMap();

    struct MapPalette
    {
        explicit MapPalette(const AnaModuleProcessor& owner);
        juce::Colour at(float value, float frequency) const;
        ana::spec::display::SpecDisplayRange range;
        ana::spec::ColourMap colours;
    };
    // The row of a map image inside its half of the split view.
    struct MapRow
    {
        MapRow(int y, int height, bool split) noexcept;
        bool secondHalf = false;
        int y = 0, height = 1;
    };

    juce::Rectangle<float> getPlotBounds() const noexcept;

    AnaModuleProcessor& processor;
    std::vector<ana::spec::SpectrumSnapshot>& snapshots;
    juce::Image spectrogramImage;
    ViewMode viewMode = ViewMode::frequency;
    bool synchronisingRanges = false;
    bool mapImageRebuildPending = false;
    int renderedMapLeftToRight = -1;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };

private:
    void updateFrequencyRangeFromSlider();
    void updateVerticalRangeFromSlider();
    void updateCursorReadouts();
    void setViewMode(ViewMode nextViewMode);
    bool drawsSecondGraph(bool split) const noexcept;
    ana::spec::SpecProcessor::DisplayType getFirstGraphType() const;

    const Source source;
    AnaParameterControl frequencyLowControl;
    AnaParameterControl frequencyHighControl;
    AnaParameterControl rangeLowControl;
    AnaParameterControl rangeHighControl;
    AnaEllipsisLabel cursorReadoutLabel;
    AnaEllipsisLabel cursorNoteReadoutLabel;
    AnaEllipsisLabel cursorVerticalReadoutLabel;
    AnaRangeSlider frequencyRangeSlider;
    AnaRangeSlider verticalRangeSlider { AnaRangeSlider::Orientation::vertical };
    std::vector<float> primarySpec;
    std::vector<float> secondarySpec;
    juce::Point<float> cursorPosition;
    bool cursorInside = false;
    float lastCursorFrequency = 0.0f;
    float renderedMapRangeLow = std::numeric_limits<float>::quiet_NaN();
    float renderedMapRangeHigh = std::numeric_limits<float>::quiet_NaN();
    float renderedMapSlope = std::numeric_limits<float>::quiet_NaN();
    int renderedMapHighQuality = -1;
    int renderedMapFrequencyScale = -1;
    int renderedMapColourMap = -1;
};
