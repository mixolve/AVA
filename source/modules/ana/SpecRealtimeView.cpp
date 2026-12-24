#include "SpecRealtimeView.h"
#include "AnalyzerViewUtilities.h"

#include <algorithm>
#include <cmath>

using namespace ana::ui::analyzer_detail;
using namespace ana::spec::display;

AnaRealtimeSpecView::AnaRealtimeSpecView(AnaModuleProcessor& processorRef,
                                         std::vector<ana::spec::SpectrumSnapshot>& snapshotData)
    : AnaSpectrumView(processorRef, Source::realtime, snapshotData)
{
    processor.getSpecProcessor().setRealtimeMapMode(viewMode == ViewMode::map);
    frame.start();
}

void AnaRealtimeSpecView::clearSpectrogram()
{
    mapWriteColumn = 0;
    mapColumnAccumulator = 0.0;
    mapLastAdvanceMilliseconds = 0.0;
    std::fill(spectrogramLevels.begin(), spectrogramLevels.end(), ana::spec::SpecProcessor::minimumDecibels);
    if (spectrogramImage.isValid())
        spectrogramImage.clear(spectrogramImage.getBounds(), ana::ui::background);
    repaint();
}

void AnaRealtimeSpecView::mouseDown(const juce::MouseEvent& event)
{
    if (event.originalComponent != this || processor.getSpecProcessor().isFrozen()
        || ! isEnabled(AnaModuleProcessor::specResetClickParameterId, false))
        return;

    processor.clearSpecProcessor();
    if (viewMode == ViewMode::map)
        clearSpectrogram();
}

juce::String AnaRealtimeSpecView::getCursorTimeText(const double normalisedX) const
{
    const auto ageSeconds = (1.0 - normalisedX) * processor.getSpecMapTimeMilliseconds() * 0.001;
    return ageSeconds > 0.0005 ? "-" + formatMapTime(ageSeconds) : formatMapTime(0.0);
}

void AnaRealtimeSpecView::viewModeChanged()
{
    processor.getSpecProcessor().setRealtimeMapMode(viewMode == ViewMode::map);
    if (viewMode == ViewMode::map)
        resetSpectrogramImage();
}

void AnaRealtimeSpecView::updateFrame()
{
    // The audio processor continues collecting data while this view is hidden.
    // Do not build spectrogram textures or poll graph controls off-screen.
    if (!isShowing() || processor.isOfflineMode())
    {
        lastDisplayFrameMilliseconds = 0.0;
        mapLastAdvanceMilliseconds = 0.0;
        return;
    }
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto frameInterval = lastDisplayFrameMilliseconds > 0.0
        ? std::max(0.0, now - lastDisplayFrameMilliseconds) : 0.0;
    const auto frameElapsed = frameInterval <= 250.0 ? frameInterval : 0.0;
    lastDisplayFrameMilliseconds = now;
    updateCursorAndMode();

    const auto currentClearRevision = processor.getSpecProcessor().getClearRevision();
    if (displayedClearRevision != currentClearRevision)
    {
        displayedClearRevision = currentClearRevision;
        clearSpectrogram();
    }

    const auto mapTimeMilliseconds = processor.getSpecMapTimeMilliseconds();
    if (viewMode == ViewMode::map)
    {
        const auto changes = updateMapSettings();
        const auto mapTimeChanged = ! juce::approximatelyEqual(renderedMapTimeMilliseconds, mapTimeMilliseconds);
        renderedMapTimeMilliseconds = mapTimeMilliseconds;
        if (changes.geometry || mapTimeChanged)
            clearSpectrogram();
        if (changes.any || mapTimeChanged)
            mapImageRebuildPending = true;
    }

    if (viewMode == ViewMode::map && mapImageRebuildPending)
    {
        mapImageRebuildPending = false;
        rebuildSpectrogramImage();
        repaint();
    }

    const auto currentRevision = viewMode == ViewMode::map
        ? processor.getSpecProcessor().getMapRevision()
        : processor.getSpecProcessor().getRevision();
    if (displayedRevision != currentRevision)
    {
        displayedRevision = currentRevision;
        if (viewMode == ViewMode::map)
        {
            const auto rawElapsedMilliseconds = mapLastAdvanceMilliseconds > 0.0
                ? std::max(0.0, now - mapLastAdvanceMilliseconds) : frameElapsed;
            const auto elapsedMilliseconds = rawElapsedMilliseconds <= 250.0
                ? rawElapsedMilliseconds : frameElapsed;
            mapLastAdvanceMilliseconds = now;
            const auto mapWidth = std::max(1, juce::roundToInt(getPlotBounds().getWidth()));
            mapColumnAccumulator += elapsedMilliseconds * static_cast<double>(mapWidth)
                / std::max(1.0, mapTimeMilliseconds);
            const auto columnCount = static_cast<int>(std::floor(mapColumnAccumulator));
            if (columnCount > 0)
            {
                mapColumnAccumulator -= static_cast<double>(columnCount);
                appendSpectrogramFrame(columnCount);
            }
        }
        repaint();
    }
}
