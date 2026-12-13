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
    juce::Rectangle<float> localBounds;
    bool stroke = false;
    uint32_t paletteSwatch = 0;
};

constexpr int sheetWidth = 536;
constexpr int sheetHeight = 348;

const std::array specs {
    ElementSpec { "plugin-background",  {0, 0, sheetWidth, sheetHeight} },
    ElementSpec { "plugin-frame",       {1, 1, sheetWidth - 2, sheetHeight - 2}, true },
    ElementSpec { "search-field",       {0, 0, 520, 22}, false, 0xffffffffu },
    ElementSpec { "search-panel",       {0, 22, 520, 38}, false, 0xff666666u },
    ElementSpec { "search-results-frame", {1, 22, 518, 37}, true, 0xffffffffu },
    ElementSpec { "search-result",      {10, 30, 500, 22}, false, 0xffffffffu },
    ElementSpec { "control-background", {0, 0, 80, 80}, false, 0xff444444u },
    ElementSpec { "control-body",       {3, 18, 74, 44}, false, 0xffbbbbbbu },
    ElementSpec { "control-frame",      {0.5f, 0.5f, 79, 79}, true, 0xffbbbbbbu },
    ElementSpec { "range-track",        {3, 9, 74, 1}, false, 0xffbbbbbbu },
    ElementSpec { "range-thumb",        {3, 3, 13, 13}, false, 0xffbbbbbbu },
    ElementSpec { "control-button",     {3, 64, 36, 13}, false, 0xffbbbbbbu },
    ElementSpec { "control-indicator",  {41, 64, 36, 13}, false, 0xffbbbbbbu }
};
constexpr auto elementCount = static_cast<size_t>(Element::count);
static_assert(std::tuple_size_v<decltype(specs)> == elementCount);

struct StateColours
{
    std::optional<juce::Colour> fill, text;
};

struct Shape
{
    juce::Path path;
    std::optional<juce::Colour> colour;
    StateColours hover, pressed;
    bool rectangle = true;

    const StateColours* coloursFor(ColourSource source) const noexcept
    {
        if (source == ColourSource::hover) return &hover;
        if (source == ColourSource::pressed) return &pressed;
        return nullptr;
    }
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
                const auto& fill = spec.stroke ? path->getStrokeFill() : path->getFill();
                if (!result.colour && fill.isColour() && !fill.colour.isTransparent()
                    && fill.colour.getARGB() != spec.paletteSwatch)
                    result.colour = fill.colour;
            }
    return result;
}

const Shape& getShape(Element element)
{
    static const auto shapes = []
    {
        const auto svg = juce::parseXML(juce::String::fromUTF8(BinaryData::ui_svg, BinaryData::ui_svgSize));
        std::array<Shape, elementCount> result;
        juce::Path rectangle;
        rectangle.addRectangle(0.0f, 0.0f, 1.0f, 1.0f);

        const auto readOrigin = [&](const char* id, juce::Point<float> inset, juce::Point<float> fallback)
        {
            if (svg == nullptr) return fallback;
            const auto guide = readArtwork(*svg, ElementSpec{id, {}, true});
            return guide.path.isEmpty() ? fallback : guide.path.getBounds().getPosition() - inset;
        };
        const auto tileOrigin = readOrigin("control-origin", {3.5f, 18.5f}, {8, 112});
        const auto searchOrigin = readOrigin("search-origin", {0.5f, 0.5f}, {8, 40});

        for (size_t index = 0; index < result.size(); ++index)
        {
            auto& shape = result[index];
            const auto& spec = specs[index];
            if (svg != nullptr)
            {
                shape = readArtwork(*svg, spec);
                const auto element = static_cast<Element>(index);
                if (element == Element::controlBody || element == Element::controlButton || element == Element::searchResult)
                {
                    const auto readState = [&](const juce::String& state)
                    {
                        const auto prefix = juce::String(spec.id) + "-" + state;
                        const auto fill = prefix + "-fill";
                        const auto text = prefix + "-text";
                        return StateColours {readArtwork(*svg, ElementSpec{fill.toRawUTF8(), {}}).colour,
                                             readArtwork(*svg, ElementSpec{text.toRawUTF8(), {}}).colour};
                    };
                    shape.hover = readState("hover");
                    shape.pressed = readState("pressed");
                }
            }
            if (shape.path.isEmpty()) shape.path = rectangle;
            else
            {
                auto sheetOffset = juce::Point<float>{};
                if (index >= static_cast<size_t>(Element::controlBackground)) sheetOffset = tileOrigin;
                else if (index >= static_cast<size_t>(Element::searchField)) sheetOffset = searchOrigin;
                const auto bounds = spec.localBounds + sheetOffset;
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

juce::Colour colourFor(Element element, juce::Colour fallback)
{
    return getShape(element).colour.value_or(fallback);
}

juce::Colour textColourFor(Element element, ColourSource source, juce::Colour fallback)
{
    if (const auto* colours = getShape(element).coloursFor(source))
        return colours->text.value_or(fallback);
    return fallback;
}

void fill(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
          juce::Colour colour, ColourSource source)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    const auto* colours = shape.coloursFor(source);
    const auto fillColour = source == ColourSource::artwork ? shape.colour.value_or(colour)
        : colours != nullptr ? colours->fill.value_or(colour) : colour;
    graphics.setColour(fillColour);
    if (shape.rectangle) graphics.fillRect(bounds);
    else graphics.fillPath(shape.path, toBounds(bounds));
}

void stroke(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
            juce::Colour colour, float thickness)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    graphics.setColour(shape.colour.value_or(colour));
    graphics.strokePath(shape.path, juce::PathStrokeType(thickness), toBounds(bounds));
}
}
