#pragma once
#include "../shell/ModuleActions.h"
#include "../shell/Controls.h"

#include "../modules/shared/BlockCatalog.h"
#include "../modules/gains/Order.h"

#include "Splitter.h"
#include "Page.h"

#include <JuceHeader.h>
#include "../modules/shared/ParameterLayout.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

class BoxTextButton;
class ChoiceControl;
class LocalChoiceControl;
class LocalContinuousControl;
class ToggleGridControl;
class ParameterControl;
class AccessoryButton;
class CrossoverModulePage;
class CrossoverSettingsControls;
class CrossoverRangePage;

class CrossoverModuleComponent final : public juce::Component, private juce::AudioProcessorValueTreeState::Listener, private juce::ValueTree::Listener
{
public:
    enum class ControlKind
    {
        parameter,
        choice,
        toggle,
        readout,
        custom,
        time
    };

    struct CrossoverControlSpec
    {
        ControlKind kind = ControlKind::parameter;
        const char* suffix = "";
        const char* label = "";
        int decimals = 2;
        const char* modeSuffix = "";
        bool hasTopGap = true;
        int sourceRangeIndex = -1;
        int controlsInRow = 1;
        bool startNewControlRow = false;
        int blockIndex = -1;
        const char* menuSuffix = nullptr; // a setting behind the tile's MENU button
        const char* menuLabel = nullptr;
        const char* secondSuffix = nullptr; // a second setting in the same tile
        const char* secondLabel = nullptr;
        int secondDecimals = 2;
    };

    struct Config
    {
        void* processorIdentity = nullptr;
        juce::String moduleKey;
        juce::AudioProcessorValueTreeState* valueTreeState = nullptr;
        std::function<void()> markParametersDirty;
        std::function<juce::String(size_t, const char*)> makeRangeParameterId;
        std::function<juce::String(const char*)> makeCrossoverParameterId;
        std::function<juce::String(size_t)> makeCrossoverSoloParameterId;
        std::function<juce::String()> makeCrossoverSplitCountParameterId;
        juce::String processingInputParameterId;
        juce::String outputMuteParameterId;
        juce::String soloChannelParameterId;
        std::function<bool(int)> isProcessingInputAvailable;
        std::function<bool(const juce::String&, int)> isRangeChoiceAvailable;
        std::function<void(ChoiceControl&)> configureSidechainControl;
        std::function<ava::modules::chain::gain::Order(size_t)> getGainOrder;
        std::function<void(size_t, const ava::modules::chain::gain::Order&)> setGainOrder;
        std::vector<CrossoverControlSpec> rangeControls;
        std::function<std::unique_ptr<juce::Component>(size_t,const juce::String&)> makeCustomControl;
        std::function<ava::modules::parameters::ControlPolicy(size_t, const juce::String&)> getControlPolicy;
        int crossoverDecimals = 0;
        bool showCrossoverControls = true;
        bool showCrossoverNavigation = true;
        bool showCrossoverSolo = true;
        std::function<void()> onPageChanged;
        std::function<void()> onSplitsRequested;
        std::function<juce::StringArray()> getNoteChoices;
        std::function<double()> getTempoBpm;

        std::function<void()> clearKeyboardFocus;
    };

    explicit CrossoverModuleComponent(Config configIn);
    ~CrossoverModuleComponent() override;

    void* getProcessorIdentity() const noexcept { return config.processorIdentity; }

    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void refreshExternalState();
    void refreshRangeControls();
    LocalContinuousControl* configureModuleScrollTile(const juce::String& title, const ModuleActions& actions);
    std::vector<juce::Component*> getMainControls();
    std::array<juce::Component*, 2> getMainSyncControls() const;
    InstanceMainRows getInstanceMainRows() const;
    std::vector<juce::Component*> getSplitControls() const;
    std::vector<std::pair<int, juce::Component*>> independentBlocks(juce::Component& parent, int width);
    int getPreferredHeight() const noexcept;
    size_t getVisibleCrossoverRange() const noexcept { return visibleRangeIndex; }
    void setExternalCrossoverRange(size_t rangeIndex);
    void selectCrossoverRange(size_t rangeIndex);
    bool revealCrossoverTarget(const juce::Component* target);

private:
    static constexpr size_t numRanges = ava::crossover::Splitter::numRanges;

    void loadUiState();
    void saveUiState();
    bool restoreUiStateIfChanged();
    juce::String getUiStateSignature() const;
    void toggleManualSolo(size_t rangeIndex);
    void setAutoSoloEnabled(bool shouldBeEnabled);
    void setManualSoloInclusive(bool shouldBeInclusive);
    void activeSplitCountChanged();
    void syncMonitorParameters();
    void synchroniseManualSoloMaskFromParameters();
    bool isRangeSoloEnabled(size_t rangeIndex) const noexcept;
    void updateRangeNavigation();
    void updateSoloState();
    void updatePageVisibility();
    void updatePageViewport();
    CrossoverModulePage* getCurrentPageComponent() const noexcept;
    int getCurrentPagePreferredHeight() const noexcept;
    size_t getActiveSplitCount() const;
    size_t getActiveRangeCount() const;
    bool setParameterNormalisedValue(juce::RangedAudioParameter& parameter, float normalisedValue);
    void clearFocus();
    void notifyPageChanged();

    void parameterChanged(const juce::String& parameterId, float) override
    {
        // Module parameters are not all layout dependencies. A knob gesture
        // must not schedule a full module refresh on every value notification.
        if ((config.moduleKey == "chain" || config.moduleKey == "dyn")
            && !uiDependentParameterIds.contains(parameterId))
            return;
        externalStateDirty.store(true, std::memory_order_release);
    }
    void valueTreePropertyChanged(juce::ValueTree& changed, const juce::Identifier&) override
    {
        // APVTS mirrors numeric changes into PARAM nodes. They are not
        // structural UI changes and must not reflow MODULES during a drag.
        if (changed.hasType("PARAM")) return;
        if (!writingUiState.load()) externalStateDirty.store(true);
    }
    void valueTreeRedirected(juce::ValueTree&) override { externalStateDirty.store(true); }
    std::atomic<bool> externalStateDirty { true }, writingUiState { false };
    juce::ValueTree observedState;
    std::vector<juce::String> observedParameterIds;
    juce::StringArray uiDependentParameterIds;
    uint32_t lastAvailabilityRefresh = 0;
    Config config;
    juce::AudioProcessorValueTreeState& valueTreeState;
    // BAND-CH picks the edited band, BAND-SS solos bands. The buttons are owned by the grids.
    std::unique_ptr<ToggleGridControl> bandChoiceControl, bandSoloControl;
    std::array<AccessoryButton*, numRanges> bandChoiceButtons {}, bandSoloButtons {};
    std::array<juce::RangedAudioParameter*, numRanges> soloParameters {};
    juce::RangedAudioParameter* activeSplitCountParameter = nullptr;
    std::array<std::unique_ptr<CrossoverModulePage>, numRanges> rangePages;
    std::unique_ptr<CrossoverSettingsControls> crossoverSettingsControls;
    UiScrollViewport pageViewport;
    std::unique_ptr<LocalContinuousControl> pageScroll;
    bool uiStateLoaded = false;
    bool pageScrollRestored = false;
    size_t visibleRangeIndex = 0;
    int restoredPageScrollY = 0;
    juce::String uiStateSignature;
    std::array<bool, numRanges> manualSoloMask {};
    bool autoSoloEnabled = false;
    bool manualSoloInclusive = false;

    friend class CrossoverRangePage;
    friend class InstanceCrossoverControls;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CrossoverModuleComponent)
};
