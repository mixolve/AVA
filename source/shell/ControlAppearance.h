#pragma once
#include "Style.h"
#include <tuple>

int resolveControlTextureIndex(juce::Rectangle<int>, juce::Component*);
void paintControlFill(juce::Graphics&, juce::Rectangle<int>, juce::Colour,
                      juce::Component* owner = nullptr);

struct ControlAppearance
{
    static constexpr int nameAccentColourId = 0x200a010;
    static juce::Colour inheritedNameAccent(const juce::Component&);
    static void setGroupNameAccent(juce::Component&, juce::Colour);

    bool frameVisible = true;
    juce::Colour fillColour = juce::Colour(0xff444444);
    juce::Colour frameColour = juce::Colour(0xffbbbbbb);

    static float pixelThickness(juce::Graphics& g, float thickness)
    {
        if (g.getInternalContext().isVectorDevice()) return thickness;
        const auto scale = juce::jmax(0.01f, g.getInternalContext().getPhysicalPixelScaleFactor());
        return static_cast<float>(juce::jmax(1, juce::roundToInt(thickness * scale))) / scale;
    }

    void paintBackground(juce::Graphics& g,juce::Rectangle<int> bounds,
                         juce::Component* owner = nullptr) const
    {
        paintControlFill(g, frameVisible && !frameColour.isTransparent() ? bounds.reduced(1) : bounds, fillColour, owner);
    }
    void paintBackground(juce::Graphics& g,const juce::Path& shape, juce::Component* owner = nullptr) const
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(shape);
        paintControlFill(g, shape.getBounds().getSmallestIntegerContainer(), fillColour, owner);
    }
    void paintFrame(juce::Graphics& g,juce::Rectangle<int> bounds) const
    {
        if (!frameVisible || frameColour.isTransparent()) return;
        // All control frames, including empty slots, share the same 1px inset.
        const auto frameBounds = bounds.reduced(1);
        if (frameBounds.isEmpty()) return;
        paintUiFrame(g, frameBounds.toFloat(), frameColour, float(ava::ui_svg::controlBevelDepth));
        ava::ui_svg::paintControlRelief(g, frameBounds, false, false);
    }
    void paintFrame(juce::Graphics& g,const juce::Path& contour) const
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(contour);
        if (frameVisible) {
            g.setColour(frameColour);
            g.strokePath(contour,juce::PathStrokeType(2.0f * pixelThickness(g, 1.0f)));
        }

    }
    void paint(juce::Graphics& g,juce::Rectangle<int> bounds, juce::Component* owner = nullptr) const
    { paintBackground(g,bounds,owner);paintFrame(g,bounds); }
    void paint(juce::Graphics& g,const juce::Path& shape, juce::Component* owner = nullptr) const
    { paintBackground(g,shape,owner);paintFrame(g,shape); }
};
