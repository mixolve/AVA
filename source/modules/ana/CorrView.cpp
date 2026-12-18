#include "CorrView.h"
#include "SpecNoteNames.h"
#include "CorrSettings.h"
#include "SpecAveragingAndSmoothing.h"
#include "SpecSmoothing.h"
#include "AnalyzerViewUtilities.h"
#include "GraphColours.h"

#include <algorithm>
#include <cmath>

using namespace ana::ui::analyzer_detail;

namespace
{
ana::frequency_scale::Scale readCorrFrequencyScale(const AnaModuleProcessor& processor) noexcept
{
    return ana::frequency_scale::scaleFromIndex(juce::roundToInt(readParameterValue(
        processor, AnaModuleProcessor::corrFrequencyScaleParameterId,
        static_cast<float>(ana::frequency_scale::defaultScaleIndex))));
}

juce::Colour readGraphColour(const AnaModuleProcessor& processor, const char* parameterId,
                             const int defaultIndex) noexcept
{
    return ana::ui::graphColour(juce::roundToInt(readParameterValue(
        processor, parameterId, static_cast<float>(defaultIndex))));
}

float readGraphOpacity(const AnaModuleProcessor& processor) noexcept
{
    return juce::jlimit(0.01f, 1.0f, readParameterValue(
        processor, AnaModuleProcessor::corrGraphOpacityParameterId, 50.0f) * 0.01f);
}
}

AnaCorrView::AnaCorrView(AnaModuleProcessor& processorRef)
    : processor(processorRef),
      frequencyLowControl(processorRef.getParameters(), AnaModuleProcessor::corrLowParameterId,
                          "LOW", [] (const double value) { return formatReadoutFrequency(value); }),
      frequencyHighControl(processorRef.getParameters(), AnaModuleProcessor::corrHighParameterId,
                           "HIGH", [] (const double value) { return formatReadoutFrequency(value); }),
      rangeLowControl(processorRef.getParameters(), AnaModuleProcessor::corrRangeLowParameterId,
                      "LOW", [] (const double value) { return formatCorrCoefficient(value); }),
      rangeHighControl(processorRef.getParameters(), AnaModuleProcessor::corrRangeHighParameterId,
                       "HIGH", [] (const double value) { return formatCorrCoefficient(value); })
{
    setName("corr-graph");
    frequencyRangeSlider.setComponentID("corr-frequency-range");
    corrRangeSlider.setComponentID("corr-coefficient-range");
    for (auto* component : std::array<juce::Component*, 8> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl,
             &cursorReadoutLabel, &cursorNoteReadoutLabel, &cursorVerticalReadoutLabel, &frequencyRangeSlider })
        addAndMakeVisible(*component);
    addAndMakeVisible(corrRangeSlider);

    for (auto* control : std::array<AnaParameterControl*, 4> {
             &frequencyLowControl, &frequencyHighControl, &rangeLowControl, &rangeHighControl })
    {
        control->setCompact(true);
        control->setRangeAdjustmentEnabled(false);
        control->onValueChanged = [this] { repaint(); };
    }
    configureCursorReadoutLabel(cursorReadoutLabel);
    configureCursorReadoutLabel(cursorNoteReadoutLabel);
    cursorNoteReadoutLabel.setBorderSize(juce::BorderSize<int>(1, 4, 1, 4));

    configureCursorReadoutLabel(cursorVerticalReadoutLabel);

    frequencyRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateFrequencyRangeFromSlider();
    };
    corrRangeSlider.onRangeChanged = [this]
    {
        if (! synchronisingRanges)
            updateCorrRangeFromSlider();
    };
    frame.start();
}

