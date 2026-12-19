#include "Editor.h"
#include "Page.h"
#include "UiSupport.h"
#include "../shell/ChoiceControl.h"
#include "../shell/ParameterControl.h"
#include "../shell/ValueEditor.h"

using namespace crossover_ui;

class InstanceCrossoverControls final : public CrossoverSettingsControls
{
public:
    explicit InstanceCrossoverControls(CrossoverModuleComponent& ownerIn) : owner(ownerIn)
    {
        if (owner.config.processingInputParameterId.isNotEmpty())
        {
            processingInputControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
                owner.config.processingInputParameterId, "CH-IN");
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
            soloChannelControl = makeParameter(owner.config.soloChannelParameterId, "CH-SOLO");
        if (owner.config.outputMuteParameterId.isNotEmpty())
            outputMuteControl = makeParameter(owner.config.outputMuteParameterId, "OUTMUTE");
        autoSoloControl = makeParameter(owner.config.makeCrossoverParameterId("auto-solo"), "AUTO-S");
        autoSoloControl->onValueChanged = [this]
        {
            owner.setAutoSoloEnabled(autoSoloControl->getValue() >= 0.5);
        };
        soloModeControl = std::make_unique<LocalChoiceControl>("MODE-S",
            juce::StringArray { "EXCL", "INCL" }, 0);
        soloModeControl->setComponentID("SOLO-MODE");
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
            control->setNameAction([this, index] { showSplit((index + 1) % splitControls.size()); });
            splitCycle->addChildComponent(*control);
            splitControls[index] = std::move(control);
        }
        splitCountControl->getProperties().set("embeddedValueRow", true);
        splitCountControl->getProperties().set("controlHelp", "Number of split points. 0 processes the whole range as one band");
        for (auto* child : splitCountControl->getChildren())
            if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
            {
                box->getProperties().set("embeddedValueRow", true);
                box->getProperties().set("embeddedValueOnly", true);
            }
        splitCycle->setFooter(*splitCountControl);
        showSplit(0);
        syncTypeControl = std::make_unique<ChoiceControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("sync-type"), "NOTE-S");
        syncTypeControl->setBottomIndicatorsVisible(false, false);
        auto bpm = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeCrossoverParameterId("bpm"), "BPM", 2);
        bpmControl = bpm.get();
        bpm->setRangeIndicatorsVisible(false);
        syncTypeControl->getProperties().set("sharedValueTitle", true);
        syncTypeControl->getProperties().set("footerValue", true);
        syncTypeControl->setBottomValue(std::move(bpm));
        if (processingInputControl != nullptr)
        {
            const auto toggle = [](ParameterControl* control) { if (control != nullptr) control->setValue(control->getValue() >= 0.5 ? 0.0 : 1.0, true); };
            const auto active = [](ParameterControl* control) { return control != nullptr && control->getValue() >= 0.5; };
            processingInputControl->setBottomActions({
                {"MUT", [this, toggle] { toggle(outputMuteControl.get()); }, [this, active] { return active(outputMuteControl.get()); }, -1, false, owner.config.outputMuteParameterId},
                {"SOL", [this, toggle] { toggle(soloChannelControl.get()); }, [this, active] { return active(soloChannelControl.get()); }, -1, false, owner.config.soloChannelParameterId}});
            processingInputControl->setBottomActionEnabled("MUT", outputMuteControl != nullptr);
            processingInputControl->setBottomActionEnabled("SOL", soloChannelControl != nullptr);
        }
        soloModeControl->setBottomActions({{"AUTO-S", [this] { autoSoloControl->setValue(autoSoloControl->getValue() >= 0.5 ? 0.0 : 1.0, true); },
            [this] { return autoSoloControl->getValue() >= 0.5; }, -1, false, autoSoloControl->getParameterId()}});
        syncTypeControl->onValueChanged = [this] { refreshExternalState(); };
        if (outputMuteControl != nullptr) outputMuteControl->onValueChanged = [this] { refreshExternalState(); };
        if (soloChannelControl != nullptr) soloChannelControl->onValueChanged = [this] { refreshExternalState(); };
        refreshExternalState();
    }

    std::array<juce::Component*, 2> getMainSyncControls() const override
    {
        return {syncTypeControl.get(), nullptr};
    }

    InstanceMainRows getInstanceMainRows() const override
    {
        InstanceMainRows rows;
        rows.secondary = {processingInputControl.get(), nullptr, nullptr};
        rows.split = splitCycle.get();
        rows.actions = {soloModeControl.get(), nullptr};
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
            soloModeControl->setBottomActionEnabled("AUTO-S", owner.getActiveSplitCount() > 0);
        }
        bpmControl->setInteractionEnabled(syncTypeControl->getSelectedChoiceIndex() == 1);
        soloModeControl->setSelectedChoiceIndex(owner.manualSoloInclusive ? 1 : 0, false);
        soloModeControl->setInteractionEnabled(!owner.autoSoloEnabled && owner.getActiveSplitCount() > 0);
        for (auto* field : {static_cast<ParameterField*>(processingInputControl.get()), static_cast<ParameterField*>(soloModeControl.get())})
            if (field != nullptr)
                for (auto* child : field->getChildren())
                    if (auto* button = dynamic_cast<InternalControlButton*>(child); button != nullptr && button->readActive)
                    {
                        const auto active = button->readActive();
                        if (button->getToggleState() != active) button->setActive(active);
                    }
        for (size_t index = 0; index < splitControls.size(); ++index)
            splitControls[index]->setInteractionEnabled(index < owner.getActiveSplitCount());
    }

    bool revealTarget(const juce::Component* target) override
    {
        for (size_t index = 0; index < splitControls.size(); ++index)
            if (splitControls[index].get() == target || splitControls[index]->isParentOf(target))
            {
                showSplit(index);
                return true;
            }
        return false;
    }

private:
    void showSplit(size_t index)
    {
        splitCycle->showOnly(splitControls[index].get());
    }

    CrossoverModuleComponent& owner;
    std::unique_ptr<ChoiceControl> processingInputControl, syncTypeControl;
    ParameterControl* bpmControl = nullptr; // owned by NOTE-S
    std::unique_ptr<ParameterControl> splitCountControl, soloChannelControl, outputMuteControl, autoSoloControl;
    std::unique_ptr<LocalChoiceControl> soloModeControl;
    std::unique_ptr<CrossoverControlCycle> splitCycle = std::make_unique<CrossoverControlCycle>();
    std::array<std::unique_ptr<ParameterControl>, splitControlCount> splitControls;
};

std::unique_ptr<CrossoverSettingsControls> makeCrossoverSettingsControls(CrossoverModuleComponent& owner)
{
    return std::make_unique<InstanceCrossoverControls>(owner);
}
