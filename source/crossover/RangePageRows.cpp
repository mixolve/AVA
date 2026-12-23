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

int CrossoverRangePage::RowBase::getTopGap() const noexcept
{
    return hasTopGap ? getUiRowGap(*this) : 0;
}

void CrossoverRangePage::RowBase::mouseDown(const juce::MouseEvent& event)
{
    if (auto* page = findParentComponentOfClass<CrossoverRangePage>())
        page->mouseDown(event.getEventRelativeTo(page));
    else clearKeyboardFocus(*this);
}

namespace
{
// One tile, two settings: the shared name, then a value per row.
void addSecondValue(ParameterField& primary, std::unique_ptr<ParameterField> secondary)
{
    primary.setBypassIndicatorVisible(false);
    primary.getProperties().set("sharedValueTitle", true);
    primary.getProperties().set("footerValue", true);
    primary.setBottomValue(std::move(secondary));
}

}

CrossoverRangePage::ParameterRow::ParameterRow(CrossoverRangePage& pageIn,
                                                CrossoverModuleComponent& ownerIn,
                                                juce::String parameterId,
                                                juce::String auxiliaryToggleParameterId,
                                                const CrossoverControlSpec& spec)
    : page(pageIn),
      owner(ownerIn),
      controlSpec(spec)
{
    control = std::make_unique<ParameterControl>(
        ownerIn.valueTreeState,
        parameterId,
        spec.label,
        spec.decimals);
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, spec.suffix);
    hasTopGap = spec.hasTopGap;
    addAndMakeVisible(*control);

    refreshInteractionState();

    // COMB is bypassed from the module menu only.
    if (juce::String(spec.suffix) != "comb.count")
        bindAuxiliary(*control, owner.valueTreeState, auxiliaryToggleParameterId, policy, control.get());
    const juce::String suffix(spec.suffix);
    if (suffix == "comb.count" && owner.valueTreeState.getParameter(owner.config.makeRangeParameterId(page.rangeIndex, "mts.haas-left")) != nullptr)
    {
        const auto id = [&](const char* name) { return owner.config.makeRangeParameterId(page.rangeIndex, name); };
        haasControl = std::make_unique<ParameterControl>(owner.valueTreeState, id("mts.haas-left"), "HAAS", 2);
        auto right = std::make_unique<ParameterControl>(owner.valueTreeState, id("mts.haas-right"), "RIGHT", 2);
        right->setRangeIndicatorsVisible(false);
        addSecondValue(*haasControl, std::move(right));
        addChildComponent(*haasControl);
    }
    if (spec.secondSuffix != nullptr)
    {
        auto secondary = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeRangeParameterId(page.rangeIndex, spec.secondSuffix), spec.secondLabel, spec.secondDecimals);
        secondary->setRangeIndicatorsVisible(false);
        addSecondValue(*control, std::move(secondary));
        page.listenToParameter(parameterId);
    }
    if (spec.menuSuffix != nullptr)
    {
        auto hidden = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeRangeParameterId(page.rangeIndex, spec.menuSuffix), spec.menuLabel, 2);
        hidden->setRangeIndicatorsVisible(false);
        control->setMenuValue(std::move(hidden));
    }
    if (suffix == "nst.cfg" || suffix == "nst.strength")
    {
        const bool guidance = suffix == "nst.cfg";
        auto secondary = std::make_unique<ParameterControl>(owner.valueTreeState,
            owner.config.makeRangeParameterId(page.rangeIndex, guidance ? "nst.apg" : "nst.steps"),
            guidance ? "APG" : "STEPS", guidance ? 2 : 0);
        secondary->setRangeIndicatorsVisible(false);
        control->setBypassIndicatorVisible(false);
        control->getProperties().set("sharedValueTitle", true);
        control->getProperties().set("footerValue", true);
        control->setBottomValue(std::move(secondary));
        if (guidance) page.listenToParameter(parameterId);
    }
    if (suffix == "impact")
    {
        const auto directionId = owner.config.makeRangeParameterId(page.rangeIndex, "direction");
        if (auto* direction = owner.valueTreeState.getParameter(directionId))
        {
            const auto select = [direction](int index)
            {
                direction->beginChangeGesture();
                direction->setValueNotifyingHost(direction->convertTo0to1(float(index)));
                direction->endChangeGesture();
            };
            const auto active = [direction](int index)
                { return juce::roundToInt(direction->convertFrom0to1(direction->getValue())) == index; };
            control->setBypassIndicatorVisible(true);
            control->setPermanentFooterActions(true);
            control->setBottomActions({
                {"L", [select] { select(0); }, [active] { return active(0); }, -1, false, directionId},
                {"R", [select] { select(1); }, [active] { return active(1); }, -1, false, directionId},
            });
            page.listenToParameter(directionId);
        }
    }
    const bool harmonic = suffix.length() == 6 && suffix.startsWith("sat.h") && suffix.getLastCharacter() >= '2';
    if (suffix == "sat.even" || suffix == "sat.odd" || harmonic)
    {
        const auto soloId = owner.config.makeRangeParameterId(page.rangeIndex, (suffix + "-solo").toRawUTF8());
        if (auto* solo = owner.valueTreeState.getParameter(soloId))
        {
            const auto toggle = [solo]
            {
                solo->beginChangeGesture();
                solo->setValueNotifyingHost(solo->getValue() >= .5f ? 0.0f : 1.0f);
                solo->endChangeGesture();
            };
            // EVEN and ODD keep SOLO in their MENU, under CURVE.
            if (!harmonic)
                control->setBottomActions({
                    {"SOLO", toggle, [solo] { return solo->getValue() >= .5f; }, -1, false, soloId,
                        false, "Hear only what this knob adds"},
                });
            else
            {
                control->setBypassIndicatorVisible(true);
                control->setPermanentFooterActions(true);
                control->setBottomActions({
                    {"S", toggle, [solo] { return solo->getValue() >= .5f; }, -1, false, soloId,
                        false, "Hear only what this knob adds"},
                });
            }
            page.listenToParameter(soloId);
        }
    }
    if (suffix == "mts.odd")
    {
        const auto turnId = owner.config.makeRangeParameterId(page.rangeIndex, "mts.odd-turn");
        if (auto* turn = owner.valueTreeState.getParameter(turnId))
        {
            const auto toggle = [turn]
            {
                turn->beginChangeGesture();
                turn->setValueNotifyingHost(turn->getValue() >= .5f ? 0.0f : 1.0f);
                turn->endChangeGesture();
            };
            control->setBypassIndicatorVisible(true);
            control->setPermanentFooterActions(true);
            control->setBottomActions({
                {"90", toggle, [turn] { return turn->getValue() >= .5f; }, -1, false, turnId,
                    false, "Turns this Side 90 degrees so no channel gets louder"},
            });
            page.listenToParameter(turnId);
        }
    }
    if (suffix == "mts.side" || suffix == "mts.asym")
    {
        const auto balanceId = owner.config.makeRangeParameterId(page.rangeIndex,
            suffix == "mts.side" ? "mts.side-balance" : "mts.asym-balance");
        if (auto* balance = owner.valueTreeState.getParameter(balanceId))
        {
            const auto toggle = [balance]
            {
                balance->beginChangeGesture();
                balance->setValueNotifyingHost(balance->getValue() >= .5f ? 0.0f : 1.0f);
                balance->endChangeGesture();
            };
            control->setBottomActions({
                {"BALANCE", toggle, [balance] { return balance->getValue() >= .5f; }, -1, false, balanceId,
                    false, "Keeps this Side from making one channel louder"},
            });
            page.listenToParameter(balanceId);
        }
    }
    if (ava::modules::nst_drop::isSeedParameter(suffix))
        ava::modules::nst_drop::configureSeed(*control, owner.valueTreeState);
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->onValueChanged = [this] { refreshInteractionState(); };
    refreshInteractionState();
}

