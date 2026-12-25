#include "SpectrumView.h"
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

AnaSpectrumView::AnaSpectrumView(AnaModuleProcessor& processorRef, const Source sourceIn,
                                 std::vector<ana::spec::SpectrumSnapshot>& snapshotData)
    : processor(processorRef), snapshots(snapshotData), source(sourceIn),
      frequencyLowControl(processorRef.getParameters(), AnaModuleProcessor::specLowParameterId,
                          "LOW", [] (const double value) { return formatReadoutFrequency(value); }),
      frequencyHighControl(processorRef.getParameters(), AnaModuleProcessor::specHighParameterId,
                           "HIGH", [] (const double value) { return formatReadoutFrequency(value); }),
      rangeLowControl(processorRef.getParameters(), AnaModuleProcessor::specRangeLowParameterId,
                      "RANGE-LOW", [] (const double value) { return formatReadoutLevel(value); }),
      rangeHighControl(processorRef.getParameters(), AnaModuleProcessor::specRangeHighParameterId,
                       "RANGE-HIGH", [] (const double value) { return formatReadoutLevel(value); })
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

    for (auto* control : std::array<AnaParameterControl*, 4> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl })
    {
        control->setCompact(true);
        control->setRangeAdjustmentEnabled(false);
    }

    const auto frequencyChanged = [this]
    {
        if (viewMode == ViewMode::map)
            invalidateMap();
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
}

AnaSpectrumView::Spectra AnaSpectrumView::getSpectra() const
{
    if (source == Source::realtime)
        return { {}, &processor.getSpecProcessor(), processor.getSpecProcessor().getSampleRate() };
    const auto result = processor.getAnalysisResult();
    if (result == nullptr || result->spec == nullptr) return {};
    return { result, result->spec.get(), result->sampleRate };
}

bool AnaSpectrumView::isEnabled(const char* parameterId, const bool fallback) const noexcept
{
    const auto* value = processor.getRawParameterValue(parameterId);
    return value != nullptr ? value->load(std::memory_order_relaxed) >= 0.5f : fallback;
}

bool AnaSpectrumView::isSplit(const ana::spec::MonitorMode mode, const bool map) const noexcept
{
    return ana::spec::supportsSplitView(mode)
        && (source == Source::offline || map || isEnabled(AnaModuleProcessor::specSplitViewParameterId, false));
}

bool AnaSpectrumView::drawsSecondGraph(const bool split) const noexcept
{
    return split || (source == Source::realtime && isEnabled(AnaModuleProcessor::specSecondGraphParameterId));
}

ana::spec::SpecProcessor::DisplayType AnaSpectrumView::getFirstGraphType() const
{
    return source == Source::offline ? readOfflineFirstSpecDisplayType(processor)
        : readSpecDisplayType(processor, AnaModuleProcessor::specFirstGraphTypeParameterId);
}

AnaSpectrumView::MapPalette::MapPalette(const AnaModuleProcessor& owner)
    : range(readSpecDisplayRange(owner)), colours(readSpecColourMap(owner)) {}

juce::Colour AnaSpectrumView::MapPalette::at(const float value, const float frequency) const
{
    const auto slopeOffset = frequency > 0.0f
        ? range.slope * std::log2(frequency / specSlopeReferenceFrequency) : 0.0f;
    return spectrogramColour(juce::jlimit(0.0f, 1.0f,
        (value + slopeOffset - range.low) / (range.high - range.low)), colours);
}

AnaSpectrumView::MapRow::MapRow(const int imageY, const int imageHeight, const bool split) noexcept
    : y(imageY), height(imageHeight)
{
    if (! split) return;
    const auto splitHeight = std::max(1, imageHeight / 2);
    secondHalf = imageY >= splitHeight;
    y = secondHalf ? imageY - splitHeight : imageY;
    height = std::max(1, secondHalf ? imageHeight - splitHeight : splitHeight);
}

