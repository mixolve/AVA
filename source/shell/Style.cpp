#include <list>
#include "Style.h"
#include "UiSvg.h"
#include <BinaryData.h>
#include "Editor.h"
#include "EditorStateSchema.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "ValueEditor.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

juce::Path makeUiCornerPath(const juce::Rectangle<float> bounds, const float radius)
{
    const auto requested = radius;
    const auto maximum = juce::jmax(0.0f, juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f);
    juce::Path path;
    path.addRoundedRectangle(bounds, juce::jlimit(0.0f, maximum, requested));
    return path;
}

void paintUiFrame(juce::Graphics& graphics, const juce::Rectangle<float> bounds,
                  const juce::Colour colour, const float thickness, const float radius)
{
    if (bounds.isEmpty()) return;
    const auto stroke = juce::jmax(0.01f, thickness);
    const auto outline = bounds.reduced(stroke * 0.5f);
    if (radius <= 0.0f)
    {
        ava::ui_svg::stroke(graphics, ava::ui_svg::Element::controlFrame, outline, colour, stroke);
        return;
    }
    graphics.setColour(colour);
    graphics.strokePath(makeUiCornerPath(outline, juce::jmax(0.0f, radius - stroke * 0.5f)),
                        juce::PathStrokeType(stroke));
}

juce::Colour uiPanelBackground()
{
    return ava::ui_svg::colourFor(ava::ui_svg::Element::pluginBackground, uiWhite);
}

void paintPluginBackground(juce::Graphics& graphics, juce::Rectangle<int> bounds)
{
    ava::ui_svg::paintPluginBackgroundArtwork(graphics, bounds, uiPanelBackground());
}

void paintSearchField(juce::Graphics& graphics, juce::Rectangle<int> bounds)
{
    // SEARCH is a grey recessed field, not the white inline control editor.
    // Do not use the white SVG search-field-fill as its visible background.
    graphics.setColour(uiGreyLight);
    graphics.fillRect(bounds);
    ava::ui_svg::paintControlRelief(graphics, bounds, true);
}

int getEditorContentInset(const juce::Component&) noexcept
{
    return uiGapDouble;
}

int getDockLength(const bool vertical, const int controls) noexcept
{
    // The compact dock reserves a SCROLL tile before the pinned controls.
    const auto stripLength = 2 * uiGap + (controls + 1) * squareControlSize + controls * uiGap;
    return vertical ? stripLength + uiGap + 2 * (controlBlockPadding + controlBlockFrameThickness)
                    : stripLength;
}

int getEditorWidth(const juce::Component& component) noexcept
{
    if (const auto* editor = dynamic_cast<const AvaAudioProcessorEditor*>(&component))
    {
        const auto& state = editor->getRootWindowState();
        if (editor->isDockOnly())
            return bool(state.getProperty(shell_editor_ui::key("dock_vertical"), false))
                ? squareControlSize + 2 * uiGap
                : getDockLength(false, shell_editor_ui::dockControlCount(state));
        return getExpandedEditorWidth(shell_editor_ui::editorColumns(state));
    }
    return getExpandedEditorWidth();
}

static_assert(maximumExpandedEditorWidth ==
    2 * uiGap + shell_editor_ui::maxEditorColumns * squareControlSize
        + (shell_editor_ui::maxEditorColumns - 1) * uiGap);

int getExpandedEditorWidth(int columns) noexcept
{
    return 2 * uiGap + columns * squareControlSize + (columns - 1) * uiGap;
}

int getEditorHeight(const juce::Component& component) noexcept
{
    if (const auto* editor = dynamic_cast<const AvaAudioProcessorEditor*>(&component))
    {
        if (editor->isDockOnly()) return editor->getMinimumEditorHeight();
        return expandedHeightForRows(shell_editor_ui::editorRows(editor->getRootWindowState()));
    }
    return expandedHeightForRows(defaultEditorRows);
}

