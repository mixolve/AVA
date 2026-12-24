#include "SpecOfflineView.h"
#include "SpecDisplay.h"
#include "SpecNoteNames.h"
#include "SpecSettings.h"
#include "SpecAveragingAndSmoothing.h"
#include "AnalyzerViewUtilities.h"
#include "SpecMapFrequencyScale.h"
#include "GraphColours.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using namespace ana::ui::analyzer_detail;
using namespace ana::spec::display;

namespace
{
constexpr int cursorNotePadding = 4;

}

AnaOfflineSpecView::AnaOfflineSpecView(AnaModuleProcessor& processorRef,
                                     std::vector<ana::spec::SpectrumSnapshot>& snapshotData)
    : processor(processorRef),
      frequencyLowControl(processorRef.getParameters(), AnaModuleProcessor::specLowParameterId,
                          "LOW", [] (const double value) { return formatReadoutFrequency(value); }),
      frequencyHighControl(processorRef.getParameters(), AnaModuleProcessor::specHighParameterId,
                           "HIGH", [] (const double value) { return formatReadoutFrequency(value); }),
      rangeLowControl(processorRef.getParameters(), AnaModuleProcessor::specRangeLowParameterId,
                      "RANGE-LOW", [] (const double value) { return formatReadoutLevel(value); }),
      rangeHighControl(processorRef.getParameters(), AnaModuleProcessor::specRangeHighParameterId,
                       "RANGE-HIGH", [] (const double value) { return formatReadoutLevel(value); }),
      snapshots(snapshotData)
{
    setName(processor.isSpecMapView() ? "spec-map-graph" : "spec-freq-graph");
    frequencyRangeSlider.setComponentID("spec-frequency-range");
    verticalRangeSlider.setComponentID("spec-level-range");

    for (auto* component : std::array<juce::Component*, 6> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl,
             &frequencyRangeSlider, &verticalRangeSlider })
        addAndMakeVisible(*component);
    mapTimeRangeSlider.setComponentID("spec-time-range");
    addAndMakeVisible(mapTimeRangeSlider);

    configureCursorReadoutLabel(cursorReadoutLabel);
    addAndMakeVisible(cursorReadoutLabel);

    configureCursorReadoutLabel(cursorNoteReadoutLabel);
    cursorNoteReadoutLabel.setBorderSize(
        juce::BorderSize<int>(1, cursorNotePadding, 1, cursorNotePadding));
    addAndMakeVisible(cursorNoteReadoutLabel);

    configureCursorReadoutLabel(cursorVerticalReadoutLabel);
    addAndMakeVisible(cursorVerticalReadoutLabel);

    configureCursorReadoutLabel(mapTimeStartReadoutLabel, ana::ui::dark);
    configureCursorReadoutLabel(mapTimeEndReadoutLabel, ana::ui::dark);
    mapTimeStartReadoutLabel.setText("00:00.000", juce::dontSendNotification);
    mapTimeEndReadoutLabel.setText("00:00.000", juce::dontSendNotification);
    addAndMakeVisible(mapTimeStartReadoutLabel);
    addAndMakeVisible(mapTimeEndReadoutLabel);

    viewMode = processor.isSpecMapView() ? ViewMode::map : ViewMode::frequency;

    for (auto* control : std::array<AnaParameterControl*, 4> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl })
    {
        control->setCompact(true);
        control->setRangeAdjustmentEnabled(false);
    }

    const auto frequencyChanged = [this]
    {
        if (viewMode == ViewMode::map)
            scheduleMapImageRebuild();
        repaint();
    };
    frequencyLowControl.onValueChanged = frequencyChanged;
    frequencyHighControl.onValueChanged = frequencyChanged;
    rangeLowControl.onValueChanged = [this] { repaint(); };
    rangeHighControl.onValueChanged = [this] { repaint(); };

    frequencyRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateFrequencyRangeFromSlider();
    };
    mapTimeRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateMapTimeRangeFromSlider();
    };
    mapTimeRangeSlider.onDragEnded = [this]
    {
        // Zoom is render-only; ending a drag must not schedule audio analysis.
        if (viewMode == ViewMode::map)
            scheduleMapImageRebuild();
    };
    verticalRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateVerticalRangeFromSlider();
    };

    // Seed only from a result belonging to the current offline page. The
    // raster is regenerated from that result on the first display frame.
    if (const auto analysisResult = processor.getAnalysisResult())
        if (analysisResult->specMapMode) scheduleMapImageRebuild();

    frame.start();
}

