#pragma once

#include "Controls.h"

class AccessoryButton;

class ParameterField : public juce::Component
{
public:
    ~ParameterField() override;
    virtual juce::String getTitleText() const = 0;
    void setBottomAccessory(AccessoryButton* accessory);
    // A button that is shown in the menu cell and not on the tile.
    void addMenuButton(juce::Button& button);
    void enableQuickActions(ValueBoxComponent& value);
    bool hasQuickButton() const noexcept;
    bool hasQuickActions() const noexcept;
    bool hasQuickBypass() const noexcept;
    int getQuickActionCount() const noexcept;
    juce::Rectangle<int> primaryTextBounds(juce::Rectangle<int> bounds) const;
    juce::Rectangle<int> secondaryTextBounds(juce::Rectangle<int> bounds) const;
    bool quickActionsOpen() const noexcept { return hasQuickActions() && quickOpen; }
    bool quickSharesFooter() const;
    void setQuickEditing(bool editing);
    bool isQuickActionAt(juce::Point<int> p) const noexcept
    { return hasQuickActions() && quickButton->isVisible() && quickButton->getBounds().contains(p); }
    juce::Rectangle<int> quickActionCell(juce::Rectangle<int> bounds, int slot, int count) const;
    const AccessoryButton* getBottomAccessory() const noexcept { return bottomAccessory; }
    void setBottomComponent(juce::Component& component);
    void setBottomValue(std::unique_ptr<ParameterField> component);
    ParameterField* getBottomValue() const noexcept { return ownedBottomValue.get(); }
    const ParameterField* getMenuValue() const noexcept { return menuValue.get(); }
    void setSecondBottomValue(std::unique_ptr<ParameterField> component);
    ParameterField* getSecondBottomValue() const noexcept { return secondBottomValue.get(); }
    // A value that only shows on the MENU page.
    void setMenuValue(std::unique_ptr<ParameterField> component);
    // With a menu value, MENU shares the footer with BP instead of hiding it.
    bool keepsIndicatorsInFooter() const noexcept { return menuValue != nullptr; }
    void mirrorBottomActions(const ParameterField& source);
    // Another control whose value this one also shows in the MENU cell.
    void addMenuValue(ParameterField& value) { linkedMenuValues.emplace_back(&value); }
    const std::vector<juce::Component::SafePointer<ParameterField>>& getLinkedMenuValues() const noexcept { return linkedMenuValues; }
    // What the MENU page holds, for the MENU cell in the top left corner.
    struct MenuItem
    {
        juce::String caption, help;
        std::function<void()> click;
        std::function<bool()> active, enabled;
        std::function<juce::String()> title {}; // a name that changes with the state
        bool passive = false; // only shows a state
        std::function<void(juce::Point<int>)> drop {}; // the button can be dragged onto something
        std::function<HostSlotGesture::Assignment()> slot {}; // Ctrl+Shift+click puts it into a host slot
    };
    std::vector<MenuItem> getMenuItems();
    ParameterField* getMenuField() const noexcept { return menuValue.get(); }
    struct BottomAction { juce::String label; std::function<void()> action; std::function<bool()> isActive = {}; int slot = -1; bool passive = false; juce::String slotTarget {}; bool pinned = false; juce::String help {}; };
    void setBottomActions(std::initializer_list<BottomAction> actions);
    void setPermanentFooterActions(bool enabled);
    void setMiddleAction(BottomAction action);
    void setMiddleActions(std::initializer_list<BottomAction> actions);
    void setMiddleActionText(int index, const juce::String& text);
    int getMiddleActionCount() const noexcept { return int(middleActions.size()); }
    // Temporarily replace the existing indicator row without discarding its
    // actions, state, or callbacks (used by the SEARCH clipboard controls).
    void setTemporaryBottomActions(std::initializer_list<BottomAction> actions);
    void clearTemporaryBottomActions();
    void setBottomActionEnabled(const juce::String& label, bool enabled);
    void setBypassIndicatorVisible(bool visible)
    {
        bypassIndicatorVisible = visible;
        layoutBottomAccessory(getLocalBounds());
        repaint();
    }
    bool isBypassIndicatorVisible() const noexcept { return bypassIndicatorVisible; }
    void setRangeIndicatorsVisible(bool visible) { rangeIndicatorsVisible = visible; repaint(); }
    bool areRangeIndicatorsVisible() const noexcept { return rangeIndicatorsVisible; }
    void setBottomIndicatorSize(int size)
    {
        bottomIndicatorSize = juce::jmax(1, size);
        layoutBottomAccessory(getLocalBounds());
        repaint();
    }
    int getBottomIndicatorSize() const noexcept;
    int getBottomComponentCount() const noexcept;
    bool hasBottomInternalControls() const noexcept;
    juce::Rectangle<int> getBypassIndicatorBounds(juce::Rectangle<int> bounds) const;
    // Layout for the filled bottom-row text indicators (one or several).
    // Adjacent zones share the standard gap, including the slot/bypass markers.
    juce::Rectangle<int> getBottomTextZone(juce::Rectangle<int> bounds, int index = 0, int count = 1) const;
    int getLayoutCellSpan() const noexcept { return int(getProperties().getWithDefault("layoutCellSpan", 1)); }

