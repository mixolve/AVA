#pragma once
#include <JuceHeader.h>
#include "Metrics.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Each painted text field retains its own bounded horizontal scroll position.
namespace ava::manual_text
{
// Side margin of every text run inside its field.
inline constexpr int textInset = 4;
// Very narrow fields give the margin up before the text itself.
inline int insetFor(int fieldWidth, int markerWidth) noexcept
{
    return juce::jlimit(0, textInset, (fieldWidth - 3 * markerWidth) / 2);
}
inline constexpr const char* helpShieldId = "ava-control-help-shield";
inline const juce::Identifier stateKey { "ava.manualTextState" };
struct Field
{
    juce::Rectangle<int> bounds;
    juce::String text;
    double offset = 0.0;
    int maximum = 0;
    bool seen = false, panOnly = false;
};
struct State final : juce::DynamicObject
{
    std::vector<Field> fields;
};
inline State* stateFor(juce::Component& c, bool create = false)
{
    auto* result = dynamic_cast<State*>(c.getProperties()[stateKey].getDynamicObject());
    if (result == nullptr && create)
    {
        result = new State();
        c.getProperties().set(stateKey, juce::var(result));
    }
    return result;
}
inline thread_local juce::Component* paintOwner = nullptr;
inline thread_local bool paintPanOnly = false;
inline thread_local bool limitCellLines = false;

// The cap is a display rule for one-cell tiles, not a value formatter.
// Do not infer it from the width of a text rectangle: a narrow button inside
// a multi-cell tile or an analyzer readout is not a one-cell tile.
inline bool isSingleCell(const juce::Component& component) noexcept
{
    return component.getWidth() == squareControlSize
        && component.getHeight() == squareControlSize;
}
inline bool isInsideSingleCell(const juce::Component& component) noexcept
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
    {
        if (isSingleCell(*c)) return true;
        if (c->getWidth() > squareControlSize || c->getHeight() > squareControlSize) return false;
    }
    return false;
}
inline bool needsCellPan(const juce::String& text)
{
    return limitCellLines && text.length() > 7;
}
// Scope a real component paint, including partial paint passes.
class Scope final
{
public:
    explicit Scope(juce::Component& c, juce::Rectangle<int> clip = {}, bool panOnly = false,
                   bool singleCellLines = false)
        : previous(paintOwner), owner(c), outer(previous != &c), previousPanOnly(paintPanOnly),
          previousCellLimit(limitCellLines)
    {
        paintOwner = &c;
        paintPanOnly = panOnly || (!outer && previousPanOnly);
        limitCellLines = !paintPanOnly && (singleCellLines || (!outer && previousCellLimit));
        if (outer)
            if (auto* s = stateFor(c))
                for (auto& f : s->fields) f.seen = !clip.isEmpty() && !clip.intersects(f.bounds);
    }
    ~Scope()
    {
        paintOwner = previous;
        paintPanOnly = previousPanOnly;
        limitCellLines = previousCellLimit;
        if (outer)
            if (auto* s = stateFor(owner))
                s->fields.erase(std::remove_if(s->fields.begin(), s->fields.end(),
                    [](const Field& f) { return !f.seen; }), s->fields.end());
    }
private:
    juce::Component* previous;
    juce::Component& owner;
    bool outer, previousPanOnly, previousCellLimit;
};
inline bool isPresentationTarget(const juce::Component* c)
{
    return c != nullptr && (c->getComponentID() == helpShieldId
        || c->getComponentID() == "ava-host-slot-flash");
}
inline bool hasNoContentChildren(const juce::Component& c)
{
    for (auto* child : c.getChildren()) if (!isPresentationTarget(child)) return false;
    return true;
}

// Reserve room for a marker in every overflowing text run. Single-cell captions
// retain their seven-character convention; larger fields use their actual width.
template<class Measure, class Draw>
inline bool draw(const juce::String& text, juce::Rectangle<int> bounds,
                 juce::Justification justification, Measure measure, Draw paint)
{
    if (text.isEmpty() || bounds.isEmpty()) return false;
    const auto fieldBounds = bounds; // wheel target and offset identity
    bounds = bounds.reduced(insetFor(bounds.getWidth(), int(measure("*"))), 0);
    const auto length = text.length();
    const auto width = double(measure(text));
    const bool capped = needsCellPan(text);
    if (length == 1 || (!capped && width <= bounds.getWidth()))
    {
        paint(text, bounds.toFloat(), justification, bounds);
        return false;
    }

    // The marker is fixed at the end of the visible field. The original
    // glyph run moves underneath a fixed clip, using the full pixel offset.
    if (bounds.getWidth() < 2)
    {
        paint("*", bounds.toFloat(), justification, bounds);
        return false;
    }
    const auto markerWidth = juce::jlimit(1, bounds.getWidth() - 1, int(measure("*")));
    auto contentWidth = bounds.getWidth() - markerWidth;
    if (capped)
        contentWidth = juce::jlimit(1, contentWidth, int(measure(text.substring(0, 6))));
    auto window = bounds.withSizeKeepingCentre(contentWidth + markerWidth, bounds.getHeight());
    if (justification.testFlags(juce::Justification::left)) window.setX(bounds.getX());
    if (justification.testFlags(juce::Justification::right)) window.setX(bounds.getRight() - window.getWidth());
    const auto content = window.removeFromLeft(contentWidth);
    const auto marker = window;

    Field local;
    local.bounds = fieldBounds;
    local.text = text;
    Field* field = &local;
    if (paintOwner != nullptr)
    {
        auto* state = stateFor(*paintOwner, true);
        auto it = std::find_if(state->fields.begin(), state->fields.end(),
            [&](const Field& f) { return f.bounds == fieldBounds; });
        if (it == state->fields.end())
        {
            state->fields.push_back(local);
            field = &state->fields.back();
        }
        else
        {
            field = &*it;
            if (field->text != text)
            {
                field->text = text;
                field->offset = 0.0;
            }
        }
    }
    field->seen = true;
    field->panOnly = paintPanOnly;
    field->maximum = juce::jmax(0, int(std::ceil(width)) - contentWidth);
    field->offset = juce::jlimit(0.0, double(field->maximum), field->offset);
    const auto run = content.toFloat().translated(-float(field->offset), 0.0f).withWidth(float(width));
    paint(text, run, juce::Justification::centredLeft, content);
    paint("*", marker.toFloat(), juce::Justification::centred, marker);
    return true; // overflowing runs must not enter static caption caches
}
}
