#pragma once

#include <JuceHeader.h>
#include <memory>
#include <cstdint>

namespace ava::host
{
class ReaperHostApplication;

struct FxLocation
{
    uintptr_t project = 0;
    juce::String trackName;
    juce::String fxGuid;
};

class TrackContext final : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication(Steinberg::FUnknown*) override;
    void setTrackName(juce::String name);
    juce::String getDisplayName() const;
    FxLocation getFxLocation() const;
    juce::StringArray getSidechainLabels() const;

private:
    std::shared_ptr<ReaperHostApplication> getReaperHost() const;
    mutable juce::CriticalSection contextLock;
    juce::String trackName;
    std::shared_ptr<ReaperHostApplication> reaperHost;
};
}
