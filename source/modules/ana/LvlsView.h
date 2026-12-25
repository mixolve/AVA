#pragma once
#include "../../shell/UiFrameClock.h"
#include "Controls.h"
#include "ParameterControl.h"
#include "LvlsProcessor.h"

#include <cstdint>
#include <JuceHeader.h>

#include <array>
#include <utility>
#include <vector>

#include "Processor.h"

class AnaLvlsView final : public juce::Component
{
public:
    explicit AnaLvlsView(AnaModuleProcessor& processorRef);
    static int minimumWidth(int leftOverlayWidth) noexcept;

    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

    // The boxes this page painted itself: the shadows of the buttons stay off them.
    const std::vector<juce::Rectangle<int>>& getPaintedBoxes() const noexcept { return paintedBoxes; }

private:
    std::vector<juce::Rectangle<int>> paintedBoxes;
    void updateFrame();
    void refreshPersistentViewState();
    void layoutPeakModeButtons();
    juce::Rectangle<int> loudnessHeaderBounds(juce::Rectangle<int> part) const;
    std::array<bool, 3> getVisibleParts() const noexcept;
    static std::array<int, 3> getMinimumPartWidths(int leftOverlayWidth) noexcept;
    std::array<juce::Rectangle<int>, 3> getPartBounds() const noexcept;

    AnaModuleProcessor& processor;
    std::array<float, 4> peakValues { ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels };
    std::array<float, 4> rmsValues { ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels };
    std::array<float, 4> peakMaximumValues { ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels };
    std::array<float, 4> peakHoldValues { ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels };
    std::array<float, 4> rmsMaximumValues { ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels, ana::lvls::LvlsProcessor::minimumDecibels };
    float momentaryLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float shortTermLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float integratedLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float momentaryMaximumLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float shortTermMaximumLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float integratedMaximumLufs = ana::lvls::LvlsProcessor::minimumDecibels;
    float loudnessRange = 0.0f;
    // Numerical readouts hold a snapshot; the meters above remain live.
    ana::lvls::LvlsProcessor::Values readoutValues;
    ana::lvls::LvlsProcessor::Values readoutLoudnessValues;
    std::array<float, 4> pendingPeakReadoutGains {};
    uint64_t lastReadoutResetEpoch = 0;
    uint32_t readoutWindowStartMs = 0;
    int lastReadoutIntervalMs = -1;
    bool readoutWindowStarted = false;
    bool readoutWindowHasAudio = false;
    float metricsTruePeak = ana::lvls::LvlsProcessor::minimumDecibels;
    std::array<juce::String, 4> metricsDifferenceReadouts { "---", "---", "---", "---" };
    std::array<juce::String, 2> halfWaveReadouts { "---", "---" };
    juce::String halfWaveRmsDifferenceReadout { "---" };
    uint64_t displayedRevision = 0;
    bool displayedOffline = false;
    static constexpr auto peakCaption = "PEAK";
    static constexpr auto rmsCaption = "RMS";
    static constexpr auto msCaption = "MS";
    AnaControlButton peakModeButton { peakCaption };
    AnaControlButton rmsModeButton { rmsCaption };
    AnaControlButton peakChannelModeButton { msCaption };
    AnaControlButton loudnessChannelButton { "ST" };
    AnaControlButton stereoInputButton { "LR" };
    int stereoInput = 0;
    int loudnessChannel = 0;
    int displayedLoudnessChannel = -1;
    bool showPeakLvls = true;
    bool showMidSideLvls = false;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };
};
