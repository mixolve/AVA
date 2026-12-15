#include "ParameterEditing.h"
#include <algorithm>
#include "ParameterControl.h"
#include "ValueEditor.h"
#include "Editor.h"
#include "../modules/shared/BlockParameters.h"
#include "../modules/dyn/Parameters.h"
#include "../modules/eql/ParameterIds.h"
#include "ModuleCopyTargets.h"

void parameter_control_support::configureHiddenSlider(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setInterceptsMouseClicks(false, false);
    slider.setScrollWheelEnabled(false);
    slider.setAlpha(0.0f);
    slider.setWantsKeyboardFocus(false);
    slider.setMouseClickGrabsKeyboardFocus(false);
}

namespace
{
// The child APVTS of a copied module uses the same local parameter IDs as
// its original. Qualify the host target using the control's actual ancestor,
// not whichever module happens to be selected in the editor.
juce::String hostTargetForControl(juce::Component& source, juce::String local)
{
    for (auto* component = &source; component != nullptr; component = component->getParentComponent())
    {
        const auto uidValue = component->getProperties().getWithDefault("moduleCopyUid", -1);
        const auto uid = static_cast<int>(uidValue);
        if (uid < ava::module_stack::originalCount) continue;
        if (local.startsWith("filter-"))
        {
            const auto band = static_cast<int>(component->getProperties().getWithDefault("moduleCopyBand", -1));
            if (!juce::isPositiveAndBelow(band, 6)) return {};
            local = "band-" + juce::String(band + 1) + "_" + local;
        }
        return ava::module_copy_targets::make(uid, local);
    }
    return local;
}

juce::RangedAudioParameter* bypassFor(juce::AudioProcessorValueTreeState& state, const juce::String& id)
{
    if (state.state.hasType("eql_state"))
    {
        for (int filter = 0; filter < EqlModuleProcessor::maxFilterCount; ++filter)
        {
            const auto bypassId = EqlModuleProcessor::getFilterBypassParamId(filter);
            bool matches = false;
            forEachFilterParameterId(filter, [&] (const juce::String& candidate) { matches = matches || id == candidate; });
            if (matches) return state.getParameter(bypassId);
        }
        return nullptr;
    }
    const auto prefix = id.upToFirstOccurrenceOf("_", true, false);
    const auto suffix = id.fromFirstOccurrenceOf("_", false, false);
    if (state.state.hasType("chain_state"))
        for (const auto& spec : ava::modules::chain::parameters::parameterSpecs)
            if (suffix == spec.suffix
                || (spec.control.modeSuffix[0] != '\0' && suffix == spec.control.modeSuffix)
                || (spec.control.noteSuffix[0] != '\0' && suffix == spec.control.noteSuffix))
                return spec.bypassSuffix[0] != '\0' ? state.getParameter(prefix + spec.bypassSuffix) : nullptr;
    if (state.state.hasType("dyn_state"))
        for (const auto& spec : dyn::parameters::parameterSpecs)
            if (dyn::parameters::hasBypass(spec)
                && (suffix == spec.suffix
                    || (spec.control.modeSuffix[0] != '\0' && suffix == spec.control.modeSuffix)
                    || (spec.control.noteSuffix[0] != '\0' && suffix == spec.control.noteSuffix)))
                return state.getParameter(prefix + dyn::parameters::bypassSuffix(spec));
    return nullptr;
}
}

