#pragma once

#include <JuceHeader.h>
#include <memory>
#include <cstdint>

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
    int trackNumber = -1; // -1 unknown, 0 master, otherwise one-based REAPER track number
    int chainPosition = -1; // one-based FX slot, -1 unavailable
};

class TrackContext final : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication(Steinberg::FUnknown*) override;

    void setTrackName(juce::String name);
    juce::String getDisplayName() const;
    FxLocation getFxLocation() const;
    // REAPER extensions are resolved only on the message thread.
    void* getReaperApi(const char* name) const;
    FxStatus getFxStatus(const FxLocation&, int* trackNumber = nullptr, int* chainPosition = nullptr) const;
    void setFxBypass(const FxLocation&, bool bypass) const;
    juce::StringArray getSidechainLabels() const;

private:
    std::shared_ptr<const ReaperHostContext> getReaperHost() const;
    mutable juce::CriticalSection contextLock;
    juce::String trackName;
    std::shared_ptr<const ReaperHostContext> reaperHost;
};
}
