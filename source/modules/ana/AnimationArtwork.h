#pragma once
#include "../../shell/UiFrameClock.h"
#include <JuceHeader.h>
#include "AnimationSettings.h"
#include <functional>
#include <memory>

namespace ava::modules::ana_module::animation
{
class AnimationArtwork final : public juce::Component
{
public:
    AnimationArtwork();
    ~AnimationArtwork() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void setAnimating(bool active);
    void setAnimationSettings(std::shared_ptr<AnimationSettings> settings);
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void()> onSettingsRequested;

private:
    void updateFrame();
    struct Animation;
    std::unique_ptr<Animation> animation;
    ava::ui_frame::Task frame { *this, [this] { updateFrame(); } };
};

}
