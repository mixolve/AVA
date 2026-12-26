#include "ParameterEditing.h"
#include <algorithm>
#include "ParameterControl.h"
#include "ValueEditor.h"
#include "Editor.h"
#include "../modules/shared/BlockParameters.h"
#include "../modules/dyn/Parameters.h"
#include "../modules/eql/ParameterIds.h"
#include "ModuleCopyTargets.h"
#include "AnaHostSlotTargets.h"
#include "ModuleSlotTargets.h"
#include "../routing/State.h"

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
    if (local == "module-slot-bypass")
    {
        for (auto* component = &source; component != nullptr; component = component->getParentComponent())
        {
            const int band = int(component->getProperties().getWithDefault("moduleSlotBand", -1));
            const int uid = int(component->getProperties().getWithDefault("moduleSlotUid", -1));
            if (band >= 0 && uid != -1) return ava::module_slot_targets::make(size_t(band), uid);
        }
        return {};
    }
    int explicitInstance = 0;
    juce::String explicitLocal;
    if (local.isEmpty() || ava::routing::parseParameterTarget(local, explicitInstance, explicitLocal)) return local;
    for (auto* component = &source; component != nullptr; component = component->getParentComponent())
    {
        const auto dockTarget = component->getProperties().getWithDefault("dockHostSlotTarget", {}).toString();
        if (dockTarget.isNotEmpty())
        {
            int instance = 0;
            juce::String base = dockTarget;
            const bool qualified = ava::routing::parseParameterTarget(dockTarget, instance, base);
            int uid = -1;
            juce::String original;
            size_t band = 0;
            if (ava::module_copy_targets::parse(base, uid, original))
            {
                if (original.startsWith("band-") && local.startsWith("filter-"))
                    local = original.upToFirstOccurrenceOf("_", true, false) + local;
                local = ava::module_copy_targets::make(uid, local);
            }
            else if (ava::ana_host_slot_targets::parseOriginal(base, band, original))
                local = ava::ana_host_slot_targets::makeOriginal(band, local);
            else if (base.startsWith("band-") && local.startsWith("filter-"))
                local = base.upToFirstOccurrenceOf("_", true, false) + local;
            if (local == AvaAudioProcessor::paramGlobalBypassId || local == AvaAudioProcessor::paramBypassCompensationId)
                return local;
            return qualified ? ava::routing::parameterTargetId(instance, local) : local;
        }
        const auto anaTarget = component->getProperties().getWithDefault("anaHostSlotTarget", {}).toString();
        if (anaTarget.isNotEmpty())
        {
            size_t band = 0;
            int uid = -1;
            juce::String original;
            if (ava::ana_host_slot_targets::parseOriginal(anaTarget, band, original))
                return ava::ana_host_slot_targets::makeOriginal(band, local);
            if (ava::module_copy_targets::parse(anaTarget, uid, original))
                return ava::module_copy_targets::make(uid, local);
        }
        const auto uid = int(component->getProperties().getWithDefault("moduleCopyUid", -1));
        if (uid < ava::module_stack::originalCount) continue;
        if (local.startsWith("filter-"))
        {
            const auto band = int(component->getProperties().getWithDefault("moduleCopyBand", -1));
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
        for (size_t index = 0; index < dyn::parameters::parameterSpecs.size(); ++index)
        {
            const auto& spec = dyn::parameters::parameterSpecs[index];
            if (dyn::parameters::hasBypass(static_cast<dyn::parameters::ParameterSlot>(index))
                && suffix == spec.suffix)
                return state.getParameter(prefix + dyn::parameters::bypassSuffix(spec));
        }
    return nullptr;
}
}

HostSlotGesture::Assignment parameter_control_support::makeSlotAssignment(juce::Component& source, const juce::String& local)
{
    auto* editor = source.findParentComponentOfClass<AvaAudioProcessorEditor>();
    const auto target = hostTargetForControl(source, local);
    if (editor == nullptr || target.isEmpty()) return {};
    return [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(editor), target]
    { return safe != nullptr ? safe->handleHostSlotAssignRequest(target)
        : ava::HostSlotAssignmentResult::unchanged; };
}

