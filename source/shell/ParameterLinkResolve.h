#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

class AvaAudioProcessor;

namespace ava::links
{
// Finds the live parameter that a dock/link entry describes. The returned
// pointer stays valid while `handle` (the owning routing instance) is alive.
juce::RangedAudioParameter* resolve(AvaAudioProcessor& owner, const juce::var& metadata,
                                    std::shared_ptr<AvaAudioProcessor>& handle);
}
