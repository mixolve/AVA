#include "UiSvg.h"
#include "UiPaintCache.h"
#include <tuple>
#include "Metrics.h"
#include <BinaryData.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <mutex>
#include <map>
#include <string>
#include <optional>
#include <thread>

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
constexpr int sheetHeight = 224;

const std::array specs {
    ElementSpec { "plugin-background",  {0, 0, sheetWidth, sheetHeight} },
    ElementSpec { "plugin-frame",       {1, 1, sheetWidth - 2, sheetHeight - 2}, true },
    ElementSpec { "search-field-fill",       {8, 8, 520, 22}, false, 0xffffffffu },
    ElementSpec { "search-results-frame", {9, 30, 518, 37}, true, 0xffffffffu },
    ElementSpec { "search-result-fill",      {18, 38, 500, 22}, false, 0xffffffffu },
    ElementSpec { "_x5F_control-tile-fill", {8, 80, 80, 80}, false, 0xff444444u },
    ElementSpec { "control-caption-fill",       {11, 98, 74, 44}, false, 0xffbbbbbbu },
    ElementSpec { "control-frame",      {8.5f, 80.5f, 79, 79}, true, 0xffbbbbbbu },
    ElementSpec { "potentiometer-track",        {11, 89, 74, 1}, false, 0xffbbbbbbu },
    ElementSpec { "potentiometer-thumb",        {11, 83, 13, 13}, false, 0xffbbbbbbu },
    ElementSpec { "inner-button-fill",     {11, 144, 36, 13}, false, 0xffbbbbbbu },
    ElementSpec { "inner-indicator-fill",  {49, 144, 36, 13}, false, 0xffbbbbbbu },
    ElementSpec { "routing-petal", {8, 176, 80, 8} },

    ElementSpec { "page-corner-arrow", {368, 80, 16, 16} },

    ElementSpec { "control-raised-profile", {288, 80, 64, 32} },
    ElementSpec { "control-depressed-profile", {288, 120, 64, 32} },
    ElementSpec { "potentiometer-track-recess", {368, 126, 64, 2} },
    ElementSpec { "routing-petal-raised-profile", {8, 192, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile", {8, 208, 80, 8} },
    // Each direction has its own illumination. Only the geometry rotates in RoutingPetal.
    ElementSpec { "routing-petal-raised-profile-right", {96, 192, 80, 8} },
    ElementSpec { "routing-petal-raised-profile-bottom", {184, 192, 80, 8} },
    ElementSpec { "routing-petal-raised-profile-left", {272, 192, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-right", {96, 208, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-bottom", {184, 208, 80, 8} },
    ElementSpec { "routing-petal-depressed-profile-left", {272, 208, 80, 8} },
    ElementSpec { "control-contact-shadow", {392, 80, 16, 16} },
    ElementSpec { "control-surface-reflection", {416, 80, 80, 32} },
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
    juce::Rectangle<float> artworkBounds;
    bool rectangle = true;
};

// Keep the artwork's ancestors so SVG group transforms are applied before
// comparing its coordinates with the tile's position on the artboard.
std::unique_ptr<juce::XmlElement> isolate(const juce::XmlElement& parent, const char* id, bool copyChildren = true)
{
    const auto elementId = parent.getStringAttribute("id");
    if (elementId == id)
    {
        if (copyChildren) return std::make_unique<juce::XmlElement>(parent);
        auto branch = std::make_unique<juce::XmlElement>(parent.getTagName());
        for (int index = 0; index < parent.getNumAttributes(); ++index)
            branch->setAttribute(parent.getAttributeName(index), parent.getAttributeValue(index));
        return branch;
    }
    if (elementId == "plugin-background") return {};
    if (elementId == "control-tile-fill" && juce::String(id) != "control-tile-fill-rectangle"
        && juce::String(id) != "_x5F_control-tile-fill_x5F_rectangle") return {};

    for (auto* child : parent.getChildIterator())
        if (auto artwork = isolate(*child, id, copyChildren))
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
    // Unlike UI symbols, the plugin background has no prescribed artboard
    // position. Remove root viewBox clipping and measure the actual artwork.
    const bool background = juce::String(spec.id) == "plugin-background";
    if (background) document->removeAttribute("viewBox");
    // Illustrator puts presentation values in CSS classes. JUCE must
    // see the original styles when it decodes the isolated artwork.
    for (auto* child : sheet.getChildIterator())
        if (child->hasTagName("defs") || child->hasTagName("style"))
            document->prependChildElement(new juce::XmlElement(*child));

    auto drawable = juce::Drawable::createFromSVGString(document->toString());
    if (drawable == nullptr || drawable->getNumChildren() == 0) return result;
    result.artworkBounds = background ? drawable->getDrawableBounds() : spec.artboardBounds;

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
    if (!result.artworkBounds.isEmpty() && needsArtwork)
    {
        result.layer = std::make_unique<LayerArtwork>();
        result.layer->drawable = std::move(drawable);
        result.layer->artboardBounds = result.artworkBounds;
    }
    return result;
}

// Allocate the sheet's owner before starting either raster worker. The XML
// itself is still parsed lazily on the first requesting thread. This also
// guarantees that the workers are joined before the sheet is destroyed at
// plugin unload (including a host that never creates an editor).
struct SheetStorage
{
    std::once_flag parsed;
    std::unique_ptr<juce::XmlElement> svg;
};

SheetStorage& sheetStorage()
{
    static SheetStorage storage;
    return storage;
}

const juce::XmlElement* getSheet()
{
    auto& storage = sheetStorage();
    std::call_once(storage.parsed, [&storage]
    {
        storage.svg = juce::parseXML(juce::String::fromUTF8(BinaryData::ui_svg, BinaryData::ui_svgSize));
    });
    return storage.svg.get();
}

// An SVG <image id="plugin-background"> can be anywhere, including outside
// the document viewBox.  Read only that image's data URI; the placement in
// the SVG is deliberately irrelevant to the editor's background rendering.
const juce::XmlElement* findBackgroundElement(const juce::XmlElement& item)
{
    if (item.getStringAttribute("id") == "plugin-background") return &item;
    for (auto* child : item.getChildIterator())
        if (const auto* result = findBackgroundElement(*child)) return result;
    return nullptr;
}

const juce::Image& embeddedBackground()
{
    static const auto image = []
    {
        const auto* sheet = getSheet();
        if (sheet == nullptr) return juce::Image{};
        const auto* element = findBackgroundElement(*sheet);
        if (element == nullptr) return juce::Image{};
        // Accept SVG 1.1 xlink:href as well as modern SVG href.
        auto uri = element->getStringAttribute("href");
        if (uri.isEmpty()) uri = element->getStringAttribute("xlink:href");
        if (!uri.startsWithIgnoreCase("data:image/")) return juce::Image{};
        const auto marker = uri.indexOfIgnoreCase(";base64,");
        if (marker < 0) return juce::Image{};
        juce::MemoryOutputStream encodedBytes;
        if (!juce::Base64::convertFromBase64(encodedBytes, uri.substring(marker + 8)))
            return juce::Image{};
        return juce::ImageFileFormat::loadFrom(encodedBytes.getData(), encodedBytes.getDataSize());
    }();
    return image;
}

// Each repaint uses a small cached image. The vector in ui.svg remains
// fully editable: a single path holds the independent Bezier dot contours.
// Building the raster off the message thread avoids a first-paint stall.
juce::Image bakePluginBackground()
{
    juce::Image result(juce::Image::RGB, backgroundCacheSide, backgroundCacheSide, false);
    juce::Graphics painter(result);
    painter.fillAll(juce::Colour(0xff444444));

    if (const auto& source = embeddedBackground(); source.isValid())
    {
        painter.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        painter.drawImage(source, result.getBounds().toFloat(),
                          juce::RectanglePlacement::stretchToFit);
        return result;
    }

    const auto* sheet = getSheet();
    const auto* element = sheet != nullptr ? findBackgroundElement(*sheet) : nullptr;
    if (element == nullptr || !element->hasTagName("svg")) return {};

    // Treat the named SVG as a standalone artboard. Ignore x/y placement on
    // the UI sheet, so moving it outside the 536x224 sheet cannot clip it.
    auto document = std::make_unique<juce::XmlElement>(*element);
    document->removeAttribute("x");
    document->removeAttribute("y");
    document->removeAttribute("transform");
    document->setAttribute("xmlns", "http://www.w3.org/2000/svg");
    auto drawable = juce::Drawable::createFromSVGString(document->toString());
    if (drawable == nullptr) return {};

    const auto sourceBounds = drawable->getDrawableBounds();
    if (sourceBounds.isEmpty()) return {};
    const auto transform = juce::AffineTransform::translation(-sourceBounds.getX(), -sourceBounds.getY())
        .scaled(float(result.getWidth()) / sourceBounds.getWidth(),
                float(result.getHeight()) / sourceBounds.getHeight());
    drawable->draw(painter, 1.0f, transform);
    return result;
}

class BackgroundRasterCache final
{
public:
    BackgroundRasterCache() : worker([this]
    {
        auto baked = bakePluginBackground();
        if (baked.isValid())
        {
            const std::lock_guard<std::mutex> lock(mutex);
            raster = std::move(baked);
            readyRevision.store(1, std::memory_order_release);
        }
    }) {}

    ~BackgroundRasterCache() { if (worker.joinable()) worker.join(); }

    juce::Image snapshot() const
    {
        const std::lock_guard<std::mutex> lock(mutex);
        return raster;
    }

    uint64_t revision() const noexcept { return readyRevision.load(std::memory_order_acquire); }

private:
    mutable std::mutex mutex;
    juce::Image raster;
    std::atomic<uint64_t> readyRevision { 0 };
    std::thread worker;
};

BackgroundRasterCache& backgroundRasterCache()
{
    (void) sheetStorage();
    static BackgroundRasterCache cache;
    return cache;
}

using TextureDeclarations = std::map<std::string, juce::String>;
using TextureClassStyles = std::map<std::string, TextureDeclarations>;

void addTextureDeclarations(TextureDeclarations& destination, const juce::String& block)
{
    juce::StringArray declarations;
    declarations.addTokens(block, ";", "");
    for (const auto& declaration : declarations)
    {
        const auto separator = declaration.indexOfChar(':');
        if (separator <= 0) continue;
        const auto property = declaration.substring(0, separator).trim().toStdString();
        const auto value = declaration.substring(separator + 1).trim();
        if (!property.empty() && value.isNotEmpty()) destination[property] = value;
    }
}

void readTextureClassStyles(const juce::XmlElement& element, TextureClassStyles& classes)
{
    if (element.hasTagName("style"))
    {
        const auto css = element.getAllSubText();
        int position = 0;
        for (;;)
        {
            const auto open = css.indexOfChar(position, '{');
            if (open < 0) break;
            const auto close = css.indexOfChar(open + 1, '}');
            if (close < 0) break;
            TextureDeclarations declarations;
            addTextureDeclarations(declarations, css.substring(open + 1, close));
            juce::StringArray selectors;
            selectors.addTokens(css.substring(position, open), ",", "");
            for (const auto& rawSelector : selectors)
            {
                const auto selector = rawSelector.trim();
                if (!selector.startsWithChar('.')) continue;
                const auto name = selector.substring(1);
                if (name.containsAnyOf(" >:#.[]\t\r\n ")) continue;
                auto& style = classes[name.toStdString()];
                for (const auto& declaration : declarations)
                    style[declaration.first] = declaration.second;
            }
            position = close + 1;
        }
    }
    const auto tag = element.getTagName();
    if (tag == "svg" || tag == "defs" || tag == "g")
        for (const auto* child : element.getChildIterator())
            if (child->hasTagName("svg") || child->hasTagName("defs") || child->hasTagName("g") || child->hasTagName("style"))
                readTextureClassStyles(*child, classes);
}


// A single immutable raster cache is generated from the editable vector master.
// The source rectangle defines the sampling area, not the UI artboard.
const juce::XmlElement* findTextureNode(const juce::XmlElement& node, const char* id)
{
    if (node.getStringAttribute("id") == id) return &node;
    for (auto* child : node.getChildIterator())
        if (const auto* found = findTextureNode(*child, id)) return found;
    return nullptr;
}

// Illustrator emits shared class declarations. Resolve them on the isolated
// texture only; leave the authored SVG, its colours and geometry unchanged.
void inlineTextureStyles(juce::XmlElement& node, const TextureClassStyles& classes)
{
    juce::StringArray names;
    names.addTokens(node.getStringAttribute("class"), " \t\r\n", "");
    for (const auto& name : names)
        if (const auto it = classes.find(name.toStdString()); it != classes.end())
            for (const auto& [property, value] : it->second)
                node.setAttribute(property.c_str(), value);
    TextureDeclarations declarations;
    addTextureDeclarations(declarations, node.getStringAttribute("style"));
    for (const auto& [property, value] : declarations)
        node.setAttribute(property.c_str(), value);
    node.removeAttribute("class");
    node.removeAttribute("style");
    for (auto* child : node.getChildIterator()) inlineTextureStyles(*child, classes);
}

void prepareTextureDocument(juce::XmlElement& document, const juce::XmlElement& sheet)
{
    // Keep ancestor transforms but eliminate the unrelated root SVG viewport.
    // No viewBox means the original SVG user coordinates are retained.
    document.removeAttribute("viewBox");
    document.setAttribute("width", sheetWidth);
    document.setAttribute("height", sheetHeight);
    for (auto* child : sheet.getChildIterator())
        if (child->hasTagName("defs"))
            document.prependChildElement(new juce::XmlElement(*child));
}

juce::Image bakeControlTexture()
{
    const auto* sheet = getSheet();
    if (sheet == nullptr) return {};
    const auto* group = findTextureNode(*sheet, "control-tile-fill");
    if (group == nullptr) return {};
    TextureClassStyles css;
    readTextureClassStyles(*sheet, css);

    // The named backing rectangle supplies the exact source bounds. Its
    // full ancestor chain is preserved, including a moved/scaled group.
    auto rectangle = isolate(*sheet, "control-tile-fill-rectangle");
    if (rectangle == nullptr) rectangle = isolate(*sheet, "_x5F_control-tile-fill_x5F_rectangle");
    if (rectangle == nullptr) return {};
    prepareTextureDocument(*rectangle, *sheet);
    inlineTextureStyles(*rectangle, css);
    const auto reference = juce::Drawable::createFromSVGString(rectangle->toString());
    if (reference == nullptr || reference->getNumChildren() != 1) return {};
    // Measure the rectangle branch, not the unrelated root viewport.
    const auto area = reference->getChild(0).getDrawableBounds();
    if (area.isEmpty() || !std::isfinite(area.getWidth()) || !std::isfinite(area.getHeight())) return {};

    // Keep aspect ratio, including non-square artwork (e.g. 5000 x 2500).
    // Cap the master resolution; actual tile paints only sample pixels.
    constexpr float longestSide = 5120.0f;
    const auto scale = longestSide / juce::jmax(area.getWidth(), area.getHeight());
    const int width = juce::jmax(1, juce::roundToInt(area.getWidth() * scale));
    const int height = juce::jmax(1, juce::roundToInt(area.getHeight() * scale));
    juce::Image result(juce::Image::ARGB, width, height, true);
    juce::Graphics painter(result);
    const auto transform = juce::AffineTransform::translation(-area.getX(), -area.getY())
        .scaled(float(width) / area.getWidth(), float(height) / area.getHeight());

    // Decode bounded batches rather than constructing 58,750 JUCE component
    // objects together. Draw in original SVG order; all batches use the same
    // reference transform, so no batch can be independently stretched.
    auto document = isolate(*sheet, "control-tile-fill", false);
    if (document == nullptr) return {};
    prepareTextureDocument(*document, *sheet);
    auto* batch = const_cast<juce::XmlElement*>(findTextureNode(*document, "control-tile-fill"));
    if (batch == nullptr) return {};
    batch->deleteAllChildElements();
    inlineTextureStyles(*document, css);
    constexpr int batchSize = 512;
    int count = 0;
    const auto flush = [&]() -> bool
    {
        if (count == 0) return true;
        auto drawable = juce::Drawable::createFromSVGString(document->toString());
        if (drawable == nullptr) return false;
        drawable->draw(painter, 1.0f, transform);
        batch->deleteAllChildElements();
        count = 0;
        return true;
    };
    for (auto* child : group->getChildIterator())
    {
        auto copy = std::make_unique<juce::XmlElement>(*child);
        inlineTextureStyles(*copy, css);
        if (copy->getStringAttribute("display") == "none"
            || copy->getStringAttribute("visibility") == "hidden") continue;
        batch->addChildElement(copy.release());
        if (++count == batchSize && !flush()) return {};
    }
    if (!flush()) return {};
    return result;
}

class ControlTextureCache final
{
public:
    ControlTextureCache() : worker([this]
    {
        auto baked = bakeControlTexture();
        if (baked.isValid())
        {
            const std::lock_guard<std::mutex> lock(mutex);
            raster = std::move(baked);
            ready.store(1, std::memory_order_release);
        }
    }) {}
    ~ControlTextureCache() { waitUntilReady(); }
    void waitUntilReady()
    {
        // Multiple editor instances may request the same atlas. Join only
        // once, even if the SVG was invalid and no image could be published.
        std::call_once(joined, [this] { if (worker.joinable()) worker.join(); });
    }
    juce::Image snapshot() const
    {
        const std::lock_guard<std::mutex> lock(mutex);
        return raster;
    }
    uint64_t revision() const noexcept { return ready.load(std::memory_order_acquire); }
private:
    mutable std::mutex mutex;
    juce::Image raster;
    std::atomic<uint64_t> ready {0};
    std::once_flag joined;
    std::thread worker;
};
ControlTextureCache& controlTextureCache()
{
    (void) sheetStorage();
    static ControlTextureCache cache;
    return cache;
}

constexpr float controlTextureZoom = 4.0f;

juce::uint32 textureHash(juce::uint32 value) noexcept
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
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
            // The flat tile master is ordinary UI artwork; the separate
            // plugin background still has its own worker cache.
            if (svg != nullptr && index != static_cast<size_t>(Element::pluginBackground))
                shape = readArtwork(*svg, spec);
            if (shape.path.isEmpty()) shape.path = rectangle;
            else
            {
                const auto bounds = shape.artworkBounds.isEmpty() ? spec.artboardBounds : shape.artworkBounds;
                if (!bounds.isEmpty())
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
    // PRESS and ACTIVE share one white-face palette and one rendering path.
    // The old pressed swatch remains parseable for older SVG sheets.
    case ColourSource::pressed:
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
    // The white face uses the same normal/dark text for PRESS and ACTIVE.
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
        const auto& image = shape.layer->imageFor(graphics, bounds);

        graphics.drawImage(image, bounds,
                           juce::RectanglePlacement::stretchToFit, recolour);
    }
    else if (shape.rectangle)
        graphics.fillRect(bounds);
    else
        graphics.fillPath(shape.path, toBounds(bounds));
}


uint64_t getBackgroundRasterRevision() noexcept
{
    return backgroundRasterCache().revision();
}

void paintPluginBackgroundArtwork(juce::Graphics& graphics, juce::Rectangle<int> bounds,
                                  juce::Colour /* fallback */)
{
    if (bounds.isEmpty()) return;
    const auto background = backgroundRasterCache().snapshot();
    const auto paint = [&](juce::Graphics& g, juce::Rectangle<int> target)
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(target);
        g.setColour(juce::Colour(0xff444444));
        g.fillRect(target);
        if (!background.isValid()) return;

        if (target.getWidth() > maximumExpandedEditorWidth
            || target.getHeight() > maximumEditorHeight)
        {
            const auto side = float(juce::jmax(target.getWidth(), target.getHeight()));
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);

            g.drawImage(background,
                        juce::Rectangle<float>(float(target.getCentreX()) - side * 0.5f,
                                               float(target.getY()), side, side),
                        juce::RectanglePlacement::stretchToFit);
        }
        else
        {

            g.drawImageAt(background, target.getCentreX() - background.getWidth() / 2, target.getY());
        }
    };

    // Cache the final crop (including the dark ground) at the physical
    // resolution of this window. Never cache the temporary fallback colour.
    // The artwork's existing fixed-scale/oversized-DOCK mapping is unchanged.
    const auto size = ui_paint_cache::physicalSize(graphics, bounds);
    constexpr size_t budget = 32u * 1024u * 1024u;
    if (background.isValid() && size.usable() && size.bytes() <= budget
        && bounds.getWidth() >= 160 && bounds.getHeight() >= 100)
    {
        using Key = std::tuple<uint64_t, int, int, ava::ui_paint_cache::Size::Key>;
        static ui_paint_cache::Cache<Key> cache(budget, 4);
        const Key key { backgroundRasterCache().revision(), bounds.getWidth(), bounds.getHeight(),
                        size.key() };
        const auto image = cache.get(key, size.bytes(), [&]
        {
            return ui_paint_cache::render(size, bounds, paint);
        });
        if (image.isValid()) { ui_paint_cache::draw(graphics, image, bounds, size); return; }
    }
    paint(graphics, bounds);
}