namespace
{
// Stable per-component atlas slots are independent of on-screen coordinates.
// Unlike assigning a crop by a tile's X/Y, this does not change its artwork
// when a viewport scrolls, a dock rearranges, or the window is resized.
const juce::Identifier textureIndexKey("__avaTextureIndex");
const juce::Identifier textureTotalKey("__avaTextureTotal");
const juce::Identifier textureColumnsKey("__avaTextureColumns");
const juce::Identifier catalogTextureGroupsKey("__avaCatalogTextureGroups");

juce::Identifier textureKey(int subIndex)
{
    return subIndex < 0 ? textureIndexKey
                        : juce::Identifier(juce::String("__avaTextureSlot_") + juce::String(subIndex));
}

struct TextureAddress
{
    int index = 0;
    int columns = 1;
    int rows = 1;
};

std::optional<TextureAddress> getTextureAddress(juce::Component& component, int subIndex)
{
    AvaAudioProcessorEditor* editor = nullptr;
    for (auto* node = &component; node != nullptr; node = node->getParentComponent())
        if (auto* current = dynamic_cast<AvaAudioProcessorEditor*>(node))
            editor = current; // outermost editor, even for an embedded instance
    if (editor == nullptr) return {};

    auto& editorProperties = editor->getProperties();
    if (!editorProperties.contains(textureTotalKey))
    {
        // Allocate indices once in tree order. Hidden controls are included,
        // so exposing a different page does not renumber the existing atlas.
        int count = 0;
        const auto allocate = [&count](juce::Component& target, int slot)
        {
            auto& properties = target.getProperties();
            const auto key = textureKey(slot);
            if (!properties.contains(key)) properties.set(key, count++);
        };
        const auto collect = [&](const auto& self, juce::Component& item) -> void
        {
            const auto isTile = dynamic_cast<BoxTextButton*>(&item) != nullptr
                || dynamic_cast<ValueBoxComponent*>(&item) != nullptr
                || dynamic_cast<SquareTextLabel*>(&item) != nullptr;
            // CAT tiles are quarters of their 80px parent cell. Their atlas
            // address belongs to the grid, never to the individual module.
            const auto* parent = item.getParentComponent();
            const auto isCatalogTile = parent != nullptr
                && int(parent->getProperties().getWithDefault(catalogTextureGroupsKey, 0)) > 0;
            if (isTile && !isCatalogTile) allocate(item, -1);
            if (auto* slots = dynamic_cast<DockSlotContent*>(&item))
            {
                const auto catalogGroups = int(slots->getProperties().getWithDefault(catalogTextureGroupsKey, 0));
                const auto slotCount = catalogGroups > 0 ? catalogGroups : int(slots->getEmptySlots().size());
                for (int slot = 0; slot < slotCount; ++slot)
                    allocate(item, slot);
            }
            for (auto* child : item.getChildren()) self(self, *child);
        };
        collect(collect, *editor);
        const auto columns = juce::jmax(1, juce::roundToInt(std::ceil(std::sqrt(double(count)))));
        editorProperties.set(textureColumnsKey, columns);
        editorProperties.set(textureTotalKey, count);
    }

    auto& properties = component.getProperties();
    const auto key = textureKey(subIndex);
    if (!properties.contains(key))
    {
        // New quick-access tiles and placeholders can appear after editor
        // construction. Give them new slots without changing older indices.
        const auto next = int(editorProperties.getWithDefault(textureTotalKey, 0));
        properties.set(key, next);
        editorProperties.set(textureTotalKey, next + 1);
    }
    const auto index = int(properties.getWithDefault(key, 0));
    const auto count = int(editorProperties.getWithDefault(textureTotalKey, 1));
    const auto columns = juce::jmax(1, int(editorProperties.getWithDefault(textureColumnsKey, 1)));
    const auto rows = juce::jmax(1, (count + columns - 1) / columns);
    return TextureAddress { index, columns, rows };
}
}

