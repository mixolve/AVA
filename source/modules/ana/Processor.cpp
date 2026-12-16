#include "Processor.h"
#include "SubmoduleParameters.h"
namespace ava::modules::ana_module {
Processor::Processor() : parameters(parameterHost, nullptr, "ANA_PARAMETERS", createParameterLayout()) {}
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
    if (auto xml = const_cast<juce::AudioProcessorValueTreeState&>(parameters).copyState().createXml()) juce::AudioProcessor::copyXmlToBinary(*xml, data);
}
bool Processor::setStateInformation(const void* data, int size) {
    if (auto xml = juce::AudioProcessor::getXmlFromBinary(data, size)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (state.hasType(parameters.state.getType())) { parameters.replaceState(state); return true; }
    }
    return false;
}
}
