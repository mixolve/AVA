#pragma once

#include <JuceHeader.h>
#include "Controls.h"
#include "NumericValueBox.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class AnaParameterControl final : public juce::Component, private juce::Timer
{
public:
    using Formatter = std::function<juce::String(double)>;

    AnaParameterControl(juce::AudioProcessorValueTreeState& state,
                     const juce::String& parameterId,
                     juce::String title,
                     Formatter formatter);
    ~AnaParameterControl() override;
    juce::Slider& getSlider() noexcept { refreshBinding(); return slider; }
    void refreshBinding();
    bool supportsRangeAdjustment() const noexcept
    {
        return parameter != nullptr && choiceParameter == nullptr && boolParameter == nullptr;
    }
    void setCompact(bool shouldUseCompactLayout);
    void setRangeAdjustmentEnabled(bool enabled);
    void paint(juce::Graphics& graphics) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseEnter(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    std::function<void()> onValueChanged;

private:
    void timerCallback() override
    {
        if (isShowing()) refreshBinding();
    }
    juce::AudioProcessorValueTreeState& parameterState;
    juce::String sourceParameterId;
    juce::String boundParameterId;

    void activateValue();
    juce::String titleText;
    Formatter valueFormatter;
    juce::Slider slider;
    juce::RangedAudioParameter* parameter = nullptr;
    juce::AudioParameterChoice* choiceParameter = nullptr;
    juce::AudioParameterBool* boolParameter = nullptr;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    AnaNumericValueBox valueBox;
    juce::Rectangle<int> titleBounds;
    juce::Rectangle<int> valueBounds;
    bool rangeAdjustmentEnabled = true;
    bool updatingBinding = false;
    bool compact = false;
    bool titleHovered=false;
    AnaHoverAnimation titleHover { *this, false };
};