void AnaCorrView::paint(juce::Graphics& graphics)
{
    graphics.fillAll(ana::ui::windowBackground);
    const auto plotBounds = getPlotBounds();
    if (plotBounds.isEmpty())
        return;

    int fftSize = 0;
    const auto modeIndex = getCorrModeIndex();
    const auto mode = ana::corr::CorrProcessor::modeFromIndex(modeIndex);
    const auto displayType = [this] (const char* parameterId)
    {
        const auto* value = processor.getRawParameterValue(parameterId);
        return value != nullptr && value->load(std::memory_order_relaxed) >= 0.5f
            ? ana::corr::CorrProcessor::DisplayType::minimum
            : ana::corr::CorrProcessor::DisplayType::average;
    };
    // Retain the result for the whole paint: the worker may publish a replacement.
    const auto offline = processor.isOfflineMode();
    const auto analysis = offline ? processor.getAnalysisResult() : nullptr;
    if (offline && (analysis == nullptr || analysis->corr == nullptr))
        return;
    const auto* displayedCorr = offline ? analysis->corr.get() : &processor.getCorrProcessor();
    const auto sampleRate = offline ? analysis->corrSampleRate : displayedCorr->getSampleRate();

    const auto primaryDisplayType = displayType(AnaModuleProcessor::corrFirstGraphTypeParameterId);
    const auto primaryColour = readGraphColour(processor,
        AnaModuleProcessor::corrFirstGraphColourParameterId, ana::ui::defaultFirstGraphColourIndex);
    const auto secondaryColour = readGraphColour(processor,
        AnaModuleProcessor::corrSecondGraphColourParameterId, ana::ui::defaultSecondGraphColourIndex);
    const auto graphOpacity = readGraphOpacity(processor);
    displayedCorr->copyCorr(mode, primaryDisplayType, primaryCorr, fftSize);
    if (fftSize <= 0 || primaryCorr.empty())
        return;

    const auto lowFrequency = std::max(ana::frequency_scale::minimumHz, readParameterValue(processor, AnaModuleProcessor::corrLowParameterId, ana::frequency_scale::minimumHz));
    const auto highFrequency = std::max(lowFrequency + ana::frequency_scale::minimumSpanHz,
                                        readParameterValue(processor, AnaModuleProcessor::corrHighParameterId, ana::frequency_scale::maximumHz));
    const auto lowRange = readParameterValue(processor, AnaModuleProcessor::corrRangeLowParameterId,
                                        modeIndex == 1 ? ana::corr::frequencyModeMinimumCoefficient
                                                       : ana::corr::defaultLowCoefficient);
    const auto highRange = std::max(lowRange + ana::corr::minimumCoefficientSpan,
                                    readParameterValue(processor, AnaModuleProcessor::corrRangeHighParameterId,
                                                       ana::corr::defaultHighCoefficient));
    const auto zeroY = plotBounds.getBottom() - juce::jlimit(0.0f, 1.0f,
        (0.0f - lowRange) / (highRange - lowRange)) * plotBounds.getHeight();
    drawCorr(graphics, primaryCorr, plotBounds, lowFrequency, highFrequency,
                    lowRange, highRange, sampleRate, fftSize,
                    primaryColour,
                    primaryColour.withAlpha(graphOpacity));

    const auto* secondGraph = processor.getRawParameterValue(
        AnaModuleProcessor::corrSecondGraphParameterId);
    if (secondGraph != nullptr && secondGraph->load(std::memory_order_relaxed) >= 0.5f)
    {
        int secondaryFftSize = 0;
        const auto secondaryDisplayType = displayType(AnaModuleProcessor::corrSecondGraphTypeParameterId);
        displayedCorr->copyCorr(
            mode, secondaryDisplayType, secondaryCorr, secondaryFftSize);
        if (secondaryFftSize == fftSize)
        {
            drawCorr(graphics, secondaryCorr, plotBounds, lowFrequency, highFrequency,
                            lowRange, highRange, sampleRate, fftSize,
                            secondaryColour,
                            secondaryColour.withAlpha(graphOpacity));
        }
    }

    graphics.setColour(ana::ui::light);
    graphics.fillRect(plotBounds.getX(), zeroY, plotBounds.getWidth(), 1.0f);

    const auto* cursorReadout = processor.getRawParameterValue(
        AnaModuleProcessor::corrCursorReadoutParameterId);
    const auto* cursorVerticalReadout = processor.getRawParameterValue(
        AnaModuleProcessor::corrCursorVerticalReadoutParameterId);
    if (cursorInside)
    {
        graphics.setColour(ana::ui::white);
        if (cursorReadout == nullptr || cursorReadout->load(std::memory_order_relaxed) >= 0.5f)
            graphics.drawLine(cursorPosition.x, plotBounds.getY(), cursorPosition.x, plotBounds.getBottom(), 0.5f);
        if (cursorVerticalReadout == nullptr || cursorVerticalReadout->load(std::memory_order_relaxed) >= 0.5f)
            graphics.drawLine(plotBounds.getX(), cursorPosition.y, plotBounds.getRight(), cursorPosition.y, 0.5f);
    }
}

