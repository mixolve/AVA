#include "../shell/ToggleGridControl.h"
#include "Editor.h"
#include "Page.h"
#include "RangePage.h"
#include "UiSupport.h"

#include "../shell/ChoiceControl.h"
#include "../shell/EditorSetup.h"
#include "../shell/ParameterControl.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace crossover_ui;

CrossoverModuleComponent::CrossoverModuleComponent(Config configIn)
    : config(std::move(configIn)),
      valueTreeState(*config.valueTreeState)
{
    getProperties().set("emptyEditorBackground",true);
    jassert(config.valueTreeState != nullptr);
    jassert(config.rangeControls.empty()
            || (config.makeRangeParameterId != nullptr && config.getControlPolicy != nullptr));

    if (config.moduleKey.isNotEmpty())
        setName("module-" + config.moduleKey);
    // MODULES' thumbs belong to their scrolling controls rather than the
    // outer editor overlay; otherwise the two repaint paths can show different frames.
    getProperties().set("paintRangeLocally", config.moduleKey == "chain" || config.moduleKey == "dyn");

    if (config.ownsCrossover)
    {
        jassert(config.makeCrossoverParameterId != nullptr);
        jassert(config.makeCrossoverSoloParameterId != nullptr);
        jassert(config.makeCrossoverSplitCountParameterId != nullptr);

        activeSplitCountParameter = dynamic_cast<juce::RangedAudioParameter*>(
            valueTreeState.getParameter(config.makeCrossoverSplitCountParameterId()));
        jassert(activeSplitCountParameter != nullptr);
    }

    loadUiState();

    size_t activeSoloCount = 0;

    for (size_t rangeIndex = 0; rangeIndex < numRanges; ++rangeIndex)
    {
        auto* parameter = config.ownsCrossover
            ? dynamic_cast<juce::RangedAudioParameter*>(valueTreeState.getParameter(config.makeCrossoverSoloParameterId(rangeIndex)))
            : nullptr;
        jassert(! config.ownsCrossover || parameter != nullptr);
        soloParameters[rangeIndex] = parameter;

        if (parameter != nullptr && parameter->getValue() >= 0.5f)
        {
            if (! uiStateLoaded && activeSoloCount == 0)
                visibleRangeIndex = rangeIndex;

            ++activeSoloCount;

            if (! uiStateLoaded && activeSoloCount == 1)
                manualSoloMask[rangeIndex] = true;
        }

        rangePages[rangeIndex] = makeCrossoverRangePage(*this, rangeIndex);
    }

    visibleRangeIndex = juce::jmin(visibleRangeIndex, getActiveRangeCount() - 1);

    if (config.ownsCrossover)
    {
        bandChoiceControl = std::make_unique<ToggleGridControl>("BCHOOSE", "Chooses which frequency band the modules below belong to", 3);
        for (size_t range = 0; range < numRanges; ++range)
        {
            auto button = std::make_unique<AccessoryButton>(juce::String(int(range + 1)));
            button->getProperties().set("disableDockSelection", true);
            button->activeProvider = [this, range] { return range == visibleRangeIndex; };
            button->onClick = [this, range] { if (range < getActiveRangeCount()) selectCrossoverRange(range); };
            bandChoiceButtons[range] = &bandChoiceControl->add(std::move(button));
        }
        bandChoiceControl->setDockTile("bands.choose");
        addAndMakeVisible(*bandChoiceControl);
        bandSoloControl = std::make_unique<ToggleGridControl>("BSOLOS", "Plays only the chosen frequency bands", 3);
        for (size_t range = 0; range < numRanges; ++range)
        {
            auto button = std::make_unique<AccessoryButton>(juce::String(int(range + 1)));
            button->bindParameter(valueTreeState, config.makeCrossoverSoloParameterId(range));
            button->onClick = [this, range] { toggleManualSolo(range); };
            bandSoloButtons[range] = &bandSoloControl->add(std::move(button));
        }
        bandSoloControl->setDockTile("bands.solo");
        addAndMakeVisible(*bandSoloControl);
        crossoverSettingsControls = makeCrossoverSettingsControls(*this);
    }
    updateSoloState();

    updateRangeNavigation();
    updatePageVisibility();
    // Capture the dependencies declared by the control policies. Only these
    // parameters can affect the module control layout/enablement; ordinary
    // value movement is already handled by each control's APVTS attachment.
    if ((config.moduleKey == "chain" || config.moduleKey == "dyn")
        && config.getControlPolicy && config.makeRangeParameterId)
    {
        for (size_t range = 0; range < numRanges; ++range)
            for (const auto& spec : config.rangeControls)
            {
                const auto policy = config.getControlPolicy(range, spec.suffix);
                for (const auto* suffix : policy.dependencies)
                    uiDependentParameterIds.addIfNotAlreadyThere(config.makeRangeParameterId(range, suffix));
                if (spec.kind == ControlKind::readout)
                {
                    uiDependentParameterIds.addIfNotAlreadyThere(config.makeRangeParameterId(range, spec.suffix));
                    if (spec.flipSuffix[0] != '\0')
                        uiDependentParameterIds.addIfNotAlreadyThere(config.makeRangeParameterId(range, spec.flipSuffix));
                }
            }
    }

    observedState = valueTreeState.state;
    observedState.addListener(this);
    for (auto* parameter : valueTreeState.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter)) {
            const auto id = ranged->getParameterID();
            if ((config.moduleKey == "chain" || config.moduleKey == "dyn")
                && !uiDependentParameterIds.contains(id))
                continue;
            observedParameterIds.push_back(id);
            valueTreeState.addParameterListener(id, this);
        }
}

