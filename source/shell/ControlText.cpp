#include <list>
#include <tuple>
#include "UiPaintCache.h"
#include "Style.h"
#include "UiFrameClock.h"
#include <BinaryData.h>
#include "Editor.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "ValueEditor.h"

#include <algorithm>
#include <cmath>
#include <limits>

UiTextVerticalMetrics getUiTextVerticalMetrics()
{
    // One fixed cap-height reference, measured with the exact UI font.
    // Per-caption bounds never participate in the vertical position or fit.
    static const auto metrics = []
    {
        const auto font = makeUiFont();
        const auto outlineFor = [&font](const juce::String& text)
        {
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText(font, text, 0.0f, 0.0f);
            juce::Path outline;
            glyphs.createPath(outline);
            return outline.getBounds();
        };
        const auto cap = outlineFor("H");
        UiTextVerticalMetrics result;
        result.capCentreY = cap.getCentreY();
        result.capHeight = juce::jmax(1.0f, cap.getHeight());
        return result;
    }();
    return metrics;
}

// There is no ExtraBold font asset in the plugin. Embolden the existing
// Iosevka Charon Mono Bold outlines only for embedded/internal controls.
// Stroke width is measured in final UI pixels; glyph metrics and placement stay
// identical to Bold, including for the small routing compensation C button.
void paintInternalControlTextInk(juce::Graphics& graphics, const juce::Path& ink,
                                 const juce::AffineTransform& transform, float glyphScale)
{
    constexpr float extraStrokePixels = 0.60f;
    juce::Path widenedInk;
    juce::PathStrokeType(extraStrokePixels / juce::jmax(0.01f, glyphScale),
                         juce::PathStrokeType::curved,
                         juce::PathStrokeType::rounded).createStrokedPath(widenedInk, ink);
    widenedInk.addPath(ink);
    paintControlTextInk(graphics, widenedInk, transform);
}

void applyInternalControlLetterSpacing(juce::GlyphArrangement& glyphs, float glyphScale)
{
    // Each glyph is eventually scaled to fit the internal button. Compensate
    // for that scale so neighbouring glyph origins are separated by exactly
    // one additional logical pixel in the final rendered label.
    if (glyphScale <= 0.0f) return;
    const auto offsetPerGlyph = internalControlLetterSpacing / glyphScale;
    for (int i = 1; i < glyphs.getNumGlyphs(); ++i)
        glyphs.getGlyph(i).moveBy(float(i) * offsetPerGlyph, 0.0f);
}

static bool drawCompactControlTextUncached(juce::Graphics& graphics, const juce::String& text,
                            juce::Rectangle<int> bounds, juce::Justification justification,
                            float fixedFontHeight)
{
    if (bounds.isEmpty()) return false;
    if (text.isEmpty())
    {
        return false;
    }

    // Compact controls use a fixed font height chosen by their owner.
    // Text length or available area must never change glyph size.
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(makeUiFont(), text.trim(), 0.0f, 0.0f);
    juce::Path ink;
    glyphs.createPath(ink);
    const auto shape = ink.getBounds();
    if (shape.isEmpty()) return false;

    const auto zone = bounds.toFloat().reduced(1.0f);
    if (zone.isEmpty()) return false;
    const auto metrics = getUiTextVerticalMetrics();
    const auto scale = juce::jmax(1.0f, fixedFontHeight) / uiFontSize;
    // Fixed 21px for MODULES / CAT, 22px elsewhere. No auto-fitting.
    const auto width = shape.getWidth() * scale;
    float x = zone.getCentreX() - width * 0.5f;
    if (justification.testFlags(juce::Justification::left)) x = zone.getX();
    if (justification.testFlags(juce::Justification::right)) x = zone.getRight() - width;
    // Baseline is tied to H, not to this string's bounding box.
    const auto y = zone.getCentreY() - metrics.capCentreY * scale;

    const juce::Graphics::ScopedSaveState saved(graphics);
    graphics.reduceClipRegion(bounds);
    paintControlTextInk(graphics, ink, juce::AffineTransform::scale(scale)
        .translated(x - shape.getX() * scale, y));
    return false;
}