void AnaCorrView::drawCorr(juce::Graphics& graphics,
                                                      const std::vector<float>& values,
                                                      const juce::Rectangle<float> plotBounds,
                                                      const float lowFrequency,
                                                      const float highFrequency,
                                                      const float lowRange,
                                                      const float highRange,
                                                      const double sampleRate,
                                                      const int fftSize,
                                                      const juce::Colour lineColour,
                                                      const juce::Colour fillColour)
{
    if (fftSize <= 0 || sampleRate <= 0.0 || values.empty() || plotBounds.isEmpty())
        return;

    const auto binFrequency = static_cast<float>(sampleRate) / static_cast<float>(fftSize);
    const auto frequencyScale = readCorrFrequencyScale(processor);
    const auto columnCount = std::max(1, static_cast<int>(std::ceil(plotBounds.getWidth())));
    const auto* smoothingParameter = processor.getRawParameterValue(
        AnaModuleProcessor::corrSmoothingParameterId);
    const auto smoothing = smoothingParameter != nullptr
        ? smoothingParameter->load(std::memory_order_relaxed)
        : ana::spectrum_processing::defaultSmoothingPercent;
    const ana::spectrum_processing::FrequencySmoothing curve(
        std::vector<double>(values.begin(), values.end()), smoothing);
    const auto displayColumns = curve.displayColumns(frequencyScale, lowFrequency, highFrequency,
                                                     binFrequency, columnCount);

    juce::Path path;
    std::vector<juce::Point<int>> aliasedPoints;
    juce::Point<float> firstPoint;
    juce::Point<float> lastPoint;
    auto hasPoint = false;
    for (int column = 0; column < columnCount; ++column)
    {
        const auto value = static_cast<float>(displayColumns[static_cast<size_t>(column)]);
        if (! std::isfinite(value))
            continue;

        const auto y = plotBounds.getBottom() - juce::jlimit(0.0f, 1.0f,
            (value - lowRange) / (highRange - lowRange)) * plotBounds.getHeight();
        const auto point = juce::Point<float>(plotBounds.getX() + static_cast<float>(column) + 0.5f, y);
        if (! hasPoint)
        {
            firstPoint = point.withX(plotBounds.getX());
            path.startNewSubPath(firstPoint);
            hasPoint = true;
        }
        else
        {
            path.lineTo(point);
        }
        if (aliasedPoints.empty())
            aliasedPoints.emplace_back(juce::roundToInt(firstPoint.x), juce::roundToInt(firstPoint.y));
        aliasedPoints.emplace_back(juce::roundToInt(point.x), juce::roundToInt(point.y));
        lastPoint = point;
    }

    if (! hasPoint)
        return;

    const auto* filled = processor.getRawParameterValue(
        AnaModuleProcessor::corrFilledDisplayParameterId);
    const bool shouldFill = filled == nullptr || filled->load(std::memory_order_relaxed) >= 0.5f;
    const auto* alias = processor.getRawParameterValue(AnaModuleProcessor::corrAntiAliasParameterId);
    if (alias != nullptr && alias->load(std::memory_order_relaxed) < 0.5f)
    {
        const auto fillBaseline = plotBounds.getBottom();
        const auto rasteriseLine = [&graphics] (juce::Point<int> from, juce::Point<int> to)
        {
            auto x0 = from.x;
            auto y0 = from.y;
            const auto x1 = to.x;
            const auto y1 = to.y;
            const auto dx = std::abs(x1 - x0);
            const auto sx = x0 < x1 ? 1 : -1;
            const auto dy = -std::abs(y1 - y0);
            const auto sy = y0 < y1 ? 1 : -1;
            auto error = dx + dy;
    
            for (;;)
            {
                graphics.fillRect(x0, y0, 1, 1);
                if (x0 == x1 && y0 == y1)
                    break;
    
                const auto twiceError = error * 2;
                if (twiceError >= dy)
                {
                    error += dy;
                    x0 += sx;
                }
                if (twiceError <= dx)
                {
                    error += dx;
                    y0 += sy;
                }
            }
        };
    
        if (shouldFill && ! aliasedPoints.empty())
        {
            const auto baselineY = juce::roundToInt(fillBaseline);
            juce::Path steppedFill;
            const auto appendColumn = [&steppedFill, baselineY] (const int x, const int y)
            {
                const auto top = static_cast<float>(std::min(y, baselineY));
                const auto left = static_cast<float>(x);
                if (steppedFill.isEmpty())
                    steppedFill.startNewSubPath(left, top);
                else
                    steppedFill.lineTo(left, top);
                steppedFill.lineTo(left + 1.0f, top);
            };
    
            appendColumn(aliasedPoints.front().x, aliasedPoints.front().y);
            for (size_t index = 1; index < aliasedPoints.size(); ++index)
            {
                const auto from = aliasedPoints[index - 1];
                const auto to = aliasedPoints[index];
                const auto xDistance = to.x - from.x;
    
                // Adjacent segments share a column. Fill it only once, otherwise
                // the graph opacity compounds and leaves vertical stripes.
                for (auto x = from.x + 1; x <= to.x; ++x)
                {
                    const auto proportion = static_cast<float>(x - from.x)
                        / static_cast<float>(xDistance);
                    const auto y = juce::roundToInt(juce::jmap(proportion,
                                                               static_cast<float>(from.y),
                                                               static_cast<float>(to.y)));
                    appendColumn(x, y);
                }
            }
            steppedFill.lineTo(static_cast<float>(aliasedPoints.back().x + 1), static_cast<float>(baselineY));
            steppedFill.lineTo(static_cast<float>(aliasedPoints.front().x), static_cast<float>(baselineY));
            steppedFill.closeSubPath();
            graphics.setColour(fillColour);
            graphics.fillPath(steppedFill);
        }
    
        graphics.setColour(lineColour);
        if (aliasedPoints.size() == 1)
        {
            graphics.fillRect(aliasedPoints.front().x, aliasedPoints.front().y, 1, 1);
            return;
        }
    
        for (size_t index = 1; index < aliasedPoints.size(); ++index)
            rasteriseLine(aliasedPoints[index - 1], aliasedPoints[index]);
        return;
    }
    if (shouldFill)
    {
        auto fillPath = path;
        fillPath.lineTo(lastPoint.x, plotBounds.getBottom());
        fillPath.lineTo(firstPoint.x, plotBounds.getBottom());
        fillPath.closeSubPath();
        graphics.setColour(fillColour);
        graphics.fillPath(fillPath);
    }

    graphics.setColour(lineColour);
    graphics.strokePath(path, juce::PathStrokeType(1.0f));
}