int CrossoverRangePage::ParameterRow::getPreferredHeight() const
{
    return getSquareControlSize(*this);
}

void CrossoverRangePage::ParameterRow::resized()
{
    if (control != nullptr) control->setBounds(getLocalBounds());
    if (haasControl != nullptr) haasControl->setBounds(getLocalBounds());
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
        control->setTitleText(policy.title != nullptr ? policy.title : controlSpec.label);
        if (juce::String(controlSpec.suffix) == "impact") control->repaint();
        if (controlSpec.secondSuffix != nullptr)
            if (auto* second = dynamic_cast<ParameterControl*>(control->getBottomValue()))
            {
                const auto other = owner.config.getControlPolicy(page.rangeIndex, controlSpec.secondSuffix);
                second->setInteractionEnabled(other.enabled);
                second->setValuePresentation(other.presentation);
            }
        if (juce::String(controlSpec.suffix) == "nst.cfg")
            if (auto* apg = dynamic_cast<ParameterControl*>(control->getBottomValue()))
                apg->setInteractionEnabled(owner.config.getControlPolicy(page.rangeIndex, "nst.apg").enabled);
        if (ava::modules::nst_drop::isSeedParameter(controlSpec.suffix))
            ava::modules::nst_drop::refreshSeed(*control, policy.enabled);
    }
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->setEnabled(policy.enabled);
    if (haasControl != nullptr)
    {
        const auto* mode = owner.valueTreeState.getRawParameterValue(owner.config.makeRangeParameterId(page.rangeIndex, "mts.mode"));
        const bool phase = mode != nullptr && mode->load() < .5f && owner.config.getControlPolicy(page.rangeIndex, "mts.mode").visible;
        control->setVisible(!phase);
        haasControl->setVisible(phase);
        haasControl->setInteractionEnabled(policy.enabled);
        if (auto* right = dynamic_cast<ParameterControl*>(haasControl->getBottomValue()))
            right->setInteractionEnabled(policy.enabled);
    }
}

