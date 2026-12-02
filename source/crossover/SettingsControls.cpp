#include "Editor.h"
#include "Page.h"
#include "UiSupport.h"
#include "../shell/ChoiceControl.h"
#include "../shell/ParameterControl.h"

using namespace crossover_ui;

class InstanceCrossoverControls final : public CrossoverSettingsControls
{
public:
    explicit InstanceCrossoverControls(CrossoverModuleComponent& ownerIn) : owner(ownerIn)
    {
        if (owner.config.processingInputParameterId.isNotEmpty())
        {
            processingInputControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
                owner.config.processingInputParameterId, "CHANNEL INPUT");
            processingInputControl->setBottomIndicatorsVisible(false, false);
        }
        const auto makeParameter = [this](const juce::String& id, const char* label)
        {
            auto control = std::make_unique<ParameterControl>(owner.valueTreeState, id, label, 0);
            control->setBottomIndicatorsVisible(false, false);
            return control;
        };
        splitCountControl = makeParameter(owner.config.makeCrossoverSplitCountParameterId(), "XOVERS");
        splitCountControl->setDiscreteChoiceIndicator(static_cast<int>(splitControls.size()) + 1);
        splitCountControl->onValueChanged = [this] { owner.activeSplitCountChanged(); };
        if (owner.config.soloChannelParameterId.isNotEmpty())
            soloChannelControl = makeParameter(owner.config.soloChannelParameterId, "CHANNEL SOLO");
        if (owner.config.outputMuteParameterId.isNotEmpty())
            outputMuteControl = makeParameter(owner.config.outputMuteParameterId, "OUT\nMUTE");
        autoSoloControl = makeParameter(owner.config.makeCrossoverParameterId("auto-solo"), "AUTO-SOLO");
        autoSoloControl->onValueChanged = [this]
        {
            owner.setAutoSoloEnabled(autoSoloControl->getValue() >= 0.5);
        };
        soloModeControl = std::make_unique<LocalChoiceControl>("SOLO-MODE",
            juce::StringArray { "EXCL", "INCL" }, 0);
        soloModeControl->setBottomIndicatorsVisible(false, false);
        soloModeControl->onValueChanged = [this]
        {
            owner.setManualSoloInclusive(soloModeControl->getSelectedChoiceIndex() == 1);
        };
        for (size_t index = 0; index < splitControls.size(); ++index)
        {
            auto control = std::make_unique<ParameterControl>(owner.valueTreeState,
                owner.config.makeCrossoverParameterId(splitParameterSuffixes[index]),
                splitLabels[index], owner.config.crossoverDecimals);
            control->setBottomIndicatorsVisible(false, false);
            splitControls[index] = std::move(control);
        }
        syncTypeControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("sync-type"), "NOTE SYNC");
        syncTypeControl->setBottomIndicatorsVisible(false, false);
        bpmControl = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("bpm"), "MANUAL BPM", 2);
        bpmControl->setBottomIndicatorsVisible(false, false);
        syncTypeControl->onValueChanged = [this] { refreshExternalState(); };
        refreshExternalState();
    }

    std::array<juce::Component*, 2> getMainSyncControls() const override
    {
        return {syncTypeControl.get(), bpmControl.get()};
    }

    InstanceMainRows getInstanceMainRows() const override
    {
        InstanceMainRows rows;
        rows.secondary = {processingInputControl.get(), outputMuteControl.get(), soloChannelControl.get()};
        rows.splits[0] = splitCountControl.get();
        for (size_t i = 0; i < splitControls.size(); ++i)
            rows.splits[i + 1] = splitControls[i].get();
        rows.actions = {autoSoloControl.get(), soloModeControl.get()};
        return rows;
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
        }
        bpmControl->setInteractionEnabled(syncTypeControl->getSelectedChoiceIndex() == 1);
        soloModeControl->setSelectedChoiceIndex(owner.manualSoloInclusive ? 1 : 0, false);
        soloModeControl->setInteractionEnabled(!owner.autoSoloEnabled && owner.getActiveSplitCount() > 0);
        for (size_t index = 0; index < splitControls.size(); ++index)
            splitControls[index]->setInteractionEnabled(index < owner.getActiveSplitCount());
    }

private:
    CrossoverModuleComponent& owner;
    std::unique_ptr<ChoiceControl> processingInputControl, syncTypeControl;
    std::unique_ptr<ParameterControl> bpmControl;
    std::unique_ptr<ParameterControl> splitCountControl, soloChannelControl, outputMuteControl, autoSoloControl;
    std::unique_ptr<LocalChoiceControl> soloModeControl;
    std::array<std::unique_ptr<ParameterControl>, splitControlCount> splitControls;
};

std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner)
{
    return std::make_unique<InstanceCrossoverControls>(owner);
}
