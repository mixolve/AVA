#pragma once

#include "Metrics.h"
#include "UiSvg.h"
#include "../modules/shared/ParameterFormatting.h"

#include <JuceHeader.h>
#include <vector>
#include <optional>

void paintPluginBackground(juce::Graphics& graphics, juce::Rectangle<int> bounds);
void paintSearchField(juce::Graphics&, juce::Rectangle<int> bounds);
void paintControlBlockFrame(juce::Graphics&, juce::Rectangle<int>, const juce::String& title,
                            juce::Colour colour = juce::Colour(0xffffffff), bool hovered = false,
                            bool collapsed = false, bool centreInkVertically = false);
int getEditorContentInset(const juce::Component& component) noexcept;
int getEditorHeight(const juce::Component& component) noexcept;
int getEditorWidth(const juce::Component& component) noexcept;
int getExpandedEditorWidth(int columns = viewportControlColumns) noexcept;
int getDockLength(bool vertical, int controls = viewportControlColumns) noexcept;

inline constexpr int defaultUiCornerRadius = 0;
juce::Path makeUiCornerPath(juce::Rectangle<float> bounds, float radius = defaultUiCornerRadius);
void paintUiFrame(juce::Graphics& graphics, juce::Rectangle<float> bounds,
                  juce::Colour colour, float thickness, float radius = defaultUiCornerRadius);

bool isManualControlSelected(const juce::Component& component);

void paintInternalControlShape(juce::Graphics&, juce::Rectangle<float>, juce::Colour, bool indicator,
                               ava::ui_svg::ColourSource = ava::ui_svg::ColourSource::artwork,
                               bool latched = false);


inline juce::Colour uiDisabledColour()
{
    return ava::ui_svg::paletteColour(ava::ui_svg::Palette::disabled);
}

inline juce::Colour paintInternalControl(juce::Graphics& g, juce::Rectangle<int> bounds,
                                         bool enabled, bool active = false, bool pressed = false,
                                         bool hovered = false, bool indicator = false,
                                         bool persistentToggle = false)
{
    using ava::ui_svg::ColourSource;
    const auto visual = enabled
        ? ava::ui_svg::controlFaceVisual(active, pressed, hovered)
        : ava::ui_svg::ControlFaceVisual { ColourSource::state, false };
    const auto colour = !enabled ? uiDisabledColour() : juce::Colour(0xffbbbbbb);
    // Both PRESS and ACTIVE pass the same source to the same bevel painter.
    paintInternalControlShape(g, bounds.toFloat(), colour, indicator, visual.source,
                              enabled && active && persistentToggle && !indicator);
    return ava::ui_svg::textColourFor(visual.source);
}

std::vector<juce::Component*> getForegroundOccluders(juce::Component& root);
juce::Rectangle<int> getVisibleControlBounds(const juce::Component& component, const juce::Component& root);

int getUiGap(const juce::Component& component) noexcept;
int getUiRowGap(const juce::Component& component) noexcept;
int getSquareControlSize(const juce::Component& component) noexcept;
int getCompactControlSize(const juce::Component& component) noexcept;

inline constexpr int standardControlTextZoneHeight = 44;
inline constexpr int maximumStoredEditorDimension = 4096;
inline constexpr int rowHeight = 30;
inline constexpr float uiFontSize = 22.0f;

juce::Colour uiPanelBackground();
inline const auto uiWhite = juce::Colour(0xffffffff);
inline const auto uiIndicatorActive = juce::Colour(0xffbbbbbb);
inline const auto uiIndicatorInactive = juce::Colour(0xffbbbbbb);
inline const auto uiIndicatorDisabled = juce::Colour(0xff888888);
inline const auto uiGreyLight = juce::Colour(0xffbbbbbb);
inline const auto uiGreyDark = juce::Colour(0xff444444);
// Construct each colour independently: cross-TU dynamic initialisation can
// otherwise copy a not-yet-initialised inline colour in Windows builds.

#include "ControlAppearance.h"

juce::Typeface::Ptr getUiTypeface();
juce::FontOptions makeUiFontOptions();
juce::Font makeUiFont();
// Fixed vertical reference for the whole UI font. Never centre a caption using
// its own ink bounds: e.g. the lower stroke of Cyrillic Щ moves the entire line.
struct UiTextVerticalMetrics
{
    float capCentreY = 0.0f;
    float capHeight = 1.0f;
};
UiTextVerticalMetrics getUiTextVerticalMetrics();
struct UiTextLine
{
    juce::Path ink;
    juce::AffineTransform transform;
};
UiTextLine makeUiTextLine(const juce::Font&, const juce::String&, juce::Rectangle<float>,
                          juce::Justification, float capCentreY, bool curtailed = false);
juce::Rectangle<int> getUiEditingTextBand(const juce::Font&, juce::Rectangle<int> face,
                                          juce::Rectangle<int> nativeLine, bool multiline, bool inlineEdit);
bool drawSearchDisplayText(juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                           const juce::Font&, double elapsedSeconds, bool startAtBeginning = false);
bool reservesInternalControlRow(const juce::Component&, juce::Rectangle<int>) noexcept;
juce::Rectangle<int> getControlTextBounds(const juce::Component& component, juce::Rectangle<int> bounds) noexcept;
bool drawCompactControlText(juce::Graphics& graphics, const juce::String& text,
                            juce::Rectangle<int> bounds,
                            juce::Justification justification = juce::Justification::centred,
                            std::optional<juce::Colour> cacheColour = std::nullopt);
