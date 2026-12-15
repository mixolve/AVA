#pragma once
#include "../../shell/UiFrameClock.h"
#include "Controls.h"
#include "ParameterControl.h"

#include <cstdint>
#include <JuceHeader.h>

#include <functional>
#include <vector>

#include "Processor.h"

class AnaCorrView final : public juce::Component
{
public:
    explicit AnaCorrView(AnaModuleProcessor& processorRef);

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void refreshMode();
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    juce::String getSettingsViewModeName() const;

private:
    void updateFrame();
    void syncRangeSliders();
    void updateFrequencyRangeFromSlider();
    void updateCorrRangeFromSlider();
    void refreshControls();
    void setCorrMode(int mode);
    int getCorrModeIndex() const noexcept;
    void drawCorr(juce::Graphics& graphics, const std::vector<float>& values,
                         const juce::Rectangle<float> plotBounds, float lowFrequency,
                         float highFrequency, float lowRange, float highRange,
                         double sampleRate, int fftSize, juce::Colour lineColour,
                         juce::Colour fillColour);
    juce::Rectangle<float> getPlotBounds() const noexcept;

    AnaModuleProcessor& processor;
    AnaParameterControl frequencyLowControl;
    AnaParameterControl frequencyHighControl;
    AnaParameterControl rangeLowControl;
    AnaParameterControl rangeHighControl;
    AnaEllipsisLabel cursorReadoutLabel;
    AnaEllipsisLabel cursorNoteReadoutLabel;
    AnaEllipsisLabel cursorVerticalReadoutLabel;
    AnaRangeSlider frequencyRangeSlider;
    AnaRangeSlider corrRangeSlider { AnaRangeSlider::Orientation::vertical };
    std::vector<float> primaryCorr;
    std::vector<float> secondaryCorr;
    uint64_t displayedRevision = 0;
    bool displayedOffline = false;
    int displayedMode = -1;
    bool synchronisingRanges = false;
    juce::Point<float> cursorPosition;
    bool cursorInside = false;
    float lastCursorFrequency = 0.0f;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };
};
