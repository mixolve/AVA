#include "Editor.h"
#include "Page.h"
#include "UiSupport.h"
#include "../shell/ChoiceControl.h"
#include "../shell/ParameterControl.h"
#include "../shell/ValueEditor.h"

using namespace crossover_ui;
using namespace parameter_control_support;

class InstanceCrossoverControls final : public CrossoverSettingsControls
{
public:
    explicit InstanceCrossoverControls(CrossoverModuleComponent& ownerIn) : owner(ownerIn)
    {
        if (owner.config.processingInputParameterId.isNotEmpty())
        {
            processingInputControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
                owner.config.processingInputParameterId, "CH-IN");
            processingInputControl->setBypassIndicatorVisible(false);
        }
        const auto makeParameter = [this](const juce::String& id, const char* label)
        {
            auto control = std::make_unique<ParameterControl>(owner.valueTreeState, id, label, 0);
            control->setBypassIndicatorVisible(false);
            return control;
        };
        splitCountControl = makeParameter(owner.config.makeCrossoverSplitCountParameterId(), "BSPLITS");
        splitCountControl->getProperties().set("namePicked", true);
        splitCountControl->getProperties().set("controlHelp", "Click the name to open split frequencies; the value is the split count");
        splitCountControl->setNameAction([this] { if (owner.config.onSplitsRequested) owner.config.onSplitsRequested(); });
        splitCountControl->setDiscreteChoiceIndicator(static_cast<int>(splitControls.size()) + 1);
        splitCountControl->onValueChanged = [this] { owner.activeSplitCountChanged(); };
        autoSoloControl = makeParameter(owner.config.makeCrossoverParameterId("auto-solo"), "AUTO-S");
        autoSoloControl->onValueChanged = [this]
        {
            owner.setAutoSoloEnabled(autoSoloControl->getValue() >= 0.5);
        };
        soloModeControl = std::make_unique<LocalChoiceControl>("BSMODE",
            juce::StringArray { "EXCL", "INCL" }, 0);
        soloModeControl->setComponentID("SOLO-MODE");
        soloModeControl->setBypassIndicatorVisible(false);
        soloModeControl->onValueChanged = [this]
        {
            owner.setManualSoloInclusive(soloModeControl->getSelectedChoiceIndex() == 1);
        };
        for (size_t index = 0; index < splitControls.size(); ++index)
        {
            auto control = std::make_unique<ParameterControl>(owner.valueTreeState,
                owner.config.makeCrossoverParameterId(splitParameterSuffixes[index]),
                splitLabels[index], owner.config.crossoverDecimals);
            control->setBypassIndicatorVisible(false);
            splitControls[index] = std::move(control);
        }
        syncTypeControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("sync-type"), "TMSYNC");
        syncTypeControl->setBypassIndicatorVisible(false);
        // BPM lives in the menu of TMSYNC.
        auto bpm = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("bpm"), "BPM", 2);
        bpmControl = bpm.get();
        syncTypeControl->setMenuValue(std::move(bpm));
        if (processingInputControl != nullptr)
        {
            auto& state = owner.valueTreeState;
            processingInputControl->setActions({
                makeToggleAction(*state.getParameter(owner.config.outputMuteParameterId), "MUT"),
                makeToggleAction(*state.getParameter(owner.config.soloChannelParameterId), "SOL")});
        }
        soloModeControl->setActions({makeToggleAction(
            *owner.valueTreeState.getParameter(autoSoloControl->getParameterId()), "AUTO-S")});
        syncTypeControl->onValueChanged = [this] { refreshExternalState(); };
        refreshExternalState();
    }

    InstanceControls getInstanceControls() const override
    {
        return {processingInputControl.get(), syncTypeControl.get(), splitCountControl.get(), soloModeControl.get()};
    }

    void refreshExternalState() override
    {
        if (processingInputControl != nullptr && owner.config.isProcessingInputAvailable)
            if (auto* parameter = dynamic_cast<juce::AudioParameterChoice*>(
                    owner.valueTreeState.getParameter(owner.config.processingInputParameterId)))
                for (int choice = 0; choice < parameter->choices.size(); ++choice)
                    processingInputControl->setChoiceEnabled(choice, owner.config.isProcessingInputAvailable(choice));
        if (autoSoloControl != nullptr)
        {
            const auto enabled = autoSoloControl->getValue() >= 0.5;
            if (owner.autoSoloEnabled != enabled) owner.setAutoSoloEnabled(enabled);
            autoSoloControl->setInteractionEnabled(owner.getActiveSplitCount() > 0);
            soloModeControl->setActionEnabled("AUTO-S", owner.getActiveSplitCount() > 0);
        }
        bpmControl->setInteractionEnabled(syncTypeControl->getSelectedChoiceIndex() == 1);
        soloModeControl->setSelectedChoiceIndex(owner.manualSoloInclusive ? 1 : 0, false);
        soloModeControl->setInteractionEnabled(!owner.autoSoloEnabled && owner.getActiveSplitCount() > 0);
        for (size_t index = 0; index < splitControls.size(); ++index)
            splitControls[index]->setInteractionEnabled(index < owner.getActiveSplitCount());
    }

    std::vector<juce::Component*> getSplitControls() const override
    {
        std::vector<juce::Component*> result;
        for (const auto& control : splitControls) result.push_back(control.get());
        return result;
    }

    bool revealTarget(const juce::Component* target) override
    {
        return std::any_of(splitControls.begin(), splitControls.end(), [target](const auto& control)
            { return control.get() == target || control->isParentOf(target); });
    }

private:
    CrossoverModuleComponent& owner;
    std::unique_ptr<ChoiceControl> processingInputControl, syncTypeControl;
    ParameterControl* bpmControl = nullptr; // owned by TMSYNC
    std::unique_ptr<ParameterControl> splitCountControl, autoSoloControl;
    std::unique_ptr<LocalChoiceControl> soloModeControl;
    std::array<std::unique_ptr<ParameterControl>, splitControlCount> splitControls;
};

std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner)
{
    return std::make_unique<InstanceCrossoverControls>(owner);
}