CrossoverRangePage::ChoiceRow::ChoiceRow(CrossoverModuleComponent& ownerIn, const size_t rangeIndexIn,
                                         const juce::String& parameterId,
                                         const juce::String& auxiliaryToggleId,
                                         const CrossoverControlSpec& spec)
    : owner(ownerIn), rangeIndex(rangeIndexIn), suffix(spec.suffix)
{
    secondSuffix = spec.secondSuffix;
    control = std::make_unique<ChoiceControl>(ownerIn.valueTreeState, parameterId, spec.label);
    const auto policy = owner.config.getControlPolicy(rangeIndexIn, spec.suffix);
    control->setBypassIndicatorVisible(true);
    control->getProperties().set("layoutCellSpan", policy.cellSpan);
    if (!policy.choices.isEmpty()) control->setChoices(policy.choices);
    addAndMakeVisible(*control);
    bindAuxiliary(*control, owner.valueTreeState, auxiliaryToggleId, policy);
    if (spec.secondSuffix != nullptr)
    {
        const auto id = owner.config.makeRangeParameterId(rangeIndexIn, spec.secondSuffix);
        if (dynamic_cast<juce::AudioParameterChoice*>(owner.valueTreeState.getParameter(id)) != nullptr)
            addSecondValue(*control, std::make_unique<ChoiceControl>(owner.valueTreeState, id, spec.secondLabel));
        else
        {
            auto secondary = std::make_unique<ParameterControl>(owner.valueTreeState, id, spec.secondLabel, 2);
            secondary->setRangeIndicatorsVisible(false);
            addSecondValue(*control, std::move(secondary));
        }
    }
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
    if (secondSuffix != nullptr)
    {
        const auto other = owner.config.getControlPolicy(rangeIndex, secondSuffix);
        if (auto* choice = dynamic_cast<ChoiceControl*>(control->getBottomValue()))
        {
            if (!other.choices.isEmpty()) choice->setChoices(other.choices);
            choice->setInteractionEnabled(other.enabled);
        }
        else if (auto* value = dynamic_cast<ParameterControl*>(control->getBottomValue()))
            value->setInteractionEnabled(other.enabled);
    }
    if (auxiliaryIndicator != nullptr) auxiliaryIndicator->setEnabled(policy.enabled);
    if (!owner.config.isRangeChoiceAvailable) return;
    if (auto* parameter = dynamic_cast<juce::AudioParameterChoice*>(
            owner.valueTreeState.getParameter(control->getParameterId())))
        for (int choice = 0; choice < parameter->choices.size(); ++choice)
            control->setChoiceEnabled(choice, owner.config.isRangeChoiceAvailable(suffix, choice));
}

