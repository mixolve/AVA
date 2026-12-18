#include "Processor.h"
#include "SubmoduleParameters.h"
#include "../shared/StateValidation.h"
namespace ava::modules::ana_module {
Processor::Processor() : parameters(parameterHost, nullptr, "ANA_PARAMETERS", createParameterLayout())
{
    for (const auto* id : semanticParameters) parameters.addParameterListener(id, this);
}
Processor::~Processor()
{
    restoringParameters.store(true, std::memory_order_release);
    for (const auto* id : semanticParameters) parameters.removeParameterListener(id, this);
    cancelPendingUpdate();
}
void Processor::parameterChanged(const juce::String& id, float)
{
    if (restoringParameters.load(std::memory_order_acquire)) return;
    for (size_t i = 0; i < semanticParameters.size(); ++i)
        if (id == semanticParameters[i])
        {
            if (pendingSemanticParameters.fetch_or(1u << i, std::memory_order_acq_rel) == 0)
                triggerAsyncUpdate();
            return;
        }
}
void Processor::handleAsyncUpdate()
{
    const auto changed = pendingSemanticParameters.exchange(0, std::memory_order_acq_rel);
    if (restoringParameters.load(std::memory_order_acquire)) return;
    for (size_t i = 0; i < semanticParameters.size(); ++i)
        if ((changed & (1u << i)) != 0) applyControlParameterChange(semanticParameters[i]);
}
std::atomic<float>* Processor::getRawParameterValue(const char* id) const noexcept {
    return parameters.getRawParameterValue(ana::submodules::selectedId(id, isSpecMapView(), getCorrModeIndex()));
}
int Processor::getCorrModeIndex() const noexcept {
    const auto* v = parameters.getRawParameterValue(corrModeParameterId);
    return v ? juce::jlimit(0, 2, juce::roundToInt(v->load())) : ana::corr::CorrProcessor::defaultModeIndex;
}
bool Processor::isOfflineMode() const noexcept {
    const auto* v = parameters.getRawParameterValue(analysisModeParameterId); return v && v->load() >= 0.5f;
}
bool Processor::isSpecMapView() const noexcept {
    const auto* v = parameters.getRawParameterValue(specViewParameterId);
    return v && v->load() >= 0.5f;
}
ana::AnalyzerPage Processor::getAnalyzerPageState() const noexcept {
    const auto* v = parameters.getRawParameterValue(moduleParameterId);
    return ana::analyzerPageFromIndex(v ? juce::roundToInt(v->load()) : 0);
}
bool Processor::isParameterEnabled(const char* id) const noexcept {
    const auto* v = getRawParameterValue(id); return v == nullptr || v->load() >= 0.5f;
}
size_t Processor::getCrossoverCount() const noexcept {
    const auto* v = getRawParameterValue(crossoverCountParameterId);
    return v ? size_t(juce::jlimit(0, int(ana::dsp::LinkwitzRileyCrossover::numCrossovers), juce::roundToInt(v->load()))) : ana::dsp::LinkwitzRileyCrossover::numCrossovers;
}
ana::dsp::LinkwitzRileyCrossover::CrossoverFrequencies Processor::getCrossoverFrequencies() const noexcept {
    auto result = ana::dsp::LinkwitzRileyCrossover::defaultFrequencies;
    for (size_t i = 0; i < result.size(); ++i) if (const auto* v = getRawParameterValue(crossoverParameterIds[i])) result[i] = v->load();
    return result;
}
void Processor::getStateInformation(juce::MemoryBlock& data) const {
    auto state = const_cast<juce::AudioProcessorValueTreeState&>(parameters).copyState();
    state.setProperty("anaDisplayOrder", 2, nullptr);
    if (auto xml = state.createXml()) juce::AudioProcessor::copyXmlToBinary(*xml, data);
}
bool Processor::setStateInformation(const void* data, int size) {
    if (auto xml = juce::AudioProcessor::getXmlFromBinary(data, size)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (!ava::modules::state::hasValidParameterState(state, parameters)) return false;
        // A complete state already carries graph layout and all parameter
        // values. Never replay edit callbacks against its half-restored state.
        restoringParameters.store(true, std::memory_order_release);
        pendingSemanticParameters.store(0, std::memory_order_release);
        cancelPendingUpdate();
        auto savedDisplay = ava::modules::state::readParameterPlainValue(state, displayChoiceParameterId);
        if (savedDisplay && int(state.getProperty("anaDisplayOrder", 1)) < 2)
        {
            if (*savedDisplay == 1.0f) *savedDisplay = 2.0f;
            else if (*savedDisplay == 2.0f) *savedDisplay = 1.0f;
        }
        state.setProperty("anaDisplayOrder", 2, nullptr);
        parameters.replaceState(state);
        // Older ANA chunks may have only MODULE/SPEC VIEW; newer chunks can
        // be saved between a DISPLAY edit and the deferred model callback.
        setDisplayChoice(savedDisplay ? juce::roundToInt(*savedDisplay) : getDisplayChoiceIndex());
        restoringParameters.store(false, std::memory_order_release);
        return true;
    }
    return false;
}
}
