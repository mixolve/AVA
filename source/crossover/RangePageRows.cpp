#include "../modules/shared/TimeUnits.h"
#include "ModuleBindings.h"
#include "RangePage.h"
#include "UiSupport.h"
#include "UiStateSchema.h"

#include "../shell/EditorSetup.h"
#include "../modules/shared/BlockParameters.h"
#include "../modules/nst/DropPanel.h"
#include "../modules/dyn/Parameters.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace crossover_ui;
using namespace parameter_control_support;

void CrossoverRangePage::RowBase::mouseDown(const juce::MouseEvent& event)
{
    if (auto* page = findParentComponentOfClass<CrossoverRangePage>())
        page->mouseDown(event.getEventRelativeTo(page));
    else clearKeyboardFocus(*this);
}

namespace
{
// The setting that a control keeps in its menu: a list or a number.
std::unique_ptr<ParameterField> makeMenuSetting(juce::AudioProcessorValueTreeState& state, const juce::String& id,
                                                const char* label)
{
    if (dynamic_cast<juce::AudioParameterChoice*>(state.getParameter(id)) != nullptr)
        return std::make_unique<ChoiceControl>(state, id, label);
    return std::make_unique<ParameterControl>(state, id, label, 2);
}
}

CrossoverRangePage::ParameterRow::ParameterRow(CrossoverRangePage& pageIn,
                                                juce::String parameterId,
                                                juce::String auxiliaryToggleParameterId,
                                                const CrossoverControlSpec& spec)
    : page(pageIn),
      owner(pageIn.owner),
      controlSpec(spec),
      control(std::make_unique<ParameterControl>(owner.valueTreeState, parameterId, spec.label, spec.decimals))
{
    const juce::String suffix(spec.suffix);
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, spec.suffix);
    addAndMakeVisible(*control);

    refreshInteractionState();

    // COMB is bypassed from the module menu only.
    if (suffix != "comb.count" && suffix != "varispeed.rate")
        bindAuxiliary(*control, owner.valueTreeState, auxiliaryToggleParameterId, policy, control.get());
    if (suffix == "varispeed.rate")
        if (auto* units = owner.valueTreeState.getParameter(auxiliaryToggleParameterId))
        {
            auto list = std::make_unique<LocalChoiceControl>("UNITS", juce::StringArray{"TIME", "NOTE"}, int(isOn(*units)));
            list->onValueChanged = [units, choice = list.get()]
                { setWithGesture(*units, choice->getSelectedChoiceIndex() == 1 ? 1.0f : 0.0f); };
            unitsList = list.get();
            control->setMenuValue(std::move(list));
        }
    if (spec.menuSuffix != nullptr)
        control->setMenuValue(makeMenuSetting(owner.valueTreeState,
            owner.config.makeRangeParameterId(page.rangeIndex, spec.menuSuffix), spec.menuLabel));
    const auto findParameter = [this](const juce::String& local)
    {
        auto* parameter = owner.valueTreeState.getParameter(owner.config.makeRangeParameterId(page.rangeIndex, local.toRawUTF8()));
        if (parameter != nullptr) page.listenToParameter(parameter->getParameterID());
        return parameter;
    };
    if (suffix == "impact")
        if (auto* direction = findParameter("direction"))
            control->setActions({makeChoiceAction(*direction, 0, "L"), makeChoiceAction(*direction, 1, "R")});
    const bool harmonic = suffix.length() == 6 && suffix.startsWith("sat.h") && suffix.getLastCharacter() >= '2';
    if (suffix == "sat.even" || suffix == "sat.odd" || harmonic)
        if (auto* solo = findParameter(suffix + "-solo"))
        {
            // EVEN and ODD keep SOLO in their menu, under CURVE.
            control->getProperties().set(harmonic ? "menuWideSecond" : "menuWideFirst", true);
            control->setActions({makeToggleAction(*solo, "SOLO", "Hear only what this knob adds")});
        }
    if (suffix == "mts.odd")
        if (auto* turn = findParameter("mts.odd-turn"))
            control->setActions({makeToggleAction(*turn, "90", "Turns this Side 90 degrees so no channel gets louder")});
    if (suffix == "mts.side" || suffix == "mts.asym")
        if (auto* balance = findParameter(suffix + "-balance"))
            control->setActions({makeToggleAction(*balance, "BAL", "Keeps this Side from making one channel louder")});
    if (ava::modules::nst_drop::isSeedParameter(suffix))
        ava::modules::nst_drop::configureSeed(*control, owner.valueTreeState);
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->onValueChanged = [this] { refreshInteractionState(); };
    refreshInteractionState();
}