LocalContinuousControl* CrossoverModuleComponent::configureModuleScrollTile(const juce::String& title, const ModuleActions& actions)
{
    if (auto* page = getCurrentPageComponent())
        return CrossoverRangePage::configureModuleScrollTile(*page, title, actions);
    return nullptr;
}

std::vector<juce::Component*> CrossoverModuleComponent::getBandControls() const
{
    std::vector<juce::Component*> controls;
    if (bandChoiceControl != nullptr) controls.push_back(bandChoiceControl.get());
    if (bandSoloControl != nullptr) controls.push_back(bandSoloControl.get());
    return controls;
}

InstanceControls CrossoverModuleComponent::getInstanceControls() const
{
    return crossoverSettingsControls != nullptr ? crossoverSettingsControls->getInstanceControls() : InstanceControls {};
}

std::vector<juce::Component*> CrossoverModuleComponent::getSplitControls() const
{
    return crossoverSettingsControls != nullptr ? crossoverSettingsControls->getSplitControls()
                                                 : std::vector<juce::Component*>{};
}

void CrossoverModuleComponent::updateSoloState()
{
    for (size_t range = 0; range < numRanges; ++range)
        if (bandSoloButtons[range] != nullptr)
            bandSoloButtons[range]->setEnabled(!autoSoloEnabled && getActiveRangeCount() > 1 && range < getActiveRangeCount());
}

CrossoverModuleComponent::~CrossoverModuleComponent()
{
    observedState.removeListener(this);
    for (const auto& id : observedParameterIds) valueTreeState.removeParameterListener(id, this);
    saveUiState();
}

std::vector<std::pair<int, juce::Component*>> CrossoverModuleComponent::independentBlocks(juce::Component& parent, int width)
{
    for (auto& page : rangePages)
        if (auto* range = dynamic_cast<CrossoverRangePage*>(page.get())) range->hideBlocks();
    if (auto* range = dynamic_cast<CrossoverRangePage*>(getCurrentPageComponent()))
        return range->independentBlocks(parent, width);
    return {};
}

size_t CrossoverModuleComponent::getActiveSplitCount() const
{
    if (activeSplitCountParameter == nullptr)
        return numRanges - 1;

    return static_cast<size_t>(juce::jlimit(0,
                                           static_cast<int>(numRanges - 1),
                                           static_cast<int>(std::round(activeSplitCountParameter->convertFrom0to1(
                                               activeSplitCountParameter->getValue())))));
}

size_t CrossoverModuleComponent::getActiveRangeCount() const
{
    return getActiveSplitCount() + 1;
}

bool CrossoverModuleComponent::setParameterNormalisedValue(juce::RangedAudioParameter& parameter, const float normalisedValue)
{
    const auto value = juce::jlimit(0.0f, 1.0f, normalisedValue);
    const auto wasDifferent = std::abs(parameter.getValue() - value) > 1.0e-6f;

    if (! wasDifferent)
        return false;

    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(value);
    parameter.endChangeGesture();

    if (config.markParametersDirty != nullptr)
        config.markParametersDirty();

    return true;
}

void CrossoverModuleComponent::clearFocus()
{
    if (config.clearKeyboardFocus != nullptr)
        config.clearKeyboardFocus();
    else
        clearKeyboardFocus(*this);
}