void parameter_control_support::bindParameterIndicators(ValueBoxComponent& value,
    juce::Component& source, std::function<juce::String()> parameterId,
    std::function<juce::RangedAudioParameter*()> parameter, juce::AudioProcessorValueTreeState& state)
{
    if (auto* field = dynamic_cast<ParameterField*>(&source)) field->attachValue(value);
    value.slotAssignment = [&source, parameterId, parameter]
    {
        return parameter() != nullptr ? makeSlotAssignment(source, parameterId()) : HostSlotGesture::Assignment{};
    };
    bindBypassIndicator(value, parameterId, state);
    if (auto* bypass = bypassFor(state, parameterId()))
    {
        const auto bypassId = bypass->getParameterID();
        value.bypassIndicator.slotAssignment = [&source, bypassId] { return makeSlotAssignment(source, bypassId); };
    }
    source.resized();
}

ValueBoxComponent::BottomIndicator parameter_control_support::makeParameterToggleIndicator(juce::RangedAudioParameter* parameter)
{
    if (parameter == nullptr) return {};
    return {
        [parameter] () -> int { return isOn(*parameter) ? 1 : 0; },
        [parameter] (bool enabled) { setWithGesture(*parameter, enabled ? 1.0f : 0.0f); }
    };
}

void parameter_control_support::bindBypassIndicator(ValueBoxComponent& value,
    std::function<juce::String()> parameterId, juce::AudioProcessorValueTreeState& state)
{
    auto* bypass = bypassFor(state, parameterId());
    value.bypassIndicator = makeParameterToggleIndicator(bypass);
    value.bypassAttachment = bypass != nullptr
        ? std::make_unique<juce::ParameterAttachment>(*bypass, [&value](float) { repaintValueOverlay(value); })
        : nullptr;
}

void ParameterField::embedValue(bool withName)
{
    getProperties().set("embeddedValueRow", true);
    setBypassIndicatorVisible(false);
    for (auto* child : getChildren())
        if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
        {
            box->getProperties().set("embeddedValueRow", true);
            box->getProperties().set("embeddedValueOnly", !withName);
        }
}

bool ParameterField::hasFooter() const noexcept
{
    return tileValue != nullptr && reservesInternalControlRow(*this, getLocalBounds())
        && !bool(getProperties().getWithDefault("menuOnlyFooter", false))
        && !bool(getProperties().getWithDefault("embeddedValueRow", false));
}

bool ParameterField::hasBypass() const noexcept
{
    return tileValue != nullptr && tileValue->isBypassIndicatorVisible()
        && tileValue->bypassIndicator.write != nullptr;
}

void ParameterField::repaintButtonHover(const juce::Component& button)
{
    repaint(getLocalArea(&button, button.getLocalBounds()).expanded(3));
}

void ParameterField::setAccessory(AccessoryButton* button)
{
    accessory = button;
    if (button != nullptr) addChildComponent(*button);
}

void ParameterField::addMenuButton(juce::Button& button)
{
    addChildComponent(button);
    std::erase_if(menuButtons, [](const auto& item) { return item == nullptr; });
    menuButtons.push_back(&button);
}

void ParameterField::setMenuValue(std::unique_ptr<ParameterField> value)
{
    menuValue = std::move(value);
    if (menuValue == nullptr) return;
    menuValue->embedValue();
    addChildComponent(*menuValue);
}

ParameterField::MenuItem ParameterField::makeMenuItem(juce::Button& button)
{
    const auto safe = juce::Component::SafePointer<juce::Button>(&button);
    MenuItem item {button.getButtonText(), button.getProperties()["controlHelp"].toString(),
        [safe] { if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick(); },
        [safe]
        {
            if (auto* internal = dynamic_cast<InternalControlButton*>(safe.getComponent()); internal != nullptr && internal->readActive)
                return internal->readActive();
            if (auto* bound = dynamic_cast<AccessoryButton*>(safe.getComponent())) return bound->isActive();
            return safe != nullptr && safe->getToggleState();
        },
        [safe] { return safe != nullptr && safe->isEnabled(); },
        [safe] { return safe != nullptr ? safe->getButtonText() : juce::String(); },
        bool(button.getProperties().getWithDefault("passiveAction", false))};
    if (auto* internal = dynamic_cast<InternalControlButton*>(&button); internal != nullptr && internal->onDrop)
        item.drop = [safe](juce::Point<int> screen)
        {
            auto* original = dynamic_cast<InternalControlButton*>(safe.getComponent());
            if (original != nullptr && original->onDrop) original->onDrop(screen);
        };
    return item;
}

