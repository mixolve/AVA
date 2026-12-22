#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "Limits.h"
#include <atomic>
#include <thread>
namespace nst::native {
struct RenderRequest {
    juce::File input, weights, log;
    std::array<juce::File, 3> outputs;
    float strength=0.3f,cfg=1.f,apg=1.f;
    int steps=8,seedFirst=0,seedSecond=1;
    int chunkCount = 1;
    int voiceCount = 1;
    bool aceStep = false; // ACE-Step instead of Stable Audio; weights is its folder.
    juce::String prompt,negativePrompt;
};
class RenderJob {
public:
    explicit RenderJob(RenderRequest);
    ~RenderJob();
    void cancel() { cancelled=true; }
    bool isFinished() const { return finished.load(); }
    int progress() const { return percentage.load(); }
    int exitCode() const { return result.load(); }
private:
    void run(RenderRequest);
    std::atomic<bool> cancelled{false},finished{false};
    std::atomic<int> percentage{0},result{1};
    std::thread worker;
};
}
