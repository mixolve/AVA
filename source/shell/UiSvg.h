#pragma once

#include <JuceHeader.h>
#include <cstdint>

namespace ava::ui_svg
{
enum class Element { pluginBackground, pluginFrame, searchField, searchResultsFrame, searchResult,
                     controlBackground, controlBody, controlFrame, rangeTrack, rangeThumb,
                     controlButton, controlIndicator, routingPetal, pageCornerArrow,
                     raisedProfile, depressedProfile, rangeTrackRecess,
                     routingPetalRaisedProfile, routingPetalDepressedProfile,
                     routingPetalRaisedRightProfile, routingPetalRaisedBottomProfile, routingPetalRaisedLeftProfile,
                     routingPetalDepressedRightProfile, routingPetalDepressedBottomProfile, routingPetalDepressedLeftProfile,
                     controlContactShadow, controlSurfaceReflection, count };

inline constexpr int controlBevelDepth = 2;

enum class ColourSource { artwork, state, hover, pressed, selected };

// A pressed and an active control resolve to exactly the same visual state.
// The entire white face (fill, bevel, contact shadow and caption offset) must
// be based on this result, never on the physical mouse-down flag separately.
constexpr bool isWhiteControlFace(ColourSource source) noexcept
{
    return source == ColourSource::selected || source == ColourSource::pressed;
}

struct ControlFaceVisual
{
    ColourSource source;
    bool depressed;
};

constexpr ControlFaceVisual controlFaceVisual(bool active, bool pressed, bool hovered,
                                               ColourSource idle = ColourSource::artwork) noexcept
{
    const auto source = active || pressed ? ColourSource::selected
                      : hovered ? ColourSource::hover : idle;
    return { source, isWhiteControlFace(source) };
}

constexpr ColourSource controlFaceSource(bool active, bool pressed, bool hovered,
                                        ColourSource idle = ColourSource::artwork) noexcept
{
    return controlFaceVisual(active, pressed, hovered, idle).source;
}

enum class Palette { unit, instance, modules, modact, cycle1, cycle2, cycle3, cycle4, cycle5, cycle6,
                     disabled, routingSignal, hoverFill, pressedFill, selectedFill, text, hoverText, searchFlash, count };

juce::Colour paletteColour(Palette);
juce::Colour colourFor(Element, juce::Colour fallback, ColourSource = ColourSource::artwork);
juce::Colour strokeColourFor(Element, juce::Colour fallback);
juce::Path outline(Element, juce::Rectangle<float>, float fixedHorizontalEnds = 0.0f);
juce::Colour textColourFor(ColourSource);
void fill(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour,
          ColourSource = ColourSource::artwork);
// The plugin background is fitted to the editor width without changing the
// source aspect ratio. The bottom is clipped by the editor when it is shorter.
void paintPluginBackgroundArtwork(juce::Graphics&, juce::Rectangle<int>, juce::Colour fallback);
uint64_t getBackgroundRasterRevision() noexcept;
// Start the shared atlas during processor construction, then ensure it is
// ready before the first editor frame. Never call the wait from audio code.
void prepareControlTextureAsync();
void waitForControlTexture();
uint64_t getControlTextureRasterRevision() noexcept;
void paintControlTextureTile(juce::Graphics&, juce::Rectangle<int>, juce::Colour fallback,
                             int tileIndex, int columns, int rows,
                             juce::Rectangle<float> region = {0.0f, 0.0f, 1.0f, 1.0f});
void paintControlRelief(juce::Graphics&, juce::Rectangle<int>, bool depressed, bool contactShadow = true);
void paintControlFrameShadow(juce::Graphics&, juce::Rectangle<int> frameBounds);
// All navigation/action arrows use the same page-corner-arrow SVG path.
void paintControlTextInk(juce::Graphics&, const juce::Path&, const juce::AffineTransform&);

enum class NavigationArrow { forward, upLeft, downRight, back };
void paintNavigationArrow(juce::Graphics&, juce::Rectangle<float>, juce::Colour, NavigationArrow);
enum class RoutingPetalSide { top, right, bottom, left };
// The contour rotates with the petal, but its side-specific SVG bevel keeps
// highlights at the screen's top/left and shadows at the bottom/right.
void paintRoutingPetalRelief(juce::Graphics&, juce::Rectangle<int>, RoutingPetalSide, bool depressed);
void stroke(juce::Graphics&, Element, juce::Rectangle<float>, juce::Colour, float thickness,
            ColourSource = ColourSource::artwork);
}
