#pragma once
#include <JuceHeader.h>

inline juce::AudioProcessorListener::ChangeDetails makeHostStateChangeDetails()
{
    return juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true);
}