void CrossoverRangePage::ParameterRow::resized()
{
    if (control != nullptr) control->setBounds(getLocalBounds());
}

void CrossoverRangePage::ParameterRow::refreshExternalState()
{
    refreshInteractionState();
}

void CrossoverRangePage::ParameterRow::refreshInteractionState()
{
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, controlSpec.suffix);
    hiddenForMode = !policy.visible;
    if (control != nullptr) {
        control->setInteractionEnabled(policy.enabled);
        control->setValuePresentation(policy.presentation);
        if (unitsList != nullptr)
            if (auto* units = owner.valueTreeState.getRawParameterValue(
                    owner.config.makeRangeParameterId(page.rangeIndex, "varispeed.units")))
                unitsList->setSelectedChoiceIndex(units->load() >= .5f ? 1 : 0, false);
        control->setTitleText(policy.title != nullptr ? policy.title : controlSpec.label);
        if (juce::String(controlSpec.suffix) == "impact") control->repaint();
        if (ava::modules::nst_drop::isSeedParameter(controlSpec.suffix))
            ava::modules::nst_drop::refreshSeed(*control, policy.enabled);
    }
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->setEnabled(policy.enabled);
}

CrossoverRangePage::ChoiceRow::ChoiceRow(CrossoverModuleComponent& ownerIn, const size_t rangeIndexIn,
                                         const juce::String& parameterId,
                                         const juce::String& auxiliaryToggleId,
                                         const CrossoverControlSpec& spec)
    : owner(ownerIn), rangeIndex(rangeIndexIn), suffix(spec.suffix)
{
    control = std::make_unique<ChoiceControl>(ownerIn.valueTreeState, parameterId, spec.label);
    const auto policy = owner.config.getControlPolicy(rangeIndexIn, spec.suffix);
    control->setBypassIndicatorVisible(true);
    if (!policy.choices.isEmpty()) control->setChoices(policy.choices);
    addAndMakeVisible(*control);
    bindAuxiliary(*control, owner.valueTreeState, auxiliaryToggleId, policy);
    if (spec.menuSuffix != nullptr)
        control->setMenuValue(makeMenuSetting(owner.valueTreeState,
            owner.config.makeRangeParameterId(rangeIndexIn, spec.menuSuffix), spec.menuLabel));
    if (suffix == "sc-channel" && owner.config.configureSidechainControl)
        owner.config.configureSidechainControl(*control);
    refreshExternalState();
}

void CrossoverRangePage::ChoiceRow::refreshExternalState()
{
    const auto policy = owner.config.getControlPolicy(rangeIndex, suffix);
    hiddenForMode = !policy.visible;
    if (policy.title != nullptr) control->setTitleText(policy.title);
    // MODE uses the same control for TIME and SPECTRAL: keep its hover
    // value choices in sync when DOMAIN changes, without rebuilding it.
    if (!policy.choices.isEmpty()) control->setChoices(policy.choices);
    control->setInteractionEnabled(policy.enabled);
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->setEnabled(policy.enabled);
    if (!owner.config.isRangeChoiceAvailable) return;
    if (auto* parameter = dynamic_cast<juce::AudioParameterChoice*>(
            owner.valueTreeState.getParameter(control->getParameterId())))
        for (int choice = 0; choice < parameter->choices.size(); ++choice)
            control->setChoiceEnabled(choice, owner.config.isRangeChoiceAvailable(suffix, choice));
}

void CrossoverRangePage::ChoiceRow::resized()
{
    if (control != nullptr) control->setBounds(getLocalBounds());
}

