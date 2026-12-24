#pragma once

#include "../shell/ModuleActions.h"
#include "Editor.h"
#include "Page.h"
#include "../modules/shared/BlockCatalog.h"
#include "../modules/shared/DspUtilities.h"

#include "../shell/ChoiceControl.h"
#include "../shell/ParameterControl.h"
#include "../shell/Controls.h"

#include <memory>
#include <vector>

class HeaderControlRow;

class CrossoverRangePage final : public CrossoverModulePage,
                                 private juce::AudioProcessorValueTreeState::Listener,
                                 private juce::AsyncUpdater
{
public:
    using CrossoverControlSpec = CrossoverModuleComponent::CrossoverControlSpec;

    CrossoverRangePage(CrossoverModuleComponent& ownerIn,
                       size_t rangeIndexIn);
    ~CrossoverRangePage() override;

    void refreshExternalState() override;
    int getPreferredHeight() const override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void hideBlocks();
    static LocalContinuousControl* configureModuleScrollTile(juce::Component& block, const juce::String& caption,
                                          ModuleActions actions);
    std::vector<std::pair<int, juce::Component*>> independentBlocks(juce::Component& parent, int width);
private:
    void applyGainOrder(const ava::modules::chain::gain::Order& order);
    std::vector<bool> laidOutHidden;
    // GAINS: a control dragged by its name takes the place it is dropped on,
    // in the layout and in the processing order.
    void bindGainNameDrag();
    void dragGainControl(int gainIndex, const juce::MouseEvent& event, bool released);
    struct RowBase : public ControlBlockComponent
    {
        RowBase() { getProperties().set("emptyEditorBackground",true); }
        virtual void refreshExternalState() {}
        void mouseDown(const juce::MouseEvent&) override;

        template <typename Control>
        void bindAuxiliary(Control& field, juce::AudioProcessorValueTreeState& state,
                           const juce::String& id, const ava::modules::parameters::ControlPolicy& policy,
                           ParameterControl* gain = nullptr)
        {
            if (id.isEmpty()) return;
            const auto& metadata = policy.metadata;
            jassert(metadata.auxiliaryLabel[0] != '\0');
            auxiliaryIndicator = std::make_unique<AccessoryButton>(metadata.auxiliaryLabel);
            auxiliaryIndicator->setButtonText(metadata.auxiliaryLabel);
            auxiliaryIndicator->bindParameter(state, id);
            auxiliaryIndicator->setEnabled(policy.enabled);
            if (metadata.gainWithMute && gain != nullptr)
                auxiliaryIndicator->bindLowerMuteThreshold(*gain, ava::modules::dsp::gainMuteThresholdDb);
            // The SOLO of the pitch shifter's two levels is in the menu cell only.
            if (id.contains("shift.solo-")) field.addMenuButton(*auxiliaryIndicator);
            else field.setAccessory(auxiliaryIndicator.get());
        }
        std::unique_ptr<AccessoryButton> auxiliaryIndicator;

        int blockIndex = -1;
        int gainIndex = -1;
        juce::String label;
        int cellSpan = 1;
        bool startsLine = false, lastColumn = false;
        // Not used in the current mode: the control leaves its row.
        bool hiddenForMode = false;
    };

    struct CustomRow final:public RowBase {
        explicit CustomRow(std::unique_ptr<juce::Component> fieldIn):field(std::move(fieldIn)){if(field)addAndMakeVisible(*field);}
        void resized() override {if(field)field->setBounds(getLocalBounds());}
        std::unique_ptr<juce::Component> field;
    };
    struct ParameterGroup final : public RowBase
    {
        ParameterGroup(const ava::modules::chain::blocks::Description& block, std::vector<std::unique_ptr<RowBase>> membersIn);
        ~ParameterGroup() override;
        int getHeightForWidth(int width) const;
        void refreshExternalState() override;
        void resized() override;
        std::vector<std::unique_ptr<RowBase>> members;
        std::unique_ptr<HeaderControlRow> grid;
    };

    struct ParameterRow final : public RowBase
    {
        ParameterRow(CrossoverRangePage& pageIn,
                     juce::String parameterId,
                     juce::String auxiliaryToggleParameterId,
                     const CrossoverControlSpec& spec);

        void resized() override;
        void refreshExternalState() override;
        void refreshInteractionState();

        CrossoverRangePage& page;
        CrossoverModuleComponent& owner;
        CrossoverControlSpec controlSpec;
        LocalChoiceControl* unitsList = nullptr;
        std::unique_ptr<ParameterControl> control;
    };

    struct ChoiceRow final : public RowBase
    {
        ChoiceRow(CrossoverModuleComponent& ownerIn, size_t rangeIndexIn,
                  const juce::String& parameterId,
                  const juce::String& auxiliaryToggleId,
                  const CrossoverControlSpec& spec);
        void resized() override;
        void refreshExternalState() override;
        CrossoverModuleComponent& owner;
        size_t rangeIndex = 0;
        juce::String suffix;
        std::unique_ptr<ChoiceControl> control;
    };

    struct ToggleRow final : public RowBase
    {
        ToggleRow(CrossoverRangePage& pageIn,
                  juce::String parameterId,
                  const juce::String& auxiliaryToggleId,
                  const CrossoverControlSpec& spec);
        void refreshExternalState() override;
        void resized() override;

        CrossoverRangePage& page;
        CrossoverModuleComponent& owner;
        juce::String parameterIdToToggle, suffix;
        std::unique_ptr<ParameterControl> control;
    };

    struct ReadoutRow final : public RowBase
    {
        ReadoutRow(CrossoverModuleComponent& ownerIn,
                   juce::String degreeParameterId,
                   juce::String flipParameterId,
                   const CrossoverControlSpec& spec);
        void refreshExternalState() override;
        void resized() override;
        void updateText();

        CrossoverModuleComponent& owner;
        juce::String degreeParameterIdToRead;
        juce::String flipParameterIdToRead;
        SquareTextLabel value;
    };

    struct TimeRow final : public RowBase
    {
        TimeRow(CrossoverModuleComponent& ownerIn, size_t rangeIndexIn,
                juce::String valueParameterId,
                juce::String modeParameterId,
                juce::String syncParameterId,
                const CrossoverControlSpec& spec);
        void refreshExternalState() override;
        void resized() override;
        bool isNoteMode() const noexcept;
        int getTimeModeIndex() const noexcept;
        juce::StringArray getNoteChoices() const;
        void updateModeControl();

        CrossoverControlSpec controlSpec;
        size_t rangeIndex;
        CrossoverModuleComponent& owner;
        juce::String valueParameterIdToEdit;
        juce::String modeParameterIdToEdit;
        juce::String noteParameterIdToEdit;
        std::unique_ptr<ChoiceControl> noteControl;
        std::unique_ptr<ParameterControl> control;
        std::unique_ptr<AccessoryButton> modeIndicator;
    };

    void listenToParameter(const juce::String& id);
    std::unique_ptr<RowBase> makeRow(const CrossoverControlSpec& spec);
    void groupBlockControls();
    void handleAsyncUpdate() override;
    void refreshRows();
    void parameterChanged(const juce::String& parameterID, float) override;

    CrossoverModuleComponent& owner;
    size_t rangeIndex = 0;
    std::vector<std::unique_ptr<RowBase>> rows;
    ava::modules::chain::gain::Order displayedGainOrder = ava::modules::chain::gain::defaultOrder;
    std::unique_ptr<HeaderControlRow> dynGrid;
    std::vector<juce::String> listenedParameterIds;
};
