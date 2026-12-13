#include "UiSvg.h"
#include <BinaryData.h>

#include <array>
#include <optional>

namespace ava::ui_svg
{
namespace
{
struct ElementSpec
{
    const char* id;
    juce::Rectangle<float> artboardBounds;
    bool stroke = false;
    uint32_t paletteSwatch = 0;
};

constexpr int sheetWidth = 536;
constexpr int sheetHeight = 168;

const std::array specs {
    ElementSpec { "plugin-background",  {0, 0, sheetWidth, sheetHeight} },
    ElementSpec { "plugin-frame",       {1, 1, sheetWidth - 2, sheetHeight - 2}, true },
    ElementSpec { "search-field-fill",       {8, 8, 520, 22}, false, 0xffffffffu },
    ElementSpec { "search-results-frame", {9, 30, 518, 37}, true, 0xffffffffu },
    ElementSpec { "search-result-fill",      {18, 38, 500, 22}, false, 0xffffffffu },
    ElementSpec { "control-tile-fill", {8, 80, 80, 80}, false, 0xff444444u },
    ElementSpec { "control-caption-fill",       {11, 98, 74, 44}, false, 0xffbbbbbbu },
    ElementSpec { "control-frame",      {8.5f, 80.5f, 79, 79}, true, 0xffbbbbbbu },
    ElementSpec { "potentiometer-track",        {11, 89, 74, 1}, false, 0xffbbbbbbu },
    ElementSpec { "potentiometer-thumb",        {11, 83, 13, 13}, false, 0xffbbbbbbu },
    ElementSpec { "inner-button-fill",     {11, 144, 36, 13}, false, 0xffbbbbbbu },
    ElementSpec { "inner-indicator-fill",  {49, 144, 36, 13}, false, 0xffbbbbbbu },
    ElementSpec { "routing-petal", {288, 80, 80, 8} },
    ElementSpec { "routing-container-frame", {384.5f, 80.5f, 79, 55}, true },
    ElementSpec { "row-separator", {480, 80, 2, 80} },
};
constexpr auto elementCount = static_cast<size_t>(Element::count);
static_assert(std::tuple_size_v<decltype(specs)> == elementCount);

struct Shape
{
    juce::Path path;
    std::optional<juce::Colour> colour, strokeColour;
    bool rectangle = true;
};

// Keep the artwork's ancestors so SVG group transforms are applied before
// comparing its coordinates with the tile's position on the artboard.
std::unique_ptr<juce::XmlElement> isolate(const juce::XmlElement& parent, const char* id)
{
    if (parent.getStringAttribute("id") == id)
        return std::make_unique<juce::XmlElement>(parent);

    for (auto* child : parent.getChildIterator())
        if (auto artwork = isolate(*child, id))
        {
            auto branch = std::make_unique<juce::XmlElement>(parent);
            branch->deleteAllChildElements();
            branch->addChildElement(artwork.release());
            return branch;
        }
    return {};
}

Shape readArtwork(const juce::XmlElement& sheet, const ElementSpec& spec)
{
    Shape result;
    auto document = isolate(sheet, spec.id);
    if (document == nullptr) return result;
    document->setAttribute("width", sheetWidth);
    document->setAttribute("height", sheetHeight);
    // Illustrator puts presentation values in CSS classes. JUCE must
    // see the original styles when it decodes the isolated artwork.
    for (auto* child : sheet.getChildIterator())
        if (child->hasTagName("defs") || child->hasTagName("style"))
            document->prependChildElement(new juce::XmlElement(*child));

    if (const auto drawable = juce::Drawable::createFromSVGString(document->toString()))
        for (int index = 0; index < drawable->getNumChildren(); ++index)
            if (const auto* path = dynamic_cast<const juce::DrawablePath*>(&drawable->getChild(index)))
            {
                result.path.addPath(path->getPath(), path->getDrawableTransform());
                const auto& stroke = path->getStrokeFill();
                if (!result.strokeColour && path->getStrokeType().getStrokeThickness() > 0.0f
                    && stroke.isColour() && !stroke.colour.isTransparent())
                    result.strokeColour = stroke.colour;
                const auto& fill = spec.stroke ? stroke : path->getFill();
                if (!result.colour && fill.isColour() && !fill.colour.isTransparent()
                    && fill.colour.getARGB() != spec.paletteSwatch)
                    result.colour = fill.colour;
            }
    return result;
}

const juce::XmlElement* getSheet()
{
    static const auto svg = juce::parseXML(juce::String::fromUTF8(BinaryData::ui_svg, BinaryData::ui_svgSize));
    return svg.get();
}

const Shape& getShape(Element element)
{
    static const auto shapes = []
    {
        const auto* svg = getSheet();
        std::array<Shape, elementCount> result;
        juce::Path rectangle;
        rectangle.addRectangle(0.0f, 0.0f, 1.0f, 1.0f);

        for (size_t index = 0; index < result.size(); ++index)
        {
            auto& shape = result[index];
            const auto& spec = specs[index];
            if (svg != nullptr) shape = readArtwork(*svg, spec);
            if (shape.path.isEmpty()) shape.path = rectangle;
            else
            {
                const auto bounds = spec.artboardBounds;
                shape.path.applyTransform(juce::AffineTransform::translation(-bounds.getX(), -bounds.getY())
                    .scaled(1.0f / bounds.getWidth(), 1.0f / bounds.getHeight()));
            }
            shape.rectangle = shape.path == rectangle;
        }
        return result;
    }();
    return shapes[static_cast<size_t>(element)];
}

juce::AffineTransform toBounds(juce::Rectangle<float> bounds)
{
    return juce::AffineTransform::scale(bounds.getWidth(), bounds.getHeight())
        .translated(bounds.getX(), bounds.getY());
}
}

juce::Colour paletteColour(Palette colour)
{
    struct Swatch { const char* id; juce::uint32 fallback; };
    static constexpr std::array swatches {
        Swatch{"palette-unit-accent", 0xffff9999}, Swatch{"palette-instance-accent", 0xff99ccff},
        Swatch{"palette-catalog-accent", 0xffcc99ff}, Swatch{"palette-active-modules-accent", 0xffcc99ff},
        Swatch{"palette-module-cycle-1", 0xffffcc99}, Swatch{"palette-module-cycle-2", 0xffffff99},
        Swatch{"palette-module-cycle-3", 0xffccff99}, Swatch{"palette-module-cycle-4", 0xff99ffcc},
        Swatch{"palette-module-cycle-5", 0xff9999ff}, Swatch{"palette-module-cycle-6", 0xffff99cc},
        Swatch{"palette-disabled-control", 0xff888888}, Swatch{"palette-routing-signal-line", 0xffffffff},
        Swatch{"palette-hover-fill", 0xff666666}, Swatch{"palette-pressed-fill", 0xffffffff},
        Swatch{"palette-selected-fill", 0xffffffff}, Swatch{"palette-normal-text", 0xff222222},
        Swatch{"palette-hover-text", 0xffffffff},
        Swatch{"palette-search-target-flash", 0xffffffff}
    };
    static_assert(swatches.size() == static_cast<size_t>(Palette::count));
    static const auto colours = []
    {
        std::array<juce::Colour, swatches.size()> result;
        const auto* svg = getSheet();
        for (size_t index = 0; index < swatches.size(); ++index)
        {
            const auto& swatch = swatches[index];
            const auto fallback = juce::Colour(swatch.fallback);
            result[index] = svg != nullptr ? readArtwork(*svg, ElementSpec{swatch.id, {}}).colour.value_or(fallback)
                                           : fallback;
        }
        return result;
    }();
    return colours[static_cast<size_t>(colour)];
}

juce::Colour colourFor(Element element, juce::Colour fallback, ColourSource source)
{
    switch (source)
    {
    case ColourSource::hover: return paletteColour(Palette::hoverFill);
    case ColourSource::pressed: return paletteColour(Palette::pressedFill);
    case ColourSource::selected: return paletteColour(Palette::selectedFill);
    case ColourSource::artwork: return getShape(element).colour.value_or(fallback);
    case ColourSource::state: return fallback;
    }
    return fallback;
}

juce::Colour strokeColourFor(Element element, juce::Colour fallback)
{
    return getShape(element).strokeColour.value_or(fallback);
}

juce::Path outline(Element element, juce::Rectangle<float> bounds, float fixedHorizontalEnds)
{
    juce::Path result;
    if (bounds.isEmpty()) return result;
    const auto& path = getShape(element).path;
    if (fixedHorizontalEnds <= 0.0f)
    {
        result.addPath(path, toBounds(bounds));
        return result;
    }

    // Keep the bevels at both ends of a routing petal the same width.
    const auto referenceWidth = specs[static_cast<size_t>(element)].artboardBounds.getWidth();
    const auto sourceInset = fixedHorizontalEnds / referenceWidth;
    const auto inset = juce::jmin(fixedHorizontalEnds, bounds.getWidth() / 2.0f);
    const auto convert = [&](float x, float y)
    {
        const auto scaledX = x <= sourceInset ? juce::jmap(x, 0.0f, sourceInset, 0.0f, inset)
            : x >= 1.0f - sourceInset ? juce::jmap(x, 1.0f - sourceInset, 1.0f, bounds.getWidth() - inset, bounds.getWidth())
            : juce::jmap(x, sourceInset, 1.0f - sourceInset, inset, bounds.getWidth() - inset);
        return juce::Point<float>(bounds.getX() + scaledX, bounds.getY() + y * bounds.getHeight());
    };
    for (juce::Path::Iterator item(path); item.next();)
    {
        using Iterator = juce::Path::Iterator;
        switch (item.elementType)
        {
        case Iterator::startNewSubPath: result.startNewSubPath(convert(item.x1, item.y1)); break;
        case Iterator::lineTo: result.lineTo(convert(item.x1, item.y1)); break;
        case Iterator::quadraticTo: result.quadraticTo(convert(item.x1, item.y1), convert(item.x2, item.y2)); break;
        case Iterator::cubicTo:
            result.cubicTo(convert(item.x1, item.y1), convert(item.x2, item.y2), convert(item.x3, item.y3));
            break;
        case Iterator::closePath: result.closeSubPath(); break;
        }
    }
    result.setUsingNonZeroWinding(path.isUsingNonZeroWinding());
    return result;
}

juce::Colour textColourFor(ColourSource source)
{
    return paletteColour(source == ColourSource::hover ? Palette::hoverText : Palette::text);
}

void fill(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
          juce::Colour colour, ColourSource source)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    graphics.setColour(colourFor(element, colour, source));
    if (shape.rectangle) graphics.fillRect(bounds);
    else graphics.fillPath(shape.path, toBounds(bounds));
}

void stroke(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
            juce::Colour colour, float thickness, ColourSource source)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    graphics.setColour(source == ColourSource::artwork && shape.colour
        ? shape.colour->withMultipliedAlpha(colour.getFloatAlpha()) : colour);
    graphics.strokePath(shape.path, juce::PathStrokeType(thickness), toBounds(bounds));
}
}
