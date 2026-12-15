#pragma once

#include <JuceHeader.h>
#include <memory>
#include <cstdint>

struct clap_host;

namespace ava::host
{
struct ReaperHostContext;

struct FxStatus
{
    int bypass = -1; // -1: unavailable, 0: enabled, 1: bypassed
    int offline = -1;
    bool canSetBypass = false;
};

struct FxLocation
{
    uintptr_t project = 0;
    juce::String trackName;
    juce::String fxGuid;
    uintptr_t track = 0, take = 0;
    int index = -1;
    FxStatus status;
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
    // REAPER extensions are resolved only on the message thread.
    void* getReaperApi(const char* name) const;
    FxStatus getFxStatus(const FxLocation&) const;
    void setFxBypass(const FxLocation&, bool bypass) const;
    juce::StringArray getSidechainLabels() const;

private:
    std::shared_ptr<const ReaperHostContext> getReaperHost() const;
    mutable juce::CriticalSection contextLock;
    juce::String trackName;
    std::shared_ptr<const ReaperHostContext> reaperHost;
};
}
