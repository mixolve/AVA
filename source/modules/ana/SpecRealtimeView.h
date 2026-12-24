#pragma once
#include "SpectrumView.h"

class AnaRealtimeSpecView final : public AnaSpectrumView
{
public:
    AnaRealtimeSpecView(AnaModuleProcessor& processorRef,
                        std::vector<ana::spec::SpectrumSnapshot>& snapshotData);

    void mouseDown(const juce::MouseEvent& event) override;

private:
    void updateFrame() override;
    void invalidateMap() override { clearSpectrogram(); }
    void viewModeChanged() override;
    void mapResized() override { resetSpectrogramImage(); }
    juce::String getCursorTimeText(double normalisedX) const override;
    void clearSpectrogram();
    void appendSpectrogramFrame(int columnCount);
    void resetSpectrogramImage();
    void rebuildSpectrogramImage();

    std::vector<float> spectrogramLevels;
    uint64_t displayedRevision = 0;
    uint64_t displayedClearRevision = 0;
    int mapWriteColumn = 0;
    double mapColumnAccumulator = 0.0;
    double mapLastAdvanceMilliseconds = 0.0;
    double lastDisplayFrameMilliseconds = 0.0;
    double renderedMapTimeMilliseconds = std::numeric_limits<double>::quiet_NaN();
};
