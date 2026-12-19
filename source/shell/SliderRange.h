#pragma once

#include <JuceHeader.h>
#include <cmath>

namespace ava::slider_range
{
inline double position(juce::Slider& slider, double plainValue)
{
    const auto range = slider.getNormalisableRange();
    if (range.end <= range.start) return 0.0;
    const auto value = juce::jlimit(range.start, range.end, plainValue);
    if (range.start > 0.0 && range.skew < 1.0 && !range.symmetricSkew)
        return juce::jlimit(0.0, 1.0, std::log(value / range.start) / std::log(range.end / range.start));
    return juce::jlimit(0.0, 1.0, slider.valueToProportionOfLength(value));
}

inline double valueAt(juce::Slider& slider, double position)
{
    position = juce::jlimit(0.0, 1.0, position);
    const auto range = slider.getNormalisableRange();
    if (range.start > 0.0 && range.skew < 1.0 && !range.symmetricSkew)
    {
        if (position <= 0.0) return range.start;
        if (position >= 1.0) return range.end;
        return range.start * std::exp(position * std::log(range.end / range.start));
    }
    return slider.proportionOfLengthToValue(position);
}
}
