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
    juce::ignoreUnused(vertical);
    return stripLength;
}

int getEditorWidth(const juce::Component& component) noexcept
{
    if (const auto* editor = dynamic_cast<const AvaAudioProcessorEditor*>(&component))
    {
        const auto& state = editor->getWindowGeometryState();
        if (editor->isDockOnly())
            return bool(state.getProperty(shell_editor_ui::key("dock_vertical"), false))
                ? squareControlSize + 2 * uiGap
                : getDockLength(false, editor->getDisplayedDockCount());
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
        return expandedHeightForRows(shell_editor_ui::editorRows(editor->getWindowGeometryState()));
    }
    return expandedHeightForRows(defaultEditorRows);
}

ControlTextureSample resolveControlTextureSample(juce::Rectangle<int> bounds,
                                                   juce::Component* owner, int /*subIndex*/)
{
    if (owner == nullptr) return {};
    AvaAudioProcessorEditor* root = nullptr;
    AvaAudioProcessorEditor* unitView = nullptr;
    for (auto* node = owner; node != nullptr; node = node->getParentComponent())
        if (auto* editor = dynamic_cast<AvaAudioProcessorEditor*>(node))
        {
            if (unitView == nullptr) unitView = editor;
            root = editor;
        }
    if (root == nullptr) return {};

    // Use the logical, unscrolled position of the fill, never a component ID
    // or the order in which an instance allocated its controls. An empty slot
    // and a control placed in that slot have exactly the same address.
    auto position = root->getLocalPoint(owner, bounds.getPosition());
    for (auto* parent = owner->getParentComponent(); parent != nullptr && parent != root;
         parent = parent->getParentComponent())
        if (auto* viewport = dynamic_cast<juce::Viewport*>(parent))
            position += viewport->getViewPosition();

    // Hash both signed coordinates using unsigned arithmetic. The existing
    // atlas crop/cache remains unchanged; tile indices must be non-negative.
    const auto x = juce::uint32(position.x);
    const auto y = juce::uint32(position.y);
    const auto unitSeed = juce::uint32(int(unitView->getRootWindowState().getProperty(
        shell_editor_ui::controlTextureSeedKey, 0)));
    const auto index = (x * 0x9e3779b1u ^ y * 0x85ebca77u ^ unitSeed) & 0x7fffffffu;
    return { static_cast<int>(index), 1, 1 };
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

juce::Colour controlNameAccent(const juce::Component& component)
{
    if (isManualControlSelected(component))
        if (const auto* editor = component.findParentComponentOfClass<AvaAudioProcessorEditor>())
            return juce::Colour(module_colours::read(editor->getRootWindowState()).dockColour);
    return ControlAppearance::inheritedRangeAccent(component);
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
    const auto titleArea = header.reduced(uiGap, 0);
    if (getTextPixelWidth(makeUiFont(), title.toUpperCase()) > titleArea.getWidth())
        drawLoopingText(graphics, title.toUpperCase(), titleArea, makeUiFont(),
                        juce::Justification::centred, 0.0, 0.0f, true, true);
    else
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

bool reservesInternalControlRow(const juce::Component& component, juce::Rectangle<int> bounds) noexcept
{
    // Compact catalog cells and dedicated three-line status displays are
    // not standard parameter/action tiles.
    if (bounds.getHeight() < getSquareControlSize(component) - 1
        || bounds.getWidth() <= getCompactControlSize(component) + 2
        || bool(component.getProperties().getWithDefault("threeLineStatusText", false))
        || component.getProperties().contains("hostSlotTileTitle")) return false;
    return dynamic_cast<const ValueBoxComponent*>(&component) != nullptr
        || dynamic_cast<const ParameterField*>(&component) != nullptr
        || dynamic_cast<const BoxTextButton*>(&component) != nullptr
        || dynamic_cast<const SquareTextLabel*>(&component) != nullptr;
}

juce::Rectangle<int> getControlTextBounds(const juce::Component& component, juce::Rectangle<int> bounds) noexcept
{
    const bool embedded = bool(component.getProperties().getWithDefault("embeddedValueRow", false));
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
        else {
            top = false; bottom = value->hasBottomInternalControls();
        }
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
    if (reservesInternalControlRow(component, bounds))
    {
        top = false;
        bottom = true;
        innerSize = controlContentRowHeight(bounds.getHeight());
    }
    constexpr int side = controlEdgeInset;
    const auto topInset = top ? controlEdgeInset + innerSize + controlInnerGap : controlEdgeInset;
    const auto bottomInset = bottom ? controlEdgeInset + innerSize + controlInnerGap : controlEdgeInset;
    auto text = juce::Rectangle<int>(bounds.getX() + side, bounds.getY() + topInset,
        juce::jmax(0, bounds.getWidth() - 2 * side), juce::jmax(0, bounds.getHeight() - topInset - bottomInset));
    if (embedded) text = bounds;
    if (component.getProperties().contains("textTopInset"))
        text.setTop(bounds.getY() + int(component.getProperties()["textTopInset"]));
    if (component.getProperties().contains("textBottomInset"))
        text.setBottom(bounds.getBottom() - int(component.getProperties()["textBottomInset"]));
    if (component.getProperties().contains("textSideInset"))
    {
        const auto inset = int(component.getProperties()["textSideInset"]);
        text.setLeft(bounds.getX() + inset); text.setRight(bounds.getRight() - inset);
    }
    if (component.getProperties().contains("textRightInset"))
        text.setRight(bounds.getRight() - int(component.getProperties()["textRightInset"]));
    if (bool(component.getProperties().getWithDefault("singleRowTextFace", false)))
        text.setHeight(juce::jmin(text.getHeight(), controlContentRowHeight(bounds.getHeight())));
    return text;
}