bool drawCompactControlText(juce::Graphics& graphics, const juce::String& text,
                            juce::Rectangle<int> bounds, juce::Justification justification,
                            float fixedFontHeight, std::optional<juce::Colour> cacheColour)
{
    if (cacheColour && !text.isEmpty() && text.length() <= 256)
    {
        const auto size = ava::ui_paint_cache::physicalSize(graphics, bounds);
        if (size.usable())
        {
            using Key = std::tuple<juce::String, juce::uint32, int, float, int, int, ava::ui_paint_cache::Size::Key>;
            static ava::ui_paint_cache::Cache<Key> cache(4u * 1024u * 1024u, 512);
            const Key key { text, cacheColour->getARGB(), justification.getFlags(), fixedFontHeight,
                            bounds.getWidth(), bounds.getHeight(), size.key() };
            const auto image = cache.get(key, size.bytes(), [&]
            {
                return ava::ui_paint_cache::render(size, bounds, [&](juce::Graphics& target, juce::Rectangle<int> local)
                {
                    target.setColour(*cacheColour);
                    drawCompactControlTextUncached(target, text, local, justification, fixedFontHeight);
                });
            });
            if (image.isValid()) { ava::ui_paint_cache::draw(graphics, image, bounds, size); return false; }
        }
    }
    return drawCompactControlTextUncached(graphics, text, bounds, justification, fixedFontHeight);
}

void drawMultilineStatusText(juce::Graphics& graphics, const juce::String& source,
                             juce::Rectangle<int> bounds)
{
    if (bounds.isEmpty()) return;
    const juce::Graphics::ScopedSaveState saved(graphics);
    if (!graphics.reduceClipRegion(bounds)) return;

    const auto lines = juce::StringArray::fromLines(source.trim());
    if (lines.isEmpty()) return;

    const auto font = makeUiFont();
    const auto metrics = getUiTextVerticalMetrics();
    const auto textLineHeight = float(bounds.getHeight()) / float(lines.size());
    for (int index = 0; index < lines.size(); ++index)
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, lines[index].trim(), 0.0f, 0.0f);
        juce::Path ink;
        glyphs.createPath(ink);
        const auto shape = ink.getBounds();
        if (shape.isEmpty()) continue;

        const auto maxWidth = juce::jmax(1.0f, float(bounds.getWidth()) - 4.0f);
        const auto maxHeight = juce::jmax(1.0f, textLineHeight - 2.0f);
        const auto scale = juce::jmin(1.0f,
            juce::jmin(maxWidth / shape.getWidth(),
                       maxHeight / metrics.capHeight));
        const auto x = float(bounds.getCentreX()) - shape.getWidth() * scale * 0.5f;
        const auto y = float(bounds.getY()) + (float(index) + 0.5f) * textLineHeight
            - metrics.capCentreY * scale;
        paintControlTextInk(graphics, ink, juce::AffineTransform::scale(scale)
            .translated(x - shape.getX() * scale, y));
    }
}

juce::String visibleControlCaption(const juce::String& source)
{
    auto text = source.trim().replaceCharacter('\r', ' ');
    if (source.containsChar('\n')) return text;
    bool containsLetters = false;
    for (const auto character : text)
        containsLetters = containsLetters || juce::CharacterFunctions::isLetter(character);
    if (containsLetters && text.indexOfChar('-') > 0)
        for (int index = 1; index < text.length(); ++index)
            if (text[index] == '-')
            {
                const auto numericSign = index + 1 < text.length()
                    && (juce::CharacterFunctions::isDigit(text[index + 1]) || text[index + 1] == '.')
                    && (juce::CharacterFunctions::isWhitespace(text[index - 1]) || text[index - 1] == '-');
                if (!numericSign) text = text.replaceSection(index, 1, " ");
            }
    return text;
}

