#include <list>
#include <tuple>
#include "UiPaintCache.h"
#include "UppercaseText.h"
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

namespace
{
bool scrollTextField(juce::Component& owner, juce::Point<int> point,
                     const juce::MouseWheelDetails& wheel, bool helpOnly, bool fine)
{
    auto* state = ava::manual_text::stateFor(owner);
    if (state == nullptr) return false;
    for (auto& field : state->fields)
    {
        if (field.maximum <= 0 || !field.bounds.contains(point) || (helpOnly && !field.panOnly)) continue;
        const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        const double motion = RangeIndicator::wheelDragPixels(-delta, owner) * (fine ? 0.1 : 1.0);
        const auto next = juce::jlimit(0.0, double(field.maximum), field.offset + motion);
        if (!juce::approximatelyEqual(next, field.offset))
        {
            field.offset = next;
            owner.repaint(field.bounds);
        }
        return true;
    }
    return false;
}

bool scrollChildText(juce::Component& owner, juce::Point<int> point,
                     const juce::MouseWheelDetails& wheel, bool helpOnly, bool fine)
{
    // Passive and disabled readouts may paint their text but leave hit-testing
    // to a parent. Search the visible child at this point before that parent.
    for (int index = owner.getNumChildComponents(); --index >= 0;)
    {
        auto* child = owner.getChildComponent(index);
        if (child == nullptr || !child->isShowing() || ava::manual_text::isPresentationTarget(child)) continue;
        const auto local = child->getLocalPoint(&owner, point);
        if (child->getLocalBounds().contains(local)
            && scrollChildText(*child, local, wheel, helpOnly, fine)) return true;
    }
    return scrollTextField(owner, point, wheel, helpOnly, fine);
}
}

// Invoked by the JUCE wheel dispatch before controls or their mouse listeners
// see the event. Unlike a hit-test overlay this leaves click/drag routing intact.
namespace juce
{
bool avaHandleTextWheel(Component&, Point<float>, const MouseWheelDetails&);

bool avaHandleTextWheel(Component& target, Point<float> position, const MouseWheelDetails& wheel)
{
    if (target.isCurrentlyBlockedByAnotherModalComponent()) return false;
    const auto mods = ModifierKeys::getCurrentModifiersRealtime();
    const bool helpOnly = target.getComponentID() == ava::manual_text::helpShieldId;
    const auto point = position.roundToInt();
    auto* editor = dynamic_cast<TextEditor*>(&target);
    if (editor == nullptr) editor = target.findParentComponentOfClass<TextEditor>();
    if (editor != nullptr && editor->hasKeyboardFocus(true))
        return scrollTextField(*editor, editor->getLocalPoint(&target, point), wheel, false, mods.isShiftDown());
    if (!helpOnly && scrollChildText(target, point, wheel, false, mods.isShiftDown())) return true;
    for (auto* owner = target.getParentComponent(); owner != nullptr; owner = owner->getParentComponent())
    {
        const auto local = owner->getLocalPoint(&target, point);
        if (!owner->getLocalBounds().contains(local)) return false;
        if (scrollTextField(*owner, local, wheel, helpOnly, mods.isShiftDown())) return true;
    }
    return false;
}
}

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
        return result;
    }();
    return metrics;
}

UiTextLine makeUiTextLine(const juce::Font& font, const juce::String& text,
                          juce::Rectangle<float> area, juce::Justification alignment,
                          float capCentreY, bool curtailed)
{
    juce::GlyphArrangement glyphs;
    if (curtailed)
        glyphs.addCurtailedLineOfText(font, text, 0.0f, 0.0f, area.getWidth(), false);
    else
        glyphs.addLineOfText(font, text, 0.0f, 0.0f);
    UiTextLine line;
    if (glyphs.getNumGlyphs() == 0) return line;
    const auto advance = glyphs.getBoundingBox(0, -1, true);
    glyphs.createPath(line.ink);
    float x = area.getCentreX() - advance.getCentreX();
    if (alignment.testFlags(juce::Justification::left)) x = area.getX() - advance.getX();
    if (alignment.testFlags(juce::Justification::right)) x = area.getRight() - advance.getRight();
    line.transform = juce::AffineTransform::translation(x, capCentreY - getUiTextVerticalMetrics().capCentreY);
    return line;
}