bool AnaOfflineSpecView::captureSnapshot(const size_t snapshotIndex)
{
    if (snapshotIndex >= snapshots.size())
        return false;

    ana::spec::SpectrumSnapshot captured;
    captured.name = snapshots[snapshotIndex].name;
    captured.colour = snapshots[snapshotIndex].colour;
    captured.gainDb = snapshots[snapshotIndex].gainDb;

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto [firstChannel, secondChannel] = specChannelsForMode(monitorMode);

    const auto useSplitView = ana::spec::supportsSplitView(monitorMode);
    captured.drawSecondGraph = useSplitView;

    const auto analysisResult = processor.getAnalysisResult();
    if (analysisResult == nullptr || analysisResult->spec == nullptr)
        return false;
    const auto* displayedSpec = analysisResult->spec.get();
    captured.sampleRate = analysisResult->sampleRate;

    const auto firstType = readOfflineFirstSpecDisplayType(processor);
    displayedSpec->copySpectrum(firstChannel, firstType, captured.primary, captured.fftSize);

    if (captured.drawSecondGraph)
    {
        auto secondaryFftSize = 0;
        const auto secondType = readSpecDisplayType(processor, AnaModuleProcessor::specSecondGraphTypeParameterId);
        displayedSpec->copySpectrum(secondChannel, secondType, captured.secondary, secondaryFftSize);
        if (secondaryFftSize != captured.fftSize)
        {
            captured.secondary.clear();
            captured.drawSecondGraph = false;
        }
    }

    captured.hasData = captured.fftSize > 0 && ! captured.primary.empty();
    if (! captured.hasData)
        return false;

    captured.visible = true;
    snapshots[snapshotIndex] = std::move(captured);
    repaint();
    return true;
}

