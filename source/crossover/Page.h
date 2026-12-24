#pragma once

#include "../shell/Style.h"

#include <JuceHeader.h>
#include "../shell/Controls.h"

#include <memory>
#include <vector>

class CrossoverModuleComponent;

// The controls of the INST column that belong to the crossover.
struct InstanceControls
{
    juce::Component* channelInput = nullptr;
    juce::Component* sync = nullptr;
    juce::Component* splits = nullptr;
    juce::Component* soloMode = nullptr;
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
    virtual InstanceControls getInstanceControls() const = 0;
    virtual std::vector<juce::Component*> getSplitControls() const = 0;
    virtual bool revealTarget(const juce::Component* target) = 0;
};

std::unique_ptr<CrossoverModulePage> makeCrossoverRangePage(CrossoverModuleComponent& owner,
                                                            size_t rangeIndex);
std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner);
