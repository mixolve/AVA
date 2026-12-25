#pragma once
#include <JuceHeader.h>

struct AnaControlAppearance
{
    AnaControlAppearance(bool activeIn=false,float hoverIn=0.0f)
        : active(activeIn),hover(hoverIn) {}

    bool active=false;
    float hover=0.0f;
    juce::Colour normalFill=juce::Colour(0xff444444),activeFill=juce::Colour(0xffffffff);
    juce::Colour normalContent=juce::Colour(0xffffffff),normalBorder=juce::Colour(0xffbbbbbb);
    juce::Colour activeBorder=juce::Colour(0xff444444);

    juce::Colour backgroundColour() const
    {
        const auto amount = juce::jlimit(0.0f, 1.0f, hover);
        return active ? activeFill.interpolatedWith(juce::Colour(0xff444444), amount)
                      : normalFill.interpolatedWith(juce::Colour(0xffbbbbbb), amount);
    }
    juce::Colour contentColour() const
    {
        const auto amount = juce::jlimit(0.0f, 1.0f, hover);
        return active ? juce::Colour(0xff222222).interpolatedWith(juce::Colour(0xffffffff), amount)
                      : normalContent.interpolatedWith(juce::Colour(0xff222222), amount);
    }

    void paintBackground(juce::Graphics& g,juce::Rectangle<int> bounds) const
    {
        g.setColour(backgroundColour());g.fillRect(bounds);
    }
    void paintBackground(juce::Graphics& g,const juce::Path& shape) const
    {
        g.setColour(backgroundColour());g.fillPath(shape);
    }
    void paintFrame(juce::Graphics& g,juce::Rectangle<int> bounds) const
    {
        juce::Path contour;contour.addRectangle(bounds.toFloat());paintFrame(g,contour);
    }
    void paintFrame(juce::Graphics& g,const juce::Path& contour) const
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(contour);
        g.setColour(active?activeBorder:normalBorder);
        // The clipped 2px stroke leaves 1px inside the contour.
        g.strokePath(contour,juce::PathStrokeType(2.0f));
    }
    void paint(juce::Graphics& g,juce::Rectangle<int> bounds) const
    { paintBackground(g,bounds);paintFrame(g,bounds); }
    void paint(juce::Graphics& g,const juce::Path& shape) const
    { paintBackground(g,shape);paintFrame(g,shape); }
};