void prepareControlTextureAsync()
{
    (void) controlTextureCache();
}

void waitForControlTexture()
{
    controlTextureCache().waitUntilReady();
}

uint64_t getControlTextureRasterRevision() noexcept
{
    return controlTextureCache().revision();
}

void paintControlTextureTile(juce::Graphics& graphics, juce::Rectangle<int> bounds,
                             juce::Colour fallback, int tileIndex, int /*columns*/, int /*rows*/,
                             juce::Rectangle<float> region)
{
    if (bounds.isEmpty()) return;
    const juce::Graphics::ScopedSaveState saved(graphics);
    graphics.reduceClipRegion(bounds);
    graphics.setColour(fallback);
    graphics.fillRect(bounds);
    const auto raster = controlTextureCache().snapshot();
    if (!raster.isValid() || tileIndex < 0 || fallback.isTransparent()) return;

    // The original 80px tile has a 78px inner texture. Keep that logical
    // density on every control; a wide control samples more of the atlas,
    // not a stretched copy of the same square. Very large surfaces are
    // covered by adjacent crops at the same scale.
    constexpr int referenceSide = squareControlSize - 2;
    const auto side = juce::jmax(1, juce::roundToInt(
        float(juce::jmin(raster.getWidth(), raster.getHeight())) / controlTextureZoom));
    const float textureScale = float(referenceSide) / float(side);
    const int maxWidth = juce::jmax(1, int(std::floor(double(raster.getWidth()) * textureScale)));
    const int maxHeight = juce::jmax(1, int(std::floor(double(raster.getHeight()) * textureScale)));
    constexpr double inverseMax = 1.0 / 4294967295.0;
    const auto seed = textureHash(juce::uint32(tileIndex) + 0x1234fba9u);
    const auto drawCrop = [&](juce::Graphics& g, juce::Rectangle<int> target)
    {
        g.setOpacity(1.0f);
        // Preserve the explicit legacy subregion API (all current control
        // fills use the full region).
        if (region != juce::Rectangle<float>(0.0f, 0.0f, 1.0f, 1.0f))
        {
            const float x = float(double(textureHash(seed + 101u)) * inverseMax) * float(raster.getWidth() - side);
            const float y = float(double(textureHash(seed + 233u)) * inverseMax) * float(raster.getHeight() - side);
            const int left = juce::jlimit(0, raster.getWidth() - 1, juce::roundToInt(x + float(side) * region.getX()));
            const int top = juce::jlimit(0, raster.getHeight() - 1, juce::roundToInt(y + float(side) * region.getY()));
            const int right = juce::jlimit(left + 1, raster.getWidth(), juce::roundToInt(x + float(side) * region.getRight()));
            const int bottom = juce::jlimit(top + 1, raster.getHeight(), juce::roundToInt(y + float(side) * region.getBottom()));
            g.drawImage(raster, target.getX(), target.getY(), target.getWidth(), target.getHeight(),
                        left, top, right - left, bottom - top);
            return;
        }
        for (int y = 0; y < target.getHeight(); y += maxHeight)
            for (int x = 0; x < target.getWidth(); x += maxWidth)
            {
                const juce::Rectangle<int> piece(target.getX() + x, target.getY() + y,
                    juce::jmin(maxWidth, target.getWidth() - x), juce::jmin(maxHeight, target.getHeight() - y));
                const auto pieceSeed = seed ^ (juce::uint32(x) * 0x9e3779b1u) ^ (juce::uint32(y) * 0x85ebca77u);
                const auto sourceWidth = juce::jlimit(1, raster.getWidth(), int(std::ceil(double(piece.getWidth()) / textureScale)));
                const auto sourceHeight = juce::jlimit(1, raster.getHeight(), int(std::ceil(double(piece.getHeight()) / textureScale)));
                const auto left = juce::roundToInt(double(textureHash(pieceSeed + 101u)) * inverseMax * (raster.getWidth() - sourceWidth));
                const auto top = juce::roundToInt(double(textureHash(pieceSeed + 233u)) * inverseMax * (raster.getHeight() - sourceHeight));
                const juce::Graphics::ScopedSaveState clip(g);
                if (!g.reduceClipRegion(piece)) continue;
                g.drawImageTransformed(raster, juce::AffineTransform::scale(textureScale)
                    .translated(float(piece.getX()) - float(left) * textureScale,
                                float(piece.getY()) - float(top) * textureScale));
            }
    };
    const auto size = ui_paint_cache::physicalSize(graphics, bounds);
    if (size.usable())
    {
        // Stable logical address, crop region and destination determine the
        // sample. Cache the final clipped texture at the physical pixel scale.
        using Key = std::tuple<uint64_t, int, float, float, float, float, int, int, ava::ui_paint_cache::Size::Key>;
        static ui_paint_cache::Cache<Key> cache(32u * 1024u * 1024u);
        const Key key { getControlTextureRasterRevision(), tileIndex,
                        region.getX(), region.getY(), region.getWidth(), region.getHeight(),
                        bounds.getWidth(), bounds.getHeight(), size.key() };
        const auto tile = cache.get(key, size.bytes(), [&]
        {
            return ui_paint_cache::render(size, bounds, drawCrop);
        });
        if (tile.isValid()) { ui_paint_cache::draw(graphics, tile, bounds, size); return; }
    }
    drawCrop(graphics, bounds);
}