std::vector<ParameterField::MenuItem> ParameterField::getMenuItems()
{
    std::vector<MenuItem> items;
    if (accessory != nullptr) items.push_back(makeMenuItem(*accessory));
    for (auto& button : actions) items.push_back(makeMenuItem(*button));
    for (auto& button : menuButtons)
        if (button != nullptr) items.push_back(makeMenuItem(*button));
    if (hasBypass())
        items.push_back({"BP", "Skips processing but keeps the settings",
            [value = tileValue] { if (value != nullptr) value->bypassIndicator.toggle(); },
            [value = tileValue] { return value != nullptr && value->bypassIndicator.state() == 1; },
            [value = tileValue] { return value != nullptr && value->bypassIndicator.state() >= 0; }});
    return items;
}

juce::Rectangle<int> ParameterField::getBypassIndicatorBounds(juce::Rectangle<int> bounds) const
{
    if (!hasFooter() || !hasBypass()) return {};
    const auto cells = int(actions.size()) + 1;
    return controlStripCell(getInternalControlStrip(*this, bounds), cells - 1, cells);
}

void ParameterField::layoutButtons(juce::Rectangle<int> bounds)
{
    if (tileValue == nullptr)
        for (auto* child : getChildren())
            if (auto* value = dynamic_cast<ValueBoxComponent*>(child)) { attachValue(*value); break; }
    if (!tileButtons.empty() && tileValue != nullptr)
    {
        const auto readout = tileValue->getLeadingReadoutBounds();
        const auto area = bool(getProperties().getWithDefault("nameTabs", false)) ? tileValue->getSelectionNameBounds()
            : readout.isEmpty() ? tileValue->getValueEditBounds() : readout;
        const auto side = tileValue->getSideButtonBounds();
        const int count = int(tileButtons.size()) - (side.isEmpty() ? 0 : 1);
        for (int index = 0; index < int(tileButtons.size()); ++index)
        {
            auto& button = *tileButtons[size_t(index)];
            button.setBounds(index < count ? controlStripCell(area, index, count) : side);
            button.toFront(false);
        }
    }
    const bool footer = hasFooter();
    const auto strip = getInternalControlStrip(*this, bounds);
    const auto cells = int(actions.size()) + int(hasBypass());
    for (int index = 0; index < int(actions.size()); ++index)
    {
        auto& button = *actions[size_t(index)];
        button.setVisible(footer);
        if (!footer) continue;
        button.setBounds(controlStripCell(strip, index, cells));
        button.toFront(false);
    }
}

std::unique_ptr<InternalControlButton> ParameterField::makeButton(const Action& action)
{
    auto button = std::make_unique<InternalControlButton>(action.label,
        action.passive ? InternalControlButton::Mode::indicator : InternalControlButton::Mode::action);
    button->setButtonText(action.label);
    button->setComponentID("action-" + action.label);
    button->getProperties().set("passiveAction", action.passive);
    bindAction(*button, action);
    return button;
}

void ParameterField::bindAction(InternalControlButton& button, const Action& action)
{
    button.onClick = action.action;
    button.readActive = action.isActive;
    button.slotAssignment = {};
    if (action.slotTarget.isNotEmpty())
        button.slotAssignment = [this, target = action.slotTarget] { return parameter_control_support::makeSlotAssignment(*this, target); };
    button.getProperties().set("slotTarget", action.slotTarget);
    button.getProperties().set("slotChoice", action.slotChoice);
    if (action.help.isNotEmpty()) button.getProperties().set("controlHelp", action.help);
}

void ParameterField::setTileButtons(std::initializer_list<Action> buttons)
{
    tileButtons.clear();
    for (const auto& action : buttons)
    {
        tileButtons.push_back(makeButton(action));
        addAndMakeVisible(*tileButtons.back());
    }
    resized();
}

void ParameterField::setTileButtonText(int index, const juce::String& text)
{
    if (!juce::isPositiveAndBelow(index, int(tileButtons.size()))) return;
    tileButtons[size_t(index)]->setButtonText(text);
}

void ParameterField::setActions(const std::vector<Action>& newActions)
{
    // The same buttons keep their identity and only get the new callbacks.
    const bool same = std::equal(newActions.begin(), newActions.end(), actions.begin(), actions.end(),
        [](const auto& action, const auto& button)
        {
            return action.label == button->getButtonText()
                && action.passive == bool(button->getProperties()["passiveAction"]);
        });
    if (!same) actions.clear();
    size_t index = 0;
    for (const auto& action : newActions)
    {
        if (same) bindAction(*actions[index++], action);
        else
        {
            actions.push_back(makeButton(action));
            addChildComponent(*actions.back());
        }
    }
    resized();
}

