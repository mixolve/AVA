#include "SpecRealtimeView.h"
#include "SpecRealtimeSplitView.h"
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
using ana::spec::realtime_detail::shouldUseSplitView;

namespace
{
constexpr int cursorNotePadding = 4;


}

AnaRealtimeSpecView::AnaRealtimeSpecView(AnaModuleProcessor& processorRef,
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

    configureCursorReadoutLabel(cursorReadoutLabel);
    addAndMakeVisible(cursorReadoutLabel);

    configureCursorReadoutLabel(cursorNoteReadoutLabel);
    cursorNoteReadoutLabel.setBorderSize(
        juce::BorderSize<int>(1, cursorNotePadding, 1, cursorNotePadding));
    addAndMakeVisible(cursorNoteReadoutLabel);

    configureCursorReadoutLabel(cursorVerticalReadoutLabel);
    addAndMakeVisible(cursorVerticalReadoutLabel);

    viewMode = processor.isSpecMapView() ? ViewMode::map : ViewMode::frequency;
    processor.getSpecProcessor().setRealtimeMapMode(viewMode == ViewMode::map);

    for (auto* control : std::array<AnaParameterControl*, 4> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl })
    {
        control->setCompact(true);
        control->setRangeAdjustmentEnabled(false);
    }

    const auto frequencyChanged = [this]
    {
        if (viewMode == ViewMode::map)
            clearSpectrogram();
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
    verticalRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateVerticalRangeFromSlider();
    };

    frame.start();
}

