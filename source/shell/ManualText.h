#pragma once
#include <JuceHeader.h>
#include "DragCursor.h"
#include "Metrics.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <functional>
#include <memory>
#include <vector>

// Bounded two-axis dragging of overflowing painted text. Each field owns
// its pixel offset; there is no clock, wraparound or arrow button.
namespace ava::manual_text
{
inline constexpr const char* dragId = "ava-manual-text-drag";
inline constexpr const char* helpShieldId = "ava-control-help-shield";
inline bool panModifier(juce::ModifierKeys mods) noexcept
{
    return mods.isCtrlDown() && !mods.isShiftDown() && !mods.isAltDown()
#if JUCE_MAC
        && !mods.isCommandDown()
#endif
        ;
}
inline const juce::Identifier stateKey { "ava.manualTextState" };
struct Field
{
    juce::Rectangle<int> bounds;
    juce::String text;
    int offset = 0, maximum = 0;
    bool seen = false, panOnly = false;
};
struct State;
class DragTarget final : public juce::Component
{
public:
    DragTarget(juce::Component& ownerIn, State& stateIn);
    bool hitTest(int x, int y) override;
    juce::Component* getTextOwner() const noexcept { return owner.getComponent(); }
    bool isPanningField(juce::Rectangle<int> bounds) const noexcept
    { return armed && !forwarding && heldField == bounds; }
    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    juce::Point<int> ownerPoint(juce::Point<int> p) const;
    bool pointVisible(juce::Point<int> p) const;
    bool helpMode() const;
    juce::Component* underlying(juce::Point<int> p);
    juce::MouseEvent routed(const juce::MouseEvent&, juce::Component&, bool down) const;
    juce::Component::SafePointer<juce::Component> owner, clickTarget, hoverTarget;
    State& state;
    juce::Rectangle<int> heldField;
    juce::ModifierKeys downMods;
    int initialOffset = 0;
    DragCursor cursor;
    bool armed = false, dragging = false, forwarding = false, lookingThrough = false;
};
struct State final : juce::DynamicObject
{
    std::vector<Field> fields;
    std::unique_ptr<DragTarget> target;
    bool pending = false;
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
inline DragTarget::DragTarget(juce::Component& c, State& s) : owner(&c), state(s)
{
    setComponentID(dragId);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    getProperties().set("passiveIndicator", true);
    setAlwaysOnTop(true);
}
inline juce::Point<int> DragTarget::ownerPoint(juce::Point<int> p) const
{
    if (owner != nullptr) return owner->getLocalPoint(this, p);
    return {};
}
inline bool DragTarget::pointVisible(juce::Point<int> p) const
{
    if (owner == nullptr || !owner->isShowing()) return false;
    // Respect all viewport/parent clipping, even for passive or disabled fields
    // whose drag target lives on an enabled ancestor instead of the field.
    for (auto* c = owner.getComponent(); c != nullptr; c = c->getParentComponent())
        if (!c->getLocalBounds().contains(c->getLocalPoint(this, p))) return false;
    return true;
}
inline bool DragTarget::helpMode() const
{
    for (auto* c = owner.getComponent(); c != nullptr; c = c->getParentComponent())
        for (auto* child : c->getChildren())
            if (child->getComponentID() == helpShieldId && child->isVisible()) return true;
    return false;
}
inline bool DragTarget::hitTest(int x, int y)
{
    if (lookingThrough || !pointVisible({ x, y })) return false;
    const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
    // Plain drags go straight to the original control (including sorting).
    if (!panModifier(mods)) return false;
    const auto local = ownerPoint({ x, y });
    const bool inspecting = helpMode();
    for (const auto& f : state.fields)
        if (f.maximum > 0 && f.bounds.contains(local) && (!inspecting || f.panOnly)) return true;
    return false;
}
inline juce::Component* DragTarget::underlying(juce::Point<int> p)
{
    juce::ScopedValueSetter<bool> guard(lookingThrough, true);
    auto* parent = getParentComponent();
    if (parent == nullptr) return nullptr;
    // The help shield stays in charge of inspection mode. Do not forward
    // a click on the displayed explanation back into that shield.
    auto* hit = parent->getComponentAt(parent->getLocalPoint(this, p));
    return hit != nullptr && hit->getComponentID() != helpShieldId
        && hit->getComponentID() != dragId ? hit : nullptr;
}
inline juce::MouseEvent DragTarget::routed(const juce::MouseEvent& e, juce::Component& target, bool down) const
{
    const auto relative = e.getEventRelativeTo(&target);
    return juce::MouseEvent(e.source, down ? relative.getMouseDownPosition().toFloat() : relative.position,
        down ? downMods : e.mods, e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY,
        &target, &target, down ? e.mouseDownTime : e.eventTime,
        relative.getMouseDownPosition().toFloat(), e.mouseDownTime, e.getNumberOfClicks(),
        !down && e.mouseWasDraggedSinceMouseDown());
}
inline void DragTarget::mouseMove(const juce::MouseEvent& e)
{
    auto* target = helpMode() ? nullptr : underlying(e.getPosition());
    for (const auto& f : state.fields)
        if (f.panOnly && f.bounds.contains(ownerPoint(e.getPosition()))) { target = nullptr; break; }
    if (hoverTarget.getComponent() != target)
    {
        if (hoverTarget != nullptr) hoverTarget->mouseExit(e.getEventRelativeTo(hoverTarget.getComponent()));
        hoverTarget = target;
        if (hoverTarget != nullptr) hoverTarget->mouseEnter(e.getEventRelativeTo(hoverTarget.getComponent()));
    }
    if (hoverTarget != nullptr) hoverTarget->mouseMove(e.getEventRelativeTo(hoverTarget.getComponent()));
}
inline void DragTarget::mouseExit(const juce::MouseEvent& e)
{
    auto target = hoverTarget; hoverTarget = nullptr;
    if (target != nullptr) target->mouseExit(e.getEventRelativeTo(target.getComponent()));
}
inline void DragTarget::mouseDown(const juce::MouseEvent& e)
{
    cursor.end();
    armed = dragging = forwarding = false;
    clickTarget = nullptr;
    // JUCE on macOS can report the physical Ctrl+left button as right.
    auto mods = e.mods;
#if JUCE_MAC
    // A native Ctrl+left event can arrive as a right click without Ctrl.
    // Keep the physical keyboard chord, including Shift which belongs to SL.
    const auto physical = juce::ModifierKeys::getCurrentModifiersRealtime();
    mods = juce::ModifierKeys(mods.getRawFlags() | (physical.getRawFlags()
        & (juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier
            | juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier)));
#endif
    if (!(mods.isLeftButtonDown() || mods.isRightButtonDown()) || !panModifier(mods)) return;
    const auto local = ownerPoint(e.getPosition());
    for (const auto& f : state.fields)
        if (f.maximum > 0 && f.bounds.contains(local) && (!helpMode() || f.panOnly))
        {
            heldField = f.bounds; initialOffset = f.offset;
            downMods = mods; armed = true;
            if (!f.panOnly) clickTarget = underlying(e.getPosition());
            return;
        }
}
inline void DragTarget::mouseDrag(const juce::MouseEvent& e)
{
    if (!armed || owner == nullptr) return;
    const auto delta = e.getOffsetFromDragStart();
    if (!dragging && !forwarding)
    {
        if (e.getDistanceFromDragStart() < 4) return;
        // Capture the Ctrl chord at mouse-down for the entire pan. Never
        // forward a drag into a reorder, reset or delete gesture.
        dragging = true;
        cursor.holdVisibleHand(e);
    }
    if (forwarding)
    {
        if (clickTarget != nullptr) clickTarget->mouseDrag(routed(e, *clickTarget, false));
        return;
    }
    for (auto& f : state.fields)
        if (f.bounds == heldField)
        {
            // Both axes scroll the same single-line text run. Left/up advance,
            // right/down retreat. Combine the displacements continuously so
            // changing drag direction cannot jump between axis offsets.
            const auto movement = delta.x + delta.y;
            const auto next = juce::jlimit(0, f.maximum, initialOffset - movement);
            if (f.offset != next) { f.offset = next; owner->repaint(); }
            return;
        }
}
inline void DragTarget::mouseUp(const juce::MouseEvent& e)
{
    cursor.end();
    const bool wasArmed = std::exchange(armed, false);
    const bool wasDragging = std::exchange(dragging, false);
    const bool wasForwarding = std::exchange(forwarding, false);
    if (!wasArmed || clickTarget == nullptr) return;
    auto target = clickTarget; clickTarget = nullptr;
    if (wasForwarding) { target->mouseUp(routed(e, *target, false)); return; }
    if (helpMode() || wasDragging || e.mouseWasDraggedSinceMouseDown()
        || !heldField.contains(ownerPoint(e.getPosition()))) return;
    // A simple click is not a text pan. Deliver the original control gesture
    // only after distinguishing it from a drag (no parameter preview on down).
    if (!target->isEnabled() || !target->isShowing()
        || target->isCurrentlyBlockedByAnotherModalComponent()) return;
    const auto down = routed(e, *target, true);
    const auto up = routed(e, *target, false);
    if (auto* text = dynamic_cast<juce::TextEditor*>(target.getComponent())) text->grabKeyboardFocus();
    if (target != nullptr) target->mouseDown(down);
    if (target != nullptr) target->mouseUp(up);
    if (target != nullptr && e.getNumberOfClicks() == 2) target->mouseDoubleClick(up);
}
inline void DragTarget::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (helpMode()) return;
    if (auto* target = underlying(e.getPosition()))
        target->mouseWheelMove(e.getEventRelativeTo(target), wheel);
}
inline juce::Component* targetParent(juce::Component& owner)
{
    for (auto* c = &owner; c != nullptr; c = c->getParentComponent())
    {
        bool self = false, children = false;
        c->getInterceptsMouseClicks(self, children);
        if (c->isEnabled() && children) return c;
    }
    return nullptr;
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
inline juce::String cellWindow(const juce::String& text, int start)
{
    if (text.length() <= 7) return text;
    const auto last = text.length() - 6;
    start = juce::jlimit(0, last, start);
    // Always reserve exactly one character for the overflow marker.
    return text.substring(start, start + 6) + "*";
}
// Scope a real component paint, not a temporary glyph/image cache. The target
// is installed asynchronously: never mutate the component tree during paint.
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
        if (outer) if (auto* s = stateFor(c)) for (auto& f : s->fields) f.seen = !clip.isEmpty() && !clip.intersects(f.bounds);
    }
    ~Scope()
    {
        paintOwner = previous;
        paintPanOnly = previousPanOnly;
        limitCellLines = previousCellLimit;
        if (!outer) return;
        auto* s = stateFor(owner);
        if (s == nullptr) return;
        s->fields.erase(std::remove_if(s->fields.begin(), s->fields.end(), [](const Field& f){ return !f.seen; }), s->fields.end());
        if ((s->target == nullptr && s->fields.empty()) || s->pending) return;
        auto* parent = targetParent(owner);
        if (s->target != nullptr && s->target->getParentComponent() == parent
            && (parent == nullptr || s->target->getBounds() == parent->getLocalBounds())
            && s->target->isVisible() == (parent != nullptr && !s->fields.empty())) return;
        s->pending = true;
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::Component>(&owner)]
        {
            if (safe == nullptr) return;
            auto* state = stateFor(*safe);
            if (state == nullptr) return;
            state->pending = false;
            auto* currentParent = targetParent(*safe);
            if (state->target == nullptr && !state->fields.empty() && currentParent != nullptr)
                state->target = std::make_unique<DragTarget>(*safe, *state);
            if (state->target != nullptr)
            {
                if (currentParent != nullptr)
                {
                    if (state->target->getParentComponent() != currentParent)
                        currentParent->addChildComponent(state->target.get());
                    state->target->setBounds(currentParent->getLocalBounds());
                }
                state->target->setVisible(currentParent != nullptr && !state->fields.empty());
            }
        });
    }