void ParameterField::mirrorActions(const ParameterField& source)
{
    // Copy the existing callbacks and active-state readers, not a new action.
    // Safe pointers keep a pinned tile from invoking a destroyed source editor.
    const bool rebuild = actions.size() != source.actions.size();
    if (rebuild) actions.clear();
    for (size_t index = 0; index < source.actions.size(); ++index)
    {
        auto& original = *source.actions[index];
        const auto safe = juce::Component::SafePointer<InternalControlButton>(&original);
        const Action action {original.getButtonText(),
            [safe] { if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick(); },
            [safe] { return safe != nullptr && (safe->readActive ? safe->readActive() : safe->getToggleState()); },
            original.getProperties()["controlHelp"].toString(), original.getProperties()["slotTarget"].toString(),
            bool(original.getProperties()["passiveAction"])};
        if (rebuild)
        {
            actions.push_back(makeButton(action));
            addChildComponent(*actions.back());
        }
        else bindAction(*actions[index], action);
        auto& button = *actions[index];
        button.setComponentID(original.getComponentID());
        button.setEnabled(original.isEnabled());
        button.onDrop = {};
        if (original.onDrop)
            button.onDrop = [safe](juce::Point<int> screen)
            { if (safe != nullptr && safe->isEnabled() && safe->onDrop) safe->onDrop(screen); };
        button.setMouseCursor(original.onDrop ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }
    if (rebuild) resized();
}

juce::Array<juce::var> ParameterField::describeParameterActions() const
{
    juce::Array<juce::var> result;
    const auto describe = [&result](const juce::Button& button, const juce::String& parameterId, int choice)
    {
        if (parameterId.isEmpty()) return;
        auto* data = new juce::DynamicObject();
        data->setProperty("label", button.getButtonText());
        data->setProperty("id", parameterId);
        data->setProperty("choice", choice);
        data->setProperty("help", button.getProperties()["controlHelp"]);
        result.add(juce::var(data));
    };
    for (const auto& button : actions)
        describe(*button, button->getProperties()["slotTarget"].toString(), int(button->getProperties()["slotChoice"]));
    for (const auto& button : menuButtons)
        if (const auto* bound = dynamic_cast<const AccessoryButton*>(button.getComponent());
            bound != nullptr && !bool(bound->getProperties().getWithDefault("ownMenuButton", false)))
            describe(*bound, bound->getParameterId(), -1);
    return result;
}

void ParameterField::restoreParameterActions(const juce::var& saved, juce::AudioProcessorValueTreeState& state)
{
    using namespace parameter_control_support;
    std::vector<Action> restored;
    if (const auto* list = saved.getArray())
        for (const auto& item : *list)
            if (auto* parameter = state.getParameter(item["id"].toString()))
            {
                const auto choice = int(item["choice"]);
                const auto label = item["label"].toString();
                restored.push_back(choice >= 0 ? makeChoiceAction(*parameter, choice, label)
                                               : makeToggleAction(*parameter, label));
                restored.back().help = item["help"].toString();
            }
    if (!restored.empty()) setActions(restored);
}

InternalControlButton* ParameterField::getActionButton(const juce::String& label) const
{
    for (const auto* buttons : { &actions, &tileButtons })
        for (const auto& button : *buttons)
            if (button->getButtonText() == label) return button.get();
    return nullptr;
}

void ParameterField::setActionEnabled(const juce::String& label, bool enabled)
{
    if (auto* button = getActionButton(label)) button->setEnabled(enabled);
}

void parameter_control_support::setWithGesture(juce::RangedAudioParameter& parameter, float plainValue)
{
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(parameter.convertTo0to1(plainValue));
    parameter.endChangeGesture();
}

ParameterField::Action parameter_control_support::makeToggleAction(juce::RangedAudioParameter& parameter,
    const juce::String& label, const juce::String& help)
{
    return {label, [&parameter] { setWithGesture(parameter, isOn(parameter) ? 0.0f : 1.0f); },
            [&parameter] { return isOn(parameter); }, help, parameter.getParameterID()};
}

ParameterField::Action parameter_control_support::makeChoiceAction(juce::RangedAudioParameter& parameter,
    int choice, const juce::String& label)
{
    return {label, [&parameter, choice] { setWithGesture(parameter, float(choice)); },
            [&parameter, choice] { return juce::roundToInt(parameter.convertFrom0to1(parameter.getValue())) == choice; },
            {}, parameter.getParameterID(), false, choice};
}
