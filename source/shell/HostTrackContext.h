#pragma once

#include <JuceHeader.h>
#include <memory>
#include <cstdint>

struct clap_host;

namespace ava::host
{
struct ReaperHostContext;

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
   #if defined(HAS_CLAP_JUCE_EXTENSIONS)
    void setClapHost(const clap_host*);
   #endif
    void setTrackName(juce::String name);
    juce::String getDisplayName() const;
    FxLocation getFxLocation() const;
    juce::StringArray getSidechainLabels() const;

private:
    std::shared_ptr<const ReaperHostContext> getReaperHost() const;
    mutable juce::CriticalSection contextLock;
    juce::String trackName;
    std::shared_ptr<const ReaperHostContext> reaperHost;
};
}