ControlTextureSample resolveControlTextureSample(juce::Rectangle<int> bounds,
                                                   juce::Component* owner, int subIndex)
{
    if (owner != nullptr)
    {
        // CAT: 4 compact modules make up ONE 80x80 texture. Use the grid's
        // permanent atlas address, and crop by the on-grid position of this
        // fill (including its one-pixel frame inset). An empty placeholder
        // uses exactly the same mapping as an occupied CAT tile.
        juce::Component* catalogGrid = nullptr;
        auto gridBounds = bounds;
        if (int(owner->getProperties().getWithDefault(catalogTextureGroupsKey, 0)) > 0)
            catalogGrid = owner;
        else if (auto* parent = owner->getParentComponent(); parent != nullptr
            && int(parent->getProperties().getWithDefault(catalogTextureGroupsKey, 0)) > 0)
        {
            catalogGrid = parent;
            gridBounds = parent->getLocalArea(owner, bounds);
        }

        if (catalogGrid != nullptr)
        {
            const int square = getSquareControlSize(*catalogGrid);
            const int step = square + getUiGap(*catalogGrid);
            const int groups = int(catalogGrid->getProperties().getWithDefault(catalogTextureGroupsKey, 1));
            const int group = juce::jlimit(0, groups - 1, gridBounds.getX() / step);
            if (const auto address = getTextureAddress(*catalogGrid, group))
            {
                const auto invSide = 1.0f / float(square);
                const juce::Rectangle<float> region {
                    float(gridBounds.getX() - group * step) * invSide,
                    float(gridBounds.getY()) * invSide,
                    float(gridBounds.getWidth()) * invSide,
                    float(gridBounds.getHeight()) * invSide
                };
                return { address->index, address->columns, address->rows, region };
            }
        }
        if (const auto address = getTextureAddress(*owner, subIndex))
        {
            return { address->index, address->columns, address->rows };
        }
    }
    // Standalone tiles use the same cached high-resolution texture.
    return {};
}

void paintControlFill(juce::Graphics& graphics, juce::Rectangle<int> bounds,
                      juce::Colour colour, juce::Component* owner, int subIndex)
{
    const auto sample = resolveControlTextureSample(bounds, owner, subIndex);
    ava::ui_svg::paintControlTextureTile(graphics, bounds, colour,
                                        sample.index, sample.columns, sample.rows, sample.region);
}

juce::Colour ControlAppearance::inheritedRangeAccent(const juce::Component& component)
{
    for (auto* current = &component; current != nullptr; current = current->getParentComponent())
        if (current->isColourSpecified(rangeAccentColourId))
            return current->findColour(rangeAccentColourId);
    return juce::Colours::transparentBlack;
}

void ControlAppearance::setGroupRangeAccent(juce::Component& component, juce::Colour colour)
{
    if (component.isColourSpecified(rangeAccentColourId) && component.findColour(rangeAccentColourId) == colour) return;
    component.setColour(rangeAccentColourId, colour);
    component.repaint();
}

void paintInternalControlShape(juce::Graphics& graphics, juce::Rectangle<float> bounds,
                               juce::Colour colour, bool indicator, ava::ui_svg::ColourSource source,
                               bool latched)
{
    const auto element = indicator ? ava::ui_svg::Element::controlIndicator : ava::ui_svg::Element::controlButton;
    ava::ui_svg::fill(graphics, element, bounds, colour, source);
    // A white ACTIVE control and a white PRESS control share the exact same
    // nine-slice depressed bevel and contact-shadow treatment.
    ava::ui_svg::paintControlRelief(graphics, bounds.getSmallestIntegerContainer(),
                                   indicator || latched || ava::ui_svg::isWhiteControlFace(source));
}

std::vector<juce::Component*> getForegroundOccluders(juce::Component& root)
{
    static const juce::Identifier foregroundKey("foregroundOccluder");
    std::vector<juce::Component*> result;
    const auto visit = [&] (const auto& self, juce::Component& parent) -> void
    {
        for (auto* child : parent.getChildren())
            if (child->isVisible())
            {
                if (bool(child->getProperties().getWithDefault(foregroundKey, false))) result.push_back(child);
                else self(self, *child);
            }
    };
    visit(visit, root);
    return result;
}

