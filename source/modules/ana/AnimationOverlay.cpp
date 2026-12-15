#include "AnimationOverlay.h"
#include "Theme.h"

namespace ava::modules::ana_module::animation
{
void AnimationBackdrop::paint(juce::Graphics& g) { g.fillAll(ana::ui::background); }

AnimationOverlay::AnimationOverlay(std::shared_ptr<AnimationSettings> settingsIn)
    : settings(std::move(settingsIn))
{
    setOpaque(false);
    artwork.setAnimationSettings(settings);
    artwork.onSettingsRequested = [this] { if (onSettingsRequested) onSettingsRequested(); };
    artwork.addMouseListener(this, false);
    addAndMakeVisible(artwork);
}
AnimationOverlay::~AnimationOverlay()
{
    artwork.setAnimating(false);
    artwork.removeMouseListener(this);
    context.detach();
}
void AnimationOverlay::setActive(const bool active)
{
    if (active)
    {
        setVisible(true);
        context.setComponentPaintingEnabled(true);
        context.attachTo(*this);
        artwork.setAnimating(true);
    }
    else
    {
        artwork.setAnimating(false);
        context.detach();
        setVisible(false);
        if (auto* parent = getParentComponent()) parent->repaint(getBounds());
        if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
    }
}
void AnimationOverlay::resized()
{
    artwork.setBounds(getLocalBounds());
}
void AnimationOverlay::paint(juce::Graphics& g)
{
    g.fillAll(ana::ui::background);
}
void AnimationOverlay::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isLeftButtonDown() && event.originalComponent == &artwork)
        if (onClose) onClose();
}

}