double MarqueeClock::elapsedSeconds(const juce::String& text)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (text != lastText)
    {
        lastText = text;
        startedAtMs = now;
    }
    return (now - startedAtMs) * 0.001;
}

bool drawSquareControlText(juce::Graphics& graphics, const juce::String& source,
                           juce::Rectangle<int> bounds, juce::Justification justification, double elapsedSeconds,
                           bool hyphenateTwoLineCaption, std::optional<juce::Colour> cacheColour)
{
    if (bounds.isEmpty()) return false;
    const juce::Graphics::ScopedSaveState saved(graphics);
    if (!graphics.reduceClipRegion(bounds)) return false;
    const auto font = makeUiFont();
    const auto explicitLines = source.containsChar('\n');
    // Explicit line breaks usually separate whole words (IN / GAIN,
    // MAKE / SIDE LR). Only these intentionally split a single word.
    // This is presentation-only: stored titles and parameter IDs stay intact.
    const auto explicitBreakInsideWord = source.equalsIgnoreCase("COMPEN\nSATION")
        || source.equalsIgnoreCase("DYNA\nMICS")
        || source.equalsIgnoreCase("OVER\nSAMPLE")
        || source.equalsIgnoreCase("HARM\nONICS");
    auto text = visibleControlCaption(source);
    if (!explicitLines)
    {
        const auto words = juce::StringArray::fromTokens(text, " \t", "");
        if (words.size() > 1)
        {
            auto bestWidth = std::numeric_limits<int>::max();
            auto bestSplit = 1;
            for (int split = 1; split < words.size(); ++split)
            {
                const auto width = juce::jmax(getTextPixelWidth(font, words.joinIntoString(" ", 0, split)),
                    getTextPixelWidth(font, words.joinIntoString(" ", split, words.size() - split)));
                if (width < bestWidth)
                {
                    bestWidth = width;
                    bestSplit = split;
                }
            }
            text = words.joinIntoString(" ", 0, bestSplit) + "\n"
                + words.joinIntoString(" ", bestSplit, words.size() - bestSplit);
        }
    }
    const auto lines = juce::StringArray::fromLines(text);
    if (lines.isEmpty()) return false;
    const auto count = juce::jmin(2, lines.size(), bounds.getHeight());
    const auto lineHeight = juce::jlimit(1, bounds.getHeight() / count, juce::roundToInt(font.getHeight()));
    graphics.setFont(font);
    auto y = bounds.getCentreY() - count * lineHeight / 2;
    bool scrolling = false;
    for (int index = 0; index < count; ++index)
    {
        auto line = lines[index];
        // Hyphenate only when the break is inside a word, never between words.
        // Automatic wrapping above splits at spaces, so it needs no hyphen.
        if (hyphenateTwoLineCaption && explicitBreakInsideWord
            && count == 2 && lines.size() == 2 && index == 0)
        {
            line = line.trimEnd();
            if (line.isNotEmpty() && !line.endsWithChar('-'))
                line += "-";
        }
        auto lineBounds = bounds.withY(y).withHeight(lineHeight);
        // visibleControlCaption trims whitespace. Honour an explicit trailing
        // space in a two-line caption as blank advance after the last digit
        // (EQL FILTERS), rather than relying on a trailing-space glyph.
        // Centring in this narrower zone reserves that space on the right
        // without shifting the first line or changing the font/arrow.
        if (explicitLines && count == 2 && index == count - 1 && source.endsWithChar(' '))
        {
            const auto spaceWidth = juce::jmax(1, getTextPixelWidth(font, "0 0")
                                                  - getTextPixelWidth(font, "00"));
            lineBounds = lineBounds.withTrimmedRight(juce::jmin(spaceWidth, lineBounds.getWidth() - 1));
        }
        scrolling = drawLoopingText(graphics, line, lineBounds,
                                    font, justification, elapsedSeconds, 0.0f, false, true, cacheColour) || scrolling;
        y += lineHeight;
    }
    return scrolling;
}