CrossoverRangePage::ToggleRow::ToggleRow(CrossoverRangePage& pageIn,
                                         juce::String parameterId,
                                         const juce::String& auxiliaryToggleId,
                                         const CrossoverControlSpec& spec)
    : page(pageIn), owner(pageIn.owner), parameterIdToToggle(std::move(parameterId)), suffix(spec.suffix),
      control(std::make_unique<ParameterControl>(owner.valueTreeState, parameterIdToToggle, spec.label, 0))
{
    addAndMakeVisible(*control);
    bindAuxiliary(*control, owner.valueTreeState, auxiliaryToggleId,
                  owner.config.getControlPolicy(page.rangeIndex, spec.suffix));
    if (spec.menuSuffix != nullptr)
        control->setMenuValue(makeMenuSetting(owner.valueTreeState,
            owner.config.makeRangeParameterId(page.rangeIndex, spec.menuSuffix), spec.menuLabel));
    if (suffix == "varispeed.preserve") page.listenToParameter(parameterIdToToggle);
    if (suffix == "true-peak")
    {
        control->setBypassIndicatorVisible(false);
        const auto rateId = owner.config.makeRangeParameterId(page.rangeIndex, "true-peak-rate");
        if (auto* rate = owner.valueTreeState.getParameter(rateId))
        {
            control->setActions({makeChoiceAction(*rate, 0, "04"), makeChoiceAction(*rate, 1, "08"), makeChoiceAction(*rate, 2, "16")});
            page.listenToParameter(rateId);
        }
    }
    refreshExternalState();
}

void CrossoverRangePage::ToggleRow::refreshExternalState()
{
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, suffix);
    hiddenForMode = !policy.visible;
    const auto enabled = policy.enabled;
    control->setInteractionEnabled(enabled);
    if (suffix == "varispeed.preserve")
        if (auto* quality = dynamic_cast<ChoiceControl*>(control->getMenuValue()))
            quality->setInteractionEnabled(owner.config.getControlPolicy(page.rangeIndex, "varispeed.quality").enabled);
    if (suffix == "true-peak")
    {
        for (const auto* label : {"04", "08", "16"}) control->setActionEnabled(label, enabled);
        for (auto* child : control->getChildren()) child->repaint();
    }
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->setEnabled(enabled);
}

void CrossoverRangePage::ToggleRow::resized()
{
    control->setBounds(getLocalBounds());
}

CrossoverRangePage::ReadoutRow::ReadoutRow(CrossoverModuleComponent& ownerIn,
                                           juce::String degreeParameterId,
                                           juce::String flipParameterId,
                                           const CrossoverControlSpec& spec)
    : owner(ownerIn),
      degreeParameterIdToRead(std::move(degreeParameterId)),
      flipParameterIdToRead(std::move(flipParameterId))
{
    value.getProperties().set(juce::Identifier("oscParameterId"), degreeParameterIdToRead);
    value.getProperties().set(juce::Identifier("oscParameterId2"), flipParameterIdToRead);
    value.getProperties().set("readoutStateType", owner.valueTreeState.state.getType().toString());
    value.setStatusTitle(spec.label);
    value.getProperties().set("controlHelpIdentity", "position-readout");
    value.setFont(makeUiFont());
    value.setColour(juce::Label::textColourId, uiWhite);
    value.setColour(juce::Label::backgroundColourId, uiGreyDark);
    value.setColour(juce::Label::outlineColourId, uiGreyLight);
    value.setJustificationType(juce::Justification::centred);
    value.setBorderSize(juce::BorderSize<int> { 1 });
    addAndMakeVisible(value);

    updateText();
}

void CrossoverRangePage::ReadoutRow::refreshExternalState()
{
    updateText();
}

void CrossoverRangePage::ReadoutRow::resized()
{
    value.setBounds(getLocalBounds());
}