void AnaOfflineSpecView::paint(juce::Graphics& graphics)
{
    graphics.fillAll(ana::ui::windowBackground);
    const auto plotBounds = getPlotBounds();
    if (plotBounds.isEmpty())
        return;

    if (viewMode == ViewMode::map)
    {
        const auto& image = offlineSpectrogramImage;
        if (image.isValid())
            graphics.drawImage(image, plotBounds);

        const auto monitorMode = readSpecMonitorMode(processor);
        const auto useSplitView = ana::spec::supportsSplitView(monitorMode);
        if (useSplitView)
        {
            graphics.setColour(ana::ui::white);
            graphics.fillRect(plotBounds.getX(), plotBounds.getCentreY(),
                              plotBounds.getWidth(), 1.0f);
        }

        const auto* cursorReadout = processor.getRawParameterValue(
            AnaModuleProcessor::specCursorReadoutParameterId);
        const auto* cursorVertical = processor.getRawParameterValue(
            AnaModuleProcessor::specCursorVerticalReadoutParameterId);
        const auto showHorizontalCursor = cursorReadout == nullptr
            || cursorReadout->load(std::memory_order_relaxed) >= 0.5f;
        const auto showVerticalCursor = cursorVertical == nullptr
            || cursorVertical->load(std::memory_order_relaxed) >= 0.5f;
        const auto* cursorNotes = processor.getRawParameterValue(AnaModuleProcessor::specCursorNotesParameterId);
        const auto showNotes = cursorNotes == nullptr || cursorNotes->load(std::memory_order_relaxed) >= 0.5f;
        if (cursorInside && (showHorizontalCursor || showVerticalCursor || showNotes))
        {
            const auto cursorPane = splitPaneForCursor(plotBounds, cursorPosition.y, useSplitView);
            graphics.setColour(ana::ui::white.withAlpha(0.65f));
            if (showVerticalCursor)
                graphics.drawLine(cursorPane.getX(), cursorPosition.y,
                                  cursorPane.getRight(), cursorPosition.y, 0.5f);
            if (showHorizontalCursor)
                graphics.drawLine(cursorPosition.x, plotBounds.getY(),
                                  cursorPosition.x, plotBounds.getBottom(), 0.5f);
        }
        return;
    }

    int fftSize = 0;
    auto sampleRate = processor.getSpecProcessor().getSampleRate();

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto [firstChannel, secondChannel] = specChannelsForMode(monitorMode);
    const auto useSplitView = ana::spec::supportsSplitView(monitorMode);
    const auto drawSecondGraph = useSplitView;
    const auto firstType = readOfflineFirstSpecDisplayType(processor);
    const auto secondType = readSpecDisplayType(processor, AnaModuleProcessor::specSecondGraphTypeParameterId);
    const auto firstColour = readGraphColour(processor,
        AnaModuleProcessor::specFirstGraphColourParameterId, ana::ui::defaultFirstGraphColourIndex);
    const auto secondColour = readGraphColour(processor,
        AnaModuleProcessor::specSecondGraphColourParameterId, ana::ui::defaultSecondGraphColourIndex);
    const auto graphOpacity = readGraphOpacity(processor);
    const auto* firstGraph = processor.getRawParameterValue(AnaModuleProcessor::specFirstGraphParameterId);
    const auto drawFirstGraph = firstGraph == nullptr || firstGraph->load(std::memory_order_relaxed) >= 0.5f;
    const auto copySpectra = [&] (const ana::spec::SpecProcessor& spec)
    {
        spec.copySpectrum(firstChannel, firstType, primarySpec, fftSize);
        if (drawSecondGraph)
            spec.copySpectrum(secondChannel, secondType, secondarySpec, fftSize);
    };
    if (const auto analysisResult = processor.getAnalysisResult();
        analysisResult != nullptr && analysisResult->spec != nullptr)
    {
        sampleRate = analysisResult->sampleRate;
        copySpectra(*analysisResult->spec);
    }

    if (useSplitView)
    {
        auto upperBounds = plotBounds;
        constexpr float dividerHeight = 1.0f;
        upperBounds.setHeight((plotBounds.getHeight() - dividerHeight) * 0.5f);
        auto lowerBounds = upperBounds.withY(upperBounds.getBottom() + dividerHeight);

        for (const auto& snapshot : snapshots)
        {
            if (! snapshot.visible || ! snapshot.hasData)
                continue;

            if (snapshot.drawSecondGraph)
                drawSpec(processor, graphics, snapshot.secondary, snapshot.fftSize, snapshot.sampleRate,
                         lowerBounds, snapshot.colour, ana::ui::dark, false, snapshot.gainDb);
            drawSpec(processor, graphics, snapshot.primary, snapshot.fftSize, snapshot.sampleRate,
                     upperBounds, snapshot.colour, ana::ui::dark, false, snapshot.gainDb);
        }

        graphics.setColour(ana::ui::white);
        graphics.fillRect(plotBounds.getX(), upperBounds.getBottom(), plotBounds.getWidth(), dividerHeight);
        drawSpec(processor, graphics, secondarySpec, fftSize, sampleRate, lowerBounds,
                     secondColour, secondColour.withAlpha(graphOpacity));
        if (drawFirstGraph)
            drawSpec(processor, graphics, primarySpec, fftSize, sampleRate, upperBounds,
                     firstColour, firstColour.withAlpha(graphOpacity));
    }
    else
    {
        for (const auto& snapshot : snapshots)
        {
            if (! snapshot.visible || ! snapshot.hasData)
                continue;

            if (snapshot.drawSecondGraph)
                drawSpec(processor, graphics, snapshot.secondary, snapshot.fftSize, snapshot.sampleRate,
                         plotBounds, snapshot.colour, ana::ui::dark, false, snapshot.gainDb);
            drawSpec(processor, graphics, snapshot.primary, snapshot.fftSize, snapshot.sampleRate,
                     plotBounds, snapshot.colour, ana::ui::dark, false, snapshot.gainDb);
        }

        if (drawSecondGraph)
            drawSpec(processor, graphics, secondarySpec, fftSize, sampleRate, plotBounds,
                         secondColour, secondColour.withAlpha(graphOpacity));
        if (drawFirstGraph)
            drawSpec(processor, graphics, primarySpec, fftSize, sampleRate, plotBounds,
                     firstColour, firstColour.withAlpha(graphOpacity));
    }

    const auto* cursorReadout = processor.getRawParameterValue(
        AnaModuleProcessor::specCursorReadoutParameterId);
    const auto* cursorVertical = processor.getRawParameterValue(
        AnaModuleProcessor::specCursorVerticalReadoutParameterId);
    const auto* cursorNotes = processor.getRawParameterValue(
        AnaModuleProcessor::specCursorNotesParameterId);
    const auto showHorizontalCursor = cursorReadout == nullptr
        || cursorReadout->load(std::memory_order_relaxed) >= 0.5f;
    const auto showVerticalCursor = cursorVertical == nullptr
        || cursorVertical->load(std::memory_order_relaxed) >= 0.5f;
    const auto showCursorNotes = cursorNotes == nullptr
        || cursorNotes->load(std::memory_order_relaxed) >= 0.5f;
    if (cursorInside && (showHorizontalCursor || showVerticalCursor || showCursorNotes))
    {
        const auto cursorPane = splitPaneForCursor(plotBounds, cursorPosition.y, useSplitView);
        graphics.setColour(ana::ui::white);
        if (showHorizontalCursor)
            graphics.drawLine(cursorPosition.x, plotBounds.getY(), cursorPosition.x, plotBounds.getBottom(), 0.5f);
        if (showVerticalCursor)
            graphics.drawLine(cursorPane.getX(), cursorPosition.y, cursorPane.getRight(), cursorPosition.y, 0.5f);
    }
}

