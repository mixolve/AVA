#pragma once
#include "../../shell/Style.h"

// Buttons, value fields and zoom sliders of the ANA window share the faces, reliefs and
// text of the plugin controls.
namespace ana::ui
{
inline void paintFaceText(juce::Graphics& g, juce::Rectangle<int> field, const juce::String& text,
                          const juce::Font& font, juce::Justification justification, juce::Colour colour,
                          bool engraved = true)
{
    if (text.isEmpty() || field.isEmpty()) return;

    const juce::Graphics::ScopedSaveState saved(g);
    if (!g.reduceClipRegion(field)) return;
    g.setColour(colour);
    // A text that is too wide for its field is squeezed to fit.
    auto area = field.toFloat();
    if (const auto width = getTextPixelWidth(font, text); width > field.getWidth())
    {
        const auto scale = area.getWidth() / float(width);
        g.addTransform(juce::AffineTransform::scale(scale, 1.0f).translated(area.getX() * (1.0f - scale), 0.0f));
        area.setWidth(float(width));
    }
    const auto line = makeUiTextLine(font, text, area, justification, area.getCentreY());
    if (line.ink.isEmpty()) return;
    if (engraved) paintControlTextInk(g, line.ink, line.transform);
    else g.fillPath(line.ink, line.transform); // white text on a dark field
}

// A value that can only be read: the information field of the plugin.
inline void paintInfoField(juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& text,
                           const juce::Font& font, juce::Justification justification, int horizontalInset = 0)
{
    if (bounds.isEmpty()) return;
    juce::Colour colour;
    const auto field = paintControlTextButton(g, bounds, false, false, false, uiIndicatorDisabled, false, true, &colour);
    paintFaceText(g, field.reduced(horizontalInset, 0), text, font, justification, colour);
}

// The dark recessed field of captions and meters.
inline void paintDarkField(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    if (bounds.isEmpty()) return;
    g.setColour(juce::Colour(0xff444444));
    g.fillRect(bounds);
    ava::ui_svg::paintControlRelief(g, bounds, true);
}

// Paints the recessed face of an editable value and its text.
inline void paintReadout(juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& text,
                         const juce::Font& font, juce::Justification justification,
                         int horizontalInset = 0, bool enabled = true, float hover = 0.0f)
{
    if (bounds.isEmpty()) return;
    juce::Rectangle<int> field;
    const auto colour = paintInternalControl(g, bounds, enabled, false, false, hover >= 0.5f, true, false, &field);
    paintFaceText(g, field.reduced(horizontalInset, 0), text, font, justification, colour);
}

// The white face behind the text editor of a value.
inline void paintReadoutEditing(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    paintInternalControl(g, bounds, true, true);
}

// The recessed track of a zoom slider. Its relief is painted last, over the parts on it.
class ZoomTrack final
{
public:
    ZoomTrack(juce::Graphics& graphics, juce::Rectangle<int> area) : g(graphics), bounds(area)
    {
        g.setColour(juce::Colour(0xff222222));
        g.fillRect(bounds);
    }
    ~ZoomTrack() { ava::ui_svg::paintControlRelief(g, bounds, true); }

    void paintRange(juce::Rectangle<int> area) const { paintInternalControl(g, area, true); }
    void paintGrip(juce::Rectangle<int> area, bool enabled = true) const
    {
        if (!enabled) { paintInternalControl(g, area, false); return; }
        ava::ui_svg::fill(g, ava::ui_svg::Element::controlButton, area.toFloat(),
                          juce::Colours::white, ava::ui_svg::ColourSource::selected);
        ava::ui_svg::paintControlRelief(g, area, false);
    }

private:
    juce::Graphics& g;
    const juce::Rectangle<int> bounds;
    JUCE_DECLARE_NON_COPYABLE(ZoomTrack)
};
}