juce::Rectangle<int> getVisibleControlBounds(const juce::Component& component, const juce::Component& root)
{
    auto bounds = root.getLocalArea(&component, component.getLocalBounds()).getIntersection(root.getLocalBounds());
    if (&component == &root) return bounds;
    for (auto* parent = component.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
    {
        bounds = bounds.getIntersection(root.getLocalArea(parent, parent->getLocalBounds()));
        if (parent == &root) break;
    }
    return bounds;
}

int getUiGap(const juce::Component&) noexcept
{
    return uiGap;
}

int getUiRowGap(const juce::Component& component) noexcept
{
    return getUiGap(component);
}

int getSquareControlSize(const juce::Component&) noexcept
{
    return squareControlSize;
}

int getCompactControlSize(const juce::Component& component) noexcept
{
    return (getSquareControlSize(component) - getUiGap(component)) / 2;
}

namespace
{
juce::Path makeControlBlockTitlePath(juce::Rectangle<int> header, const juce::String& title,
                                     bool centreInkVertically)
{
    // All section headers share the same cap baseline, including when the
    // legacy centreInkVertically flag is set. Letter outlines never move it.
    juce::ignoreUnused(centreInkVertically);
    const auto font = makeUiFont();
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, title.toUpperCase(), 0.0f, 0.0f);
    juce::Path ink;
    glyphs.createPath(ink);
    const auto inkBounds = ink.getBounds();
    const auto metrics = getUiTextVerticalMetrics();
    const auto textArea = header.reduced(uiGap, 0).toFloat();
    if (!inkBounds.isEmpty() && !textArea.isEmpty())
    {
        constexpr float verticalInset = 2.0f;
        const auto maxHalfHeight = juce::jmax(1.0f, textArea.getHeight() * 0.5f - verticalInset);
        // Fit against fixed cap height, not a letter-dependent ink extent.
        const auto scale = juce::jmin(1.0f,
            juce::jmin(textArea.getWidth() / inkBounds.getWidth(),
                       maxHalfHeight / (metrics.capHeight * 0.5f)));
        const auto x = textArea.getCentreX() - inkBounds.getCentreX() * scale;
        const auto y = textArea.getCentreY() - metrics.capCentreY * scale;
        ink.applyTransform(juce::AffineTransform::scale(scale).translated(x, y));
        return ink;
    }
    return {};
}
}

void paintControlBlockFrame(juce::Graphics& graphics, juce::Rectangle<int> bounds, const juce::String& title,
                            juce::Colour colour, bool hovered, bool collapsed, bool centreInkVertically)
{
    if (bounds.isEmpty()) return;
    const auto header = bounds.withHeight(controlBlockHeaderHeight);
    const auto effectiveColour = hovered ? ava::ui_svg::paletteColour(ava::ui_svg::Palette::hoverFill)
        : (colour == uiWhite ? uiWhite : uiGreyDark);
    graphics.setColour(effectiveColour);
    graphics.fillRect(header);
    ava::ui_svg::paintControlRelief(graphics, header, false);
    graphics.setColour(hovered ? ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::hover)
        : effectiveColour == uiGreyDark ? uiWhite : ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    paintControlTextInk(graphics, makeControlBlockTitlePath(header, title, centreInkVertically), {});
    if (collapsed) return;
    const auto thickness = juce::jmin(controlBlockFrameThickness, juce::jmin(bounds.getWidth(), bounds.getHeight()));
    graphics.setColour(effectiveColour);
    graphics.fillRect(bounds.withWidth(thickness));
    graphics.fillRect(bounds.withLeft(bounds.getRight() - thickness));
    graphics.fillRect(bounds.withHeight(thickness));
    graphics.fillRect(bounds.withTop(bounds.getBottom() - thickness));
}