juce::Rectangle<int> getUiEditingTextBand(const juce::Font& font, juce::Rectangle<int> face,
                                          juce::Rectangle<int> nativeLine, bool multiline, bool inlineEdit)
{
    juce::GlyphArrangement reference;
    reference.addLineOfText(font, "H", 0.0f, 0.0f);
    juce::Path ink;
    reference.createPath(ink);
    const auto inkHeight = juce::jmax(1, juce::roundToInt(ink.getBounds().getHeight()));
    const auto centre = multiline ? nativeLine.getCentreY()
        : face.getCentreY() + (inlineEdit ? ava::ui_svg::controlBevelDepth / 2 : 0);
    const auto height = juce::jmin(face.getHeight(), inkHeight + 3);
    return nativeLine.withY(centre - (height - 1) / 2).withHeight(height);
}

static bool drawCompactControlTextUncached(juce::Graphics& graphics, const juce::String& text,
                            juce::Rectangle<int> bounds, juce::Justification justification)
{
    if (bounds.isEmpty()) return false;
    if (text.isEmpty())
    {
        return false;
    }

    // All controls use the standard font, regardless of text length.
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(makeUiFont(), text.trim(), 0.0f, 0.0f);
    juce::Path ink;
    glyphs.createPath(ink);
    const auto shape = ink.getBounds();
    if (shape.isEmpty()) return false;

    const auto zone = bounds.toFloat().reduced(1.0f);
    if (zone.isEmpty()) return false;
    const auto metrics = getUiTextVerticalMetrics();
    const auto width = shape.getWidth();
    float x = zone.getCentreX() - width * 0.5f;
    if (justification.testFlags(juce::Justification::left)) x = zone.getX();
    if (justification.testFlags(juce::Justification::right)) x = zone.getRight() - width;
    // Baseline is tied to H, not to this string's bounding box.
    const auto y = zone.getCentreY() - metrics.capCentreY;

    const juce::Graphics::ScopedSaveState saved(graphics);
    graphics.reduceClipRegion(bounds);
    paintControlTextInk(graphics, ink, juce::AffineTransform::translation(x - shape.getX(), y));
    return false;
}

bool drawCompactControlText(juce::Graphics& graphics, const juce::String& source,
                            juce::Rectangle<int> bounds, juce::Justification justification,
                            std::optional<juce::Colour> cacheColour)
{
    const auto text = uppercaseText(source);
    if (ava::manual_text::needsCellPan(text.trim()))
        return drawScrollableText(graphics, text.trim(), bounds.reduced(1), makeUiFont(), justification, 0.0f, cacheColour);
    if (getTextPixelWidth(makeUiFont(), text.trim()) > bounds.reduced(1).getWidth())
        return drawScrollableText(graphics, text.trim(), bounds.reduced(1), makeUiFont(), justification, 0.0f, cacheColour);
    if (cacheColour && !text.isEmpty() && text.length() <= 256)
    {
        const auto size = ava::ui_paint_cache::physicalSize(graphics, bounds);
        if (size.usable())
        {
            using Key = std::tuple<juce::String, juce::uint32, int, int, int, ava::ui_paint_cache::Size::Key>;
            static ava::ui_paint_cache::Cache<Key> cache(4u * 1024u * 1024u, 512);
            const Key key { text, cacheColour->getARGB(), justification.getFlags(),
                            bounds.getWidth(), bounds.getHeight(), size.key() };
            const auto image = cache.get(key, size.bytes(), [&]
            {
                return ava::ui_paint_cache::render(size, bounds, [&](juce::Graphics& target, juce::Rectangle<int> local)
                {
                    target.setColour(*cacheColour);
                    drawCompactControlTextUncached(target, text, local, justification);
                });
            });
            if (image.isValid()) { ava::ui_paint_cache::draw(graphics, image, bounds, size); return false; }
        }
    }
    return drawCompactControlTextUncached(graphics, text, bounds, justification);
}

void drawMultilineStatusText(juce::Graphics& graphics, const juce::String& source,
                             juce::Rectangle<int> bounds)
{
    if (bounds.isEmpty()) return;
    const juce::Graphics::ScopedSaveState saved(graphics);
    if (!graphics.reduceClipRegion(bounds)) return;
    const auto lines = juce::StringArray::fromLines(source.trim());
    if (lines.isEmpty()) return;
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto top = bounds.getY() + bounds.getHeight() * i / lines.size();
        const auto bottom = bounds.getY() + bounds.getHeight() * (i + 1) / lines.size();
        drawScrollableText(graphics, lines[i].trim(),
            bounds.withY(top).withHeight(bottom - top), makeUiFont(),
            juce::Justification::centred, 0.0f);
    }
}