void parameter_control_support::bindParameterIndicators(ValueBoxComponent& value,
    juce::Component& source, std::function<juce::String()> parameterId,
    std::function<juce::RangedAudioParameter*()> parameter, juce::AudioProcessorValueTreeState& state)
{
    const auto suffix = parameterId().fromFirstOccurrenceOf("_", false, false);
    const auto& specs = ava::modules::chain::parameters::parameterSpecs;
    const auto spec = std::find_if(specs.begin(), specs.end(),
                                   [&suffix](const auto& entry) { return suffix == entry.suffix; });
    const auto allowsHostSlot = !state.state.hasType("chain_state") || spec == specs.end() || spec->control.hostSlot;
    value.getProperties().set("hostSlotUnavailable", !allowsHostSlot);
    if (!allowsHostSlot)
    {
        if (auto* field = dynamic_cast<ParameterField*>(&source))
            field->setBottomIndicatorsVisible(false, field->isBottomIndicatorVisible(1));
        value.bottomIndicators[0] = {};
        bindBypassIndicator(value, std::move(parameterId), state);
        return;
    }
    value.bottomIndicators[0] = {
        [&source, parameterId, parameter] () -> int
        {
            if (parameter() == nullptr) return -1;
            if (auto* owner = source.findParentComponentOfClass<AvaAudioProcessorEditor>())
                return owner->isHostSlotAssigned(hostTargetForControl(source, parameterId())) ? 1 : 0;
            return -1;
        },
        [&source, parameterId, parameter] (bool)
        {
            if (parameter() != nullptr)
                if (auto* owner = source.findParentComponentOfClass<AvaAudioProcessorEditor>())
                    owner->handleHostSlotAssignRequest(hostTargetForControl(source, parameterId()));
        }
    };
    bindBypassIndicator(value, std::move(parameterId), state);
}

ValueBoxComponent::BottomIndicator parameter_control_support::makeParameterToggleIndicator(juce::RangedAudioParameter* parameter)
{
    return {
        [parameter] () -> int { return parameter != nullptr ? (parameter->getValue() >= 0.5f ? 1 : 0) : -1; },
        [parameter] (bool enabled)
        {
            if (parameter != nullptr)
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
                parameter->endChangeGesture();
            }
        }
    };
}

void parameter_control_support::bindBypassIndicator(ValueBoxComponent& value,
    std::function<juce::String()> parameterId, juce::AudioProcessorValueTreeState& state)
{
    value.bottomIndicators[1] = makeParameterToggleIndicator(bypassFor(state, parameterId()));
}

void ParameterField::paintOverChildren(juce::Graphics& graphics)
{
    const auto drawHover = [this, &graphics] (const juce::Button* button)
    {
        if (button == nullptr || !button->isVisible() || !button->isEnabled()
            || bool(button->getProperties().getWithDefault("passiveBottomAction", false))) return;
        const auto fieldBounds = getLocalArea(button, button->getLocalBounds());
        RangeIndicator::paintHover(graphics, *button, *this, fieldBounds, true);
    };
    drawHover(bottomAccessory);
    drawHover(dynamic_cast<AccessoryButton*>(bottomComponent.getComponent()));
    for (const auto& button : bottomActions) drawHover(button.get());
    for (const auto& button : temporaryBottomActions) drawHover(button.get());
}

void ParameterField::repaintBottomHover(const juce::Component& button)
{
    repaint(getLocalArea(&button, button.getLocalBounds()).expanded(3));
}

void ParameterField::setBottomAccessory(AccessoryButton* accessory)
{
    bottomAccessory = accessory;
    if (accessory != nullptr) addAndMakeVisible(*accessory);
    resized();
}

void ParameterField::setBottomComponent(juce::Component& component)
{
    if (bottomComponent == &component) return;
    if (bottomComponent != nullptr) removeChildComponent(bottomComponent.getComponent());
    bottomComponent = &component;
    addAndMakeVisible(component);
    resized();
    repaint();
}

void ParameterField::setBottomValue(std::unique_ptr<ParameterField> component)
{
    ownedBottomValue = std::move(component);
    if (ownedBottomValue == nullptr) return;
    ownedBottomValue->getProperties().set("embeddedValueRow", true);
    ownedBottomValue->setBottomIndicatorsVisible(false, false);
    for (auto* child : ownedBottomValue->getChildren())
        if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
            box->getProperties().set("embeddedValueRow", true);
    setBottomComponent(*ownedBottomValue);
}

