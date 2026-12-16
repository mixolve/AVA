#pragma once
#include "../../shell/UiFrameClock.h"
#include "ScopBandView.h"
#include "ScopChannelData.h"
#include "ScopRealtimeProcessor.h"
#include "ScopHistory.h"

#include <cstddef>
#include <cstdint>
#include <JuceHeader.h>

#include <array>
#include <functional>
#include <memory>

class AnaRealtimeScopView final : public ana::scop::BandView
{
public:
    explicit AnaRealtimeScopView(AnaModuleProcessor& processorRef);

    void setFrozen(bool shouldFreeze);
    bool isFrozen() const noexcept { return frozen; }
    void setFullSourceView(bool shouldShowFullSource) override;
    void refreshDisplaySettings();
    void paint(juce::Graphics& graphics) override;
    void resized() override;

private:
    uint64_t clearRevision=0;
    void updateFrame();
    void clearHistory();
    void resetHistory();
    void resizeHistory(size_t newColumnCount);
    void clearBandHistory(size_t bandIndex) override;
    bool isBandNormalizationEnabled(size_t bandIndex) const override;
    int minimumBandHeight() const noexcept override;
    const ana::scop::Envelope* getBandEnvelope(
        size_t bandIndex, size_t channelIndex) const noexcept override;
    void appendHistoryColumn(size_t activeBandCount);
    ana::scop::AnalysisChannelSamples getRealtimeAnalysisChannelSamples(
        size_t bandIndex, size_t sampleIndex) const noexcept;

    ana::MultibandScop::SampleBatch incomingSamples;
    ana::ScopHistory history;
    uint64_t observedResetRevision = 0;
    uint64_t observedSlopeRevision = 0;
    size_t leftToRightColumn = 0;
    int renderedLeftToRight = -1;
    bool frozen = false;
    bool suspendedWhileHidden = false;
    bool usingPeakAggregation = false;
    int lastComponentWidth = 0;
    int lastComponentHeight = 0;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };
};