juce::String visibleControlCaption(const juce::String& source)
{
    return source.trim().replaceCharacter('\r', ' ');
}

bool drawSquareControlText(juce::Graphics& graphics, const juce::String& source,
                           juce::Rectangle<int> bounds, juce::Justification justification,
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
    const auto explicitBreakInsideWord = source.equalsIgnoreCase("DYNA\nMICS")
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
        scrolling = drawScrollableText(graphics, line, lineBounds,
                                    font, justification, 0.0f, cacheColour) || scrolling;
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

static bool drawScrollableTextUncached(juce::Graphics& graphics,
                     const juce::String& text,
                     const juce::Rectangle<int>& bounds,
                     const juce::Font& font,
                     const juce::Justification justification,
                     const float verticalOffset)
{
    if (text.isEmpty() || bounds.isEmpty())
        return false;

    const auto drawText = [&](const juce::String& value, juce::Rectangle<float> area,
                              juce::Justification alignment)
    {
        // JUCE's justifyGlyphs centres by the ink of the current string.
        // Щ, Й, digits and lowercase descenders then move the whole caption.
        // Align horizontally by advance width, and vertically to one fixed H
        // cap baseline for every rendered string, including clipped text.
        const auto line = makeUiTextLine(font, value, area, alignment,
                                         area.getCentreY() + verticalOffset, false);
        if (line.ink.isEmpty()) return;
        // The outer callback clips in unscaled face coordinates. A second
        // clip here would cut off the right edge of a horizontally fitted run.
        paintControlTextInk(graphics, line.ink, line.transform);
    };
    return ava::manual_text::draw(text, bounds, justification,
        [&](const juce::String& value) { return getTextPixelWidth(font, value); },
        [&](const juce::String& value, juce::Rectangle<float> area, juce::Justification alignment, juce::Rectangle<int> clipBounds)
        {
            const juce::Graphics::ScopedSaveState clip(graphics);
            if (!graphics.reduceClipRegion(clipBounds)) return;
            const auto width = getTextPixelWidth(font, value);
            if (float(width) > area.getWidth() && (value.length() == 1 || value.endsWithChar('*') || ava::manual_text::limitCellLines))
            {
                const auto scale = float(area.getWidth()) / float(width);
                graphics.addTransform(juce::AffineTransform::scale(scale, 1.0f).translated(float(area.getX()) * (1.0f - scale), 0.0f));
                drawText(value, area.withWidth(float(width)), alignment);
            }
            else drawText(value, area, alignment);
        });
}

bool drawScrollableText(juce::Graphics& graphics, const juce::String& source,
                     const juce::Rectangle<int>& bounds, const juce::Font& font,
                     juce::Justification justification,
                     float verticalOffset,
                     std::optional<juce::Colour> cacheColour)
{
    const auto text = uppercaseText(source);
    // Cache only captions that fit their field. Overflow uses the live offset.
    if (!ava::manual_text::needsCellPan(text) && cacheColour && !text.isEmpty() && text.length() <= 256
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
                    drawScrollableTextUncached(target, text, local, font, justification, verticalOffset);
                });
            });
            if (image.isValid()) { ava::ui_paint_cache::draw(graphics, image, bounds, size); return false; }
        }
    }
    return drawScrollableTextUncached(graphics, text, bounds, font, justification,
                                   verticalOffset);
}

void drawSearchDisplayText(juce::Graphics& graphics, const juce::String& text,
                           juce::Rectangle<int> bounds, const juce::Font& font)
{
    // SEARCH's editable text is authoritative: same band, cap baseline,
    // line-outline renderer, relief, and clipping for every display state.
    const auto face = bounds.reduced(ava::ui_svg::controlBevelDepth);
    if (face.isEmpty() || text.isEmpty()) return;
    const auto band = getUiEditingTextBand(font, bounds, bounds, false, false);
    const auto verticalOffset = float(band.getCentreY()) - 0.5f - face.toFloat().getCentreY();
    const juce::Graphics::ScopedSaveState clip(graphics);
    if (!graphics.reduceClipRegion(face)) return;
    graphics.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    drawScrollableText(graphics, text, face, font, juce::Justification::centred, verticalOffset);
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

void drawEmbeddedButtonText(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                            juce::Colour colour)
{
    g.setColour(colour);
    drawScrollableText(g, text.trim(), bounds, makeUiFont(),
                           juce::Justification::centred,
                           0.0f, colour);
}
