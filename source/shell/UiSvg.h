#pragma once

#include <JuceHeader.h>

namespace ava::ui_svg
{
enum class Element { pluginBackground, pluginFrame, searchField, searchResultsFrame, searchResult,
                     controlBackground, controlBody, controlFrame, rangeTrack, rangeThumb,
                     controlButton, controlIndicator, routingPetal, pageCornerArrow,
                     raisedProfile, depressedProfile, rangeTrackRecess,
                     routingPetalRaisedProfile, routingPetalDepressedProfile,
                     routingPetalRaisedRightProfile, routingPetalRaisedBottomProfile, routingPetalRaisedLeftProfile,
                     routingPetalDepressedRightProfile, routingPetalDepressedBottomProfile, routingPetalDepressedLeftProfile,
                     count };

inline constexpr int controlBevelDepth = 2;

enum class ColourSource { artwork, state, hover, pressed, selected };
enum class Palette { unit, instance, modules, modact, cycle1, cycle2, cycle3, cycle4, cycle5, cycle6,
                     disabled, routingSignal, hoverFill, pressedFill, selectedFill, text, hoverText, searchFlash, count };

juce::Colour paletteColour(Palette);
juce::Colour colourFor(Element, juce::Colour fallback, ColourSource = ColourSource::artwork);
juce::Colour strokeColourFor(Element, juce::Colour fallback);
juce::Path outline(Element, juce::Rectangle<float>, float fixedHorizontalEnds = 0.0f);
juce::Colour textColourFor(ColourSource);
void fill(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour,
          ColourSource = ColourSource::artwork);
void paintControlRelief(juce::Graphics&, juce::Rectangle<int>, bool depressed);
// All navigation/action arrows use the same page-corner-arrow SVG path.
enum class NavigationArrow { forward, upLeft, downRight, back };
void paintNavigationArrow(juce::Graphics&, juce::Rectangle<float>, juce::Colour, NavigationArrow);
enum class RoutingPetalSide { top, right, bottom, left };
// The contour rotates with the petal, but its side-specific SVG bevel keeps
// highlights at the screen's top/left and shadows at the bottom/right.
void paintRoutingPetalRelief(juce::Graphics&, juce::Rectangle<int>, RoutingPetalSide, bool depressed);
void stroke(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour, float thickness,
            ColourSource = ColourSource::artwork);
}