void AnaCorrView::resized()
{
    const auto plotBounds = getPlotBounds().toNearestInt();
    const auto* cursor = processor.getRawParameterValue(
        AnaModuleProcessor::corrCursorReadoutParameterId);
    const auto* verticalCursor = processor.getRawParameterValue(
        AnaModuleProcessor::corrCursorVerticalReadoutParameterId);
    const auto* notes = processor.getRawParameterValue(AnaModuleProcessor::corrCursorNotesParameterId);
    const auto showCursorNotes = notes == nullptr || notes->load(std::memory_order_relaxed) >= 0.5f;
    const auto showCursorHorizontal = cursor == nullptr || cursor->load(std::memory_order_relaxed) >= 0.5f;
    const auto showCursorVertical = verticalCursor == nullptr || verticalCursor->load(std::memory_order_relaxed) >= 0.5f;
    const auto* horizontalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrHorizontalZoomParameterId);
    const auto* verticalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrVerticalZoomParameterId);
    const auto showHorizontalZoom = horizontalZoom == nullptr
        || horizontalZoom->load(std::memory_order_relaxed) >= 0.5f;
    const auto showVerticalZoom = verticalZoom == nullptr
        || verticalZoom->load(std::memory_order_relaxed) >= 0.5f;
    const auto frequencyReadoutWidth = ana::ui::textControlWidth(8);
    const auto coefficientReadoutWidth = ana::ui::textControlWidth(5);
    const auto readoutY = plotBounds.getBottom() - ana::ui::controlHeight;
    const auto graphRight = plotBounds.getRight();
    auto topArea = juce::Rectangle<int>(plotBounds.getX(), plotBounds.getY(),
                                        plotBounds.getWidth(), ana::ui::controlHeight);
    topArea.removeFromLeft(ana::ui::analyzer_detail::topLeftOverlayWidth(*this));
    auto topReadouts = topArea.removeFromRight(coefficientReadoutWidth);
    ana::ui::gap.removeFromRight(topArea);
    ana::ui::FixedGapRow topReadoutControls(topReadouts);
    rangeHighControl.setBounds(topReadoutControls.takeLeft(coefficientReadoutWidth));
    frequencyLowControl.setBounds(plotBounds.getX(), readoutY, frequencyReadoutWidth, ana::ui::controlHeight);
    const auto* verticalReadouts = processor.getRawParameterValue(
        AnaModuleProcessor::corrVerticalReadoutsParameterId);
    const auto showVerticalReadouts = verticalReadouts == nullptr
        || verticalReadouts->load(std::memory_order_relaxed) >= 0.5f;
    frequencyHighControl.setBounds(graphRight - frequencyReadoutWidth
                                       - (showVerticalReadouts ? coefficientReadoutWidth + ana::ui::gap.pixels() : 0), readoutY,
                                   frequencyReadoutWidth, ana::ui::controlHeight);
    rangeLowControl.setBounds(graphRight - coefficientReadoutWidth, readoutY,
                              coefficientReadoutWidth, ana::ui::controlHeight);
    const auto cursorNoteWidth = ana::ui::textControlWidth(4)
        - 2 * (ana::ui::textPadding - 4);
    ana::ui::analyzer_detail::layoutCursorReadoutsAtTop(topArea, plotBounds, {
        { &cursorReadoutLabel, showCursorHorizontal ? frequencyReadoutWidth : 0 },
        { &cursorNoteReadoutLabel, showCursorNotes ? cursorNoteWidth : 0 },
        { &cursorVerticalReadoutLabel, showCursorVertical ? coefficientReadoutWidth : 0 }
    });
    frequencyRangeSlider.setBounds(showHorizontalZoom
        ? juce::Rectangle<int>(0, getHeight() - bandRangeSliderHeight,
                               getWidth() - (showVerticalZoom
                                   ? bandRangeSliderHeight + ana::ui::gap.pixels() : 0),
                               bandRangeSliderHeight)
        : juce::Rectangle<int>());
    corrRangeSlider.setBounds(showVerticalZoom
        ? juce::Rectangle<int>(getWidth() - bandRangeSliderHeight, 0,
                               bandRangeSliderHeight, getHeight())
        : juce::Rectangle<int>());
    syncRangeSliders();
    refreshControls();
}

