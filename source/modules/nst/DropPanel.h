#pragma once
#include <JuceHeader.h>
#include <optional>

class ParameterControl;

namespace ava::modules::nst_drop
{
class Session;
std::shared_ptr<Session> makeSession(juce::AudioProcessor& owner);
juce::String saveSessionState(const Session&);
void restoreSessionState(Session&, const juce::String&);
void processLive(Session&, juce::AudioBuffer<float>&, std::optional<double> position, double rate, int mode, float sourceGainDb);
// REAPER's position of the block being processed; empty outside REAPER.
std::optional<double> hostPosition(const Session&);
std::unique_ptr<juce::Component> makeModeControl(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t);
// onChange gets the control itself after the engine in use changes.
std::unique_ptr<juce::Component> makeEngineControl(std::shared_ptr<Session>,
                                                   std::function<void(juce::Component&)> onChange);
bool usesAceStep(const Session&);
std::unique_ptr<juce::Component> makeSourceControl(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t);
inline bool isSeedParameter(const juce::String& id)
{
    // MTS's pattern number takes the same RANDOM footer as the NST seeds.
    return id.endsWith("nst.seed-left") || id.endsWith("nst.seed-right") || id.endsWith("mts.seed");
}
void configureSeed(ParameterControl&, juce::AudioProcessorValueTreeState&);
void refreshSeed(ParameterControl&, bool enabled);
std::unique_ptr<juce::Component> makePanel(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeStartControl(std::shared_ptr<Session>, juce::AudioProcessorValueTreeState&, size_t band);
std::unique_ptr<juce::Component> makeProgressControl(std::shared_ptr<Session>);
enum class Result : size_t { first, second, both };
juce::String getProgressText(Session&);
std::unique_ptr<juce::Component> makeWeightsControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeDragsControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makeSavesControl(std::shared_ptr<Session>);
std::unique_ptr<juce::Component> makePrompt(juce::AudioProcessorValueTreeState&, size_t band, bool negative);
}
