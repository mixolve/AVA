#pragma once
#include "SpectrumView.h"

class AnaOfflineSpecView final : public AnaSpectrumView
{
public:
    AnaOfflineSpecView(AnaModuleProcessor& processorRef,
                       std::vector<ana::spec::SpectrumSnapshot>& snapshotData);

    void resized() override;

private:
    void updateFrame() override;
    void invalidateMap() override { mapImageRebuildPending = true; }
    void viewModeChanged() override;
    void mapResized() override;
    juce::String getCursorTimeText(double normalisedX) const override;
    void refreshControls() override;
    void syncRangeSliders() override;
    void updateTimeRangeFromSlider();
    void updateTimeReadouts();
    void rebuildSpectrogramImage();
    void requestMapAnalysis();

    AnaEllipsisLabel timeStartReadoutLabel;
    AnaEllipsisLabel timeEndReadoutLabel;
    AnaRangeSlider timeRangeSlider;
    uint64_t displayedRevision = 0;
    int displayedFirstGraphType = -1;
    float timeRangeStart = 0.0f;
    float timeRangeEnd = 1.0f;
    int renderedMonitorMode = -1;
    bool renderedSplitView = false;
};
