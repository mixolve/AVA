#pragma once
#include <unordered_map>
#include "../../shell/UiFrameClock.h"
#include "../../shell/ManualText.h"

#include <cstddef>
#include <cmath>
#include "../../shell/UppercaseText.h"
#include <JuceHeader.h>
#include "ControlAppearance.h"
#include "FaceAppearance.h"

namespace ana::ui
{
inline constexpr float baseFontSize = 22.0f;
inline constexpr int controlHeight = 24;
inline constexpr int dragHandleSlotWidth = 30;
inline constexpr int resizeHandleThickness = 4;
inline constexpr int letterSpacing = 0;
inline constexpr int textPadding = 8;
inline constexpr int borderWidth = 1;

inline juce::Font makeFont()
{
#if JUCE_TARGET_HAS_BINARY_DATA
    static const auto typeface = juce::Typeface::createSystemTypefaceFor(
        BinaryData::IosevkaCharonMonoBold_ttf,
        static_cast<size_t>(BinaryData::IosevkaCharonMonoBold_ttfSize));
    if (typeface != nullptr)
        return juce::Font(juce::FontOptions(typeface).withHeight(baseFontSize))
            .withExtraKerningFactor(letterSpacing / baseFontSize);
#endif

    return juce::Font(juce::FontOptions("Iosevka Charon Mono", "Bold", baseFontSize))
        .withExtraKerningFactor(letterSpacing / baseFontSize);
}

inline int getTextPixelWidth(const juce::Font& font, const juce::String& text)
{
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, text, 0.0f, 0.0f);
    return static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()));
}

inline bool drawScrollableText(juce::Graphics& graphics,
                     const juce::String& source,
                     const juce::Rectangle<int>& bounds,
                     const juce::Font& font,
                     const juce::Justification justification = juce::Justification::centred)
{
    const auto& text = source;
    if (text.isEmpty() || bounds.isEmpty())
        return false;

    // ANA does not use the overflow marker of the other controls: its fields are
    // sized for their text, and a text that is still too wide is squeezed to fit.
    const juce::Graphics::ScopedSaveState textState(graphics);
    graphics.setFont(font);
    if (!graphics.reduceClipRegion(bounds)) return false;
    const auto width = getTextPixelWidth(font, text);
    if (width > bounds.getWidth() && width > 0)
    {
        const auto scale = float(bounds.getWidth()) / float(width);
        graphics.addTransform(juce::AffineTransform::scale(scale, 1.0f).translated(float(bounds.getX()) * (1.0f - scale), 0.0f));
        graphics.drawText(text, bounds.withWidth(width).toFloat(), justification, false);
    }
    else graphics.drawText(text, bounds.toFloat(), justification, false);
    return false;
}

inline int readoutVerticalOffset()
{
    // Distance from the centre of the digits to the centre of the text line,
    // where JUCE's inline editor places its text. One numeric reference for
    // every value, so opening the editor cannot move the baseline.
    static const auto offset = []
    {
        juce::GlyphArrangement reference;
        reference.addLineOfText(makeFont(), "0123456789", 0.0f, 0.0f);
        juce::Path outlines;
        reference.createPath(outlines);
        if (outlines.isEmpty()) return 0;
        return juce::roundToInt(reference.getBoundingBox(0, reference.getNumGlyphs(), false).getCentreY()
            - outlines.getBounds().getCentreY());
    }();
    return offset;
}

// A painted field places its text itself, while JUCE's inline text editor has
// its own (surprising) vertical placement rules. Lay the editor out, measure
// where it really draws the text line, then translate it until that line's
// centre lands where the painted text was drawn, so the text does not move when
// editing starts.
inline void alignInlineEditorText(juce::TextEditor& editor,
                                  const juce::Rectangle<int>& bounds,
                                  const int paintedTextCentreY)
{
    editor.setBounds(bounds);

    const juce::Range<int> range { 0, editor.getTotalNumChars() };

    if (range.isEmpty())
        return;

    const auto textBounds = editor.getTextBounds(range).getBounds();

    if (textBounds.isEmpty())
        return;

    editor.setBounds(bounds.translated(0, paintedTextCentreY - textBounds.getCentreY()));
}

inline int textControlWidth(const juce::String& text) noexcept
{
    // Layouts ask on every frame and shaping text is slow, so each text is
    // measured once. Only the message thread lays controls out.
    static std::unordered_map<juce::String, int> widths;
    if (const auto found = widths.find(text); found != widths.end()) return found->second;
    if (widths.size() >= 512) widths.clear(); // texts with numbers would pile up
    const auto width = borderWidth * 2 + textPadding * 2 + getTextPixelWidth(makeFont(), text);
    widths.emplace(text, width);
    return width;
}

inline int textControlWidth(const int characterCount) noexcept
{
    return textControlWidth(juce::String::repeatedString(
        "0", std::max(0, characterCount)));
}

static_assert(dragHandleSlotWidth == 30);

class FixedGap final
{
public:
    static constexpr int pixels() noexcept { return 8; }

    void removeFromLeft(juce::Rectangle<int>& bounds) const noexcept
    {
        bounds.removeFromLeft(std::min(pixels(), bounds.getWidth()));
    }

    void removeFromRight(juce::Rectangle<int>& bounds) const noexcept
    {
        bounds.removeFromRight(std::min(pixels(), bounds.getWidth()));
    }

    void removeFromTop(juce::Rectangle<int>& bounds) const noexcept
    {
        bounds.removeFromTop(std::min(pixels(), bounds.getHeight()));
    }

    void removeFromBottom(juce::Rectangle<int>& bounds) const noexcept
    {
        bounds.removeFromBottom(std::min(pixels(), bounds.getHeight()));
    }
};

inline constexpr FixedGap gap {};
static_assert(FixedGap::pixels() == 8);

class FixedGapRow final
{
public:
    explicit FixedGapRow(juce::Rectangle<int> bounds) noexcept : remainingBounds(bounds) {}

    juce::Rectangle<int> takeLeft(const int width) noexcept
    {
        if (width <= 0 || remainingBounds.getWidth() < width)
            return {};
        const auto bounds = remainingBounds.removeFromLeft(width);
        gap.removeFromLeft(remainingBounds);
        return bounds;
    }

    juce::Rectangle<int> remaining() const noexcept { return remainingBounds; }

private:
    juce::Rectangle<int> remainingBounds;
};

inline const auto white = juce::Colour(0xffffffff);
inline const auto light = juce::Colour(0xffbbbbbb);
inline const auto dark = juce::Colour(0xff444444);
inline const auto black = juce::Colour(0xff000000);
inline const auto background = juce::Colour(0xff222222);
inline const auto windowBackground = juce::Colour(0xff666666);

inline juce::Colour opacityShade(const float opacity) noexcept
{
    if (opacity <= 0.0f)
        return background;
    if (opacity < 0.5f)
        return dark;
    if (opacity < 0.8f)
        return light;
    return white;
}

}