bool isHoverInversionReady(juce::Component& component, const bool hovering, const char* region)
{
    // Only the paint state is delayed. Mouse gestures, focus and dragging
    // still run on their original synchronous handlers.
    const auto prefix = juce::String("ava.ui.hover.") + region + ".";
    const juce::Identifier requested(prefix + "requested");
    const juce::Identifier shown(prefix + "shown");
    const juce::Identifier generation(prefix + "generation");
    auto& properties = component.getProperties();
    if (!hovering)
    {
        if (bool(properties.getWithDefault(requested, false)))
        {
            properties.set(requested, false);
            properties.set(shown, false);
            // Discard a pending reveal even if the pointer returns immediately.
            properties.set(generation, int(properties.getWithDefault(generation, 0)) + 1);
        }
        return false;
    }
    if (!bool(properties.getWithDefault(requested, false)))
    {
        const int current = int(properties.getWithDefault(generation, 0)) + 1;
        properties.set(generation, current);
        properties.set(requested, true);
        properties.set(shown, false);
        juce::Timer::callAfterDelay(50,
            [safe = juce::Component::SafePointer<juce::Component>(&component),
             requested, shown, generation, current]
            {
                if (safe == nullptr) return;
                auto& state = safe->getProperties();
                if (bool(state.getWithDefault(requested, false))
                    && int(state.getWithDefault(generation, 0)) == current)
                {
                    state.set(shown, true);
                    repaintValueOverlay(*safe);
                }
            });
    }
    return bool(properties.getWithDefault(shown, false));
}

juce::Rectangle<int> getControlTextBounds(const juce::Component& component, juce::Rectangle<int> bounds) noexcept
{
    bool top = true, bottom = true, known = false;
    int innerSize = RangeIndicator::bottomControlSize(component, bounds);
    if (bool(component.getProperties().getWithDefault("passiveTextControl", false)))
    { top = bottom = false; known = true; }
    if (const auto* value = dynamic_cast<const ValueBoxComponent*>(&component))
    {
        if (const auto* field = value->findParentComponentOfClass<ParameterField>())
        {
            top = field->hasTopInternalControls(); bottom = field->hasBottomInternalControls();
            innerSize = field->getBottomIndicatorSize();
        }
        else { top = value->hasTopInternalControls(); bottom = value->hasBottomInternalControls(); }
        known = true;
    }
    else if (const auto* field = dynamic_cast<const ParameterField*>(&component))
    {
        top = field->hasTopInternalControls(); bottom = field->hasBottomInternalControls();
        innerSize = field->getBottomIndicatorSize(); known = true;
    }
    else if (const auto* button = dynamic_cast<const BoxTextButton*>(&component))
    { top = false; bottom = button->hasBottomInternalControls(); known = true; }
    const auto compact = bounds.getHeight() <= getCompactControlSize(component) + 2
        && bounds.getWidth() <= getCompactControlSize(component) + 2;
    if (compact && !known) top = bottom = false;
    constexpr int side = controlEdgeInset;
    const auto topInset = top ? controlEdgeInset + innerSize + controlInnerGap : controlEdgeInset;
    const auto bottomInset = bottom ? controlEdgeInset + innerSize + controlInnerGap : controlEdgeInset;
    auto text = juce::Rectangle<int>(bounds.getX() + side, bounds.getY() + topInset,
        juce::jmax(0, bounds.getWidth() - 2 * side), juce::jmax(0, bounds.getHeight() - topInset - bottomInset));
    if (component.getProperties().contains("textTopInset"))
        text.setTop(bounds.getY() + int(component.getProperties()["textTopInset"]));
    if (component.getProperties().contains("textBottomInset"))
        text.setBottom(bounds.getBottom() - int(component.getProperties()["textBottomInset"]));
    if (component.getProperties().contains("textSideInset"))
    {
        const auto inset = int(component.getProperties()["textSideInset"]);
        text.setLeft(bounds.getX() + inset); text.setRight(bounds.getRight() - inset);
    }
    return text;
}