void CrossoverRangePage::ReadoutRow::updateText()
{
    const auto degree = readRawParameter(owner.valueTreeState, degreeParameterIdToRead, 0.0f);
    const auto flipRight = readRawParameter(owner.valueTreeState, flipParameterIdToRead, 0.0f) >= 0.5f;
    value.setText(getOrthogonalPositionDescription(degree, flipRight), juce::dontSendNotification);
}

CrossoverRangePage::TimeRow::TimeRow(CrossoverModuleComponent& ownerIn, const size_t rangeIndexIn,
                                     juce::String valueParameterId,
                                     juce::String modeParameterId,
                                     juce::String syncParameterId,
                                     const CrossoverControlSpec& spec)
    : controlSpec(spec), rangeIndex(rangeIndexIn), owner(ownerIn),
      valueParameterIdToEdit(std::move(valueParameterId)),
      modeParameterIdToEdit(std::move(modeParameterId)),
      noteParameterIdToEdit(std::move(syncParameterId))
{
    // Only one of the two presentations is a searchable control at a time.
    getProperties().set("searchVisibleChildrenOnly", true);
    control = std::make_unique<ParameterControl>(
        owner.valueTreeState,
        valueParameterIdToEdit,
        spec.label,
        spec.decimals);
    addAndMakeVisible(*control);

    noteControl = std::make_unique<ChoiceControl>(owner.valueTreeState, noteParameterIdToEdit, spec.label);
    addChildComponent(*noteControl);
    modeIndicator = std::make_unique<AccessoryButton>("MD");
    modeIndicator->bindParameter(owner.valueTreeState, modeParameterIdToEdit, true);
    modeIndicator->onValueChanged = [this] { updateModeControl(); };
    // Time values have no BP button; MD is the only button here.
    control->setBypassIndicatorVisible(false);
    noteControl->setBypassIndicatorVisible(false);
    control->setAccessory(modeIndicator.get());
    updateModeControl();
}

void CrossoverRangePage::TimeRow::refreshExternalState()
{
    updateModeControl();
}

void CrossoverRangePage::TimeRow::resized()
{
    if (control != nullptr) control->setBounds(getLocalBounds());
    if (noteControl != nullptr) noteControl->setBounds(getLocalBounds());
}

bool CrossoverRangePage::TimeRow::isNoteMode() const noexcept
{
    return getTimeModeIndex() > 0;
}

int CrossoverRangePage::TimeRow::getTimeModeIndex() const noexcept
{
    return juce::jmax(0,
                      static_cast<int>(std::round(readRawParameter(owner.valueTreeState,
                                                                    modeParameterIdToEdit,
                                                                    0.0f))));
}

juce::StringArray CrossoverRangePage::TimeRow::getNoteChoices() const
{
    auto choices = owner.config.getNoteChoices != nullptr
        ? owner.config.getNoteChoices()
        : juce::StringArray {};
    const auto typeIndex = getTimeModeIndex();

    if (typeIndex == 2)
        for (auto& choice : choices)
            choice << "T";
    else if (typeIndex == 3)
        for (auto& choice : choices)
            choice << ".";

    return choices;
}

void CrossoverRangePage::TimeRow::updateModeControl()
{
    if (control == nullptr)
        return;

    const auto noteMode = isNoteMode();
    control->setVisible(!noteMode);
    noteControl->setVisible(noteMode);
    noteControl->setChoices(getNoteChoices());
    if (modeIndicator != nullptr)
    {
        auto* target = noteMode ? static_cast<juce::Component*>(noteControl.get()) : control.get();
        if (modeIndicator->getParentComponent() != target)
        {
            control->setAccessory(nullptr);
            noteControl->setAccessory(nullptr);
            if (noteMode) noteControl->setAccessory(modeIndicator.get());
            else control->setAccessory(modeIndicator.get());
        }
    }
    {
        const auto policy = owner.config.getControlPolicy(rangeIndex, controlSpec.suffix);
        hiddenForMode = !policy.visible;
        const auto enabled = policy.enabled;
        control->setInteractionEnabled(enabled);
        noteControl->setInteractionEnabled(enabled);
        if (modeIndicator != nullptr) modeIndicator->setEnabled(enabled);
    }
}