juce::Typeface::Ptr getUiTypeface()
{
#if JUCE_TARGET_HAS_BINARY_DATA
    static const auto typeface = juce::Typeface::createSystemTypefaceFor(BinaryData::IosevkaCharonMonoBold_ttf,
                                                                         BinaryData::IosevkaCharonMonoBold_ttfSize);
    return typeface;
#else
    return {};
#endif
}

juce::FontOptions makeUiFontOptions()
{
#if JUCE_TARGET_HAS_BINARY_DATA
    if (auto typeface = getUiTypeface())
        return juce::FontOptions(typeface).withHeight(uiFontSize);
#endif

    return juce::FontOptions("Iosevka Charon Mono", "Bold", uiFontSize);
}

juce::Font makeUiFont()
{
    return juce::Font(makeUiFontOptions());
}

int getTextPixelWidth(const juce::Font& font, const juce::String& text)
{
    struct Measurement { juce::Font font; juce::String text; int width; };
    // Measuring also shapes the text. Share stable measurements across controls
    // while keeping numeric edits and arbitrary labels bounded per UI thread.
    static thread_local std::list<Measurement> measurements;
    static thread_local size_t characters = 0;
    const auto found = std::find_if(measurements.begin(), measurements.end(), [&font, &text](const auto& item) {
        return item.text == text && item.font == font;
    });
    if (found != measurements.end()) {
        const auto width = found->width;
        measurements.splice(measurements.end(), measurements, found);
        return width;
    }
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, text, 0.0f, 0.0f);
    const auto width = static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()));
    const auto length = size_t(text.length());
    if (length <= 4096) {
        while (!measurements.empty() && (measurements.size() >= 512 || characters + length > 65536)) {
            characters -= size_t(measurements.front().text.length());
            measurements.pop_front();
        }
        measurements.push_back({font, text, width});
        characters += length;
    }
    return width;
}

static float marqueeOffset(double elapsedSeconds, double pixelsPerSecond, double zoneWidth, double period)
{
    const auto distance = elapsedSeconds * pixelsPerSecond - zoneWidth * 0.25;
    // The first pass enters from the quarter mark. Later passes use the
    // regular period so the gap between repetitions stays continuous.
    return float(distance < 0.0 ? distance : std::fmod(distance, period));
}