int CrossoverRangePage::ChoiceRow::getPreferredHeight() const
{
    return getSquareControlSize(*this);
}

void CrossoverRangePage::ChoiceRow::resized()
{
    if (control != nullptr) control->setBounds(getLocalBounds());
}

CrossoverRangePage::ToggleRow::ToggleRow(CrossoverRangePage& pageIn,
                                         CrossoverModuleComponent& ownerIn,
                                         juce::String parameterId,
                                         const CrossoverControlSpec& spec)
    : page(pageIn), owner(ownerIn), parameterIdToToggle(std::move(parameterId)), suffix(spec.suffix)
{
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, spec.suffix);
    control = std::make_unique<ParameterControl>(owner.valueTreeState, parameterIdToToggle, spec.label, 0);
    hasTopGap = spec.hasTopGap;
    addAndMakeVisible(*control);
    const auto auxiliaryId = policy.metadata.auxiliarySuffix[0] != '\0'
        ? owner.config.makeRangeParameterId(page.rangeIndex, policy.metadata.auxiliarySuffix) : juce::String {};
    bindAuxiliary(*control, owner.valueTreeState, auxiliaryId, policy);
    if (suffix == "true-peak")
    {
        control->setBypassIndicatorVisible(false);
        const auto rateId = owner.config.makeRangeParameterId(page.rangeIndex, "true-peak-rate");
        if (auto* rate = owner.valueTreeState.getParameter(rateId))
        {
            const auto select = [this, rate](int index)
            {
                rate->beginChangeGesture();
                rate->setValueNotifyingHost(rate->convertTo0to1(float(index)));
                rate->endChangeGesture();
                control->repaint();
            };
            const auto active = [rate](int index) { return juce::roundToInt(rate->convertFrom0to1(rate->getValue())) == index; };
            control->setBottomActions({
                {"04", [select] { select(0); }, [active] { return active(0); }},
                {"08", [select] { select(1); }, [active] { return active(1); }},
                {"16", [select] { select(2); }, [active] { return active(2); }},
            });
            page.listenToParameter(rateId);
        }
    }
    refreshExternalState();
}

int CrossoverRangePage::ToggleRow::getPreferredHeight() const
{
    return getSquareControlSize(*this);
}

void CrossoverRangePage::ToggleRow::refreshExternalState()
{
    const auto policy = owner.config.getControlPolicy(page.rangeIndex, suffix);
    hiddenForMode = !policy.visible;
    const auto enabled = policy.enabled;
    control->setInteractionEnabled(enabled);
    if (suffix == "true-peak")
    {
        for (const auto* label : {"04", "08", "16"}) control->setBottomActionEnabled(label, enabled);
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

    hasTopGap = spec.hasTopGap;
    updateText();
}

int CrossoverRangePage::ReadoutRow::getPreferredHeight() const
{
    return getSquareControlSize(*this);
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
    hasTopGap = spec.hasTopGap;
    addAndMakeVisible(*control);

    noteControl = std::make_unique<ChoiceControl>(owner.valueTreeState, noteParameterIdToEdit, spec.label);
    addChildComponent(*noteControl);
    modeIndicator = std::make_unique<AccessoryButton>("MD");
    modeIndicator->bindParameter(owner.valueTreeState, modeParameterIdToEdit, true);
    modeIndicator->onValueChanged = [this] { updateModeControl(); };
    // Time values have no BP button; MD is the only button here.
    control->setBypassIndicatorVisible(false);
    noteControl->setBypassIndicatorVisible(false);
    control->setBottomAccessory(modeIndicator.get());
    updateModeControl();
}

int CrossoverRangePage::TimeRow::getPreferredHeight() const
{
    return getSquareControlSize(*this);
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
            control->setBottomAccessory(nullptr);
            noteControl->setBottomAccessory(nullptr);
            if (noteMode) noteControl->setBottomAccessory(modeIndicator.get());
            else control->setBottomAccessory(modeIndicator.get());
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