using ava::ui_svg::paintControlTextInk;
juce::String visibleControlCaption(const juce::String& text);
class MarqueeClock
{
public:
    double elapsedSeconds(const juce::String& text);
    void reset() { lastText.clear(); }

private:
    juce::String lastText;
    double startedAtMs = 0.0;
};

bool drawSquareControlText(juce::Graphics& graphics, const juce::String& text,
                           juce::Rectangle<int> bounds,
                           juce::Justification justification, double elapsedSeconds,
                           bool hyphenateTwoLineCaption = false,
                           std::optional<juce::Colour> cacheColour = std::nullopt);
bool drawMultilineStatusText(juce::Graphics& graphics, const juce::String& text,
                             juce::Rectangle<int> bounds, double elapsedSeconds);
int getTextPixelWidth(const juce::Font& font, const juce::String& text);
bool drawLoopingText(juce::Graphics& graphics,
                     const juce::String& text,
                     const juce::Rectangle<int>& bounds,
                     const juce::Font& font,
                     juce::Justification justification,
                     double elapsedSeconds,
                     float verticalOffset = 0.0f,
                     bool startAtBeginning = false,
                     bool withRelief = false,
                     std::optional<juce::Colour> cacheColour = std::nullopt);
// pending must belong to component, so both share the same lifetime.
void scheduleMarqueeRepaint(juce::Component& component, bool& pending);
using ava::modules::parameters::formatFixedDecimalValue;
using ava::modules::parameters::formatRangeDecimalValue;
using ava::modules::parameters::parseNumericInput;
double findNearestChoiceIndex(double targetValue, const juce::StringArray& choices, const juce::String& enteredText);
void clearKeyboardFocus(juce::Component& component);
bool isMouseHovering(const juce::Component& component) noexcept;
bool isMouseHovering(const juce::Component& component,juce::Rectangle<int> region) noexcept;
// Visual inversion appears 50 ms after pointer entry; never delays click handling.
bool isHoverInversionReady(juce::Component& component, bool hovering, const char* region = "main");
bool isEmptyEditorBackground(const juce::Component* component);

inline juce::Rectangle<int> getInternalControlStrip(const juce::Component& component, juce::Rectangle<int> bounds)
{
    const auto caption = getControlTextBounds(component, bounds);
    auto strip = bounds.reduced(controlEdgeInset).withX(caption.getX()).withWidth(caption.getWidth());
    const auto top = caption.getBottom() + controlInnerGap;
    strip.setTop(juce::jlimit(strip.getY(), strip.getBottom(), top));
    return strip;
}

inline void paintEmptyInternalControlStrip(juce::Graphics& g, const juce::Component& component,
                                           juce::Rectangle<int> bounds)
{
    if (!reservesInternalControlRow(component, bounds)) return;
    const auto strip = getInternalControlStrip(component, bounds);
    if (!strip.isEmpty())
        paintInternalControl(g, strip, false, false, false, false, true);
}

inline juce::Rectangle<int> controlStripCell(juce::Rectangle<int> strip, int slot, int columns)
{
    if (columns <= 1)
        return strip;

    slot = juce::jlimit(0, columns - 1, slot);
    const auto usable = juce::jmax(0, strip.getWidth() - controlInnerGap * (columns - 1));
    const auto left = strip.getX() + usable * slot / columns + controlInnerGap * slot;
    const auto right = strip.getX() + usable * (slot + 1) / columns + controlInnerGap * slot;
    return {left, strip.getY(), right - left, strip.getHeight()};
}

bool drawEmbeddedButtonText(juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                            juce::Colour colour = juce::Colour(0xff222222), double elapsedSeconds = 0.0);

juce::Colour controlNameAccent(const juce::Component&);

inline juce::Rectangle<int> paintControlTextButton(juce::Graphics& g, juce::Rectangle<int> bounds, bool hovered = false, bool active = false, bool pressed = false, juce::Colour normal = juce::Colour(0xffbbbbbb), bool persistentToggleOn = false, bool informationalReadout = false, juce::Colour* captionColour = nullptr, juce::Colour nameAccent = juce::Colours::transparentBlack)
{
    using ava::ui_svg::ColourSource;
    const auto base = !nameAccent.isTransparent() ? nameAccent : normal == uiIndicatorDisabled ? uiDisabledColour() : normal;
    const auto idle = normal == uiWhite ? ColourSource::selected
        : normal == uiIndicatorDisabled || !nameAccent.isTransparent() ? ColourSource::state : ColourSource::artwork;
    const auto visual = ava::ui_svg::controlFaceVisual(active, pressed, hovered, idle);
    ava::ui_svg::fill(g, ava::ui_svg::Element::controlBody, bounds.toFloat(), base, visual.source);
    // PRESS and ACTIVE share the same selected state, recessed SVG profile,
    // contact shadow treatment and 2px caption offset.
    const bool depressed = visual.depressed || persistentToggleOn || informationalReadout;
    ava::ui_svg::paintControlRelief(g, bounds, depressed);
    const auto textColour = ava::ui_svg::textColourFor(visual.source);
    if (captionColour != nullptr) *captionColour = textColour;
    g.setColour(textColour);
    return depressed ? bounds.withTrimmedTop(2) : bounds;
}
