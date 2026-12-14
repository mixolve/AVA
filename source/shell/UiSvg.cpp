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

    ElementSpec { "page-corner-arrow", {488, 99, 16, 16} },

    ElementSpec { "control-raised-profile", {288, 94, 64, 32} },
    ElementSpec { "control-depressed-profile", {288, 130, 64, 32} },
    ElementSpec { "potentiometer-track-recess", {288, 89, 64, 2} },
    ElementSpec { "routing-petal-raised-profile", {288, 80, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile", {384, 140, 80, 8} },
    // Each direction has its own illumination. Only the geometry rotates in RoutingPetal.
    ElementSpec { "routing-petal-raised-profile-right", {8, 70, 80, 8} },
    ElementSpec { "routing-petal-raised-profile-bottom", {96, 70, 80, 8} },
    ElementSpec { "routing-petal-raised-profile-left", {184, 70, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-right", {272, 70, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-bottom", {360, 70, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-left", {448, 70, 80, 8} },
};
constexpr auto elementCount = static_cast<size_t>(Element::count);
static_assert(std::tuple_size_v<decltype(specs)> == elementCount);

struct LayerArtwork
{
    std::unique_ptr<juce::DrawableComposite> drawable;
    juce::Rectangle<float> artboardBounds;
    mutable std::array<juce::Image, 8> cache;
    mutable size_t next = 0;

    const juce::Image& imageFor(const juce::Graphics& graphics, juce::Rectangle<float> bounds) const
    {
        const auto scale = juce::jmax(0.01f, graphics.getInternalContext().getPhysicalPixelScaleFactor());
        const auto pixels = [scale](float size)
        {
            return juce::jmax(1, juce::roundToInt(juce::jmin(size * scale, 640.0f)));
        };
        return imageFor(pixels(bounds.getWidth()), pixels(bounds.getHeight()));
    }

    const juce::Image& imageFor(int width, int height) const
    {
        for (const auto& image : cache)
            if (image.getWidth() == width && image.getHeight() == height)
                return image;

        auto& image = cache[next];
        next = (next + 1) % cache.size();
        image = juce::Image(juce::Image::ARGB, width, height, true);
        juce::Graphics graphics(image);
        const auto transform = juce::AffineTransform::translation(-artboardBounds.getX(), -artboardBounds.getY())
            .scaled(float(width) / artboardBounds.getWidth(), float(height) / artboardBounds.getHeight());
        drawable->draw(graphics, 1.0f, transform);
        return image;
    }
};

struct Shape
{
    std::unique_ptr<LayerArtwork> layer;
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
            auto branch = std::make_unique<juce::XmlElement>(parent.getTagName());
            for (int index = 0; index < parent.getNumAttributes(); ++index)
                branch->setAttribute(parent.getAttributeName(index), parent.getAttributeValue(index));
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

    auto drawable = juce::Drawable::createFromSVGString(document->toString());
    if (drawable == nullptr || drawable->getNumChildren() == 0) return result;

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

    // Preserve paint order and colours when the master cannot be drawn as one solid path.
    const auto* singlePath = drawable->getNumChildren() == 1
        ? dynamic_cast<const juce::DrawablePath*>(&drawable->getChild(0)) : nullptr;
    const auto hasVisibleStroke = singlePath != nullptr
        && singlePath->getStrokeType().getStrokeThickness() > 0.0f
        && !singlePath->getStrokeFill().isInvisible();
    const auto needsArtwork = singlePath == nullptr
        || (spec.stroke ? !singlePath->getStrokeFill().isColour() || !singlePath->getFill().isInvisible()
                        : !singlePath->getFill().isColour() || hasVisibleStroke);
    if (!spec.artboardBounds.isEmpty() && needsArtwork)
    {
        result.layer = std::make_unique<LayerArtwork>();
        result.layer->drawable = std::move(drawable);
        result.layer->artboardBounds = spec.artboardBounds;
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
    // The pressed face is white. Keep its lettering dark even when the
    // palette's hover text is white.
    if (source == ColourSource::pressed) return juce::Colour(0xff222222);
    return paletteColour(source == ColourSource::hover ? Palette::hoverText : Palette::text);
}

void fill(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
          juce::Colour colour, ColourSource source)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    graphics.setColour(colourFor(element, colour, source));
    if (shape.layer != nullptr)
    {
        const auto recolour = source != ColourSource::artwork;
        if (!recolour) graphics.setOpacity(1.0f);
        graphics.drawImage(shape.layer->imageFor(graphics, bounds), bounds,
                           juce::RectanglePlacement::stretchToFit, recolour);
        return;
    }

    if (shape.rectangle) graphics.fillRect(bounds);
    else graphics.fillPath(shape.path, toBounds(bounds));
}


void paintNavigationArrow(juce::Graphics& graphics, juce::Rectangle<float> faceBounds,
                          juce::Colour colour, NavigationArrow direction)
{
    if (faceBounds.isEmpty() || colour.isTransparent()) return;
    const juce::Graphics::ScopedSaveState saved(graphics);

    // Use the visible stroke itself as the arrow footprint. The SVG path's
    // centreline bounds are not the stroke bounds: butt caps and mitered joins
    // extend by different amounts on different sides. Rotating around the
    // centreline made the visible arrow shift within the placement square.
    constexpr float iconSide = 16.0f; // original SVG artboard
    constexpr float edgeGap = 6.0f;
    constexpr float strokeWidth = 2.0f;
    const auto centreline = outline(Element::pageCornerArrow,
                                    {0.0f, 0.0f, iconSide, iconSide});
    if (centreline.isEmpty()) return;

    juce::Path arrow;
    juce::PathStrokeType(strokeWidth, juce::PathStrokeType::mitered,
                         juce::PathStrokeType::butt).createStrokedPath(arrow, centreline);
    if (arrow.isEmpty()) return;

    const auto paintedBounds = arrow.getBounds();
    const auto squareSide = juce::jmax(paintedBounds.getWidth(), paintedBounds.getHeight());
    if (faceBounds.getWidth() < squareSide + 2.0f * edgeGap
        || faceBounds.getHeight() < squareSide + 2.0f * edgeGap) return;

    // The SAME square is anchored 6 px from the caption face for every
    // direction. Rotation happens about the visible arrow's actual centre,
    // never its centreline or the corner of the 16x16 SVG artboard.
    const auto squareX = direction == NavigationArrow::back
        ? faceBounds.getX() + edgeGap
        : faceBounds.getRight() - edgeGap - squareSide;
    const auto squareY = direction == NavigationArrow::forward
        ? faceBounds.getY() + edgeGap
        : faceBounds.getBottom() - edgeGap - squareSide;
    const juce::Rectangle<float> square(squareX, squareY, squareSide, squareSide);
    const auto centre = paintedBounds.getCentre();
    switch (direction)
    {
    case NavigationArrow::forward:
        break;
    case NavigationArrow::upLeft:
        arrow.applyTransform(juce::AffineTransform::rotation(
            -juce::MathConstants<float>::halfPi, centre.x, centre.y));
        break;
    case NavigationArrow::downRight:
        arrow.applyTransform(juce::AffineTransform::rotation(
            juce::MathConstants<float>::halfPi, centre.x, centre.y));
        break;
    case NavigationArrow::back:
        arrow.applyTransform(juce::AffineTransform::rotation(
            juce::MathConstants<float>::pi, centre.x, centre.y));
        break;
    }
    arrow.applyTransform(juce::AffineTransform::translation(
        square.getCentreX() - centre.x, square.getCentreY() - centre.y));
    graphics.setColour(colour);
    graphics.fillPath(arrow);
}

namespace
{
void paintNineSliceRelief(juce::Graphics& graphics, juce::Rectangle<int> bounds,
                          Element element, int edgeX, int edgeY)
{
    if (bounds.getWidth() <= 2 * edgeX || bounds.getHeight() <= 2 * edgeY) return;
    const auto& shape = getShape(element);
    if (shape.layer == nullptr) return;

    // Keep the bevel thickness and routing-petal end slopes constant when
    // controls, long petals and nested routing containers change dimensions.
    constexpr int texelsPerPixel = 2;
    const auto& master = specs[static_cast<size_t>(element)].artboardBounds;
    const auto& image = shape.layer->imageFor(juce::roundToInt(master.getWidth()) * texelsPerPixel,
                                              juce::roundToInt(master.getHeight()) * texelsPerPixel);
    const auto sourceEdgeX = edgeX * texelsPerPixel;
    const auto sourceEdgeY = edgeY * texelsPerPixel;
    const std::array x { bounds.getX(), bounds.getX() + edgeX, bounds.getRight() - edgeX, bounds.getRight() };
    const std::array y { bounds.getY(), bounds.getY() + edgeY, bounds.getBottom() - edgeY, bounds.getBottom() };
    const std::array sourceX { 0, sourceEdgeX, image.getWidth() - sourceEdgeX, image.getWidth() };
    const std::array sourceY { 0, sourceEdgeY, image.getHeight() - sourceEdgeY, image.getHeight() };
    const juce::Graphics::ScopedSaveState state(graphics);
    graphics.setOpacity(1.0f);
    for (size_t row = 0; row < 3; ++row)
        for (size_t column = 0; column < 3; ++column)
        {
            if (row == 1 && column == 1) continue; // Keep the state-coloured centre untouched.
            graphics.drawImage(image, x[column], y[row], x[column + 1] - x[column], y[row + 1] - y[row],
                               sourceX[column], sourceY[row], sourceX[column + 1] - sourceX[column],
                               sourceY[row + 1] - sourceY[row]);
        }
}
}

void paintControlRelief(juce::Graphics& graphics, juce::Rectangle<int> bounds, bool depressed)
{
    paintNineSliceRelief(graphics, bounds, depressed ? Element::depressedProfile : Element::raisedProfile,
                         controlBevelDepth, controlBevelDepth);
}

void paintRoutingPetalRelief(juce::Graphics& graphics, juce::Rectangle<int> horizontalBounds,
                             RoutingPetalSide side, bool depressed)
{
    // The caller still rotates the petal geometry. Choose a different SVG lighting
    // profile for each direction so the light source remains fixed at upper left.
    Element artwork = Element::routingPetalRaisedProfile;
    switch (side)
    {
    case RoutingPetalSide::top:
        artwork = depressed ? Element::routingPetalDepressedProfile : Element::routingPetalRaisedProfile;
        break;
    case RoutingPetalSide::right:
        artwork = depressed ? Element::routingPetalDepressedRightProfile : Element::routingPetalRaisedRightProfile;
        break;
    case RoutingPetalSide::bottom:
        artwork = depressed ? Element::routingPetalDepressedBottomProfile : Element::routingPetalRaisedBottomProfile;
        break;
    case RoutingPetalSide::left:
        artwork = depressed ? Element::routingPetalDepressedLeftProfile : Element::routingPetalRaisedLeftProfile;
        break;
    }
    // Routing petals are now rectangular, so preserve only the two-pixel bevel depth.
    paintNineSliceRelief(graphics, horizontalBounds, artwork, controlBevelDepth, controlBevelDepth);
}

void stroke(juce::Graphics& graphics, Element element, juce::Rectangle<float> bounds,
            juce::Colour colour, float thickness, ColourSource source)
{
    if (bounds.isEmpty()) return;
    const auto& shape = getShape(element);
    if (shape.layer != nullptr)
    {
        const auto recolour = source != ColourSource::artwork;
        if (recolour) graphics.setColour(colourFor(element, colour, source));
        else graphics.setOpacity(colour.getFloatAlpha());
        const auto area = bounds.expanded(thickness * 0.5f);
        graphics.drawImage(shape.layer->imageFor(graphics, area), area,
                           juce::RectanglePlacement::stretchToFit, recolour);
        return;
    }

    graphics.setColour(source == ColourSource::artwork && shape.colour
        ? shape.colour->withMultipliedAlpha(colour.getFloatAlpha()) : colour);
    graphics.strokePath(shape.path, juce::PathStrokeType(thickness), toBounds(bounds));
}
}