void paintControlTextInk(juce::Graphics& graphics, const juce::Path& ink,
                         const juce::AffineTransform& transform)
{
    const auto height = ink.getBoundsTransformed(transform).getHeight();
    const auto offset = juce::jmin(0.75f, height * 0.08f);
    {
        const juce::Graphics::ScopedSaveState colours(graphics);
        graphics.setColour(juce::Colours::black.withAlpha(0.24f));
        graphics.fillPath(ink, transform.translated(-offset, -offset));
        graphics.setColour(juce::Colours::white.withAlpha(0.36f));
        graphics.fillPath(ink, transform.translated(offset, offset));
    }
    graphics.fillPath(ink, transform);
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
    paintControlTextInk(graphics, arrow, {});
}

namespace
{
void drawNineSliceRelief(juce::Graphics& graphics, juce::Rectangle<int> bounds,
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

void paintNineSliceRelief(juce::Graphics& graphics, juce::Rectangle<int> bounds,
                          Element element, int edgeX, int edgeY)
{
    if (bounds.getWidth() <= 2 * edgeX || bounds.getHeight() <= 2 * edgeY) return;
    const auto size = ui_paint_cache::physicalSize(graphics, bounds);
    if (size.usable())
    {
        // Include logical dimensions: the bevel widths are logical pixels,
        // even when two different zoom levels yield the same physical size.
        using Key = std::tuple<int, int, int, int, int, ava::ui_paint_cache::Size::Key>;
        static ui_paint_cache::Cache<Key> cache(16u * 1024u * 1024u, 512);
        const Key key { int(element), edgeX, edgeY, bounds.getWidth(), bounds.getHeight(),
                        size.key() };
        const auto image = cache.get(key, size.bytes(), [&]
        {
            return ui_paint_cache::render(size, bounds, [&](juce::Graphics& g, juce::Rectangle<int> local)
            {
                drawNineSliceRelief(g, local, element, edgeX, edgeY);
            });
        });
        if (image.isValid()) { ui_paint_cache::draw(graphics, image, bounds, size); return; }
    }
    drawNineSliceRelief(graphics, bounds, element, edgeX, edgeY);
}
}


void paintControlRelief(juce::Graphics& graphics, juce::Rectangle<int> bounds, bool depressed, bool contactShadow)
{
    if (bounds.isEmpty()) return;
    if (!depressed && contactShadow)
    {
        const juce::Graphics::ScopedSaveState clip(graphics);
        graphics.excludeClipRegion(bounds);
        fill(graphics, Element::controlContactShadow, bounds.toFloat().translated(1.0f, 1.0f),
             juce::Colour(0xff222222));
    }
    paintNineSliceRelief(graphics, bounds, depressed ? Element::depressedProfile : Element::raisedProfile,
                         controlBevelDepth, controlBevelDepth);
}

void paintControlFrameShadow(juce::Graphics& graphics, juce::Rectangle<int> frameBounds)
{
    if (frameBounds.isEmpty()) return;

    // A soft full-frame shadow, not hard-edged bands clipped to the right and
    // bottom. The editor's common shadow pass masks every visible control face,
    // so this can be drawn naturally in the gaps without covering its neighbours.
    // The outer layer is broad; the tighter layer provides the contact weight.
    const juce::Graphics::ScopedSaveState saved(graphics);
    graphics.excludeClipRegion(frameBounds);
    const auto drawShadows = [](juce::Graphics& g, juce::Rectangle<int> frame)
    {
        juce::DropShadow(juce::Colour(0x88000000), 8, {2, 3}).drawForRectangle(g, frame);
        juce::DropShadow(juce::Colour(0xb0000000), 4, {1, 2}).drawForRectangle(g, frame);
    };
    // Same two gradients and offsets, baked into a transparent image. All
    // editor viewport and foreground masks still apply at the draw site.
    constexpr int padding = 12;
    const auto area = frameBounds.expanded(padding);
    const auto size = ui_paint_cache::physicalSize(graphics, area);
    if (size.usable())
    {
        using Key = std::tuple<int, int, ava::ui_paint_cache::Size::Key>;
        static ui_paint_cache::Cache<Key> cache(16u * 1024u * 1024u, 256);
        const Key key { frameBounds.getWidth(), frameBounds.getHeight(), size.key() };
        const auto image = cache.get(key, size.bytes(), [&]
        {
            return ui_paint_cache::render(size, area, [&](juce::Graphics& g, juce::Rectangle<int> local)
            {
                const auto frame = local.reduced(padding);
                g.excludeClipRegion(frame);
                drawShadows(g, frame);
            });
        });
        if (image.isValid()) { ui_paint_cache::draw(graphics, image, area, size); return; }
    }
    drawShadows(graphics, frameBounds);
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
        const auto& image = shape.layer->imageFor(graphics, area);

        graphics.drawImage(image, area,
                           juce::RectanglePlacement::stretchToFit, recolour);
        return;
    }

    graphics.setColour(source == ColourSource::artwork && shape.colour
        ? shape.colour->withMultipliedAlpha(colour.getFloatAlpha()) : colour);
    graphics.strokePath(shape.path, juce::PathStrokeType(thickness), toBounds(bounds));
}
}