void AnaCorrView::mouseDown(const juce::MouseEvent& event)
{
    const auto* resetClick = processor.getRawParameterValue(
        AnaModuleProcessor::corrResetClickParameterId);
    if (! processor.isOfflineMode() && event.originalComponent == this
        && ! processor.getCorrProcessor().isFrozen()
        && resetClick != nullptr && resetClick->load(std::memory_order_relaxed) >= 0.5f)
        processor.clearCorrProcessor();
}

void AnaCorrView::mouseMove(const juce::MouseEvent& event)
{
    const auto plotBounds = getPlotBounds();
    const auto nextCursorInside = plotBounds.contains(event.position);
    if (cursorInside == nextCursorInside && cursorPosition == event.position)
        return;
    cursorInside = nextCursorInside;
    cursorPosition = event.position;
    if (cursorInside)
    {
        const auto* low = processor.getRawParameterValue(AnaModuleProcessor::corrLowParameterId);
        const auto* high = processor.getRawParameterValue(AnaModuleProcessor::corrHighParameterId);
        const auto lowFrequency = std::max(ana::frequency_scale::minimumHz, low != nullptr ? low->load(std::memory_order_relaxed) : ana::frequency_scale::minimumHz);
        const auto highFrequency = std::max(lowFrequency + ana::frequency_scale::minimumSpanHz,
            high != nullptr ? high->load(std::memory_order_relaxed) : ana::frequency_scale::maximumHz);
        const auto normalisedX = juce::jlimit(0.0f, 1.0f,
            (cursorPosition.x - plotBounds.getX()) / plotBounds.getWidth());
        lastCursorFrequency = ana::frequency_scale::frequencyAt(
            readCorrFrequencyScale(processor), lowFrequency, highFrequency, normalisedX);
        cursorReadoutLabel.setText(formatReadoutFrequency(lastCursorFrequency), juce::dontSendNotification);
        cursorNoteReadoutLabel.setText(ana::ui::cursorNoteName(lastCursorFrequency), juce::dontSendNotification);
        const auto* lowRangeParameter = processor.getRawParameterValue(
            AnaModuleProcessor::corrRangeLowParameterId);
        const auto* highRangeParameter = processor.getRawParameterValue(
            AnaModuleProcessor::corrRangeHighParameterId);
        const auto lowRange = lowRangeParameter != nullptr
            ? lowRangeParameter->load(std::memory_order_relaxed)
            : (getCorrModeIndex()
                   == ana::corr::CorrProcessor::modeIndex(ana::corr::CorrProcessor::Mode::frequency)
               ? ana::corr::frequencyModeMinimumCoefficient
               : ana::corr::defaultLowCoefficient);
        const auto highRange = std::max(lowRange + ana::corr::minimumCoefficientSpan,
            highRangeParameter != nullptr ? highRangeParameter->load(std::memory_order_relaxed)
                                          : ana::corr::defaultHighCoefficient);
        const auto normalisedY = juce::jlimit(0.0f, 1.0f,
            (cursorPosition.y - plotBounds.getY()) / plotBounds.getHeight());
        cursorVerticalReadoutLabel.setText(formatCorrCoefficient(
                                               highRange - normalisedY * (highRange - lowRange)),
                                           juce::dontSendNotification);
    }
    else if (!isInsidePluginWindow(*this, event.getScreenPosition()))
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    repaint();
}

