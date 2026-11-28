#pragma once
#include "../shell/Style.h"
#include "../shell/ChoiceControl.h"

#include <JuceHeader.h>
#include <memory>
#include <functional>

class BoxTextButton;
class AvaAudioProcessor;

class RoutingPanel final : public juce::Component,
                           private juce::Timer
{
public:
    explicit RoutingPanel(AvaAudioProcessor& processor);
    ~RoutingPanel() override;

    void setOnBack(std::function<void()> action);
    void setOnOpenRoot(std::function<void()> action);
    void setOnOpenInstance(std::function<void(int)> action);
    void setOnTopologyChanged(std::function<void()> action);
    void setOnRenameRequest(std::function<void(int, const juce::String&, juce::Component&)> action);

    bool cancelMoveMode();
    void restoreUiState();
    void scrollToOrigin();
    void setLayoutBounds(juce::Rectangle<int> bounds, int centerY);
    void resized() override;

private:
    class Content;

    void timerCallback() override;
    void openInstance(int instanceId);
    void syncScrollControls();
    void refreshContainerVisibility();

    juce::AudioProcessorValueTreeState& parameters;
    UiScrollViewport viewport;
    PushControl back { "BACK" };
    LocalContinuousControl horizontalScroll { "HORIZ\nSCROLL" };
    LocalContinuousControl verticalScroll { "VERTICAL\nSCROLL" };
    int graphCenterY = 0;
    bool updatingViewport = true;
    bool restoreScrollPending = true;
    std::unique_ptr<Content> content;
    std::function<void()> onOpenRoot;
    std::function<void(int)> onOpenInstance;
    std::function<void()> onTopologyChanged;
    std::function<void(int, const juce::String&, juce::Component&)> onRenameRequest;
    int scrollReflowGeneration = 0;
    juce::Point<int> scrollReflowStart;
    bool scrollReflowActive = false;
};
