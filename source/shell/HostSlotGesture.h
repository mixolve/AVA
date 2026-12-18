#pragma once
#include "UiSvg.h"
#include "HostSlotAssignmentResult.h"
#include <functional>
#include <memory>
#include <utility>

// The assignment chord owns the whole mouse gesture. In particular it must
// not also reset a value, activate a push, or start a drag on macOS.
class HostSlotGesture final
{
public:
    using Assignment = std::function<ava::HostSlotAssignmentResult()>;
    static bool matches(juce::ModifierKeys mods) noexcept
    {
        if (!(mods.isLeftButtonDown() || mods.isRightButtonDown())) return false;
        if (mods.isAltDown()) return false;
#if JUCE_MAC
        // The native Ctrl-click path may report a right click. Recover the
        // physical chord at mouse-down if the peer dropped the Ctrl flag.
        const auto physical = juce::ModifierKeys::getCurrentModifiersRealtime();
        if (mods.isCommandDown() || physical.isCommandDown() || physical.isAltDown()) return false;
        return (mods.isCtrlDown() || physical.isCtrlDown())
            && (mods.isShiftDown() || physical.isShiftDown());
#else
        return mods.isCtrlDown() && mods.isShiftDown();
#endif
    }
    bool begin(juce::Component& owner, const juce::MouseEvent& event,
               juce::Rectangle<int> region, Assignment assignment)
    {
        pending = matches(event.mods);
        action = {};
        if (!pending) return false;
        bounds = region.getIntersection(owner.getLocalBounds());
        if (owner.isEnabled() && bounds.contains(event.getEventRelativeTo(&owner).getPosition()))
            action = std::move(assignment);
        return true;
    }
    bool isActive() const noexcept { return pending; }
    bool finish(juce::Component& owner, const juce::MouseEvent& event)
    {
        if (!std::exchange(pending, false)) return false;
        auto callback = std::exchange(action, {});
        if (!callback || !owner.isEnabled() || event.mouseWasDraggedSinceMouseDown()
            || !bounds.contains(event.getEventRelativeTo(&owner).getPosition())) return true;
        const auto area = bounds;
        const auto safe = juce::Component::SafePointer<juce::Component>(&owner);
        const auto result = callback();
        if (result != ava::HostSlotAssignmentResult::unchanged && safe != nullptr)
        {
            // Same frame and 140 ms cadence as SEARCH. White confirms
            // assignment; FF9999 confirms removal of an existing binding.
            flash.reset();
            flash = std::make_unique<Flash>(*safe, area, result);
            flash->show();
        }
        return true;
    }
private:
    class Flash final : public juce::Component, private juce::Timer
    {
    public:
        Flash(juce::Component& source, juce::Rectangle<int> region, ava::HostSlotAssignmentResult result)
            : target(&source), localRegion(region),
              colour(result == ava::HostSlotAssignmentResult::removed ? juce::Colour(0xffff9999u)
                  : ava::ui_svg::paletteColour(ava::ui_svg::Palette::searchFlash))
        {
            setInterceptsMouseClicks(false, false);
            setWantsKeyboardFocus(false);
            setAlwaysOnTop(true);
            getProperties().set("passiveIndicator", true);
            setComponentID("ava-host-slot-flash");
        }
        void show()
        {
            if (target == nullptr) return;
            // ValueBox paints its entire face in paintOverChildren. A child
            // of that box is covered by the face, even when brought to front.
            // Place the flash at the window level and follow the action.
            auto* root = target->getTopLevelComponent();
            if (root == nullptr || root == target.getComponent()) return;
            root->addAndMakeVisible(*this);
            if (!updateBounds()) { setVisible(false); return; }
            toFront(false);
            startTimer(140);
        }
        void paint(juce::Graphics& g) override
        {
            if ((phase % 2) != 0) return;
            ava::ui_svg::stroke(g, ava::ui_svg::Element::controlFrame,
                frame.toFloat().reduced(1.0f),
                colour, 2.0f,
                ava::ui_svg::ColourSource::state);
        }
    private:
        juce::Component::SafePointer<juce::Component> target;
        juce::Rectangle<int> localRegion, frame;
        const juce::Colour colour;
        int phase = 0;
        bool updateBounds()
        {
            auto* root = getParentComponent();
            if (target == nullptr || root == nullptr || !target->isShowing()
                || !root->isParentOf(target.getComponent())) return false;
            const auto region = root->getLocalArea(target.getComponent(), localRegion);
            auto clipped = region.getIntersection(root->getLocalBounds());
            for (auto* c = target.getComponent(); c != nullptr && c != root; c = c->getParentComponent())
                clipped = clipped.getIntersection(root->getLocalArea(c, c->getLocalBounds()));
            if (clipped.isEmpty()) return false;
            frame = region.translated(-clipped.getX(), -clipped.getY());
            setBounds(clipped);
            return true;
        }
        void timerCallback() override
        {
            if (++phase >= 8 || !updateBounds()) { stopTimer(); setVisible(false); }
            else repaint();
        }
    };
    bool pending = false;
    juce::Rectangle<int> bounds;
    Assignment action;
    std::unique_ptr<Flash> flash;
};

// Native graph windows do not have an AVA editor as an ancestor. Resolve
// their local parameter IDs through the owning module's persistent session.
class HostSlotAssignmentScope
{
public:
    virtual ~HostSlotAssignmentScope() = default;
    virtual ava::HostSlotAssignmentResult assignHostSlot(const juce::String&) = 0;
    static HostSlotGesture::Assignment forComponent(juce::Component& component)
    {
        const auto id = component.getProperties().getWithDefault("oscParameterId", {}).toString();
        if (id.isEmpty()) return {};
        for (auto* parent = component.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
            if (dynamic_cast<HostSlotAssignmentScope*>(parent) != nullptr)
                return [safe = juce::Component::SafePointer<juce::Component>(parent), id]
                {
                    auto* scope = dynamic_cast<HostSlotAssignmentScope*>(safe.getComponent());
                    return scope != nullptr ? scope->assignHostSlot(id) : ava::HostSlotAssignmentResult::unchanged;
                };
        return {};
    }
};