void AnaCorrView::mouseExit(const juce::MouseEvent& event)
{
    ana::ui::analyzer_detail::handleCursorExit(*this, event.getScreenPosition(), cursorInside,
        cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    repaint();
}

void AnaCorrView::refreshMode()
{
    displayedOffline = processor.isOfflineMode();
    displayedMode = getCorrModeIndex();
    displayedRevision = 0;
    cursorInside = false;
    clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    primaryCorr.clear();
    secondaryCorr.clear();
    refreshControls();
    resized();
    repaint();
}

void AnaCorrView::updateFrame()
{
    if (!isShowing()) return;
    if (!isInsidePluginWindow(*this, juce::Desktop::getMousePosition()))
    {
        cursorInside = false;
        clearCursorReadouts(cursorReadoutLabel, cursorNoteReadoutLabel, cursorVerticalReadoutLabel);
    }
    if (displayedOffline != processor.isOfflineMode() || displayedMode != getCorrModeIndex())
        refreshMode();
    syncRangeSliders();
    refreshControls();
    if (processor.getAnalyzerPageState() != ana::AnalyzerPage::corr)
        return;

    auto revision = processor.getCorrProcessor().getRevision();
    if (displayedOffline)
    {
        processor.requestOfflineAnalysis(size_t { 1 });
        const auto analysis = processor.getAnalysisResult();
        revision = analysis != nullptr ? analysis->revision : 0;
    }
    if (displayedRevision != revision)
    {
        displayedRevision = revision;
        repaint();
    }
}

juce::String AnaCorrView::getSettingsViewModeName() const
{
    switch (ana::corr::CorrProcessor::modeFromIndex(getCorrModeIndex()))
    {
        case ana::corr::CorrProcessor::Mode::frequency: return "FREQ";
        case ana::corr::CorrProcessor::Mode::signedCorrelation: return "SIGNED";
        case ana::corr::CorrProcessor::Mode::phase:
        default: return "PHASE";
    }
}

void AnaCorrView::setCorrMode(const int mode)
{
    processor.setCorrMode(mode);
    resized();
    repaint();

}

int AnaCorrView::getCorrModeIndex() const noexcept
{
    if (const auto* mode = processor.getRawParameterValue(
            AnaModuleProcessor::corrModeParameterId))
        return juce::jlimit(0, ana::corr::CorrProcessor::modeCount - 1,
                             juce::roundToInt(mode->load(std::memory_order_relaxed)));

    return ana::corr::CorrProcessor::defaultModeIndex;
}

void AnaCorrView::syncRangeSliders()
{
    const auto lowFrequency = readParameterValue(processor, AnaModuleProcessor::corrLowParameterId, ana::frequency_scale::minimumHz);
    const auto highFrequency = readParameterValue(processor, AnaModuleProcessor::corrHighParameterId, ana::frequency_scale::maximumHz);
    const auto frequencyMode = getCorrModeIndex()
        == ana::corr::CorrProcessor::modeIndex(ana::corr::CorrProcessor::Mode::frequency);
    const auto minimumRange = ana::corr::rangeMinimum(frequencyMode);
    const auto lowRange = std::max(minimumRange,
                                   readParameterValue(processor, AnaModuleProcessor::corrRangeLowParameterId, minimumRange));
    const auto highRange = readParameterValue(processor, AnaModuleProcessor::corrRangeHighParameterId,
                                ana::corr::defaultHighCoefficient);
    const auto* horizontalReadouts = processor.getRawParameterValue(
        AnaModuleProcessor::corrHorizontalReadoutsParameterId);
    const auto* verticalReadouts = processor.getRawParameterValue(
        AnaModuleProcessor::corrVerticalReadoutsParameterId);
    const auto* cursor = processor.getRawParameterValue(AnaModuleProcessor::corrCursorReadoutParameterId);
    const auto* verticalCursor = processor.getRawParameterValue(
        AnaModuleProcessor::corrCursorVerticalReadoutParameterId);
    const auto showHorizontalReadouts = horizontalReadouts == nullptr
        || horizontalReadouts->load(std::memory_order_relaxed) >= 0.5f;
    const auto showVerticalReadouts = verticalReadouts == nullptr
        || verticalReadouts->load(std::memory_order_relaxed) >= 0.5f;
    const auto* notes = processor.getRawParameterValue(AnaModuleProcessor::corrCursorNotesParameterId);
    cursorNoteReadoutLabel.setVisible(notes == nullptr || notes->load(std::memory_order_relaxed) >= 0.5f);
    frequencyLowControl.setVisible(showHorizontalReadouts);
    frequencyHighControl.setVisible(showHorizontalReadouts);
    rangeLowControl.setVisible(showVerticalReadouts);
    rangeHighControl.setVisible(showVerticalReadouts);
    cursorReadoutLabel.setVisible(cursor == nullptr || cursor->load(std::memory_order_relaxed) >= 0.5f);
    cursorVerticalReadoutLabel.setVisible(verticalCursor == nullptr
        || verticalCursor->load(std::memory_order_relaxed) >= 0.5f);
    const juce::ScopedValueSetter<bool> guard(synchronisingRanges, true);
    const auto frequencyScale = readCorrFrequencyScale(processor);
    frequencyRangeSlider.setRange(
        ana::frequency_scale::normalisedForFrequency(
            frequencyScale, ana::frequency_scale::minimumHz,
            ana::frequency_scale::maximumHz, std::min(lowFrequency, highFrequency)),
        ana::frequency_scale::normalisedForFrequency(
            frequencyScale, ana::frequency_scale::minimumHz,
            ana::frequency_scale::maximumHz, std::max(lowFrequency, highFrequency)));
    corrRangeSlider.setRange(
        ana::corr::toInvertedNormalised(std::max(lowRange, highRange), frequencyMode),
        ana::corr::toInvertedNormalised(std::min(lowRange, highRange), frequencyMode));
}

void AnaCorrView::refreshControls()
{
    const auto* horizontalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrHorizontalZoomParameterId);
    const auto* verticalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrVerticalZoomParameterId);
    const auto mode = getCorrModeIndex();
    const auto freqMode = mode
        == ana::corr::CorrProcessor::modeIndex(ana::corr::CorrProcessor::Mode::frequency);
    auto& lowRangeSlider = rangeLowControl.getSlider();
    auto& highRangeSlider = rangeHighControl.getSlider();
    const auto minimumRange = static_cast<double>(ana::corr::rangeMinimum(freqMode));
    lowRangeSlider.setRange(minimumRange, ana::corr::maximumCoefficient, ana::corr::coefficientStep);
    highRangeSlider.setRange(minimumRange, ana::corr::maximumCoefficient, ana::corr::coefficientStep);

    // setRange() may clamp only the Slider's local value; restore from the active APVTS parameter.
    const auto readRangeParameter = [this] (const char* parameterId, const double fallback)
    {
        if (const auto* value = processor.getRawParameterValue(parameterId))
            return static_cast<double>(value->load(std::memory_order_relaxed));
        return fallback;
    };
    lowRangeSlider.setValue(juce::jlimit(minimumRange, static_cast<double>(ana::corr::maximumCoefficient),
                                         readRangeParameter(AnaModuleProcessor::corrRangeLowParameterId,
                                                            minimumRange)),
                            juce::dontSendNotification);
    highRangeSlider.setValue(juce::jlimit(minimumRange, static_cast<double>(ana::corr::maximumCoefficient),
                                          readRangeParameter(AnaModuleProcessor::corrRangeHighParameterId,
                                                             ana::corr::defaultHighCoefficient)),
                             juce::dontSendNotification);

    frequencyRangeSlider.setVisible(horizontalZoom == nullptr
        || horizontalZoom->load(std::memory_order_relaxed) >= 0.5f);
    corrRangeSlider.setVisible(verticalZoom == nullptr
        || verticalZoom->load(std::memory_order_relaxed) >= 0.5f);
}

