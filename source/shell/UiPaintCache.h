#pragma once

#include <JuceHeader.h>
#include "UiPixelContext.h"
#include <cmath>
#include <cstddef>
#include <list>
#include <iterator>
#include <map>
#include <utility>
#include <tuple>

namespace ava::ui_paint_cache
{
// Used only on the GUI paint thread, like the existing SVG shape cache.
// Retain complete images, not clipped Image subsections: CoreGraphics can
// then reuse the native CGImage on subsequent paints.
template <typename Key>
class Cache
{
public:
    explicit Cache(size_t budgetBytes, size_t maxEntries = 2048)
        : budget(budgetBytes), limit(maxEntries) {}

    template <typename Make>
    juce::Image get(const Key& key, size_t bytes, Make&& make)
    {
        if (auto it = entries.find(key); it != entries.end())
        {
            order.splice(order.end(), order, it->second.position);
            return it->second.image;
        }
        auto image = make();
        if (bytes > budget || limit == 0) return image;
        // Invalid images may be used as a negative cache entry for animated
        // text. They still count against the entry limit.
        if (!image.isValid()) bytes = 0;
        while (!order.empty() && (entries.size() >= limit || used > budget - bytes))
        {
            auto first = entries.find(order.front());
            used -= first->second.bytes;
            entries.erase(first);
            order.pop_front();
        }
        order.push_back(key);
        entries.emplace(key, Entry { image, bytes, std::prev(order.end()) });
        used += bytes;
        return image;
    }

private:
    using Order = std::list<Key>;
    struct Entry { juce::Image image; size_t bytes; typename Order::iterator position; };
    size_t budget, limit, used = 0;
    Order order;
    std::map<Key, Entry> entries;
};

struct Size
{
    int width = 0, height = 0;
    float scaleX = 0, scaleY = 0, phaseX = 0, phaseY = 0;
    bool snapped = false;
    using Key = std::tuple<int, int, float, float, float, float, bool>;
    Key key() const { return { width, height, scaleX, scaleY, phaseX, phaseY, snapped }; }
    size_t bytes() const { return size_t(width) * size_t(height) * 4; }
    bool usable() const { return width > 0 && height > 0 && width <= 4096 && height <= 4096; }
};

// Cover the exact logical rectangle in the physical bitmap. Fractional edge
// coverage is rasterised at its real phase, not stretched after rasterisation.
inline Size alignedSize(const juce::AffineTransform& t, juce::Rectangle<int> area)
{
    if (area.isEmpty() || !std::isfinite(t.mat00) || !std::isfinite(t.mat11)
        || !std::isfinite(t.mat02) || !std::isfinite(t.mat12)
        || !std::isfinite(t.mat01) || !std::isfinite(t.mat10)
        || std::abs(t.mat01) > 0.000001f || std::abs(t.mat10) > 0.000001f
        || t.mat00 <= 0.0f || t.mat11 <= 0.0f) return {};
    const auto stableCoordinate = [](double coordinate, float scale)
    {
        // A scroll correction may be non-representable as a float in logical
        // units. Recover the exact binary grid after matrix multiplication,
        // so tiny arithmetic errors cannot create distinct cache keys.
        if (std::abs(double(scale) * 8.0 - std::round(double(scale) * 8.0)) <= 0.000001)
        {
            const auto grid = std::round(coordinate * 8.0) / 8.0;
            if (std::abs(coordinate - grid) <= 0.002) return grid;
        }
        return coordinate;
    };
    const auto x = stableCoordinate(double(t.mat00) * area.getX() + t.mat02, t.mat00);
    const auto y = stableCoordinate(double(t.mat11) * area.getY() + t.mat12, t.mat11);
    const auto phaseX = x - std::floor(x);
    const auto phaseY = y - std::floor(y);
    const auto w = std::ceil(phaseX + double(t.mat00) * area.getWidth());
    const auto h = std::ceil(phaseY + double(t.mat11) * area.getHeight());
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return {};
    return { int(w), int(h), t.mat00, t.mat11, float(phaseX), float(phaseY), true };
}

inline Size physicalSize(juce::Graphics& g, juce::Rectangle<int> area)
{
    auto& context = g.getInternalContext();
    if (const auto* tracked = ui_pixel_context::trackedContext(g))
        if (const auto size = alignedSize(tracked->transform(), area); size.usable())
            return size;
    const auto scale = context.getPhysicalPixelScaleFactor();
    if (!std::isfinite(scale) || scale <= 0 || area.isEmpty()) return {};
    const auto w = std::ceil(double(area.getWidth()) * scale);
    const auto h = std::ceil(double(area.getHeight()) * scale);
    if (w > 4096 || h > 4096) return {};
    return { int(w), int(h) };
}

inline juce::AffineTransform alignedDrawTransform(Size size, juce::Rectangle<int> area)
{
    return juce::AffineTransform::scale(1.0f / size.scaleX, 1.0f / size.scaleY)
        .translated(float(area.getX()) - size.phaseX / size.scaleX,
                    float(area.getY()) - size.phaseY / size.scaleY);
}

template <typename Paint>
juce::Image render(Size size, juce::Rectangle<int> logical, Paint&& paint)
{
    juce::Image image(juce::Image::ARGB, size.width, size.height, true);
    if (!image.isValid()) return {};
    juce::Graphics raw(image);
    if (size.snapped)
    {
        // Nested texture/relief/text requests inside a composite use the same
        // physical scale and phase as the equivalent direct paint path.
        ui_pixel_context::Context tracked(raw.getInternalContext());
        juce::Graphics g(tracked);
        g.addTransform(juce::AffineTransform::scale(size.scaleX, size.scaleY)
                           .translated(size.phaseX, size.phaseY));
        paint(g, logical.withZeroOrigin());
    }
    else
    {
        raw.addTransform(juce::AffineTransform::scale(float(size.width) / float(logical.getWidth()),
                                                      float(size.height) / float(logical.getHeight())));
        paint(raw, logical.withZeroOrigin());
    }
    return image;
}

inline void draw(juce::Graphics& g, const juce::Image& image, juce::Rectangle<int> area,
                 Size size)
{
    const bool aligned = size.snapped && image.getWidth() == size.width && image.getHeight() == size.height
        && ui_pixel_context::trackedContext(g) != nullptr;
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.setOpacity(1.0f);
        if (aligned)
        {
            // The artwork has already been sampled at the destination phase.
            // A 1:1 blit must not interpolate it a second time.
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            g.drawImageTransformed(image, alignedDrawTransform(size, area));
        }
        else
        {
            g.drawImage(image, area.toFloat(), juce::RectanglePlacement::stretchToFit);
        }
    }
}
}
