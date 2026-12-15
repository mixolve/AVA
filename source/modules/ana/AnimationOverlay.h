#pragma once
#include "AnimationArtwork.h"
#include "AnimationOpenGLContext.h"
#include <functional>
#include <memory>

namespace ava::modules::ana_module::animation
{
class AnimationBackdrop final : public juce::Component
{
public:
    void paint(juce::Graphics&) override;
};

class AnimationOverlay final : public juce::Component
{
public:
    explicit AnimationOverlay(std::shared_ptr<AnimationSettings>);
    ~AnimationOverlay() override;
    void setActive(bool);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void()> onClose, onSettingsRequested;
private:
    std::shared_ptr<AnimationSettings> settings;
    AnimationArtwork artwork;
    AnimationOpenGLContext context;
};
}