void AnaOfflineSpecView::resized()
{
    const auto plotBounds = getPlotBounds().toNearestInt();
    const auto readVisibility = [this] (const char* parameterId)
    {
        const auto* value = processor.getRawParameterValue(parameterId);
        return value == nullptr || value->load(std::memory_order_relaxed) >= 0.5f;
    };
    const auto freqMode = viewMode == ViewMode::frequency;
    const auto mapMode = viewMode == ViewMode::map;
    const auto showCursorHorizontal = (freqMode || mapMode)
        && readVisibility(AnaModuleProcessor::specCursorReadoutParameterId);
    const auto showCursorNotes = readVisibility(AnaModuleProcessor::specCursorNotesParameterId);
    const auto showCursorVertical = (freqMode || mapMode)
        && readVisibility(AnaModuleProcessor::specCursorVerticalReadoutParameterId);
    const auto showHorizontalZoom = (freqMode || mapMode)
        && readVisibility(AnaModuleProcessor::specHorizontalZoomParameterId);
    const auto showVerticalZoom = (freqMode || mapMode)
        && readVisibility(AnaModuleProcessor::specVerticalZoomParameterId);
    const auto showVerticalReadouts = readVisibility(AnaModuleProcessor::specVerticalReadoutsParameterId);
    const auto frequencyReadoutWidth = ana::ui::textControlWidth(8);
    const auto levelReadoutWidth = ana::ui::textControlWidth(7);
    const auto timeReadoutWidth = ana::ui::textControlWidth(10);
    const auto mapCursorTimeWidth = timeReadoutWidth;
    const auto mapCursorFrequencyWidth = frequencyReadoutWidth;
    const auto readoutY = plotBounds.getBottom() - ana::ui::controlHeight;
    const auto graphRight = plotBounds.getRight();
    const auto rangeReadoutWidth = mapMode ? frequencyReadoutWidth
        : (freqMode ? levelReadoutWidth : 0);
    auto topArea = juce::Rectangle<int>(plotBounds.getX(), plotBounds.getY(),
                                        plotBounds.getWidth(), ana::ui::controlHeight);
    topArea.removeFromLeft(ana::ui::analyzer_detail::topLeftOverlayWidth(*this));
    auto topReadouts = topArea.removeFromRight(rangeReadoutWidth);
    if (rangeReadoutWidth > 0)
        ana::ui::gap.removeFromRight(topArea);

    if (rangeReadoutWidth > 0)
    {
        ana::ui::FixedGapRow topReadoutControls(topReadouts);
        if (mapMode)
        {
            frequencyHighControl.setBounds(
                topReadoutControls.takeLeft(frequencyReadoutWidth));
            rangeHighControl.setBounds({});
        }
        else
        {
            rangeHighControl.setBounds(topReadoutControls.takeLeft(levelReadoutWidth));
        }
    }
    else
    {
        if (! freqMode)
            frequencyHighControl.setBounds({});
        rangeHighControl.setBounds({});
    }

    if (freqMode)
    {
        frequencyLowControl.setBounds(plotBounds.getX(), readoutY,
                                      frequencyReadoutWidth, ana::ui::controlHeight);
        frequencyHighControl.setBounds(graphRight - frequencyReadoutWidth
                                           - (showVerticalReadouts ? levelReadoutWidth + ana::ui::gap.pixels() : 0), readoutY,
                                       frequencyReadoutWidth, ana::ui::controlHeight);
        rangeLowControl.setBounds(graphRight - levelReadoutWidth, readoutY,
                                  levelReadoutWidth, ana::ui::controlHeight);
        mapTimeStartReadoutLabel.setBounds({});
        mapTimeEndReadoutLabel.setBounds({});
    }
    else if (mapMode)
    {
        frequencyLowControl.setBounds(graphRight - frequencyReadoutWidth, readoutY,
                                      frequencyReadoutWidth, ana::ui::controlHeight);
        rangeLowControl.setBounds({});
        if (mapMode)
        {
            mapTimeStartReadoutLabel.setBounds(plotBounds.getX(), readoutY,
                                               timeReadoutWidth, ana::ui::controlHeight);
            mapTimeEndReadoutLabel.setBounds(graphRight - timeReadoutWidth
                                                 - (showVerticalReadouts ? frequencyReadoutWidth + ana::ui::gap.pixels() : 0),
                                             readoutY, timeReadoutWidth,
                                             ana::ui::controlHeight);
        }
        else
        {
            mapTimeStartReadoutLabel.setBounds({});
            mapTimeEndReadoutLabel.setBounds({});
        }
    }

    const auto cursorNoteWidth = ana::ui::textControlWidth(4)
        - 2 * (ana::ui::textPadding - cursorNotePadding);
    if (freqMode)
    {
        ana::ui::analyzer_detail::layoutCursorReadoutsAtTop(topArea, plotBounds, {
            { &cursorReadoutLabel, showCursorHorizontal ? frequencyReadoutWidth : 0 },
            { &cursorNoteReadoutLabel, showCursorNotes ? cursorNoteWidth : 0 },
            { &cursorVerticalReadoutLabel, showCursorVertical ? levelReadoutWidth : 0 }
        });
    }
    else if (mapMode)
    {
        ana::ui::analyzer_detail::layoutCursorReadoutsAtTop(topArea, plotBounds, {
            { &cursorVerticalReadoutLabel, showCursorVertical ? mapCursorFrequencyWidth : 0 },
            { &cursorNoteReadoutLabel, showCursorNotes ? cursorNoteWidth : 0 },
            { &cursorReadoutLabel, showCursorHorizontal ? mapCursorTimeWidth : 0 }
        });
    }
    else
    {
        cursorReadoutLabel.setBounds({});
        cursorNoteReadoutLabel.setBounds({});
        cursorVerticalReadoutLabel.setBounds({});
    }

    const auto horizontalZoomWidth = getWidth() - (showVerticalZoom
        ? bandZoomSliderWidth + ana::ui::gap.pixels() : 0);
    frequencyRangeSlider.setBounds(showHorizontalZoom && freqMode
        ? juce::Rectangle<int>(0, getHeight() - bandRangeSliderHeight,
                               horizontalZoomWidth, bandRangeSliderHeight)
        : juce::Rectangle<int>());
    mapTimeRangeSlider.setBounds(showHorizontalZoom && mapMode
        ? juce::Rectangle<int>(0, getHeight() - bandRangeSliderHeight,
                               horizontalZoomWidth, bandRangeSliderHeight)
        : juce::Rectangle<int>());
    verticalRangeSlider.setBounds(showVerticalZoom
        ? juce::Rectangle<int>(getWidth() - bandZoomSliderWidth, 0,
                               bandZoomSliderWidth, getHeight())
        : juce::Rectangle<int>());

    if (mapMode)
    {
        {
            const auto analysisGeometryChanged = ! offlineSpectrogramImage.isValid()
                || offlineSpectrogramImage.getWidth() != plotBounds.getWidth()
                || offlineSpectrogramImage.getHeight() != plotBounds.getHeight();

            // Cache geometry follows the plot, but always spans the full source duration.
            if (analysisGeometryChanged
                && processor.getAnalyzerPageState() == ana::AnalyzerPage::spec)
                processor.requestOfflineAnalysis(getOfflineMapColumnCount(), false, true,
                                                 getOfflineMapRowCount());

            if (analysisGeometryChanged)
            {
                if (! offlineSpectrogramImage.isValid())
                    rebuildOfflineSpectrogramImage();
                else
                    scheduleMapImageRebuild();
            }
        }
    }

    syncRangeSliders();
}