bool AnaRealtimeSpecView::captureSnapshot(const size_t snapshotIndex)
{
    if (snapshotIndex >= snapshots.size())
        return false;

    ana::spec::SpectrumSnapshot captured;
    captured.name = snapshots[snapshotIndex].name;
    captured.colour = snapshots[snapshotIndex].colour;
    captured.gainDb = snapshots[snapshotIndex].gainDb;

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto [firstChannel, secondChannel] = specChannelsForMode(monitorMode);
    const auto useSplitView = shouldUseSplitView(processor, monitorMode, false);
    const auto* secondGraphEnabled = processor.getRawParameterValue(
        AnaModuleProcessor::specSecondGraphParameterId);
    captured.drawSecondGraph = useSplitView || secondGraphEnabled == nullptr
        || secondGraphEnabled->load(std::memory_order_relaxed) >= 0.5f;

    const auto* displayedSpec = &processor.getSpecProcessor();
    captured.sampleRate = displayedSpec->getSampleRate();

    const auto firstType = readSpecDisplayType(processor, AnaModuleProcessor::specFirstGraphTypeParameterId);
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

void AnaRealtimeSpecView::clearSpectrogram()
{
    realtimeMapWriteColumn = 0;
    realtimeMapColumnAccumulator = 0.0;
    realtimeMapLastAdvanceMilliseconds = 0.0;
    std::fill(realtimeSpectrogramLevels.begin(), realtimeSpectrogramLevels.end(), ana::spec::SpecProcessor::minimumDecibels);
    if (spectrogramImage.isValid())
        spectrogramImage.clear(spectrogramImage.getBounds(), ana::ui::background);
    repaint();
}

void AnaRealtimeSpecView::paint(juce::Graphics& graphics)
{
    graphics.fillAll(ana::ui::windowBackground);
    const auto plotBounds = getPlotBounds();
    if (plotBounds.isEmpty())
        return;

    if (viewMode == ViewMode::map)
    {
        const auto& image = spectrogramImage;
        if (image.isValid())
            graphics.drawImage(image, plotBounds);

        const auto monitorMode = readSpecMonitorMode(processor);
        const auto useSplitView = shouldUseSplitView(processor, monitorMode, true);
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
    const auto useSplitView = shouldUseSplitView(processor, monitorMode, false);
    const auto* secondGraphEnabled = processor.getRawParameterValue(
        AnaModuleProcessor::specSecondGraphParameterId);
    const auto drawSecondGraph = useSplitView
        || secondGraphEnabled == nullptr
        || secondGraphEnabled->load(std::memory_order_relaxed) >= 0.5f;
    const auto firstType = readSpecDisplayType(processor, AnaModuleProcessor::specFirstGraphTypeParameterId);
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
    copySpectra(processor.getSpecProcessor());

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

void AnaRealtimeSpecView::resized()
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
    const auto showHorizontalZoom = freqMode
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
    }
    else if (mapMode)
    {
        frequencyLowControl.setBounds(graphRight - frequencyReadoutWidth, readoutY,
                                      frequencyReadoutWidth, ana::ui::controlHeight);
        rangeLowControl.setBounds({});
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
    verticalRangeSlider.setBounds(showVerticalZoom
        ? juce::Rectangle<int>(getWidth() - bandZoomSliderWidth, 0,
                               bandZoomSliderWidth, getHeight())
        : juce::Rectangle<int>());

    if (mapMode)
    {
        resetSpectrogramImage();
    }

    syncRangeSliders();
}

void AnaRealtimeSpecView::mouseDown(const juce::MouseEvent& event)
{
    const auto* resetClick = processor.getRawParameterValue(
        AnaModuleProcessor::specResetClickParameterId);
    if (event.originalComponent != this || processor.getSpecProcessor().isFrozen()
        || resetClick == nullptr || resetClick->load(std::memory_order_relaxed) < 0.5f)
        return;

    processor.clearSpecProcessor();
    if (viewMode == ViewMode::map)
        clearSpectrogram();
}

void AnaRealtimeSpecView::mouseMove(const juce::MouseEvent& event)
{
    ana::ui::analyzer_detail::handleCursorHover(
        *this, cursorInside, cursorPosition, getPlotBounds(), event.position,
        [this] { updateCursorReadouts(); });
}

void AnaRealtimeSpecView::updateCursorReadouts()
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
        const auto useSplitView = shouldUseSplitView(
            processor, monitorMode, viewMode == ViewMode::map);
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
            {
                const auto ageSeconds = (1.0 - static_cast<double>(normalisedX))
                    * processor.getSpecMapTimeMilliseconds() * 0.001;
                cursorReadoutLabel.setText(ageSeconds > 0.0005
                                               ? "-" + formatMapTime(ageSeconds)
                                               : formatMapTime(0.0),
                                           juce::dontSendNotification);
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

void AnaRealtimeSpecView::mouseExit(const juce::MouseEvent& event)
{
    ana::ui::analyzer_detail::handleCursorExit(*this, event.getScreenPosition(), cursorInside,
        cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    repaint();
}

juce::Rectangle<float> AnaRealtimeSpecView::getPlotBounds() const noexcept
{
    return ana::ui::analyzer_detail::specPlotBounds(
        *this, processor, viewMode == ViewMode::frequency,
        viewMode == ViewMode::map, false);
}

void AnaRealtimeSpecView::updateFrame()
{
    // The audio processor continues collecting data while this view is hidden.
    // Do not build spectrogram textures or poll graph controls off-screen.
    if (!isShowing() || processor.isOfflineMode())
    {
        lastDisplayFrameMilliseconds = 0.0;
        realtimeMapLastAdvanceMilliseconds = 0.0;
        return;
    }
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto frameInterval = lastDisplayFrameMilliseconds > 0.0
        ? std::max(0.0, now - lastDisplayFrameMilliseconds) : 0.0;
    const auto frameElapsed = frameInterval <= 250.0 ? frameInterval : 0.0;
    lastDisplayFrameMilliseconds = now;
    if (!isInsidePluginWindow(*this, juce::Desktop::getMousePosition()))
    {
        cursorInside = false;
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    }
    const auto restoredViewMode = processor.isSpecMapView()
        ? ViewMode::map : ViewMode::frequency;
    if (restoredViewMode != viewMode)
        setViewMode(restoredViewMode);

    syncRangeSliders();

    const auto currentClearRevision = processor.getSpecProcessor().getClearRevision();
    if (displayedClearRevision != currentClearRevision)
    {
        displayedClearRevision = currentClearRevision;
        clearSpectrogram();
    }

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
    const auto mapTimeMilliseconds = processor.getSpecMapTimeMilliseconds();
    const auto mapTimeChanged = ! juce::approximatelyEqual(
        renderedMapTimeMilliseconds, mapTimeMilliseconds);
    const auto frequencyScaleChanged = renderedMapFrequencyScale
        != static_cast<int>(frequencyScale);
    const auto colourMapChanged = renderedMapColourMap != static_cast<int>(colourMap);
    if (viewMode == ViewMode::map
        && (rangeChanged || slopeChanged || highQualityChanged || mapDirectionChanged || mapTimeChanged
            || frequencyScaleChanged || colourMapChanged))
    {
        if (highQualityChanged || mapDirectionChanged || frequencyScaleChanged || mapTimeChanged)
            clearSpectrogram();
        scheduleMapImageRebuild();
        renderedMapHighQuality = highQuality ? 1 : 0;
        renderedMapLeftToRight = mapLeftToRight ? 1 : 0;
        renderedMapFrequencyScale = static_cast<int>(frequencyScale);
        renderedMapColourMap = static_cast<int>(colourMap);
        renderedMapTimeMilliseconds = mapTimeMilliseconds;
    }

    if (viewMode == ViewMode::map && mapImageRebuildPending)
    {
        mapImageRebuildPending = false;
        rebuildRealtimeSpectrogramImage();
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
            const auto rawElapsedMilliseconds = realtimeMapLastAdvanceMilliseconds > 0.0
                ? std::max(0.0, now - realtimeMapLastAdvanceMilliseconds) : frameElapsed;
            const auto elapsedMilliseconds = rawElapsedMilliseconds <= 250.0
                ? rawElapsedMilliseconds : frameElapsed;
            realtimeMapLastAdvanceMilliseconds = now;
            const auto mapWidth = std::max(1, juce::roundToInt(getPlotBounds().getWidth()));
            realtimeMapColumnAccumulator += elapsedMilliseconds * static_cast<double>(mapWidth)
                / std::max(1.0, mapTimeMilliseconds);
            const auto columnCount = static_cast<int>(std::floor(realtimeMapColumnAccumulator));
            if (columnCount > 0)
            {
                realtimeMapColumnAccumulator -= static_cast<double>(columnCount);
                appendSpectrogramFrame(columnCount);
            }
        }
        repaint();
    }
}

void AnaRealtimeSpecView::refreshControls()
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
    verticalRangeSlider.setVisible(showVerticalZoom && (freqMode || mapMode));

    frequencyLowControl.setVisible((freqMode && showHorizontalReadouts)
        || (mapMode && showVerticalReadouts));
    frequencyHighControl.setVisible((freqMode && showHorizontalReadouts)
        || (mapMode && showVerticalReadouts));
    rangeLowControl.setVisible(freqMode && showVerticalReadouts);
    rangeHighControl.setVisible(freqMode && showVerticalReadouts);
    cursorReadoutLabel.setVisible((freqMode || mapMode) && showCursorHorizontal);
    cursorNoteReadoutLabel.setVisible(showCursorNotes);
    cursorVerticalReadoutLabel.setVisible((freqMode || mapMode) && showCursorVertical);
}

void AnaRealtimeSpecView::setViewMode(const ViewMode nextViewMode)
{
    setName(nextViewMode == ViewMode::map ? "spec-map-graph" : "spec-freq-graph");
    if (viewMode == nextViewMode)
        return;

    viewMode = nextViewMode;
    processor.getSpecProcessor().setRealtimeMapMode(viewMode == ViewMode::map);
    cursorInside = false;
    // The pointer is still on MAP/FREQ, so no plot mouseMove arrives yet.
    // Discard readouts from the previous coordinate system immediately.
    clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    if (viewMode == ViewMode::map)
    {
        resetSpectrogramImage();
    }
    resized();
    repaint();
}

void AnaRealtimeSpecView::scheduleMapImageRebuild() noexcept
{
    mapImageRebuildPending = true;
}

void AnaRealtimeSpecView::syncRangeSliders()
{
    refreshControls();
    {
        const juce::ScopedValueSetter<bool> guard(synchronisingRanges, true);
        syncZoomRanges(processor, viewMode == ViewMode::map, frequencyRangeSlider, verticalRangeSlider);
    }
    updateCursorReadouts();
}

void AnaRealtimeSpecView::updateFrequencyRangeFromSlider()
{
    ana::spec::display::applyFrequencySliderToRange(
        readSpecFrequencyScale(processor), frequencyRangeSlider,
        frequencyLowControl, frequencyHighControl);
    repaint();
}

void AnaRealtimeSpecView::updateVerticalRangeFromSlider()
{
    if (viewMode == ViewMode::map)
    {
        ana::spec::display::applyVerticalSliderToFrequencyRange(
            readSpecFrequencyScale(processor), verticalRangeSlider,
            frequencyLowControl, frequencyHighControl);

        clearSpectrogram();
        repaint();
        return;
    }

    ana::spec::display::applyVerticalSliderToLevelRange(
        verticalRangeSlider, rangeLowControl, rangeHighControl);
    repaint();
}
