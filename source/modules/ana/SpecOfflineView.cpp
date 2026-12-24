#include "SpecOfflineView.h"
#include "AnalyzerViewUtilities.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace ana::ui::analyzer_detail;
using namespace ana::spec::display;

AnaOfflineSpecView::AnaOfflineSpecView(AnaModuleProcessor& processorRef,
                                       std::vector<ana::spec::SpectrumSnapshot>& snapshotData)
    : AnaSpectrumView(processorRef, Source::offline, snapshotData)
{
    timeRangeSlider.setComponentID("spec-time-range");
    addAndMakeVisible(timeRangeSlider);
    for (auto* label : { &timeStartReadoutLabel, &timeEndReadoutLabel })
    {
        configureCursorReadoutLabel(*label, ana::ui::dark);
        label->setText("00:00.000", juce::dontSendNotification);
        addAndMakeVisible(*label);
    }
    timeRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateTimeRangeFromSlider();
    };
    timeRangeSlider.onDragEnded = [this]
    {
        // Zoom is render-only; ending a drag must not schedule audio analysis.
        if (viewMode == ViewMode::map)
            mapImageRebuildPending = true;
    };

    // Seed only from a result belonging to the current offline page. The
    // raster is regenerated from that result on the first display frame.
    if (const auto analysisResult = processor.getAnalysisResult())
        if (analysisResult->specMapMode) mapImageRebuildPending = true;

    frame.start();
}

void AnaOfflineSpecView::resized()
{
    AnaSpectrumView::resized();
    if (viewMode != ViewMode::map)
    {
        timeStartReadoutLabel.setBounds({});
        timeEndReadoutLabel.setBounds({});
        timeRangeSlider.setBounds({});
        return;
    }
    const auto plotBounds = getPlotBounds().toNearestInt();
    const auto width = ana::ui::textControlWidth(10);
    const auto y = plotBounds.getBottom() - ana::ui::controlHeight;
    const auto frequencyReadout = isEnabled(AnaModuleProcessor::specVerticalReadoutsParameterId)
        ? ana::ui::textControlWidth(8) + ana::ui::gap.pixels() : 0;
    timeStartReadoutLabel.setBounds(plotBounds.getX(), y, width, ana::ui::controlHeight);
    timeEndReadoutLabel.setBounds(plotBounds.getRight() - width - frequencyReadout, y,
                                  width, ana::ui::controlHeight);
    const auto verticalZoom = isEnabled(AnaModuleProcessor::specVerticalZoomParameterId)
        ? bandZoomSliderWidth + ana::ui::gap.pixels() : 0;
    timeRangeSlider.setBounds(isEnabled(AnaModuleProcessor::specHorizontalZoomParameterId)
        ? juce::Rectangle<int>(0, getHeight() - bandRangeSliderHeight,
                               getWidth() - verticalZoom, bandRangeSliderHeight)
        : juce::Rectangle<int>());
}

void AnaOfflineSpecView::mapResized()
{
    // Cache geometry follows the plot, but always spans the full source duration.
    const auto plotBounds = getPlotBounds().toNearestInt();
    if (spectrogramImage.isValid() && spectrogramImage.getWidth() == plotBounds.getWidth()
        && spectrogramImage.getHeight() == plotBounds.getHeight()) return;
    if (processor.getAnalyzerPageState() == ana::AnalyzerPage::spec)
        requestMapAnalysis();
    if (! spectrogramImage.isValid())
        rebuildSpectrogramImage();
    else
        mapImageRebuildPending = true;
}

juce::String AnaOfflineSpecView::getCursorTimeText(const double normalisedX) const
{
    const auto analysisResult = processor.getAnalysisResult();
    if (analysisResult == nullptr || analysisResult->durationSeconds <= 0.0) return {};
    return formatMapTime(analysisResult->startTimeSeconds + analysisResult->durationSeconds
        * (timeRangeStart + normalisedX * (timeRangeEnd - timeRangeStart)));
}