    // Draw embedded-action hover with the existing indicator routine at the
    // field level: the 1px outline extends beyond the button's own bounds.
    void paintOverChildren(juce::Graphics& graphics) override;
    void repaintBottomHover(const juce::Component& button);

    void modifierKeysChanged(const juce::ModifierKeys& modifiers) override
    {
        repaint();
        juce::Component::modifierKeysChanged(modifiers);
    }

protected:
    void layoutBottomAccessory(juce::Rectangle<int> bounds);

private:
    std::unique_ptr<InternalControlButton> quickButton;
    std::unique_ptr<ParameterField> menuValue;
    std::vector<std::unique_ptr<InternalControlButton>> middleActions;
    juce::Component::SafePointer<ValueBoxComponent> quickValue;
    bool quickOpen = false, quickEditing = false;
    // Registered only while MENU is open.
    struct OutsideAction final : juce::MouseListener
    {
        explicit OutsideAction(ParameterField& fieldIn) : field(fieldIn) {}
        void mouseDown(const juce::MouseEvent& event) override { dismiss(event); }
        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails&) override { dismiss(event); }
        void dismiss(const juce::MouseEvent& event)
        {
            if (event.eventComponent != &field && !field.isParentOf(event.eventComponent)) field.setQuickOpen(false);
        }
        ParameterField& field;
    } outsideAction {*this};
    void setQuickOpen(bool open);
    bool permanentFooterActions = false;
    bool rangeIndicatorsVisible = true;
    int bottomIndicatorSize = 8;
    AccessoryButton* bottomAccessory = nullptr;
    std::vector<juce::Component::SafePointer<juce::Button>> menuButtons;
    std::vector<juce::Component::SafePointer<ParameterField>> linkedMenuValues;
    juce::Component::SafePointer<juce::Component> bottomComponent;
    std::unique_ptr<ParameterField> ownedBottomValue, secondBottomValue;
    std::vector<std::unique_ptr<juce::Button>> bottomActions;
    std::vector<std::unique_ptr<juce::Button>> temporaryBottomActions;
    bool bypassIndicatorVisible = true;
};

namespace parameter_control_support
{
void configureHiddenSlider(juce::Slider& slider);
HostSlotGesture::Assignment makeSlotAssignment(juce::Component& source, const juce::String& local);
inline void applySliderValue(juce::Component& owner,
                             juce::Slider& slider,
                             ValueBoxComponent* valueBox,
                             const double value,
                             const bool sendNotification)
{
    slider.setValue(value, sendNotification ? juce::sendNotificationSync
                                            : juce::dontSendNotification);

    if (valueBox != nullptr)
        valueBox->repaint();

    owner.repaint();

    if (auto* parent = owner.getParentComponent())
        parent->repaint();
}
ValueBoxComponent::BottomIndicator makeParameterToggleIndicator(juce::RangedAudioParameter* parameter);
void bindBypassIndicator(ValueBoxComponent& value, std::function<juce::String()> parameterId,
                         juce::AudioProcessorValueTreeState& state);
void bindParameterIndicators(ValueBoxComponent& value, juce::Component& source,
    std::function<juce::String()> parameterId,
    std::function<juce::RangedAudioParameter*()> parameter,
    juce::AudioProcessorValueTreeState& state);
}