void ParameterField::mirrorBottomActions(const ParameterField& source)
{
    // Copy the existing callbacks and active-state readers, not a new action.
    // Safe pointers keep a pinned tile from invoking a destroyed source editor.
    if (bottomActions.size() != source.bottomActions.size())
    {
        bottomActions.clear();
        for (const auto& original : source.bottomActions)
        {
            auto button = std::make_unique<InternalControlButton>(original->getButtonText());
            button->setButtonText(original->getButtonText());
            button->setComponentID(original->getComponentID());
            button->getProperties().set("actionSlot", original->getProperties()["actionSlot"]);
            addAndMakeVisible(*button);
            bottomActions.push_back(std::move(button));
        }
        resized();
    }
    for (size_t i = 0; i < bottomActions.size(); ++i)
    {
        auto& button = static_cast<InternalControlButton&>(*bottomActions[i]);
        auto* original = static_cast<InternalControlButton*>(source.bottomActions[i].get());
        auto safe = juce::Component::SafePointer<InternalControlButton>(original);
        button.onClick = [safe] { if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick(); };
        button.readActive = [safe] { return safe != nullptr && (safe->readActive ? safe->readActive() : safe->getToggleState()); };
        button.setEnabled(original->isEnabled());
        const bool active = button.readActive();
        if (button.getToggleState() != active) button.setActive(active);
    }
}

bool ParameterField::hasTopInternalControls() const noexcept
{
    for (auto* child : getChildren())
        if (const auto* value = dynamic_cast<const ValueBoxComponent*>(child))
            return value->hasTopInternalControls();
    return false;
}

bool ParameterField::hasBottomInternalControls() const noexcept
{
    if (bottomAccessory != nullptr || bottomComponent != nullptr
        || !bottomActions.empty() || !temporaryBottomActions.empty()) return true;
    for (auto* child : getChildren())
        if (const auto* value = dynamic_cast<const ValueBoxComponent*>(child))
            return value->hasBottomInternalControls();
    return bottomIndicatorsVisible[0] || bottomIndicatorsVisible[1];
}

int ParameterField::getBottomIndicatorSize() const noexcept
{
    return RangeIndicator::bottomControlSize(*this, getLocalBounds(), bottomIndicatorSize);
}

int ParameterField::getBottomComponentCount() const noexcept
{
    const auto& actions = temporaryBottomActions.empty() ? bottomActions : temporaryBottomActions;
    return int(actions.size()) + int(bottomAccessory != nullptr) + int(bottomComponent != nullptr);
}

namespace
{
juce::Rectangle<int> bottomFieldCell(const ParameterField& field, juce::Rectangle<int> strip, int slot, int columns)
{
    if (columns == 2 && bool(field.getProperties().getWithDefault("wideBandSolo", false)))
    {
        const auto slWidth = juce::jmin(strip.getWidth() / 2, controlContentRowHeight(field.getHeight()));
        const auto sl = strip.removeFromLeft(slWidth);
        strip.removeFromLeft(juce::jmin(controlInnerGap, strip.getWidth()));
        return slot == 0 ? sl : strip;
    }
    return controlStripCell(strip, slot, columns);
}
}

juce::Rectangle<int> ParameterField::getBottomTextZone(juce::Rectangle<int> bounds, int index, int count) const
{
    const auto strip = getInternalControlStrip(*this, bounds);

    // The actual indicator can be hidden by a choice control even when its
    // field-level visibility flag remains set. Reserve spacing only for
    // markers that are really painted.
    auto indicatorShown = [this] (int side)
    {
        if (!isBottomIndicatorVisible(side)) return false;
        for (auto* child : getChildren())
            if (const auto* box = dynamic_cast<const ValueBoxComponent*>(child))
                return box->isBottomIndicatorVisible(side);
        return true;
    };
    const auto leftCount = indicatorShown(0) ? 1 : 0;
    const auto rightCount = indicatorShown(1) ? 1 : 0;
    const auto columns = juce::jmax(1, count + leftCount + rightCount);
    const auto slot = juce::jlimit(0, columns - 1, index + leftCount);
    return bottomFieldCell(*this, strip, slot, columns);
}

juce::Rectangle<int> ParameterField::getBottomSideZone(juce::Rectangle<int> bounds, int side) const
{
    const auto count = getBottomComponentCount();
    auto left = isBottomIndicatorVisible(0), right = isBottomIndicatorVisible(1);
    for (auto* child : getChildren())
        if (const auto* box = dynamic_cast<const ValueBoxComponent*>(child))
        { left = box->isBottomIndicatorVisible(0); right = box->isBottomIndicatorVisible(1); break; }
    const auto columns = juce::jmax(1, count + int(left) + int(right));
    const auto strip = getInternalControlStrip(*this, bounds);
    const auto slot = side == 0 ? 0 : columns - 1;
    return bottomFieldCell(*this, strip, slot, columns);
}

