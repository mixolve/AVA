#include "Processor.h"
#include "ReaperSourceProvider.h"
#include "LayoutWeights.h"
#include "SubmoduleParameters.h"
#include "ScopNoteLengths.h"
#include "SpecSettings.h"
#include "SpecMonitorMode.h"
#include "CorrSettings.h"
#include <cmath>
#include <algorithm>
namespace ava::modules::ana_module {
using ana::processor_detail::normalizeLayoutWeights;
const char* resolveParameterId(const juce::AudioProcessorValueTreeState& state, const char* id) noexcept {
    auto* map = state.getRawParameterValue(Processor::specViewParameterId);
    auto* corr = state.getRawParameterValue(Processor::corrModeParameterId);
    return ana::submodules::selectedId(id, map && map->load() >= 0.5f, corr ? juce::roundToInt(corr->load()) : ana::corr::CorrProcessor::defaultModeIndex);
}
const char* Processor::resolveParameterId(const char* id) const noexcept { return ava::modules::ana_module::resolveParameterId(parameters,id); }
void Processor::setPlainParameter(const char* id, float value) {
    if (auto* p = parameters.getParameter(id)) { const auto n = p->convertTo0to1(value); if (!juce::approximatelyEqual(n,p->getValue())) { p->beginChangeGesture(); p->setValueNotifyingHost(n); p->endChangeGesture(); } }
}
// The DOCK can render controls without an instantiated ANA View. Use the
// owning processor to evaluate the same parameter gates in either location.
bool Processor::isControlParameterInteractionEnabled(const juce::String& id) const
{
    const bool offline = isOfflineMode();
    if (id == analysisModeParameterId)
        return offline || offlineProvider == nullptr || isOfflineAvailable();
    if (id == offlineMonitorParameterId || id == offlineKeepSecondTakeParameterId)
        return offline && (offlineProvider == nullptr || isOfflineAvailable());
    if (id == scopOverallMonitorParameterId) return isScopFullSourceView();
    for (size_t index = 0; index < crossoverParameterIds.size(); ++index)
        if (id == crossoverParameterIds[index]) return index < getCrossoverCount();
    if (id == specSplitViewParameterId)
    {
        const auto* mode = parameters.getRawParameterValue(specMonitorModeParameterId);
        return mode != nullptr && ana::spec::supportsSplitView(
            static_cast<ana::spec::MonitorMode>(juce::roundToInt(mode->load())));
    }
    if (id == scopHorizontalZoomControlsParameterId || id == scopHorizontalReadoutsParameterId
        || id == ana::submodules::selectedId(specHorizontalZoomParameterId, true, 0)
        || id == ana::submodules::selectedId(specHorizontalReadoutsParameterId, true, 0))
        return offline;
    if (id == compensationParameterId || id == specMapTimeParameterId
        || id == specMapNoteLengthParameterId || id == specMapTimeBaseParameterId
        || id == specMapLeftToRightParameterId || id == specAverageTimeParameterId
        || id == specSecondGraphParameterId || id == specFirstGraphTypeParameterId
        || id == specSecondGraphTypeParameterId || id == specClearOnPlayParameterId
        || id == specResetClickParameterId
        || id == ana::submodules::selectedId(specClearOnPlayParameterId, true, 0)
        || id == ana::submodules::selectedId(specResetClickParameterId, true, 0)
        || id == lvlsRmsWindowMsParameterId || id == lvlsPeakHoldMsParameterId
        || id == lvlsReadoutIntervalMsParameterId || id == lvlsClearOnPlayParameterId
        || id == lvlsResetClickParameterId || id == scopTimeParameterId
        || id == scopNoteLengthParameterId || id == scopTimeBaseParameterId
        || id == scopLeftToRightParameterId)
        return !offline;
    for (int mode = 0; mode < ana::corr::CorrProcessor::modeCount; ++mode)
        for (const auto* base : { corrAverageTimeParameterId, corrSecondGraphParameterId,
                corrFirstGraphTypeParameterId, corrSecondGraphTypeParameterId,
                corrClearOnPlayParameterId, corrResetClickParameterId })
            if (id == ana::submodules::selectedId(base, false, mode)) return !offline;
    return true;
}

// Called on the message thread from the APVTS listener, for UI, DOCK,
// automation, OSC, clipboard and INSTANCE-link edits alike.
void Processor::applyControlParameterChange(const juce::String& id)
{
    if (applyingControlParameterChange) return;
    const juce::ScopedValueSetter<bool> guard(applyingControlParameterChange, true);
    if (id == displayChoiceParameterId)
    {
        if (const auto* value = parameters.getRawParameterValue(displayChoiceParameterId))
            setDisplayChoice(juce::roundToInt(value->load()));
    }
    else if (id == analysisModeParameterId)
    {
        if (isOfflineMode()) forceOfflineRefresh();
        else cancelOfflineAnalysis();
    }
    else if (id == offlineMonitorParameterId || id == offlineKeepSecondTakeParameterId)
        forceOfflineRefresh();
    else if (id == corrModeParameterId)
        constrainCorrRangeForMode(getCorrModeIndex());
    else if (id == scopOverallFullParameterId)
    {
        // FULL is already committed by its APVTS attachment. Do not write it
        // back from a slider callback (which can also be an attachment update).
        if (isScopFullSourceView()) setScopSingleViewBand(-1);
    }
    else if (id == scopEqualHeightParameterId)
        setScopBandsEqualHeight(areScopBandsEqualHeight());
    else if (id == lvlsPeakRmsVisibleParameterId || id == lvlsLoudnessVisibleParameterId
             || id == lvlsMetricsVisibleParameterId)
    {
        if (!isParameterEnabled(lvlsPeakRmsVisibleParameterId)
            && !isParameterEnabled(lvlsLoudnessVisibleParameterId)
            && !isParameterEnabled(lvlsMetricsVisibleParameterId))
            setPlainParameter(id.toRawUTF8(), 1.0f);
    }
    else
    {
        const auto count = getCrossoverCount();
        for (size_t index = 0; index < count; ++index)
        {
            if (id != crossoverCountParameterId && id != crossoverParameterIds[index]) continue;
            const auto* parameter = parameters.getParameter(crossoverParameterIds[index]);
            if (!parameter) continue;
            const auto frequencies = getCrossoverFrequencies();
            const auto range = parameter->getNormalisableRange();
            const double lo = index > 0 ? frequencies[index - 1] + 1.0 : static_cast<double>(range.start);
            const double hi = index + 1 < count ? frequencies[index + 1] - 1.0 : static_cast<double>(range.end);
            setPlainParameter(crossoverParameterIds[index],
                static_cast<float>(juce::jlimit(lo, juce::jmax(lo, hi), frequencies[index])));
        }
    }
}

void Processor::setDisplayChoice(int i) {
    i = juce::jlimit(0, 4, i);
    setAnalyzerPageState(ana::analyzerPageFromIndex(i == 0 || i == 2 ? 0 : i == 1 ? 1 : i - 1));
    if (i == 0 || i == 2) setSpecMapView(i == 2);
    setPlainParameter(displayChoiceParameterId, float(i));
}
void Processor::requestOfflineAnalysis(size_t columns, bool force, bool map, size_t rows) {
    if (offlineProvider && isOfflineMode()) offlineProvider->request(*this, columns, force, map, rows);
}
std::shared_ptr<const ana::offline::AnalysisResult> Processor::getAnalysisResult() const
{
    const auto result = offlineProvider && isOfflineMode() ? offlineProvider->getResult() : nullptr;
    if (!result || result->analyzerPage != getAnalyzerPageState()) return nullptr;
    if (result->analyzerPage == ana::AnalyzerPage::spec && result->specMapMode != isSpecMapView()) return nullptr;
    if (result->analyzerPage == ana::AnalyzerPage::corr && result->corrMode != getCorrModeIndex()) return nullptr;
    return result;
}
bool Processor::isOfflineAvailable() const noexcept { return offlineProvider && offlineProvider->isAvailable(); }
int Processor::getSelectedOfflineTakeNumber() const noexcept { auto* p=getRawParameterValue(offlineKeepSecondTakeParameterId); return p && p->load()>=0.5f ? 2 : 1; }
void Processor::setSelectedOfflineTakeNumber(int take) { setPlainParameter(offlineKeepSecondTakeParameterId, take==2 ? 1.0f : 0.0f); forceOfflineRefresh(); }
void Processor::forceOfflineRefresh() { if(offlineProvider && isOfflineMode()) offlineProvider->update(*this,true); }
void Processor::cancelOfflineAnalysis() { if(offlineProvider) offlineProvider->stop(); }
double Processor::getScopTimeMilliseconds() const noexcept
{
    if (isScopTimeNoteBased())
    {
        const auto* noteValue = getRawParameterValue(scopNoteLengthParameterId);
        const auto noteIndex = noteValue != nullptr
            ? juce::roundToInt(noteValue->load(std::memory_order_relaxed))
            : ana::scop::defaultNoteLengthIndex;
        return ana::scop::noteLengthMilliseconds(
            noteIndex, hostTempoBpm.load(std::memory_order_relaxed));
    }

    if (const auto* value = getRawParameterValue(scopTimeParameterId))
        return static_cast<double>(value->load(std::memory_order_relaxed));

    return ana::scop::defaultTimeMilliseconds;
}

bool Processor::isScopTimeNoteBased() const noexcept
{
    if (const auto* value = getRawParameterValue(scopTimeBaseParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return false;
}

double Processor::getSpecMapTimeMilliseconds() const noexcept
{
    if (isSpecMapTimeNoteBased())
    {
        const auto* noteValue = getRawParameterValue(specMapNoteLengthParameterId);
        const auto noteIndex = noteValue != nullptr
            ? juce::roundToInt(noteValue->load(std::memory_order_relaxed))
            : ana::scop::defaultNoteLengthIndex;
        return ana::scop::noteLengthMilliseconds(
            noteIndex, hostTempoBpm.load(std::memory_order_relaxed));
    }

    if (const auto* value = getRawParameterValue(specMapTimeParameterId))
        return static_cast<double>(value->load(std::memory_order_relaxed));

    return ana::spec::defaultMapTimeMilliseconds;
}

bool Processor::isSpecMapTimeNoteBased() const noexcept
{
    if (const auto* value = getRawParameterValue(specMapTimeBaseParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return false;
}

bool Processor::isScopFilledStyle() const noexcept
{
    if (const auto* value = getRawParameterValue(scopStyleParameterId))
        return value->load(std::memory_order_relaxed) < 0.5f;

    return ana::scop::defaultFilledStyle;
}

float Processor::getScopOpacity() const noexcept
{
    if (const auto* value = getRawParameterValue(scopOpacityParameterId))
        return juce::jlimit(ana::scop::minimumOpacityPercent * 0.01f,
                            ana::scop::maximumOpacityPercent * 0.01f,
                            value->load(std::memory_order_relaxed) * 0.01f);

    return ana::scop::defaultOpacityPercent * 0.01f;
}

bool Processor::areScopVerticalZoomControlsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopVerticalZoomControlsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return ana::scop::defaultZoomControlsVisible;
}

bool Processor::areScopVerticalReadoutsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopVerticalReadoutsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return true;
}

bool Processor::areScopMonitorControlsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopMonitorControlsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return ana::scop::defaultMonitorControlsVisible;
}

bool Processor::areScopToolsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopToolsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return ana::scop::defaultToolsVisible;
}

ana::ScopChannelMode Processor::getScopChannelMode(const size_t bandIndex) const noexcept
{
    if (bandIndex < scopChannelModeParameterIds.size())
    {
        if (const auto* value = getRawParameterValue(scopChannelModeParameterIds[bandIndex]))
        {
            const auto mode = juce::jlimit(0, static_cast<int>(ana::scopChannelModeCount) - 1,
                                          static_cast<int>(std::round(value->load(std::memory_order_relaxed))));
            return static_cast<ana::ScopChannelMode>(mode);
        }
    }

    return ana::scop::defaultChannelMode;
}

ana::ScopChannelMode Processor::getScopOverallMonitorMode() const noexcept
{
    if (const auto* value = getRawParameterValue(scopOverallMonitorParameterId))
    {
        const auto index = juce::jlimit(0, static_cast<int>(ana::scopChannelModeCount) - 1,
                                        static_cast<int>(std::round(value->load(std::memory_order_relaxed))));
        return static_cast<ana::ScopChannelMode>(index);
    }
    return ana::scop::defaultChannelMode;
}

float Processor::getScopVerticalZoomDecibels(const size_t bandIndex) const noexcept
{
    if (bandIndex < scopVerticalZoomParameterIds.size())
    {
        if (const auto* value = getRawParameterValue(scopVerticalZoomParameterIds[bandIndex]))
        {
            return juce::jlimit(ana::scop::minimumVerticalZoomDecibels,
                                ana::scop::maximumVerticalZoomDecibels,
                                value->load(std::memory_order_relaxed));
        }
    }

    return ana::scop::defaultVerticalZoomDecibels;
}

bool Processor::isScopBandNormalized(const size_t bandIndex) const noexcept
{
    if (bandIndex < scopNormalizeParameterIds.size())
        if (const auto* value = getRawParameterValue(scopNormalizeParameterIds[bandIndex]))
            return value->load(std::memory_order_relaxed) >= 0.5f;

    return ana::scop::defaultBandNormalized;
}

bool Processor::isScopLinkedNormalized() const noexcept
{
    if (const auto* value = getRawParameterValue(scopLinkedNormalizeParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;
    return false;
}

bool Processor::areScopBandsEqualHeight() const noexcept
{
    const auto* value = getRawParameterValue(scopEqualHeightParameterId);
    return value != nullptr && value->load(std::memory_order_relaxed) >= 0.5f;
}

void Processor::setScopBandsEqualHeight(bool enabled)
{
    auto* parameter=parameters.getParameter(scopEqualHeightParameterId);
    const auto value=enabled?1.0f:0.0f;
    if(!juce::approximatelyEqual(parameter->getValue(),value)) parameter->setValueNotifyingHost(value);
    if (enabled)
    {
        std::array<float,ana::dsp::LinkwitzRileyCrossover::numBands> weights;
        weights.fill(1.0f);
        setScopBandHeightWeights(weights);
    }
}

std::array<float, ana::dsp::LinkwitzRileyCrossover::numBands>
Processor::getScopBandHeightWeights() const noexcept
{
    std::array<float, ana::dsp::LinkwitzRileyCrossover::numBands> weights {};
    for (size_t index = 0; index < weights.size(); ++index)
    {
        const auto stored = static_cast<float>(parameters.state.getProperty(
            scopBandHeightStateKeys[index], 1.0));
        weights[index] = std::isfinite(stored) && stored > 0.0f ? stored : 1.0f;
    }
    normalizeLayoutWeights(weights);
    return weights;
}

int Processor::getScopSingleViewBand() const noexcept
{
    return juce::jlimit(-1, static_cast<int>(ana::dsp::LinkwitzRileyCrossover::numBands) - 1,
                        static_cast<int>(parameters.state.getProperty(scopSingleViewStateKey, -1)));
}

bool Processor::isScopFullSourceView() const noexcept
{
    const auto* value = getRawParameterValue(scopOverallFullParameterId);
    return value != nullptr && value->load(std::memory_order_relaxed) >= 0.5f;
}

int Processor::getDisplayChoiceIndex() const noexcept
{
    const auto page = getAnalyzerPageState();
    return page == ana::AnalyzerPage::spec ? (isSpecMapView() ? 2 : 0) : page == ana::AnalyzerPage::corr ? 1 : static_cast<int>(page) + 1;
}

juce::RangedAudioParameter* Processor::getActiveParameter(const char* id) const noexcept
{
    return parameters.getParameter(resolveParameterId(id));
}

void Processor::setCorrMode(const int mode)
{
    const auto nextMode = juce::jlimit(0, ana::corr::CorrProcessor::modeCount - 1, mode);
    auto* modeParameter = getActiveParameter(corrModeParameterId);
    if (modeParameter == nullptr)
        return;

    const auto previousMode = juce::roundToInt(modeParameter->getValue()
                                               * static_cast<float>(modeParameter->getNumSteps() - 1));
    if (previousMode == nextMode)
        return;

    modeParameter->setValueNotifyingHost(modeParameter->convertTo0to1(static_cast<float>(nextMode)));
    constrainCorrRangeForMode(nextMode);
}

void Processor::constrainCorrRangeForMode(const int mode)
{
    if (mode != ana::corr::CorrProcessor::modeIndex(
                    ana::corr::CorrProcessor::Mode::frequency))
        return;

    auto* lowParameter = getActiveParameter(corrRangeLowParameterId);
    auto* highParameter = getActiveParameter(corrRangeHighParameterId);
    const auto* lowValue = getRawParameterValue(corrRangeLowParameterId);
    const auto* highValue = getRawParameterValue(corrRangeHighParameterId);
    if (lowParameter == nullptr || highParameter == nullptr || lowValue == nullptr || highValue == nullptr)
        return;

    auto low = juce::jlimit(ana::corr::frequencyModeMinimumCoefficient,
                            ana::corr::maximumCoefficient,
                            lowValue->load(std::memory_order_relaxed));
    auto high = juce::jlimit(ana::corr::frequencyModeMinimumCoefficient,
                             ana::corr::maximumCoefficient,
                             highValue->load(std::memory_order_relaxed));
    if (high < low + ana::corr::minimumCoefficientSpan)
    {
        if (low <= ana::corr::maximumCoefficient - ana::corr::minimumCoefficientSpan)
            high = low + ana::corr::minimumCoefficientSpan;
        else
        {
            low = ana::corr::maximumCoefficient - ana::corr::minimumCoefficientSpan;
            high = ana::corr::maximumCoefficient;
        }
    }

    const auto lowNormalized = lowParameter->convertTo0to1(low);
    const auto highNormalized = highParameter->convertTo0to1(high);
    if (! juce::approximatelyEqual(lowParameter->getValue(), lowNormalized))
        lowParameter->setValueNotifyingHost(lowNormalized);
    if (! juce::approximatelyEqual(highParameter->getValue(), highNormalized))
        highParameter->setValueNotifyingHost(highNormalized);
}

void Processor::setScopBandHeightWeights(
    const std::array<float, ana::dsp::LinkwitzRileyCrossover::numBands>& weights)
{
    auto safeWeights = weights;
    for (auto& weight : safeWeights)
    {
        weight = std::isfinite(weight) ? std::max(0.001f, weight) : 1.0f;
    }
    normalizeLayoutWeights(safeWeights);

    const auto current = getScopBandHeightWeights();
    for (size_t index = 0; index < safeWeights.size(); ++index)
    {
        if (std::abs(current[index] - safeWeights[index]) <= 1.0e-5f)
            continue;
        parameters.state.setProperty(scopBandHeightStateKeys[index], safeWeights[index], nullptr);
    }
}

void Processor::setAnalyzerPageState(const ana::AnalyzerPage page)
{
    if (getAnalyzerPageState() == page)
        return;

    if (auto* module = parameters.getParameter(moduleParameterId))
        module->setValueNotifyingHost(module->convertTo0to1(static_cast<float>(page)));
}

void Processor::setSpecMapView(const bool shouldUseMap)
{
    auto* view = parameters.getParameter(specViewParameterId);
    if (view == nullptr || isSpecMapView() == shouldUseMap)
        return;
    view->setValueNotifyingHost(view->convertTo0to1(shouldUseMap ? 1.0f : 0.0f));
    if (getAnalyzerPageState() == ana::AnalyzerPage::spec)
        setPlainParameter(displayChoiceParameterId, shouldUseMap ? 2.0f : 0.0f);
}

void Processor::setScopSingleViewBand(const int bandIndex)
{
    const auto validBand = juce::jlimit(-1,
                                        static_cast<int>(ana::dsp::LinkwitzRileyCrossover::numBands) - 1,
                                        bandIndex);

    if (getScopSingleViewBand() == validBand)
        return;

    parameters.state.setProperty(scopSingleViewStateKey, validBand, nullptr);
}

void Processor::setScopFullSourceView(const bool shouldShowFullSource)
{
    // Use the same gestured APVTS write as other graph controls. FULL and
    // OF are mutually exclusive, including when there is no live View.
    if (shouldShowFullSource) setScopSingleViewBand(-1);
    setPlainParameter(scopOverallFullParameterId, shouldShowFullSource ? 1.0f : 0.0f);
}

void Processor::setScopChannelMode(const size_t bandIndex, const ana::ScopChannelMode mode)
{
    if (bandIndex >= scopChannelModeParameterIds.size())
        return;

    auto* parameter = getActiveParameter(scopChannelModeParameterIds[bandIndex]);
    if (parameter == nullptr)
        return;

    const auto plainValue = static_cast<float>(mode);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->convertTo0to1(plainValue));
    parameter->endChangeGesture();
}

void Processor::setScopVerticalZoomDecibels(const size_t bandIndex, const float decibels)
{
    if (bandIndex >= scopVerticalZoomParameterIds.size())
        return;

    auto* parameter = getActiveParameter(scopVerticalZoomParameterIds[bandIndex]);
    if (parameter == nullptr)
        return;

    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->convertTo0to1(juce::jlimit(ana::scop::minimumVerticalZoomDecibels,
                                                                      ana::scop::maximumVerticalZoomDecibels,
                                                                      decibels)));
    parameter->endChangeGesture();
}

void Processor::setScopBandNormalized(const size_t bandIndex, const bool shouldNormalize)
{
    if (bandIndex >= scopNormalizeParameterIds.size())
        return;

    auto* parameter = getActiveParameter(scopNormalizeParameterIds[bandIndex]);
    if (parameter == nullptr)
        return;

    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(shouldNormalize ? 1.0f : 0.0f);
    parameter->endChangeGesture();
}

void Processor::setScopLinkedNormalized(const bool shouldNormalize)
{
    if (auto* parameter = getActiveParameter(scopLinkedNormalizeParameterId))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(shouldNormalize ? 1.0f : 0.0f);
        parameter->endChangeGesture();
    }
}

bool Processor::areScopHorizontalZoomControlsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopHorizontalZoomControlsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return ana::scop::defaultZoomControlsVisible;
}

bool Processor::areScopHorizontalReadoutsVisible() const noexcept
{
    if (const auto* value = getRawParameterValue(scopHorizontalReadoutsParameterId))
        return value->load(std::memory_order_relaxed) >= 0.5f;

    return true;
}
}