static bool drawLoopingTextUncached(juce::Graphics& graphics,
                     const juce::String& text,
                     const juce::Rectangle<int>& bounds,
                     const juce::Font& font,
                     const juce::Justification justification,
                     const double elapsedSeconds,
                     const float verticalOffset,
                     const bool startAtBeginning,
                     const bool withRelief)
{
    if (text.isEmpty() || bounds.isEmpty())
        return false;

    const auto drawText = [&](const juce::String& value, juce::Rectangle<float> area,
                              juce::Justification alignment)
    {
        // JUCE's justifyGlyphs centres by the ink of the current string.
        // Щ, Й, digits and lowercase descenders then move the whole caption.
        // Align horizontally by advance width, and vertically to one fixed H
        // cap baseline for every rendered string, including marquee copies.
        juce::GlyphArrangement glyphs;
        glyphs.addCurtailedLineOfText(font, value, 0.0f, 0.0f, area.getWidth(), false);
        if (glyphs.getNumGlyphs() == 0) return;
        const auto advance = glyphs.getBoundingBox(0, -1, true);
        juce::Path outlines;
        glyphs.createPath(outlines);
        const auto metrics = getUiTextVerticalMetrics();
        float x = area.getCentreX() - advance.getCentreX();
        if (alignment.testFlags(juce::Justification::left)) x = area.getX() - advance.getX();
        if (alignment.testFlags(juce::Justification::right)) x = area.getRight() - advance.getRight();
        const auto y = area.getCentreY() - metrics.capCentreY + verticalOffset;
        const auto transform = juce::AffineTransform::translation(x, y);
        if (withRelief)
        {
            const juce::Graphics::ScopedSaveState clip(graphics);
            graphics.reduceClipRegion(bounds);
            paintControlTextInk(graphics, outlines, transform);
        }
        else
            graphics.fillPath(outlines, transform);
    };
    const auto textWidth = static_cast<float>(getTextPixelWidth(font, text));

    if (textWidth <= static_cast<float>(bounds.getWidth()))
    {
        drawText(text, bounds.toFloat(), justification);
        return false;
    }

    constexpr auto pixelsPerSecond = 32.0f;
    const auto loopText = text + " :: ";
    const auto loopWidth = static_cast<float>(getTextPixelWidth(font, loopText));
    const auto offset = startAtBeginning
        ? float(std::fmod(juce::jmax(0.0, elapsedSeconds) * pixelsPerSecond, double(loopWidth)))
        : marqueeOffset(elapsedSeconds, pixelsPerSecond, bounds.getWidth(), loopWidth);
    const auto textY = static_cast<float>(bounds.getY());
    const auto textHeight = static_cast<float>(bounds.getHeight());
    const auto firstX = static_cast<float>(bounds.getX()) - offset;

    graphics.saveState();
    graphics.reduceClipRegion(bounds);
    drawText(loopText, {firstX, textY, loopWidth + 1.0f, textHeight}, juce::Justification::centredLeft);
    drawText(loopText, {firstX + loopWidth, textY, loopWidth + 1.0f, textHeight}, juce::Justification::centredLeft);
    graphics.restoreState();
    return true;
}

bool drawLoopingText(juce::Graphics& graphics, const juce::String& text,
                     const juce::Rectangle<int>& bounds, const juce::Font& font,
                     juce::Justification justification, double elapsedSeconds,
                     float verticalOffset, bool startAtBeginning, bool withRelief,
                     std::optional<juce::Colour> cacheColour)
{
    // Only cache static captions using the immutable UI typeface. The
    // animated marquee retains the exact original fractional positioning.
    if (cacheColour && withRelief && !text.isEmpty() && text.length() <= 256
        && font == makeUiFont() && getTextPixelWidth(font, text) <= bounds.getWidth())
    {
        const auto size = ava::ui_paint_cache::physicalSize(graphics, bounds);
        if (size.usable())
        {
            using Key = std::tuple<juce::String, juce::uint32, int, float, int, int, ava::ui_paint_cache::Size::Key>;
            static ava::ui_paint_cache::Cache<Key> cache(8u * 1024u * 1024u, 1024);
            const Key key { text, cacheColour->getARGB(), justification.getFlags(), verticalOffset,
                            bounds.getWidth(), bounds.getHeight(), size.key() };
            const auto image = cache.get(key, size.bytes(), [&]
            {
                return ava::ui_paint_cache::render(size, bounds, [&](juce::Graphics& target, juce::Rectangle<int> local)
                {
                    target.setColour(*cacheColour);
                    drawLoopingTextUncached(target, text, local, font, justification,
                                            0.0, verticalOffset, startAtBeginning, withRelief);
                });
            });
            if (image.isValid()) { ava::ui_paint_cache::draw(graphics, image, bounds, size); return false; }
        }
    }
    return drawLoopingTextUncached(graphics, text, bounds, font, justification, elapsedSeconds,
                                   verticalOffset, startAtBeginning, withRelief);
}

void scheduleMarqueeRepaint(juce::Component& component, bool& pending)
{
    if (pending || ! component.isShowing())
        return;

    pending = true;
    ava::ui_frame::request(component, [safeComponent = juce::Component::SafePointer<juce::Component>(&component), &pending]
    {
        if (safeComponent == nullptr)
            return;

        pending = false;
        if (safeComponent->isShowing())
        {
            safeComponent->repaint();
        }
    });
}

