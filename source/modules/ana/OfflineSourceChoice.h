#pragma once

#include <JuceHeader.h>

namespace ana::offline
{
struct SourceChoice
{
    juce::String sourceId;
    juce::String takeId;
    int takeNumber = 1;
    double playbackStartSeconds = 0.0;
    double playbackDurationSeconds = 0.0;
    double sourceStartSeconds = 0.0;
    double playRate = 1.0;
    double gain = 1.0;
    bool hostEnumerated = false;

    bool operator==(const SourceChoice& other) const
    {
        return sourceId == other.sourceId
            && takeId == other.takeId
            && takeNumber == other.takeNumber
            && juce::approximatelyEqual(playbackStartSeconds, other.playbackStartSeconds)
            && juce::approximatelyEqual(playbackDurationSeconds, other.playbackDurationSeconds)
            && juce::approximatelyEqual(sourceStartSeconds, other.sourceStartSeconds)
            && juce::approximatelyEqual(playRate, other.playRate)
            && juce::approximatelyEqual(gain, other.gain)
            && hostEnumerated == other.hostEnumerated;
    }
};
}