void ParameterField::layoutBottomAccessory(juce::Rectangle<int> bounds)
{
    if (bottomAccessory != nullptr) bottomAccessory->placeIn(bounds);
    const auto& actions = temporaryBottomActions.empty() ? bottomActions : temporaryBottomActions;
    const auto actionCount = static_cast<int>(actions.size());
    const auto count = getBottomComponentCount();
    const auto firstAction = int(bottomAccessory != nullptr);
    for (int index = 0; index < actionCount; ++index)
    {
        const auto zone = getBottomTextZone(bounds, firstAction + index, count);
        actions[static_cast<size_t>(index)]->setBounds(zone);
        actions[static_cast<size_t>(index)]->toFront(false);
    }
    if (bottomComponent != nullptr)
    {
        bottomComponent->setBounds(getBottomTextZone(bounds, count - 1, count));
        bottomComponent->toFront(false);
    }
}

void ParameterField::setBottomActions(std::initializer_list<BottomAction> actions)
{
    if (bottomActions.size() == actions.size()
        && std::equal(actions.begin(), actions.end(), bottomActions.begin(),
            [](const auto& action, const auto& button) { return action.label == button->getButtonText()
                && action.passive == bool(button->getProperties().getWithDefault("passiveBottomAction", false)); }))
    {
        size_t index = 0;
        for (const auto& action : actions)
        {
            auto& button = static_cast<InternalControlButton&>(*bottomActions[index]);
            button.getProperties().set("actionSlot", action.slot >= 0 ? action.slot : int(index));
            ++index;
            button.onClick = action.action;
            button.readActive = action.isActive;
            button.repaint();
        }
        resized();
        return;
    }
    bottomActions.clear();
    for (const auto& action : actions)
    {
        auto button = std::make_unique<InternalControlButton>(action.label,
            action.passive ? InternalControlButton::Mode::indicator : InternalControlButton::Mode::action);
        button->setButtonText(action.label);
        button->getProperties().set("passiveBottomAction", action.passive);
        button->setComponentID("sort-" + action.label);
        if (action.passive) button->getProperties().set("embeddedControlButton", true);
        button->getProperties().set("actionSlot", action.slot >= 0 ? action.slot : int(bottomActions.size()));
        button->onClick = action.action;
        button->readActive = action.isActive;
        addAndMakeVisible(*button);
        bottomActions.push_back(std::move(button));
    }
    resized();
}

void ParameterField::setTemporaryBottomActions(std::initializer_list<BottomAction> actions)
{
    // Keep the permanent help button intact while temporary SEARCH CP/PT actions are visible.
    temporaryBottomActions.clear();
    if (actions.size() == 0)
    {
        for (auto& button : bottomActions) button->setVisible(true);
    }
    else
    {
        for (auto& button : bottomActions) button->setVisible(false);
        for (const auto& action : actions)
        {
            auto button = std::make_unique<InternalControlButton>(action.label);
            button->setButtonText(action.label);
            button->setComponentID("search-clipboard-" + action.label);
            button->getProperties().set("controlHelp", action.label == "CP"
                ? "CP. Copies the selected SEARCH text."
                : "PT. Pastes clipboard text into SEARCH.");
            button->onClick = action.action;
            button->readActive = action.isActive;
            addAndMakeVisible(*button);
            temporaryBottomActions.push_back(std::move(button));
        }
    }
    resized();
    repaint();
}

void ParameterField::clearTemporaryBottomActions()
{
    if (!temporaryBottomActions.empty()) setTemporaryBottomActions({});
}

void ParameterField::setBottomActionEnabled(const juce::String& label, bool enabled)
{
    for (auto* actions : { &bottomActions, &temporaryBottomActions })
        for (auto& button : *actions)
            if (button->getButtonText() == label) button->setEnabled(enabled);
}