private:
    juce::Component* previous;
    juce::Component& owner;
    bool outer, previousPanOnly, previousCellLimit;
};
inline bool isPresentationTarget(const juce::Component* c)
{
    return c != nullptr && (c->getComponentID() == dragId || c->getComponentID() == helpShieldId
        || c->getComponentID() == "ava-host-slot-flash");
}
inline bool hasNoContentChildren(const juce::Component& c)
{
    for (auto* child : c.getChildren()) if (!isPresentationTarget(child)) return false;
    return true;
}
// Draw the entire run translated inside a fixed clip. Measure using the same
// metrics as the renderer; the last pixel is reachable without blank overshoot.
template<class Measure, class Draw>
inline bool draw(const juce::String& text, juce::Rectangle<int> bounds,
                 juce::Justification justification, Measure measure, Draw paint)
{
    if (text.isEmpty() || bounds.isEmpty()) return false;
    const int width = juce::jmax(0, int(std::ceil(double(measure(text)))));
    const bool capped = needsCellPan(text);
    if (!capped && (limitCellLines || width <= bounds.getWidth()))
    { paint(text, bounds, justification, bounds); return false; }
    Field local; local.bounds = bounds; local.text = text;
    Field* field = &local;
    if (paintOwner != nullptr)
    {
        auto* state = stateFor(*paintOwner, true);
        auto it = std::find_if(state->fields.begin(), state->fields.end(), [&](const Field& f){ return f.bounds == bounds; });
        if (it == state->fields.end()) { state->fields.push_back(local); field = &state->fields.back(); }
        else
        {
            field = &*it;
            if (field->text != text)
            {
                field->text = text;
                if (state->target == nullptr || !state->target->isPanningField(bounds)) field->offset = 0;
            }
        }
    }
    field->seen = true;
    field->panOnly = paintPanOnly;
    if (capped)
    {
        // A fixed seven-character window pans over the original string.
        // Drag offsets are pixels; the visible window advances in characters.
        const auto step = juce::jmax(1, juce::roundToInt(double(width) / text.length()));
        const auto last = text.length() - 6;
        field->maximum = last * step;
        field->offset = juce::jlimit(0, field->maximum, field->offset);
        const auto first = juce::jlimit(0, last, field->offset / step);
        paint(cellWindow(text, first), bounds, justification, bounds);
    }
    else
    {
        field->maximum = width - bounds.getWidth();
        field->offset = juce::jlimit(0, field->maximum, field->offset);
        paint(text, bounds.translated(-field->offset, 0).withWidth(width),
              juce::Justification::centredLeft, bounds);
    }
    return true; // keep overflowing runs out of static caption caches
}
}
