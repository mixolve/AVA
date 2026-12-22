#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

namespace nst::native
{
inline constexpr int aceSampleRate = 48000;
inline constexpr std::array aceModelFiles {
    "acestep-v15-turbo-Q8_0.gguf", "Qwen3-Embedding-0.6B-Q8_0.gguf", "vae-BF16.gguf" };

struct AceTakes
{
    juce::File weights;
    juce::String prompt;
    float distance = 0.3f; // 0 stays closest to the source, 1 goes farthest.
    int steps = 8;
    int chunks = 1; // Parts rendered one by one and crossfaded.
    std::vector<int> seeds;
};

// One mono take per seed, as long as the mono 48 kHz source. Throws on failure and
// returns fewer takes than seeds only when cancelled.
std::vector<std::vector<float>> renderAceTakes(const AceTakes&, const std::vector<float>& source,
                                               const std::function<bool()>& cancelled,
                                               const std::function<void(float)>& progress);
}
