#pragma once

#include "Controls.h"

class AccessoryButton;

class ParameterField : public juce::Component
{
public:
    virtual juce::String getTitleText() const = 0;

    struct Action
    {
        juce::String label;
        std::function<void()> action;
        std::function<bool()> isActive = {};
        juce::String help {};
        juce::String slotTarget {}; // the parameter that Ctrl+Shift+click puts into a host slot
        bool passive = false; // only shows a state
        int slotChoice = -1; // the list item it picks; -1 switches the parameter on and off
    };
    // The extra buttons of the control. They are read in the menu cell; only a
    // tile of three rows also keeps them in its last row.
    void setActions(const std::vector<Action>& newActions);
    void setActionEnabled(const juce::String& label, bool enabled);
    InternalControlButton* getActionButton(const juce::String& label) const;
    void mirrorActions(const ParameterField& source);
    // The menu buttons that switch a parameter, so DOCK can rebuild them without this page.
    juce::Array<juce::var> describeParameterActions() const;
    void restoreParameterActions(const juce::var& saved, juce::AudioProcessorValueTreeState& state);
    // Two more kinds of menu buttons: one bound to a parameter, others owned by the caller.
    void setAccessory(AccessoryButton* button);
    const AccessoryButton* getAccessory() const noexcept { return accessory; }
    void addMenuButton(juce::Button& button);

    // Buttons that stand on the tile itself: in the value row, or instead of
    // the name when the tile has "nameTabs".
    void setTileButtons(std::initializer_list<Action> buttons);
    void setTileButtonText(int index, const juce::String& text);

    // A value that only shows in the menu cell.
    void setMenuValue(std::unique_ptr<ParameterField> value);
    ParameterField* getMenuValue() const noexcept { return menuValue.get(); }
    // Another control whose value this one also shows in the menu cell.
    void addMenuValue(ParameterField& value) { linkedMenuValues.emplace_back(&value); }
    const std::vector<juce::Component::SafePointer<ParameterField>>& getLinkedMenuValues() const noexcept { return linkedMenuValues; }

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
    static MenuItem makeMenuItem(juce::Button& button);
    std::vector<MenuItem> getMenuItems();

    // Turns the tile into a bare value inside another tile or in the menu cell.
    void embedValue(bool withName = false);
    void attachValue(ValueBoxComponent& value) { tileValue = &value; }

    void setBypassIndicatorVisible(bool visible)
    {
        bypassIndicatorVisible = visible;
        layoutButtons(getLocalBounds());
        repaint();
    }
    bool isBypassIndicatorVisible() const noexcept { return bypassIndicatorVisible; }
    // The last row of a three-row tile: its actions and BP.
    bool hasFooter() const noexcept;
    bool hasBypass() const noexcept;
    juce::Rectangle<int> getBypassIndicatorBounds(juce::Rectangle<int> bounds) const;
    int getLayoutCellSpan() const noexcept { return int(getProperties().getWithDefault("layoutCellSpan", 1)); }
    void repaintButtonHover(const juce::Component& button);

    void modifierKeysChanged(const juce::ModifierKeys& modifiers) override
    {
        repaint();
        juce::Component::modifierKeysChanged(modifiers);
    }

protected:
    void layoutButtons(juce::Rectangle<int> bounds);

private:
    std::unique_ptr<InternalControlButton> makeButton(const Action& action);
    void bindAction(InternalControlButton& button, const Action& action);

    juce::Component::SafePointer<ValueBoxComponent> tileValue;
    std::unique_ptr<ParameterField> menuValue;
    std::vector<juce::Component::SafePointer<ParameterField>> linkedMenuValues;
    AccessoryButton* accessory = nullptr;
    std::vector<std::unique_ptr<InternalControlButton>> actions, tileButtons;
    std::vector<juce::Component::SafePointer<juce::Button>> menuButtons;
    bool bypassIndicatorVisible = true;
};

namespace parameter_control_support
{
void configureHiddenSlider(juce::Slider& slider);
HostSlotGesture::Assignment makeSlotAssignment(juce::Component& source, const juce::String& local);

inline bool isOn(const juce::RangedAudioParameter& parameter) { return parameter.getValue() >= 0.5f; }
void setWithGesture(juce::RangedAudioParameter& parameter, float plainValue);
// Buttons that switch a parameter: on and off, or to one item of a list.
ParameterField::Action makeToggleAction(juce::RangedAudioParameter& parameter, const juce::String& label,
                                        const juce::String& help = {});
ParameterField::Action makeChoiceAction(juce::RangedAudioParameter& parameter, int choice, const juce::String& label);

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
