#pragma once

#include <JuceHeader.h>

namespace ava::ui_svg
{
enum class Element { pluginBackground, pluginFrame, searchField, searchPanel, searchResultsFrame, searchResult,
                     controlBackground, controlBody, controlFrame, rangeTrack, rangeThumb,
                     controlButton, controlIndicator, count };

enum class ColourSource { artwork, state, hover, pressed };

juce::Colour colourFor(Element, juce::Colour fallback);
juce::Colour textColourFor(Element, ColourSource, juce::Colour fallback);
void fill(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour,
          ColourSource = ColourSource::artwork);
void stroke(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour, float thickness);
}