double findNearestChoiceIndex(const double targetValue, const juce::StringArray& choices, const juce::String& enteredText)
{
    const auto trimmedText = enteredText.trim();

    for (int index = 0; index < choices.size(); ++index)
    {
        if (trimmedText.equalsIgnoreCase(choices[index].trim()))
            return static_cast<double>(index);
    }

    auto bestIndex = 0;
    auto bestDistance = std::numeric_limits<double>::max();

    for (int index = 0; index < choices.size(); ++index)
    {
        const auto distance = std::abs(parseNumericInput(choices[index]) - targetValue);

        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestIndex = index;
        }
    }

    return static_cast<double>(bestIndex);
}

static bool drawEmbeddedButtonTextUncached(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                            juce::Colour colour, double elapsedSeconds)
{
    if (bounds.isEmpty()) return false;
    g.setColour(colour);
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(makeUiFont(), text.trim(), 0.0f, 0.0f);
    const auto zone = bounds.reduced(1).toFloat();
    const auto metrics = getUiTextVerticalMetrics();
    const auto scale = juce::jmax(0.0f, zone.getHeight() - 3.0f) / metrics.capHeight;
    if (scale <= 0.0f) return false;
    applyInternalControlLetterSpacing(glyphs, scale);
    juce::Path ink;
    glyphs.createPath(ink);
    const auto shape = ink.getBounds();
    if (!shape.isEmpty())
    {
        const auto width = shape.getWidth() * scale;
        const auto overflow = width > zone.getWidth();
        const auto period = width + 8.0f;
        const auto offset = overflow ? marqueeOffset(elapsedSeconds, 24.0, zone.getWidth(), period) : 0.0f;
        const auto x = overflow ? zone.getX() - offset : zone.getCentreX() - width * 0.5f;
        const auto y = zone.getCentreY() - metrics.capCentreY * scale;
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(bounds.reduced(1));
        paintInternalControlTextInk(g, ink, juce::AffineTransform::scale(scale).translated(x - shape.getX() * scale, y), scale);
        if (overflow)
        {
            paintInternalControlTextInk(g, ink, juce::AffineTransform::scale(scale).translated(x + period - shape.getX() * scale, y), scale);
            return true;
        }
    }
    return false;
}


bool drawEmbeddedButtonText(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                            juce::Colour colour, double elapsedSeconds)
{
    if (bounds.isEmpty()) return false;
    g.setColour(colour);
    if (text.isEmpty()) return false;
    if (text.length() > 256) return drawEmbeddedButtonTextUncached(g, text, bounds, colour, elapsedSeconds);
    const auto size = ava::ui_paint_cache::physicalSize(g, bounds);
    if (size.usable())
    {
        using Key = std::tuple<juce::String, juce::uint32, int, int, ava::ui_paint_cache::Size::Key>;
        static ava::ui_paint_cache::Cache<Key> cache(8u * 1024u * 1024u, 1024);
        const Key key { text, colour.getARGB(), bounds.getWidth(), bounds.getHeight(), size.key() };
        const auto image = cache.get(key, size.bytes(), [&]
        {
            bool scrolling = false;
            auto rendered = ava::ui_paint_cache::render(size, bounds, [&](juce::Graphics& target, juce::Rectangle<int> local)
            {
                scrolling = drawEmbeddedButtonTextUncached(target, text, local, colour, 0.0);
            });
            // Do not freeze the marquee or change its fractional motion.
            return scrolling ? juce::Image{} : rendered;
        });
        if (image.isValid())
        {
            ava::ui_paint_cache::draw(g, image, bounds, size);
            return false;
        }
    }
    return drawEmbeddedButtonTextUncached(g, text, bounds, colour, elapsedSeconds);
}