void AnaOfflineSpecView::mouseMove(const juce::MouseEvent& event)
{
    ana::ui::analyzer_detail::handleCursorHover(
        *this, cursorInside, cursorPosition, getPlotBounds(), event.position,
        [this] { updateCursorReadouts(); });
}

void AnaOfflineSpecView::updateCursorReadouts()
{
    if (getPlotBounds().isEmpty())
    {
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
        return;
    }
    if (!cursorInside)
        return;
    {
        const auto plotBounds = getPlotBounds();
        const auto frequencyRange = readSpecFrequencyRange(processor);
        const auto lowFrequency = frequencyRange.low;
        const auto highFrequency = frequencyRange.high;
        const auto monitorMode = readSpecMonitorMode(processor);
        const auto useSplitView = ana::spec::supportsSplitView(monitorMode);
        const auto cursorPane = splitPaneForCursor(plotBounds, cursorPosition.y, useSplitView);

        if (viewMode == ViewMode::map)
        {
            // In SPLIT, map cursor Y within the hovered pane's full frequency axis.
            const auto normalisedY = juce::jlimit(0.0f, 1.0f,
                (cursorPosition.y - cursorPane.getY()) / std::max(1.0f, cursorPane.getHeight()));
            lastCursorFrequency = ana::frequency_scale::frequencyAt(
                readSpecFrequencyScale(processor), lowFrequency, highFrequency,
                1.0f - normalisedY);
            cursorNoteReadoutLabel.setText(ana::ui::cursorNoteName(lastCursorFrequency), juce::dontSendNotification);
            cursorVerticalReadoutLabel.setText(formatReadoutFrequency(lastCursorFrequency),
                                               juce::dontSendNotification);

            const auto normalisedX = juce::jlimit(0.0f, 1.0f,
                (cursorPosition.x - plotBounds.getX()) / plotBounds.getWidth());
            if (const auto analysisResult = processor.getAnalysisResult();
                analysisResult != nullptr && analysisResult->durationSeconds > 0.0)
            {
                const auto visibleNormalised = mapTimeRangeStart
                    + normalisedX * (mapTimeRangeEnd - mapTimeRangeStart);
                const auto seconds = analysisResult->startTimeSeconds
                    + analysisResult->durationSeconds * visibleNormalised;
                cursorReadoutLabel.setText(formatMapTime(seconds), juce::dontSendNotification);
            }
            return;
        }

        const auto normalisedX = juce::jlimit(0.0f, 1.0f,
                                              (cursorPosition.x - plotBounds.getX())
                                                  / plotBounds.getWidth());
        lastCursorFrequency = ana::frequency_scale::frequencyAt(
            readSpecFrequencyScale(processor), lowFrequency, highFrequency, normalisedX);
        cursorReadoutLabel.setText(formatReadoutFrequency(lastCursorFrequency), juce::dontSendNotification);
        cursorNoteReadoutLabel.setText(ana::ui::cursorNoteName(lastCursorFrequency), juce::dontSendNotification);
        const auto displayRange = readSpecDisplayRange(processor);
        const auto lowRange = displayRange.low;
        const auto highRange = displayRange.high;
        const auto normalisedY = juce::jlimit(0.0f, 1.0f,
            (cursorPosition.y - cursorPane.getY()) / std::max(1.0f, cursorPane.getHeight()));
        cursorVerticalReadoutLabel.setText(formatReadoutLevel(
                                               highRange - normalisedY * (highRange - lowRange)),
                                           juce::dontSendNotification);
    }
}