void AnaOfflineSpecView::requestMapAnalysis()
{
    // Time Overlap oversamples the plot-width base raster; it is not FFT-window
    // overlap. The rows do not depend on the monitor mode: all channel variants
    // are calculated in one pass, so switching ST/LR/L/R/MS/M/S is render-only.
    const auto plotBounds = getPlotBounds();
    const auto columns = std::max(1, static_cast<int>(std::ceil(plotBounds.getWidth())));
    const auto rows = std::max({ 1, static_cast<int>(ana::offline::SpectrogramMap::minimumRowCount),
                                 static_cast<int>(std::ceil(plotBounds.getHeight())) });
    processor.requestOfflineAnalysis(static_cast<size_t>(columns), false, true, static_cast<size_t>(rows));
}

void AnaOfflineSpecView::updateFrame()
{
    if (!isShowing()) return;
    updateCursorAndMode();
    if (!processor.isOfflineMode())
        return;
    if (updateMapSettings().any)
        mapImageRebuildPending = true;

    if (viewMode == ViewMode::map)
    {
        if (processor.getAnalyzerPageState() != ana::AnalyzerPage::spec)
            return;
        // Keep a full-duration cache; horizontal time zoom remains render-only.
        requestMapAnalysis();
        if (updateOfflineRevision(processor, displayedRevision))
        {
            if (displayedRevision == 0)
                spectrogramImage = {};
            mapImageRebuildPending = true;
            repaint();
        }

        const auto monitorMode = readSpecMonitorMode(processor);
        if (renderedMonitorMode != ana::spec::monitorModeIndex(monitorMode)
            || renderedSplitView != isSplit(monitorMode, true))
            mapImageRebuildPending = true;
        if (std::exchange(mapImageRebuildPending, false))
            rebuildSpectrogramImage();
        return;
    }

    const auto firstGraphType = static_cast<int>(readOfflineFirstSpecDisplayType(processor));
    if (displayedFirstGraphType != firstGraphType)
    {
        displayedFirstGraphType = firstGraphType;
        repaint();
    }
    processor.requestOfflineAnalysis(size_t { 1 });
    if (updateOfflineRevision(processor, displayedRevision))
        repaint();
}

void AnaOfflineSpecView::refreshControls()
{
    AnaSpectrumView::refreshControls();
    const auto mapMode = viewMode == ViewMode::map;
    const auto showReadouts = mapMode && isEnabled(AnaModuleProcessor::specHorizontalReadoutsParameterId);
    timeRangeSlider.setVisible(mapMode && isEnabled(AnaModuleProcessor::specHorizontalZoomParameterId));
    timeStartReadoutLabel.setVisible(showReadouts);
    timeEndReadoutLabel.setVisible(showReadouts);
}

void AnaOfflineSpecView::viewModeChanged()
{
    if (viewMode != ViewMode::map) return;
    if (processor.getAnalyzerPageState() == ana::AnalyzerPage::spec)
        requestMapAnalysis();
    mapImageRebuildPending = true;
}

void AnaOfflineSpecView::syncRangeSliders()
{
    timeRangeStart = readParameterValue(processor, AnaModuleProcessor::specMapTimeRangeStartParameterId, 0.0f);
    timeRangeEnd = readParameterValue(processor, AnaModuleProcessor::specMapTimeRangeEndParameterId, 1.0f);
    if (timeRangeEnd < timeRangeStart)
        std::swap(timeRangeStart, timeRangeEnd);
    {
        const juce::ScopedValueSetter<bool> guard(synchronisingRanges, true);
        timeRangeSlider.setRange(timeRangeStart, timeRangeEnd);
    }
    AnaSpectrumView::syncRangeSliders();
    updateTimeReadouts();
}

void AnaOfflineSpecView::updateTimeRangeFromSlider()
{
    timeRangeStart = timeRangeSlider.getRangeStart();
    timeRangeEnd = timeRangeSlider.getRangeEnd();
    setParameterPlainValue(processor, AnaModuleProcessor::specMapTimeRangeStartParameterId, timeRangeStart);
    setParameterPlainValue(processor, AnaModuleProcessor::specMapTimeRangeEndParameterId, timeRangeEnd);
    updateTimeReadouts();
    mapImageRebuildPending = true;
    repaint();
}

void AnaOfflineSpecView::updateTimeReadouts()
{
    const auto start = getCursorTimeText(0.0), end = getCursorTimeText(1.0);
    timeStartReadoutLabel.setText(start.isNotEmpty() ? start : "00:00.000", juce::dontSendNotification);
    timeEndReadoutLabel.setText(end.isNotEmpty() ? end : "00:00.000", juce::dontSendNotification);
}
