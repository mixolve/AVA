#pragma once

#include <JuceHeader.h>
#include <vector>
#include <cmath>
#include <memory>

namespace ava::ui_pixel_context
{
// Track the transform of a graphics context that starts at the origin of our
// own backing bitmap. JUCE's public graphics API exposes scale but not the
// translation of the current matrix. All actual rendering is still delegated
// to the original context; no assumptions about the host's native context.
class Context final : public juce::LowLevelGraphicsContext
{
public:
    explicit Context(juce::LowLevelGraphicsContext& targetIn) : target(targetIn) { stack.reserve(32); }
    const juce::AffineTransform& transform() const noexcept { return matrix; }
    bool isVectorDevice() const override { return target.isVectorDevice(); }
    void setOrigin(juce::Point<int> p) override
    {
        matrix = juce::AffineTransform::translation(float(p.x), float(p.y)).followedBy(matrix);
        target.setOrigin(p);
    }
    void addTransform(const juce::AffineTransform& t) override
    {
        matrix = t.followedBy(matrix);
        target.addTransform(t);
    }
    float getPhysicalPixelScaleFactor() const override { return target.getPhysicalPixelScaleFactor(); }
    bool clipToRectangle(const juce::Rectangle<int>& r) override { return target.clipToRectangle(r); }
    bool clipToRectangleList(const juce::RectangleList<int>& r) override { return target.clipToRectangleList(r); }
    void excludeClipRectangle(const juce::Rectangle<int>& r) override { target.excludeClipRectangle(r); }
    void clipToPath(const juce::Path& p, const juce::AffineTransform& t) override { target.clipToPath(p, t); }
    void clipToImageAlpha(const juce::Image& i, const juce::AffineTransform& t) override { target.clipToImageAlpha(i, t); }
    bool clipRegionIntersects(const juce::Rectangle<int>& r) override { return target.clipRegionIntersects(r); }
    juce::Rectangle<int> getClipBounds() const override { return target.getClipBounds(); }
    bool isClipEmpty() const override { return target.isClipEmpty(); }
    void saveState() override { stack.push_back(matrix); target.saveState(); }
    void restoreState() override { target.restoreState(); restoreMatrix(); }
    void beginTransparencyLayer(float opacity) override { stack.push_back(matrix); target.beginTransparencyLayer(opacity); }
    void endTransparencyLayer() override { target.endTransparencyLayer(); restoreMatrix(); }
    void setFill(const juce::FillType& f) override { target.setFill(f); }
    void setOpacity(float opacity) override { target.setOpacity(opacity); }
    void setImageBlendMode(juce::BlendMode mode) override { target.setImageBlendMode(mode); }
    void setInterpolationQuality(juce::Graphics::ResamplingQuality quality) override { target.setInterpolationQuality(quality); }
    void fillAll() override { target.fillAll(); }
    void fillRect(const juce::Rectangle<int>& r, bool replace) override { target.fillRect(r, replace); }
    void fillRect(const juce::Rectangle<float>& r) override { target.fillRect(r); }
    void fillRectList(const juce::RectangleList<float>& r) override { target.fillRectList(r); }
    void fillPath(const juce::Path& p, const juce::AffineTransform& t) override { target.fillPath(p, t); }
    void drawRect(const juce::Rectangle<float>& r, float thickness) override { target.drawRect(r, thickness); }
    void strokePath(const juce::Path& p, const juce::PathStrokeType& s, const juce::AffineTransform& t) override { target.strokePath(p, s, t); }
    void drawImage(const juce::Image& i, const juce::AffineTransform& t) override { target.drawImage(i, t); }
    void drawLine(const juce::Line<float>& l) override { target.drawLine(l); }
    void drawLineWithThickness(const juce::Line<float>& l, float thickness) override { target.drawLineWithThickness(l, thickness); }
    void setFont(const juce::Font& f) override { target.setFont(f); }
    const juce::Font& getFont() override { return target.getFont(); }
    void drawGlyphs(juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions,
                    const juce::AffineTransform& t) override { target.drawGlyphs(glyphs, positions, t); }
    std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override
    { return target.getPreferredImageTypeForTemporaryImages(); }
    void drawRoundedRectangle(const juce::Rectangle<float>& r, float corner, float thickness) override
    { target.drawRoundedRectangle(r, corner, thickness); }
    void fillRoundedRectangle(const juce::Rectangle<float>& r, float corner) override { target.fillRoundedRectangle(r, corner); }
    void drawEllipse(const juce::Rectangle<float>& r, float thickness) override { target.drawEllipse(r, thickness); }
    void fillEllipse(const juce::Rectangle<float>& r) override { target.fillEllipse(r); }
    uint64_t getFrameId() const override { return target.getFrameId(); }
private:
    void restoreMatrix()
    {
        jassert(!stack.empty());
        if (!stack.empty()) { matrix = stack.back(); stack.pop_back(); }
    }
    juce::LowLevelGraphicsContext& target;
    juce::AffineTransform matrix;
    std::vector<juce::AffineTransform> stack;
};

// Round only the scrolling displacement, keeping the unscrolled artwork's
// phase. This is a paint-only adjustment; viewport ranges, clicks and layout
// continue to use their original integer logical coordinates.
inline juce::Point<float> scrollCorrection(juce::Point<int> position, float scaleX, float scaleY)
{
    const auto correction = [](int coordinate, float scale)
    {
        if (!std::isfinite(scale) || scale <= 0.0f) return 0.0f;
        const auto physical = double(coordinate) * double(scale);
        // floor(+0.5) keeps the rounding rule translation-invariant, including
        // negative scroll positions and exact half-pixel ties.
        return float((std::floor(physical + 0.5) - physical) / double(scale));
    };
    return { correction(position.x, scaleX), correction(position.y, scaleY) };
}

inline const Context* trackedContext(juce::Graphics& g)
{
    auto* context = dynamic_cast<const Context*>(&g.getInternalContext());
    if (context == nullptr || context->isVectorDevice()) return nullptr;
    const auto& t = context->transform();
    if (!std::isfinite(t.mat00) || !std::isfinite(t.mat11)
        || t.mat00 <= 0.0f || t.mat11 <= 0.0f
        || std::abs(t.mat01) > 0.000001f || std::abs(t.mat10) > 0.000001f)
        return nullptr;
    return context;
}

// A paint hook, NOT another bitmap cache. JUCE calls it after translating to
// the viewed component; the existing backing bitmap is still the only editor
// surface. Both axes get one shared correction for the complete subtree.
class ScrollContentPaint final : public juce::CachedComponentImage
{
public:
    explicit ScrollContentPaint(juce::Component& component) : owner(component) {}
    void paint(juce::Graphics& g) override
    {
        const juce::Graphics::ScopedSaveState saved(g);
        if (const auto* context = trackedContext(g))
        {
            const auto& t = context->transform();
            const auto offset = scrollCorrection(owner.getPosition(), t.mat00, t.mat11);
            if (std::abs(offset.x) > 0.000001f || std::abs(offset.y) > 0.000001f)
                g.addTransform(juce::AffineTransform::translation(offset.x, offset.y));
        }
        owner.paintEntireComponent(g, false);
    }
    bool invalidateAll() override { return true; }
    bool invalidate(const juce::Rectangle<int>&) override { return true; }
    void releaseResources() override {}
private:
    juce::Component& owner;
};

inline bool isScrollPaintHook(const juce::Component& component)
{
    return dynamic_cast<const ScrollContentPaint*>(component.getCachedComponentImage()) != nullptr;
}

// Shadows and value indicators are drawn later in editor coordinates. Apply
// the same correction as the viewed-component hook, once per ancestor. The
// existing viewport/foreground clips remain in their original coordinates.
inline void applyScrollOverlayCorrection(juce::Graphics& g, const juce::Component& item,
                                         const juce::Component& root)
{
    const auto* context = trackedContext(g);
    if (context == nullptr) return;
    const auto& t = context->transform();
    float dx = 0.0f, dy = 0.0f;
    for (auto* ancestor = &item; ancestor != nullptr && ancestor != &root;
         ancestor = ancestor->getParentComponent())
    {
        // AVA viewport children have no independent scale/rotation. Do not
        // apply an approximate overlay shift to an unrelated transformed tree.
        if (ancestor->isTransformed()) return;
        if (isScrollPaintHook(*ancestor))
        {
            const auto offset = scrollCorrection(ancestor->getPosition(), t.mat00, t.mat11);
            dx += offset.x;
            dy += offset.y;
        }
    }
    if (std::abs(dx) > 0.000001f || std::abs(dy) > 0.000001f)
        g.addTransform(juce::AffineTransform::translation(dx, dy));
}

// Keep the editor's existing dirty-region buffering, but expose the actual
// logical-to-bitmap transform during child painting. The host output remains
// unchanged. Only native macOS backing images use this class.
class EditorBackingImage final : public juce::CachedComponentImage
{
public:
    explicit EditorBackingImage(juce::Component& component) : owner(component) {}
    void paint(juce::Graphics& destination) override
    {
        const auto scale = destination.getInternalContext().getPhysicalPixelScaleFactor();
        const auto bounds = owner.getLocalBounds();
        if (bounds.isEmpty() || !std::isfinite(scale) || scale <= 0.0f) return;
        const auto width = juce::jmax(1, juce::roundToInt(float(bounds.getWidth()) * scale));
        const auto height = juce::jmax(1, juce::roundToInt(float(bounds.getHeight()) * scale));
        if (!image.isValid() || image.getWidth() != width || image.getHeight() != height
            || std::abs(scale - previousScale) > 0.000001f)
        {
            auto type = destination.getInternalContext().getPreferredImageTypeForTemporaryImages();
            image = juce::Image(owner.isOpaque() ? juce::Image::RGB : juce::Image::ARGB,
                                width, height, !owner.isOpaque(), *type);
            valid.clear();
            previousScale = scale;
        }
        if (!image.isValid())
        {
            owner.paintEntireComponent(destination, false);
            return;
        }
        if (!valid.containsRectangle(bounds))
        {
            juce::Graphics raw(image);
            Context tracked(raw.getInternalContext());
            juce::Graphics graphics(tracked);
            graphics.addTransform(juce::AffineTransform::scale(scale));
            for (const auto& r : valid) graphics.excludeClipRegion(r);
            if (!owner.isOpaque())
            {
                tracked.setFill(juce::FillType(juce::Colours::transparentBlack));
                tracked.fillRect(bounds, true);
                graphics.setColour(juce::Colours::black);
            }
            owner.paintEntireComponent(graphics, true);
            valid = juce::RectangleList<int>(bounds);
        }
        destination.setColour(juce::Colours::black.withAlpha(owner.getAlpha()));
        destination.drawImageTransformed(image, juce::AffineTransform::scale(
            float(bounds.getWidth()) / float(width), float(bounds.getHeight()) / float(height)));
    }
    bool invalidateAll() override { valid.clear(); return true; }
    bool invalidate(const juce::Rectangle<int>& area) override
    {
        // The phase-aligned image can contain a partially covered edge pixel.
        // Invalidate its neighbour as well, rather than retaining a stale fringe.
        valid.subtract(area.expanded(1));
        return true;
    }
    void releaseResources() override { image = {}; valid.clear(); }
private:
    juce::Component& owner;
    juce::Image image;
    juce::RectangleList<int> valid;
    float previousScale = 0.0f;
};
}