void AnaOfflineSpecView::mouseExit(const juce::MouseEvent& event)
{
    ana::ui::analyzer_detail::handleCursorExit(*this, event.getScreenPosition(), cursorInside,
        cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    repaint();
}

juce::Rectangle<float> AnaOfflineSpecView::getPlotBounds() const noexcept
{
    return ana::ui::analyzer_detail::specPlotBounds(
        *this, processor, viewMode == ViewMode::frequency,
        viewMode == ViewMode::map, true);
}

size_t AnaOfflineSpecView::getOfflineMapColumnCount() const noexcept
{
    // Time Overlap oversamples the plot-width base raster; it is not FFT-window overlap.
    return static_cast<size_t>(std::max(1,
        static_cast<int>(std::ceil(getPlotBounds().getWidth()))));
}

size_t AnaOfflineSpecView::getOfflineMapRowCount() const noexcept
{
    // Keep analysis geometry independent of monitor mode. All channel variants are
    // calculated in one pass, so switching ST/LR/L/R/MS/M/S is render-only.
    const auto height = std::max(1, static_cast<int>(std::ceil(getPlotBounds().getHeight())));
    return static_cast<size_t>(std::max(
        static_cast<int>(ana::offline::SpectrogramMap::minimumRowCount), height));
}

void AnaOfflineSpecView::updateFrame()
{
    if (!isShowing()) return;
    if (!isInsidePluginWindow(*this, juce::Desktop::getMousePosition()))
    {
        cursorInside = false;
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    }
    if (!processor.isOfflineMode())
        return;
    const auto restoredViewMode = processor.isSpecMapView()
        ? ViewMode::map : ViewMode::frequency;
    if (restoredViewMode != viewMode)
        setViewMode(restoredViewMode);

    syncRangeSliders();

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto displayRange = readSpecDisplayRange(processor);
    const auto lowRange = displayRange.low;
    const auto highRange = displayRange.high;
    const auto slope = displayRange.slope;
    const auto frequencyScale = readSpecFrequencyScale(processor);
    const auto colourMap = readSpecColourMap(processor);
    const auto rangeChanged = ! juce::approximatelyEqual(renderedMapRangeLow, lowRange)
        || ! juce::approximatelyEqual(renderedMapRangeHigh, highRange);
    const auto slopeChanged = ! juce::approximatelyEqual(renderedMapSlope, slope);
    const auto highQuality = readParameterValue(
        processor, AnaModuleProcessor::specMapHighQualityRenderingParameterId, 1.0f) >= 0.5f;
    const auto highQualityChanged = renderedMapHighQuality != (highQuality ? 1 : 0);
    const auto mapLeftToRight = readParameterValue(
        processor, AnaModuleProcessor::specMapLeftToRightParameterId, 0.0f) >= 0.5f;
    const auto mapDirectionChanged = renderedMapLeftToRight != (mapLeftToRight ? 1 : 0);
    const auto frequencyScaleChanged = renderedMapFrequencyScale
        != static_cast<int>(frequencyScale);
    const auto colourMapChanged = renderedMapColourMap != static_cast<int>(colourMap);
    if (viewMode == ViewMode::map
        && (rangeChanged || slopeChanged || highQualityChanged || mapDirectionChanged
            || frequencyScaleChanged || colourMapChanged))
    {
        scheduleMapImageRebuild();
        renderedMapHighQuality = highQuality ? 1 : 0;
        renderedMapLeftToRight = mapLeftToRight ? 1 : 0;
        renderedMapFrequencyScale = static_cast<int>(frequencyScale);
        renderedMapColourMap = static_cast<int>(colourMap);
    }

    {
        if (processor.getAnalyzerPageState() != ana::AnalyzerPage::spec)
            return;

        if (viewMode == ViewMode::map)
        {
            // Keep a full-duration cache; horizontal time zoom remains render-only.
            processor.requestOfflineAnalysis(getOfflineMapColumnCount(), false, true,
                                             getOfflineMapRowCount());

            if (updateOfflineRevision(processor, displayedOfflineRevision))
            {
                if (displayedOfflineRevision == 0) {
                    offlineSpectrogramImage = {};
                }
                scheduleMapImageRebuild();
                repaint();
            }

            const auto useSplit = ana::spec::supportsSplitView(monitorMode);
            if (renderedOfflineMonitorMode != ana::spec::monitorModeIndex(monitorMode)
                || renderedOfflineSplitView != useSplit)
                scheduleMapImageRebuild();

            if (mapImageRebuildPending)
            {
                mapImageRebuildPending = false;
                rebuildOfflineSpectrogramImage();
            }
        }
        else
        {
            const auto firstGraphType = static_cast<int>(readOfflineFirstSpecDisplayType(processor));
            if (displayedFirstGraphType != firstGraphType)
            {
                displayedFirstGraphType = firstGraphType;
                repaint();
            }
            processor.requestOfflineAnalysis(size_t { 1 });
            if (updateOfflineRevision(processor, displayedOfflineRevision))
            {
                repaint();
            }
        }
        return;
    }
}

void AnaOfflineSpecView::refreshControls()
{
    const auto freqMode = viewMode == ViewMode::frequency;
    const auto mapMode = viewMode == ViewMode::map;
    const auto showHorizontalZoom = readParameterValue(processor, AnaModuleProcessor::specHorizontalZoomParameterId, 1.0f) >= 0.5f;
    const auto showVerticalZoom = readParameterValue(processor, AnaModuleProcessor::specVerticalZoomParameterId, 1.0f) >= 0.5f;
    const auto showHorizontalReadouts = readParameterValue(processor, AnaModuleProcessor::specHorizontalReadoutsParameterId, 1.0f) >= 0.5f;
    const auto showVerticalReadouts = readParameterValue(processor, AnaModuleProcessor::specVerticalReadoutsParameterId, 1.0f) >= 0.5f;
    const auto showCursorHorizontal = readParameterValue(processor, AnaModuleProcessor::specCursorReadoutParameterId, 1.0f) >= 0.5f;
    const auto showCursorNotes = readParameterValue(processor, AnaModuleProcessor::specCursorNotesParameterId, 1.0f) >= 0.5f;
    const auto showCursorVertical = readParameterValue(processor, AnaModuleProcessor::specCursorVerticalReadoutParameterId, 1.0f) >= 0.5f;
    frequencyRangeSlider.setVisible(showHorizontalZoom && freqMode);
    mapTimeRangeSlider.setVisible(showHorizontalZoom && mapMode);
    verticalRangeSlider.setVisible(showVerticalZoom && (freqMode || mapMode));

    frequencyLowControl.setVisible((freqMode && showHorizontalReadouts)
        || (mapMode && showVerticalReadouts));
    frequencyHighControl.setVisible((freqMode && showHorizontalReadouts)
        || (mapMode && showVerticalReadouts));
    rangeLowControl.setVisible(freqMode && showVerticalReadouts);
    rangeHighControl.setVisible(freqMode && showVerticalReadouts);
    mapTimeStartReadoutLabel.setVisible(mapMode && showHorizontalReadouts);
    mapTimeEndReadoutLabel.setVisible(mapMode && showHorizontalReadouts);
    cursorReadoutLabel.setVisible((freqMode || mapMode) && showCursorHorizontal);
    cursorNoteReadoutLabel.setVisible(showCursorNotes);
    cursorVerticalReadoutLabel.setVisible((freqMode || mapMode) && showCursorVertical);
}

void AnaOfflineSpecView::setViewMode(const ViewMode nextViewMode)
{
    setName(nextViewMode == ViewMode::map ? "spec-map-graph" : "spec-freq-graph");
    if (viewMode == nextViewMode)
        return;

    viewMode = nextViewMode;
    cursorInside = false;
    // The pointer is still on MAP/FREQ, so no plot mouseMove arrives yet.
    // Discard readouts from the previous coordinate system immediately.
    clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    if (viewMode == ViewMode::map)
    {
        if (processor.getAnalyzerPageState() == ana::AnalyzerPage::spec)
            processor.requestOfflineAnalysis(getOfflineMapColumnCount(), false, true,
                                             getOfflineMapRowCount());
        scheduleMapImageRebuild();
    }
    resized();
    repaint();
}

void AnaOfflineSpecView::scheduleMapImageRebuild() noexcept
{
    mapImageRebuildPending = true;
}

void AnaOfflineSpecView::syncRangeSliders()
{
    refreshControls();
    mapTimeRangeStart = readParameterValue(processor, AnaModuleProcessor::specMapTimeRangeStartParameterId, 0.0f);
    mapTimeRangeEnd = readParameterValue(processor, AnaModuleProcessor::specMapTimeRangeEndParameterId, 1.0f);
    if (mapTimeRangeEnd < mapTimeRangeStart)
        std::swap(mapTimeRangeStart, mapTimeRangeEnd);

    {
        const juce::ScopedValueSetter<bool> guard(synchronisingRanges, true);
        syncZoomRanges(processor, viewMode == ViewMode::map, frequencyRangeSlider, verticalRangeSlider);
        mapTimeRangeSlider.setRange(mapTimeRangeStart, mapTimeRangeEnd);
    }
    updateCursorReadouts();
    updateMapTimeReadouts();
}

void AnaOfflineSpecView::updateFrequencyRangeFromSlider()
{
    ana::spec::display::applyFrequencySliderToRange(
        readSpecFrequencyScale(processor), frequencyRangeSlider,
        frequencyLowControl, frequencyHighControl);
    repaint();
}

void AnaOfflineSpecView::updateVerticalRangeFromSlider()
{
    if (viewMode == ViewMode::map)
    {
        ana::spec::display::applyVerticalSliderToFrequencyRange(
            readSpecFrequencyScale(processor), verticalRangeSlider,
            frequencyLowControl, frequencyHighControl);

        scheduleMapImageRebuild();
        repaint();
        return;
    }

    ana::spec::display::applyVerticalSliderToLevelRange(
        verticalRangeSlider, rangeLowControl, rangeHighControl);

    repaint();
}

void AnaOfflineSpecView::updateMapTimeRangeFromSlider()
{
    mapTimeRangeStart = mapTimeRangeSlider.getRangeStart();
    mapTimeRangeEnd = mapTimeRangeSlider.getRangeEnd();
    setParameterPlainValue(processor, AnaModuleProcessor::specMapTimeRangeStartParameterId,
                           mapTimeRangeStart);
    setParameterPlainValue(processor, AnaModuleProcessor::specMapTimeRangeEndParameterId,
                           mapTimeRangeEnd);
    updateMapTimeReadouts();

    scheduleMapImageRebuild();
    repaint();
}

void AnaOfflineSpecView::updateMapTimeReadouts()
{
    const auto analysisResult = processor.getAnalysisResult();
    if (analysisResult == nullptr || analysisResult->durationSeconds <= 0.0)
    {
        mapTimeStartReadoutLabel.setText("00:00.000", juce::dontSendNotification);
        mapTimeEndReadoutLabel.setText("00:00.000", juce::dontSendNotification);
        return;
    }
    mapTimeStartReadoutLabel.setText(
        formatMapTime(analysisResult->startTimeSeconds + analysisResult->durationSeconds * mapTimeRangeStart),
        juce::dontSendNotification);
    mapTimeEndReadoutLabel.setText(
        formatMapTime(analysisResult->startTimeSeconds + analysisResult->durationSeconds * mapTimeRangeEnd),
        juce::dontSendNotification);
}