bool AnaSpectrumView::captureSnapshot(const size_t snapshotIndex)
{
    if (snapshotIndex >= snapshots.size())
        return false;

    ana::spec::SpectrumSnapshot captured;
    captured.name = snapshots[snapshotIndex].name;
    captured.colour = snapshots[snapshotIndex].colour;
    captured.gainDb = snapshots[snapshotIndex].gainDb;
    captured.cell = snapshots[snapshotIndex].cell;
    captured.id = snapshots[snapshotIndex].id;

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto [firstChannel, secondChannel] = specChannelsForMode(monitorMode);
    captured.drawSecondGraph = drawsSecondGraph(isSplit(monitorMode, false));

    const auto spectra = getSpectra();
    if (spectra.spectrum == nullptr)
        return false;
    captured.sampleRate = spectra.sampleRate;

    const auto firstType = getFirstGraphType();
    spectra.spectrum->copySpectrum(firstChannel, firstType, captured.primary, captured.fftSize);

    if (captured.drawSecondGraph)
    {
        auto secondaryFftSize = 0;
        const auto secondType = readSpecDisplayType(processor, AnaModuleProcessor::specSecondGraphTypeParameterId);
        spectra.spectrum->copySpectrum(secondChannel, secondType, captured.secondary, secondaryFftSize);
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

void AnaSpectrumView::paint(juce::Graphics& graphics)
{
    graphics.fillAll(ana::ui::windowBackground);
    const auto plotBounds = getPlotBounds();
    if (plotBounds.isEmpty())
        return;

    if (viewMode == ViewMode::map)
    {
        if (spectrogramImage.isValid())
            graphics.drawImage(spectrogramImage, plotBounds);

        const auto monitorMode = readSpecMonitorMode(processor);
        const auto useSplitView = isSplit(monitorMode, true);
        if (useSplitView)
        {
            graphics.setColour(ana::ui::white);
            graphics.fillRect(plotBounds.getX(), plotBounds.getCentreY(),
                              plotBounds.getWidth(), 1.0f);
        }

        const auto showHorizontalCursor = isEnabled(AnaModuleProcessor::specCursorReadoutParameterId);
        const auto showVerticalCursor = isEnabled(AnaModuleProcessor::specCursorVerticalReadoutParameterId);
        const auto showNotes = isEnabled(AnaModuleProcessor::specCursorNotesParameterId);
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

    const auto monitorMode = readSpecMonitorMode(processor);
    const auto [firstChannel, secondChannel] = specChannelsForMode(monitorMode);
    const auto useSplitView = isSplit(monitorMode, false);
    const auto drawSecondGraph = drawsSecondGraph(useSplitView);
    const auto firstType = getFirstGraphType();
    const auto secondType = readSpecDisplayType(processor, AnaModuleProcessor::specSecondGraphTypeParameterId);
    const auto firstColour = readGraphColour(processor,
        AnaModuleProcessor::specFirstGraphColourParameterId, ana::ui::defaultFirstGraphColourIndex);
    const auto secondColour = readGraphColour(processor,
        AnaModuleProcessor::specSecondGraphColourParameterId, ana::ui::defaultSecondGraphColourIndex);
    const auto graphOpacity = readGraphOpacity(processor);
    const auto drawFirstGraph = isEnabled(AnaModuleProcessor::specFirstGraphParameterId);
    const auto spectra = getSpectra();
    const auto sampleRate = spectra.sampleRate;
    if (spectra.spectrum != nullptr)
    {
        spectra.spectrum->copySpectrum(firstChannel, firstType, primarySpec, fftSize);
        if (drawSecondGraph)
            spectra.spectrum->copySpectrum(secondChannel, secondType, secondarySpec, fftSize);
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

    const auto showHorizontalCursor = isEnabled(AnaModuleProcessor::specCursorReadoutParameterId);
    const auto showVerticalCursor = isEnabled(AnaModuleProcessor::specCursorVerticalReadoutParameterId);
    const auto showCursorNotes = isEnabled(AnaModuleProcessor::specCursorNotesParameterId);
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

void AnaSpectrumView::resized()
{
    const auto plotBounds = getPlotBounds().toNearestInt();
    const auto mapMode = viewMode == ViewMode::map;
    const auto showCursorHorizontal = isEnabled(AnaModuleProcessor::specCursorReadoutParameterId);
    const auto showCursorNotes = isEnabled(AnaModuleProcessor::specCursorNotesParameterId);
    const auto showCursorVertical = isEnabled(AnaModuleProcessor::specCursorVerticalReadoutParameterId);
    const auto showHorizontalZoom = ! mapMode
        && isEnabled(AnaModuleProcessor::specHorizontalZoomParameterId);
    const auto showVerticalZoom = isEnabled(AnaModuleProcessor::specVerticalZoomParameterId);
    const auto showVerticalReadouts = isEnabled(AnaModuleProcessor::specVerticalReadoutsParameterId);
    const auto frequencyReadoutWidth = ana::ui::textControlWidth(8);
    const auto levelReadoutWidth = ana::ui::textControlWidth(7);
    const auto timeReadoutWidth = ana::ui::textControlWidth(10);
    const auto readoutY = plotBounds.getBottom() - ana::ui::controlHeight;
    const auto graphRight = plotBounds.getRight();
    const auto rangeReadoutWidth = mapMode ? frequencyReadoutWidth : levelReadoutWidth;
    auto topArea = juce::Rectangle<int>(plotBounds.getX(), plotBounds.getY(),
                                        plotBounds.getWidth(), ana::ui::controlHeight);
    topArea.removeFromLeft(topLeftOverlayWidth(*this));
    const auto topReadout = topArea.removeFromRight(rangeReadoutWidth);
    ana::ui::gap.removeFromRight(topArea);

    if (mapMode)
    {
        frequencyHighControl.setBounds(topReadout);
        rangeHighControl.setBounds({});
        frequencyLowControl.setBounds(graphRight - frequencyReadoutWidth, readoutY,
                                      frequencyReadoutWidth, ana::ui::controlHeight);
        rangeLowControl.setBounds({});
    }
    else
    {
        rangeHighControl.setBounds(topReadout);
        frequencyLowControl.setBounds(plotBounds.getX(), readoutY,
                                      frequencyReadoutWidth, ana::ui::controlHeight);
        frequencyHighControl.setBounds(graphRight - frequencyReadoutWidth
                                           - (showVerticalReadouts ? levelReadoutWidth + ana::ui::gap.pixels() : 0), readoutY,
                                       frequencyReadoutWidth, ana::ui::controlHeight);
        rangeLowControl.setBounds(graphRight - levelReadoutWidth, readoutY,
                                  levelReadoutWidth, ana::ui::controlHeight);
    }

    const auto cursorNoteWidth = ana::ui::textControlWidth(4)
        - 2 * (ana::ui::textPadding - cursorNotePadding);
    if (! mapMode)
    {
        layoutCursorReadoutsAtTop(topArea, plotBounds, {
            { &cursorReadoutLabel, showCursorHorizontal ? frequencyReadoutWidth : 0 },
            { &cursorNoteReadoutLabel, showCursorNotes ? cursorNoteWidth : 0 },
            { &cursorVerticalReadoutLabel, showCursorVertical ? levelReadoutWidth : 0 }
        });
    }
    else
    {
        layoutCursorReadoutsAtTop(topArea, plotBounds, {
            { &cursorVerticalReadoutLabel, showCursorVertical ? frequencyReadoutWidth : 0 },
            { &cursorNoteReadoutLabel, showCursorNotes ? cursorNoteWidth : 0 },
            { &cursorReadoutLabel, showCursorHorizontal ? timeReadoutWidth : 0 }
        });
    }

    const auto horizontalZoomWidth = getWidth() - (showVerticalZoom
        ? bandZoomSliderWidth + ana::ui::gap.pixels() : 0);
    frequencyRangeSlider.setBounds(showHorizontalZoom
        ? juce::Rectangle<int>(0, getHeight() - bandRangeSliderHeight,
                               horizontalZoomWidth, bandRangeSliderHeight)
        : juce::Rectangle<int>());
    verticalRangeSlider.setBounds(showVerticalZoom
        ? juce::Rectangle<int>(getWidth() - bandZoomSliderWidth, 0,
                               bandZoomSliderWidth, getHeight())
        : juce::Rectangle<int>());

    if (mapMode)
        mapResized();

    syncRangeSliders();
}

void AnaSpectrumView::mouseMove(const juce::MouseEvent& event)
{
    handleCursorHover(
        *this, cursorInside, cursorPosition, getPlotBounds(), event.position,
        [this] { updateCursorReadouts(); });
}

void AnaSpectrumView::updateCursorReadouts()
{
    if (getPlotBounds().isEmpty())
    {
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
        return;
    }
    if (!cursorInside)
        return;
    const auto plotBounds = getPlotBounds();
    const auto frequencyRange = readSpecFrequencyRange(processor);
    const auto lowFrequency = frequencyRange.low;
    const auto highFrequency = frequencyRange.high;
    const auto monitorMode = readSpecMonitorMode(processor);
    const auto useSplitView = isSplit(monitorMode, viewMode == ViewMode::map);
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
        if (const auto time = getCursorTimeText(normalisedX); time.isNotEmpty())
            cursorReadoutLabel.setText(time, juce::dontSendNotification);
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

void AnaSpectrumView::mouseExit(const juce::MouseEvent& event)
{
    handleCursorExit(*this, event.getScreenPosition(), cursorInside,
        cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    repaint();
}

juce::Rectangle<float> AnaSpectrumView::getPlotBounds() const noexcept
{
    return specPlotBounds(
        *this, processor, viewMode == ViewMode::frequency,
        viewMode == ViewMode::map, source == Source::offline);
}

void AnaSpectrumView::updateCursorAndMode()
{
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
}

AnaSpectrumView::MapChanges AnaSpectrumView::updateMapSettings()
{
    if (viewMode != ViewMode::map) return {};
    const auto displayRange = readSpecDisplayRange(processor);
    const auto frequencyScale = readSpecFrequencyScale(processor);
    const auto colourMap = readSpecColourMap(processor);
    const auto rangeChanged = ! juce::approximatelyEqual(renderedMapRangeLow, displayRange.low)
        || ! juce::approximatelyEqual(renderedMapRangeHigh, displayRange.high);
    const auto slopeChanged = ! juce::approximatelyEqual(renderedMapSlope, displayRange.slope);
    const auto highQuality = isEnabled(AnaModuleProcessor::specMapHighQualityRenderingParameterId);
    const auto highQualityChanged = renderedMapHighQuality != (highQuality ? 1 : 0);
    const auto mapLeftToRight = isEnabled(AnaModuleProcessor::specMapLeftToRightParameterId, false);
    const auto mapDirectionChanged = renderedMapLeftToRight != (mapLeftToRight ? 1 : 0);
    const auto frequencyScaleChanged = renderedMapFrequencyScale
        != static_cast<int>(frequencyScale);
    const auto colourMapChanged = renderedMapColourMap != static_cast<int>(colourMap);
    // The range and the slope are stored when an image is made with them.
    renderedMapHighQuality = highQuality ? 1 : 0;
    renderedMapLeftToRight = mapLeftToRight ? 1 : 0;
    renderedMapFrequencyScale = static_cast<int>(frequencyScale);
    renderedMapColourMap = static_cast<int>(colourMap);
    const auto geometryChanged = highQualityChanged || mapDirectionChanged || frequencyScaleChanged;
    return { rangeChanged || slopeChanged || colourMapChanged || geometryChanged, geometryChanged };
}

void AnaSpectrumView::storeRenderedMap()
{
    const auto displayRange = readSpecDisplayRange(processor);
    renderedMapRangeLow = displayRange.low;
    renderedMapRangeHigh = displayRange.high;
    renderedMapSlope = displayRange.slope;
    renderedMapHighQuality = isEnabled(AnaModuleProcessor::specMapHighQualityRenderingParameterId) ? 1 : 0;
    renderedMapFrequencyScale = static_cast<int>(readSpecFrequencyScale(processor));
    renderedMapColourMap = static_cast<int>(readSpecColourMap(processor));
}

void AnaSpectrumView::refreshControls()
{
    const auto mapMode = viewMode == ViewMode::map;
    const auto showHorizontalReadouts = isEnabled(AnaModuleProcessor::specHorizontalReadoutsParameterId);
    const auto showVerticalReadouts = isEnabled(AnaModuleProcessor::specVerticalReadoutsParameterId);
    frequencyRangeSlider.setVisible(! mapMode && isEnabled(AnaModuleProcessor::specHorizontalZoomParameterId));
    verticalRangeSlider.setVisible(isEnabled(AnaModuleProcessor::specVerticalZoomParameterId));

    frequencyLowControl.setVisible(mapMode ? showVerticalReadouts : showHorizontalReadouts);
    frequencyHighControl.setVisible(mapMode ? showVerticalReadouts : showHorizontalReadouts);
    rangeLowControl.setVisible(! mapMode && showVerticalReadouts);
    rangeHighControl.setVisible(! mapMode && showVerticalReadouts);
    cursorReadoutLabel.setVisible(isEnabled(AnaModuleProcessor::specCursorReadoutParameterId));
    cursorNoteReadoutLabel.setVisible(isEnabled(AnaModuleProcessor::specCursorNotesParameterId));
    cursorVerticalReadoutLabel.setVisible(isEnabled(AnaModuleProcessor::specCursorVerticalReadoutParameterId));
}

void AnaSpectrumView::setViewMode(const ViewMode nextViewMode)
{
    setName(nextViewMode == ViewMode::map ? "spec-map-graph" : "spec-freq-graph");
    if (viewMode == nextViewMode)
        return;

    viewMode = nextViewMode;
    cursorInside = false;
    // The pointer is still on MAP/FREQ, so no plot mouseMove arrives yet.
    // Discard readouts from the previous coordinate system immediately.
    clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    viewModeChanged();
    resized();
    repaint();
}

void AnaSpectrumView::syncRangeSliders()
{
    refreshControls();
    {
        const juce::ScopedValueSetter<bool> guard(synchronisingRanges, true);
        syncZoomRanges(processor, viewMode == ViewMode::map, frequencyRangeSlider, verticalRangeSlider);
    }
    updateCursorReadouts();
}

void AnaSpectrumView::updateFrequencyRangeFromSlider()
{
    applyFrequencySliderToRange(
        readSpecFrequencyScale(processor), frequencyRangeSlider,
        frequencyLowControl, frequencyHighControl);
    repaint();
}

void AnaSpectrumView::updateVerticalRangeFromSlider()
{
    if (viewMode == ViewMode::map)
    {
        applyVerticalSliderToFrequencyRange(
            readSpecFrequencyScale(processor), verticalRangeSlider,
            frequencyLowControl, frequencyHighControl);

        invalidateMap();
        repaint();
        return;
    }

    applyVerticalSliderToLevelRange(
        verticalRangeSlider, rangeLowControl, rangeHighControl);
    repaint();
}
