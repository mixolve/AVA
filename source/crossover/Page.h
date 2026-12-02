#pragma once

#include <JuceHeader.h>
#include "../shell/Controls.h"

#include <array>
#include <memory>
#include <vector>

class CrossoverModuleComponent;

struct InstanceMainRows
{
    std::array<juce::Component*, 3> secondary {};  // CHANNEL INPUT, OUT MUTE, CHANNEL SOLO
    std::array<juce::Component*, 6> splits {};     // XOVERS, SPLIT 1..5
    std::array<juce::Component*, 2> actions {};    // AUTO SOLO, SOLO MODE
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
};

std::unique_ptr<CrossoverModulePage> makeCrossoverRangePage(CrossoverModuleComponent& owner,
                                                            size_t rangeIndex);
std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner);
