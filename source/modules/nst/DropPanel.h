#pragma once
#include <JuceHeader.h>

namespace ava::modules::nst_drop
{
class Session;
std::shared_ptr<Session> makeSession();
std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t band);
std::unique_ptr<juce::Component> makeStartControl(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t band);
std::unique_ptr<juce::Component> makeProgressControl(std::shared_ptr<Session>);
enum class Result : size_t { first, second, both };
juce::String getStatusText(Session&);
juce::String getProgressText(Session&);
std::unique_ptr<juce::Component> makeWeightsControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeResultControl(std::shared_ptr<Session>, Result);
std::unique_ptr<juce::Component> makePrompt(juce::AudioProcessorValueTreeState&, size_t band, bool negative);
}
