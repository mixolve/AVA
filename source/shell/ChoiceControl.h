#pragma once

#include "ParameterEditing.h"

#include <functional>
#include <memory>
#include <vector>

class ChoiceField : public ParameterField
{
public:
    void setInteractionEnabled(bool enabled);
    bool isInteractionEnabled() const noexcept { return interactionEnabled; }
    void setSelectionHighlighted(bool selected) { valueBox->setSelectionHighlighted(selected); }
    bool isSelectionHighlighted() const noexcept { return valueBox->isSelectionHighlighted(); }
    void setToggleAppearance(bool enabled) { valueBox->getProperties().set("persistentToggle", enabled); valueBox->repaint(); }
    bool hasToggleAppearance() const { return bool(valueBox->getProperties().getWithDefault("persistentToggle", false)); }
    void resized() override;
    void setIdleLabelVisible(bool visible);
    juce::String getTitleText() const override { return titleText; }
    const juce::StringArray& getChoiceItems() const noexcept { return items; }
    bool isChoiceEnabled(int index) const
    { return !juce::isPositiveAndBelow(index, int(itemEnabled.size())) || itemEnabled[size_t(index)]; }
    void bindParameterIndicators(juce::AudioProcessorValueTreeState* state, const juce::String& parameterId = {});
    void setTitleText(const juce::String& text);
    std::function<juce::String(int, const juce::String&)> displayFormatter;
    std::function<void()> onValueChanged;
    std::function<void()> onResetRequested;

protected:
    explicit ChoiceField(const juce::String& title);
    void setItems(const juce::StringArray& items);
    void setDisplayIndex(int index);
    int getDisplayIndex() const noexcept;
    void setDisplayItemEnabled(int index, bool enabled);
    void resetSelection();

    juce::String titleText;
    juce::Slider choiceSlider;
    std::unique_ptr<ValueBoxComponent> valueBox;
    juce::StringArray items;
    juce::String overrideText;
    std::vector<bool> itemEnabled;
    std::function<void(int)> selectionChanged;
    int defaultDisplayIndex = 0;
    bool interactionEnabled = true;

private:
    int previousIndex = 0;
    bool updatingSelection = false;
};

class ChoiceControl final : public ChoiceField
{
public:
    using Attachment = juce::ParameterAttachment;
    ChoiceControl(juce::AudioProcessorValueTreeState& state, const juce::String& parameterId,
                  const juce::String& title);
    ~ChoiceControl() override;
    void detach() noexcept;
    void rebind(juce::AudioProcessorValueTreeState& state);
    int getSelectedChoiceIndex() const noexcept;
    const juce::String& getParameterId() const noexcept { return parameterId; }
    juce::AudioProcessorValueTreeState* getBoundState() const noexcept { return boundState; }
    void setSelectedChoiceIndex(int index, bool sendNotification);
    void setChoices(const juce::StringArray& choices);
    void setChoiceEnabled(int index, bool enabled);
    void setOverrideText(const juce::String& text);
    void clearOverrideText();

private:
    void commitSelection(int displayIndex);
    juce::String parameterId;
    juce::AudioParameterChoice* parameter = nullptr;
    std::unique_ptr<Attachment> attachment;
    juce::StringArray choices;
    juce::AudioProcessorValueTreeState* boundState = nullptr;
    bool gestureActive = false;
};

class LocalChoiceControl final : public ChoiceField
{
public:
    LocalChoiceControl(const juce::String& title, const juce::StringArray& choices, int defaultIndex);
    int getSelectedChoiceIndex() const noexcept { return getDisplayIndex(); }
    void setSelectedChoiceIndex(int index, bool sendNotification);
    void setChoiceEnabled(int index, bool enabled) { setDisplayItemEnabled(index, enabled); }
    void setAlwaysUseChoiceList(bool enabled) { alwaysUseChoiceList = enabled; valueBox->setAlwaysUseChoiceList(enabled); }
    bool usesChoiceListWithTwoOptions() const noexcept { return alwaysUseChoiceList; }
    void setChoices(const juce::StringArray& choices);
private:
    bool alwaysUseChoiceList = false;
};

// A list of two items bound to an on/off parameter.
std::unique_ptr<LocalChoiceControl> makeSwitchList(juce::RangedAudioParameter& parameter,
                                                   const juce::String& title, const juce::StringArray& choices);

// A UI-only continuous parameter. The existing ValueBox / RangeIndicator handles
// unbounded pointer dragging; without discrete choices the value is clamped,
// never wrapped to the opposite end.
class LocalContinuousControl final : public ParameterField
{
public:
    explicit LocalContinuousControl(const juce::String& title);
    ~LocalContinuousControl() override;
    juce::String getTitleText() const override { return titleText; }
    void setTitleText(const juce::String& text);
    // What the third line reads instead of SCRL.
    void setValueText(const juce::String& text);
    double getValue() const noexcept { return slider.getValue(); }
    void setValue(double normalized, bool sendNotification = false);
    void setInteractionEnabled(bool enabled);
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resized() override;
    std::function<void()> onValueChanged;
    // Body click steps the associated viewport by exactly one tile/row.
    // Dragging the rail still uses the continuous range indicator.
    std::function<void(int)> onStepRequested;
    void setNameDragAction(std::function<void(const juce::MouseEvent&, bool)> action)
    { valueBox->onNameDrag = std::move(action); valueBox->repaint(); }
    void setDropHighlighted(bool highlighted) { valueBox->setDragTargetHighlighted(highlighted); }
    void setSelectionHighlighted(bool selected) { valueBox->setSelectionHighlighted(selected); }
    void setNameAction(std::function<void()> action) { valueBox->onNameClick = std::move(action); valueBox->repaint(); }
    void finishScrollGesture() { flushPendingScroll(); }
    void stepByClick(int direction)
    {
        flushPendingScroll();
        if (interactionEnabled && onStepRequested) onStepRequested(direction);
    }

private:
    bool interactionEnabled = true;
    void queueScroll();
    void flushPendingScroll();
    void cancelPendingScroll() noexcept;
    bool scrollPending = false;
    unsigned scrollGeneration = 0;
    juce::String titleText;
    juce::String valueText { "SCRL" };
    juce::Slider slider;
    std::unique_ptr<ValueBoxComponent> valueBox;
};

class PushControl final : public ChoiceField
{
public:
    explicit PushControl(const juce::String& title, bool showStateIndicators = true);
    void setRestingState(bool active) { valueBox->setMomentaryRestingState(active); }
    bool getRestingState() const noexcept { return valueBox->getMomentaryRestingState(); }
    void setDisplayText(const juce::String& text) { overrideText=text;valueBox->repaint(); }
    void setDragAction(std::function<void(const juce::MouseEvent&, bool)> action, std::function<void()> cancelled = {})
    { valueBox->onMomentaryDrag = std::move(action); valueBox->onMomentaryDragCancelled = std::move(cancelled); }
    void setDragTargetHighlighted(bool highlighted) { valueBox->setDragTargetHighlighted(highlighted); }
    void setNameAction(std::function<void()> action) { valueBox->onNameClick = std::move(action); valueBox->repaint(); }
    const std::function<void()>& getNameAction() const noexcept { return valueBox->onNameClick; }
    bool hasNameAction() const noexcept { return valueBox->onNameClick != nullptr; }
    std::function<void()> onTrigger;
};
