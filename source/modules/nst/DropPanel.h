#pragma once
#include <JuceHeader.h>

class ParameterControl;

namespace ava::modules::nst_drop
{
class Session;
std::shared_ptr<Session> makeSession();
inline bool isSeedParameter(const juce::String& id)
{
    return id.endsWith("nst.seed-left") || id.endsWith("nst.seed-right");
}
void configureSeed(ParameterControl&, juce::AudioProcessorValueTreeState&);
void refreshSeed(ParameterControl&, bool enabled);
std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t band);
std::unique_ptr<juce::Component> makeStartControl(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t band);
std::unique_ptr<juce::Component> makeProgressControl(std::shared_ptr<Session>);
enum class Result : size_t { first, second, both };
juce::String getStatusText(Session&);
juce::String getProgressText(Session&);
std::unique_ptr<juce::Component> makeWeightsControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeDragsControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeSavesControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makePrompt(juce::AudioProcessorValueTreeState&, size_t band, bool negative);
}
