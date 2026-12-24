#pragma once

#include "../shell/Style.h"

#include <JuceHeader.h>
#include "../shell/Controls.h"

#include <array>
#include <memory>
#include <vector>

class CrossoverModuleComponent;

class CrossoverControlCycle final : public juce::Component
{
public:
    CrossoverControlCycle() { setInterceptsMouseClicks(false, true); }
    void showOnly(juce::Component* selected)
    {
        for (auto* child : getChildren()) child->setVisible(child == selected || child == footer);
        if (footer != nullptr) footer->toFront(false);
    }
    // A value-only control that stays in the third row whatever is shown above.
    void setFooter(juce::Component& component)
    {
        footer = &component;
        addAndMakeVisible(component);
        resized();
    }
    void resized() override
    {
        for (auto* child : getChildren())
            if (child != footer) child->setBounds(getLocalBounds());
        for (auto* child : getChildren())
            if (child != footer && footer != nullptr)
            {
                footer->setBounds(getInternalControlStrip(*child, getLocalBounds()));
                break;
            }
    }
private:
    juce::Component* footer = nullptr;
};

struct InstanceMainRows
{
    std::array<juce::Component*, 3> secondary {};  // CH IN (includes MUT and SOL)
    juce::Component* split = nullptr;              // SPLITS selector and split count
    std::array<juce::Component*, 2> actions {};    // MODE S (includes AUTO S)
};

class CrossoverModulePage : public ControlBlockComponent
{
public:
    CrossoverModulePage() { getProperties().set("emptyEditorBackground",true); }
    ~CrossoverModulePage() override = default;

    virtual void refreshExternalState() = 0;
    virtual int getPreferredHeight() const = 0;
};

class CrossoverSettingsControls
{
public:
    virtual ~CrossoverSettingsControls() = default;
    virtual void refreshExternalState() = 0;
    virtual std::array<juce::Component*, 2> getMainSyncControls() const = 0;
    virtual InstanceMainRows getInstanceMainRows() const = 0;
    virtual std::vector<juce::Component*> getSplitControls() const = 0;
    virtual bool revealTarget(const juce::Component* target) = 0;
};

std::unique_ptr<CrossoverModulePage> makeCrossoverRangePage(CrossoverModuleComponent& owner,
                                                            size_t rangeIndex);
std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner);
