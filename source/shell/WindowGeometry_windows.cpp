#include "WindowGeometry.h"

#if ! JUCE_MAC
namespace window_geometry
{
std::vector<SnapTarget> getScreenSnapTargets()
{
    std::vector<SnapTarget> targets;
    for (const auto& display : juce::Desktop::getInstance().getDisplays().displays)
        targets.push_back({ toSnapBounds(display.userBounds.toNearestInt()), true });
    return targets;
}
}
#endif

#if JUCE_WINDOWS
#include <windows.h>

namespace window_geometry
{
namespace
{

HWND getWindow(juce::Component& component)
{
    auto* view = static_cast<HWND>(component.getWindowHandle());
    return view != nullptr ? GetAncestor(view, GA_ROOT) : nullptr;
}
}

bool canMoveNativeWindow(juce::Component& component)
{
    if (dynamic_cast<juce::AudioProcessorEditor*>(&component) == nullptr) return true;
    auto* window = getWindow(component);
    RECT content {};
    if (window == nullptr || IsZoomed(window) || !GetClientRect(window, &content)) return false;
    const auto logical = juce::Desktop::getInstance().getDisplays().physicalToLogical(
        juce::Rectangle<int>(content.left, content.top, content.right-content.left, content.bottom-content.top));
    const auto editor = component.getScreenBounds();
    return editor.getWidth() >= logical.getWidth() * 0.65 && editor.getHeight() >= logical.getHeight() * 0.65;
}

juce::Rectangle<int> getBounds(juce::Component& component)
{
    RECT bounds {};
    if (auto* window = getWindow(component); window != nullptr && GetWindowRect(window, &bounds))
        return juce::Desktop::getInstance().getDisplays().physicalToLogical(
            juce::Rectangle<int>(bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top));
    return component.getTopLevelComponent()->getScreenBounds();
}

void setPosition(juce::Component& component, juce::Point<int> position)
{
    if (auto* window = getWindow(component))
    {
        const auto physical = juce::Desktop::getInstance().getDisplays().logicalToPhysical(position.toFloat()).roundToInt();
        SetWindowPos(window, nullptr, physical.x, physical.y, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    }
}

void syncAuxiliaryWindow(juce::Component& component, juce::Component* owner,
                         bool pinned, bool raise)
{
    auto* window = getWindow(component);
    auto* hostWindow = owner != nullptr ? getWindow(*owner) : nullptr;
    if (window == nullptr || window == hostWindow) return;

    const auto isTopmost = [](HWND handle) {
        return handle != nullptr && (GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    };
    const bool topmost = pinned || isTopmost(hostWindow);
    // Windows has only two z-order groups. If both windows are topmost, keep
    // the pinned auxiliary above its editor without activating it.
    bool belowHost = false;
    if (pinned && hostWindow != nullptr && isTopmost(hostWindow))
        for (auto* above = GetWindow(window, GW_HWNDPREV); above != nullptr;
             above = GetWindow(above, GW_HWNDPREV))
            if (above == hostWindow) { belowHost = true; break; }

    if (raise || belowHost || topmost != isTopmost(window))
        SetWindowPos(window, topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (raise && !topmost)
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void returnAuxiliaryKeyboardFocus(juce::Component& component, juce::Component& owner,
                                  bool pinned)
{
    auto* window = getWindow(component);
    auto* target = static_cast<HWND>(owner.getWindowHandle());
    if (window == nullptr || target == nullptr || GetAncestor(target, GA_ROOT) == window
        || GetAncestor(GetFocus(), GA_ROOT) != window) return;
    // The normal editor is already registered with the host's keyboard route.
    // Restore that route, then restore the graph's z-order without activation.
    if (auto* peer = owner.getPeer()) peer->grabFocus();
    if (GetAncestor(GetFocus(), GA_ROOT) != window)
        syncAuxiliaryWindow(component, &owner, pinned, true);
}

void returnAuxiliaryKeyboardFocusToHost(juce::Component& component, void* hostHandle, bool pinned)
{
    auto* window = getWindow(component);
    auto* target = static_cast<HWND>(hostHandle);
    if (window == nullptr || target == nullptr || !IsWindow(target)
        || GetAncestor(target, GA_ROOT) == window || GetAncestor(GetFocus(), GA_ROOT) != window) return;
    SetForegroundWindow(GetAncestor(target, GA_ROOT));
    SetFocus(target);
    if (GetAncestor(GetFocus(), GA_ROOT) != window) syncAuxiliaryWindow(component, nullptr, pinned, true);
}

}
#elif ! JUCE_MAC
namespace window_geometry
{
bool canMoveNativeWindow(juce::Component& component) { return component.getTopLevelComponent()->isOnDesktop(); }

juce::Rectangle<int> getBounds(juce::Component& component)
{
    return component.getTopLevelComponent()->getScreenBounds();
}
void setPosition(juce::Component& component, juce::Point<int> position)
{
    auto* top = component.getTopLevelComponent();
    if (top->isOnDesktop())
        top->setTopLeftPosition(position);
}

void syncAuxiliaryWindow(juce::Component& component, juce::Component* owner,
                         bool pinned, bool raise)
{
    const bool topmost = pinned || (owner != nullptr && owner->isAlwaysOnTop());
    if (component.isAlwaysOnTop() != topmost) component.setAlwaysOnTop(topmost);
    if (raise) component.toFront(false);
}

void returnAuxiliaryKeyboardFocus(juce::Component& component, juce::Component& owner,
                                  bool pinned)
{
    if (auto* peer = component.getPeer(); peer != nullptr && peer->isFocused())
        if (auto* target = owner.getPeer(); target != nullptr && target != peer)
        {
            target->grabFocus();
            if (!peer->isFocused()) syncAuxiliaryWindow(component, &owner, pinned, true);
        }
}

void returnAuxiliaryKeyboardFocusToHost(juce::Component&, void*, bool) {}

}
#endif