void AnaCorrView::updateFrequencyRangeFromSlider()
{
    const auto frequencyScale = readCorrFrequencyScale(processor);
    frequencyLowControl.getSlider().setValue(ana::frequency_scale::frequencyAt(
                                                  frequencyScale,
                                                  ana::frequency_scale::minimumHz,
                                                  ana::frequency_scale::maximumHz,
                                                  frequencyRangeSlider.getRangeStart()),
                                              juce::sendNotificationSync);
    frequencyHighControl.getSlider().setValue(ana::frequency_scale::frequencyAt(
                                                   frequencyScale,
                                                   ana::frequency_scale::minimumHz,
                                                   ana::frequency_scale::maximumHz,
                                                   frequencyRangeSlider.getRangeEnd()),
                                               juce::sendNotificationSync);
}

void AnaCorrView::updateCorrRangeFromSlider()
{
    const auto frequencyMode = getCorrModeIndex()
        == ana::corr::CorrProcessor::modeIndex(ana::corr::CorrProcessor::Mode::frequency);
    rangeHighControl.getSlider().setValue(
        ana::corr::fromInvertedNormalised(
            static_cast<float>(corrRangeSlider.getRangeStart()), frequencyMode),
        juce::sendNotificationSync);
    rangeLowControl.getSlider().setValue(
        ana::corr::fromInvertedNormalised(
            static_cast<float>(corrRangeSlider.getRangeEnd()), frequencyMode),
        juce::sendNotificationSync);
}

juce::Rectangle<float> AnaCorrView::getPlotBounds() const noexcept
{
    auto bounds = getLocalBounds().toFloat();
    const auto* horizontalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrHorizontalZoomParameterId);
    const auto* verticalZoom = processor.getRawParameterValue(
        AnaModuleProcessor::corrVerticalZoomParameterId);
    if (horizontalZoom == nullptr || horizontalZoom->load(std::memory_order_relaxed) >= 0.5f)
        bounds.removeFromBottom(static_cast<float>(bandRangeSliderHeight + ana::ui::gap.pixels()));
    if (verticalZoom == nullptr || verticalZoom->load(std::memory_order_relaxed) >= 0.5f)
        bounds.removeFromRight(static_cast<float>(bandRangeSliderHeight + ana::ui::gap.pixels()));
    return bounds;
}
