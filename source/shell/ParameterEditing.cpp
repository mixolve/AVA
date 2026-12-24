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
    if (auto* field = dynamic_cast<ParameterField*>(&source)) field->enableQuickActions(value);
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
    auto* bypass = bypassFor(state, parameterId());
    value.bypassIndicator = makeParameterToggleIndicator(bypass);
    value.bypassAttachment = bypass != nullptr
        ? std::make_unique<juce::ParameterAttachment>(*bypass, [&value](float) { repaintValueOverlay(value); })
        : nullptr;
}

void ParameterField::enableQuickActions(ValueBoxComponent& value)
{
    quickValue = &value;
    if (quickButton != nullptr) return;
    quickButton = std::make_unique<InternalControlButton>("MENU");
    quickButton->setButtonText("MENU");
    quickButton->setComponentID("parameter-quick-actions");
    quickButton->getProperties().set("controlHelp", "Shows or hides extra buttons for this control");
    quickButton->readActive = [this] { return quickActionsOpen(); };
    quickButton->onClick = [this]
    {
        if (!hasQuickActions() || quickEditing || quickValue == nullptr
            || quickValue->isTextEditing() || juce::Component::getCurrentlyModalComponent() != nullptr) return;
        if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>(); editor != nullptr && editor->hasActiveTextPrompt()) return;
        setQuickOpen(!quickOpen);
    };
    addChildComponent(quickButton.get());
}

bool ParameterField::hasQuickButton() const noexcept
{
    if (bool(getProperties().getWithDefault("menuOnlyFooter", false))) return false;
    return quickButton != nullptr && quickValue != nullptr
        && reservesInternalControlRow(*this, getLocalBounds())
        && !bool(getProperties().getWithDefault("embeddedValueRow", false));
}

bool ParameterField::hasQuickBypass() const noexcept
{
    return quickValue != nullptr && quickValue->isBypassIndicatorVisible()
        && quickValue->bypassIndicator.write != nullptr;
}

int ParameterField::getQuickActionCount() const noexcept
{
    if (menuValue != nullptr) return 1;
    const bool middleAccessory = bool(getProperties().getWithDefault("middleBandSolo", false));
    int count = int(hasQuickBypass()) + int(bottomAccessory != nullptr && !middleAccessory);
    for (const auto& action : bottomActions)
        if (!bool(action->getProperties().getWithDefault("passiveBottomAction", false))
            && !bool(action->getProperties().getWithDefault("pinnedBottomAction", false))) ++count;
    if (bottomComponent != nullptr && dynamic_cast<juce::Button*>(bottomComponent.getComponent()) != nullptr) ++count;
    // Fixed footer groups manage their own layout (DOCK: three buttons,
    // INSTS/UNITS: two buttons and a drag pad). They have no Q page.
    return count;
}

bool ParameterField::hasQuickActions() const noexcept
{
    return hasQuickButton() && !(permanentFooterActions && getLayoutCellSpan() >= 4)
        && !bool(getProperties().getWithDefault("flatFooter", false))
        && temporaryBottomActions.empty() && (menuValue != nullptr || getQuickActionCount() >= 4);
}

ParameterField::~ParameterField()
{
    juce::Desktop::getInstance().removeGlobalMouseListener(&outsideAction);
}

void ParameterField::setQuickOpen(bool open)
{
    if (quickOpen == open) return;
    quickOpen = open;
    auto& desktop = juce::Desktop::getInstance();
    desktop.removeGlobalMouseListener(&outsideAction);
    if (open) desktop.addGlobalMouseListener(&outsideAction);
    layoutBottomAccessory(getLocalBounds());
    if (quickValue != nullptr) repaintValueOverlay(*quickValue);
    repaint();
}

bool ParameterField::quickSharesFooter() const
{
    if (menuValue != nullptr && hasQuickBypass()) return true;
    if (bool(getProperties().getWithDefault("footerValue", false))) return true;
    if (bottomComponent != nullptr && dynamic_cast<juce::Button*>(bottomComponent.getComponent()) == nullptr) return true;
    return std::any_of(bottomActions.begin(), bottomActions.end(), [](const auto& button)
        { return bool(button->getProperties().getWithDefault("passiveBottomAction", false))
              || bool(button->getProperties().getWithDefault("pinnedBottomAction", false)); });
}

void ParameterField::setQuickEditing(bool editing)
{
    quickEditing = editing;
    if (getProperties().contains("quickAccessSelectionKey"))
        getProperties().set("dockValueEditing", editing);
    if (quickButton != nullptr) quickButton->setEnabled(hasQuickActions() && !editing);
    if (bool(getProperties().getWithDefault("embeddedValueRow", false)))
        if (auto* owner = findParentComponentOfClass<ParameterField>()) owner->setQuickEditing(editing);
}

juce::Rectangle<int> ParameterField::primaryTextBounds(juce::Rectangle<int> bounds) const
{
    const auto area = getControlTextBounds(*this, bounds);
    return ownedBottomValue != nullptr && hasQuickButton()
        && !bool(getProperties().getWithDefault("footerValue", false))
        ? controlStripCell(area, 0, 2) : area;
}

juce::Rectangle<int> ParameterField::secondaryTextBounds(juce::Rectangle<int> bounds) const
{
    if (bool(getProperties().getWithDefault("footerValue", false)))
    {
        const auto strip = getInternalControlStrip(*this, bounds);
        return hasQuickActions() ? controlStripCell(strip, 1, 2) : strip;
    }
    auto area = getControlTextBounds(*this, bounds);
    if (bool(getProperties().getWithDefault("sharedValueTitle", false)))
        area = area.removeFromBottom(juce::jmin(juce::jmax(0, area.getHeight() - controlInnerGap),
                                                controlContentRowHeight(bounds.getHeight())));
    return controlStripCell(area, 1, 2);
}

juce::Rectangle<int> ParameterField::quickActionCell(juce::Rectangle<int> bounds, int slot, int count) const
{
    auto area = getControlTextBounds(*this, bounds);
    const int first = (count + 1) / 2;
    auto top = area.removeFromTop(juce::jmax(0, (area.getHeight() - controlInnerGap) / 2));
    area.removeFromTop(juce::jmin(controlInnerGap, area.getHeight()));
    // Long captions need more of the row than short ones.
    if (count == int(bottomActions.size()) && juce::isPositiveAndBelow(slot, count)
        && bool(getProperties().getWithDefault("captionWeightedMenu", false)))
    {
        const int begin = slot < first ? 0 : first, end = slot < first ? first : count;
        const auto row = slot < first ? top : area;
        const auto weight = [this](int index) { return bottomActions[size_t(index)]->getButtonText().length() + 1; };
        int total = 0, before = 0;
        for (int index = begin; index < end; ++index)
        {
            if (index < slot) before += weight(index);
            total += weight(index);
        }
        const auto usable = juce::jmax(0, row.getWidth() - (end - begin - 1) * controlInnerGap);
        // The last button of the lower row sits exactly under the one above it.
        if (begin == first)
        {
            int topTotal = 0;
            for (int index = 0; index < first; ++index) topTotal += weight(index);
            const auto topUsable = juce::jmax(0, top.getWidth() - (first - 1) * controlInnerGap);
            const auto lastWidth = topUsable - topUsable * (topTotal - weight(first - 1)) / topTotal;
            const auto rest = juce::jmax(0, row.getWidth() - lastWidth - controlInnerGap);
            if (end - begin == 2)
                return slot == begin ? row.withWidth(rest) : row.withTrimmedLeft(rest + controlInnerGap);
        }
        const auto left = usable * before / total, right = usable * (before + weight(slot)) / total;
        return { row.getX() + left + (slot - begin) * controlInnerGap, row.getY(), right - left, row.getHeight() };
    }
    return slot < first ? controlStripCell(top, slot, juce::jmax(1, first))
                        : controlStripCell(area, slot - first, juce::jmax(1, count - first));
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
    drawHover(quickButton.get());
    for (const auto& button : middleActions) drawHover(button.get());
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

void ParameterField::addMenuButton(juce::Button& button)
{
    addChildComponent(button);
    menuButtons.push_back(&button);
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
    ownedBottomValue->setBypassIndicatorVisible(false);
    for (auto* child : ownedBottomValue->getChildren())
        if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
        {
            box->getProperties().set("embeddedValueRow", true);
            if (bool(getProperties().getWithDefault("sharedValueTitle", false)))
                box->getProperties().set("embeddedValueOnly", true);
        }
    setBottomComponent(*ownedBottomValue);
}

void ParameterField::setMenuValue(std::unique_ptr<ParameterField> component)
{
    menuValue = std::move(component);
    if (menuValue != nullptr)
    {
        menuValue->getProperties().set("embeddedValueRow", true);
        menuValue->setBypassIndicatorVisible(false);
        for (auto* child : menuValue->getChildren())
            if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
            {
                box->getProperties().set("embeddedValueRow", true);
                box->getProperties().set("embeddedValueOnly", true);
            }
        addChildComponent(*menuValue);
    }
    resized();
    repaint();
}

void ParameterField::setSecondBottomValue(std::unique_ptr<ParameterField> component)
{
    secondBottomValue = std::move(component);
    if (secondBottomValue != nullptr)
    {
        secondBottomValue->getProperties().set("embeddedValueRow", true);
        secondBottomValue->setBypassIndicatorVisible(false);
        for (auto* child : secondBottomValue->getChildren())
            if (auto* box = dynamic_cast<ValueBoxComponent*>(child))
            {
                box->getProperties().set("embeddedValueRow", true);
                box->getProperties().set("embeddedValueOnly", true);
            }
        addAndMakeVisible(*secondBottomValue);
    }
    resized();
    repaint();
}

std::vector<ParameterField::MenuItem> ParameterField::getMenuItems()
{
    std::vector<MenuItem> items;
    const auto addButton = [&items](juce::Button& button)
    {
        const auto safe = juce::Component::SafePointer<juce::Button>(&button);
        items.push_back({button.getButtonText(), button.getProperties()["controlHelp"].toString(),
            [safe] { if (safe != nullptr && safe->isEnabled() && safe->onClick) safe->onClick(); },
            [safe]
            {
                auto* internal = dynamic_cast<InternalControlButton*>(safe.getComponent());
                if (internal != nullptr && internal->readActive) return internal->readActive();
                return safe != nullptr && safe->getToggleState();
            },
            [safe] { return safe != nullptr && safe->isEnabled(); },
            [safe] { return safe != nullptr ? safe->getButtonText() : juce::String(); },
            bool(button.getProperties().getWithDefault("passiveBottomAction", false))});
        if (auto* internal = dynamic_cast<InternalControlButton*>(&button); internal != nullptr && internal->onDrop)
            items.back().drop = [safe](juce::Point<int> screen)
            {
                auto* original = dynamic_cast<InternalControlButton*>(safe.getComponent());
                if (original != nullptr && original->onDrop) original->onDrop(screen);
            };
    };
    if (bottomAccessory != nullptr && !bool(getProperties().getWithDefault("middleBandSolo", false)))
        addButton(*bottomAccessory);
    for (auto& button : bottomActions)
        if (!bool(button->getProperties().getWithDefault("passiveBottomAction", false))
            || bool(getProperties().getWithDefault("menuPassiveActions", false)))
            addButton(*button);
    for (auto& button : menuButtons)
        if (button != nullptr) addButton(*button);
    if (auto* button = dynamic_cast<juce::Button*>(bottomComponent.getComponent())) addButton(*button);
    const auto addBypass = [&items](ValueBoxComponent* value, const juce::String& caption)
    {
        if (value == nullptr || value->bypassIndicator.write == nullptr) return;
        const auto safe = juce::Component::SafePointer<ValueBoxComponent>(value);
        items.push_back({caption, "Skips processing but keeps the settings",
            [safe] { if (safe != nullptr) safe->bypassIndicator.write(safe->bypassIndicator.state() != 1); },
            [safe] { return safe != nullptr && safe->bypassIndicator.state() == 1; },
            [safe] { return safe != nullptr && safe->bypassIndicator.state() >= 0; }});
    };
    // A pair with a BP for each value has no footer room: both are here.
    if (ownedBottomValue != nullptr && bool(getProperties().getWithDefault("pairBypass", false)))
    {
        addBypass(quickValue, "BP-L");
        addBypass(ownedBottomValue->quickValue, "BP-R");
    }
    else if (hasQuickBypass())
        addBypass(quickValue, "BP");
    return items;
}

void ParameterField::mirrorBottomActions(const ParameterField& source)
{
    // Copy the existing callbacks and active-state readers, not a new action.
    // Safe pointers keep a pinned tile from invoking a destroyed source editor.
    setPermanentFooterActions(source.permanentFooterActions);
    if (bottomActions.size() != source.bottomActions.size())
    {
        bottomActions.clear();
        for (const auto& original : source.bottomActions)
        {
            const bool passive = bool(original->getProperties().getWithDefault("passiveBottomAction", false));
            auto button = std::make_unique<InternalControlButton>(original->getButtonText(),
                passive ? InternalControlButton::Mode::indicator : InternalControlButton::Mode::action);
            button->getProperties().set("passiveBottomAction", passive);
            button->setButtonText(original->getButtonText());
            button->setComponentID(original->getComponentID());
            button->getProperties().set("actionSlot", original->getProperties()["actionSlot"]);
            button->getProperties().set("controlHelp", original->getProperties()["controlHelp"]);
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
        const auto target = original->getProperties().getWithDefault("hostSlotActionTarget", {}).toString();
        button.getProperties().set("hostSlotActionTarget", target);
        button.slotAssignment = [this, target, safe] {
            if (target.isNotEmpty()) return parameter_control_support::makeSlotAssignment(*this, target);
            return safe != nullptr && safe->slotAssignment ? safe->slotAssignment() : HostSlotGesture::Assignment{};
        };
        if (original->onDrop)
        {
            button.onDrop = [safe](juce::Point<int> screen)
            {
                if (safe != nullptr && safe->isEnabled() && safe->onDrop) safe->onDrop(screen);
            };
            button.setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }
        else
        {
            button.onDrop = {};
            button.setMouseCursor(juce::MouseCursor::NormalCursor);
        }
        button.readActive = [safe] { return safe != nullptr && (safe->readActive ? safe->readActive() : safe->getToggleState()); };
        button.setEnabled(original->isEnabled());
        button.getProperties().set("passiveBottomAction", original->getProperties()["passiveBottomAction"]);
        const bool active = button.readActive();
        if (button.getToggleState() != active) button.setActive(active);
    }
}

bool ParameterField::hasBottomInternalControls() const noexcept
{
    if (bool(getProperties().getWithDefault("menuOnlyFooter", false))) return false;
    if (hasQuickButton() || bottomAccessory != nullptr || bottomComponent != nullptr
        || !bottomActions.empty() || !temporaryBottomActions.empty()) return true;
    for (auto* child : getChildren())
        if (const auto* value = dynamic_cast<const ValueBoxComponent*>(child))
            return value->hasBottomInternalControls();
    return bypassIndicatorVisible;
}

int ParameterField::getBottomIndicatorSize() const noexcept
{
    return RangeIndicator::bottomControlSize(*this, getLocalBounds(), bottomIndicatorSize);
}

int ParameterField::getBottomComponentCount() const noexcept
{
    const auto& actions = temporaryBottomActions.empty() ? bottomActions : temporaryBottomActions;
    return int(actions.size()) + (temporaryBottomActions.empty()
        ? int(bottomAccessory != nullptr && !bool(getProperties().getWithDefault("middleBandSolo", false)))
            + int(bottomComponent != nullptr) + int(secondBottomValue != nullptr) : 0);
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
    if (hasQuickActions())
        return quickActionsOpen() ? quickActionCell(bounds, index, juce::jmax(1, getQuickActionCount()))
                                  : juce::Rectangle<int>();
    const auto strip = getInternalControlStrip(*this, bounds);
    bool bypass = isBypassIndicatorVisible();
    if (hasQuickButton()) bypass = temporaryBottomActions.empty() && hasQuickBypass();
    else
        for (auto* child : getChildren())
            if (const auto* box = dynamic_cast<const ValueBoxComponent*>(child))
            { bypass = box->isBypassIndicatorVisible(); break; }
    const auto columns = juce::jmax(1, count + int(bypass));
    return bottomFieldCell(*this, strip, juce::jlimit(0, columns - 1, index), columns);
}

juce::Rectangle<int> ParameterField::getBypassIndicatorBounds(juce::Rectangle<int> bounds) const
{
    const auto strip = getInternalControlStrip(*this, bounds);
    if (hasQuickButton())
    {
        if (!hasQuickBypass()) return {};
        if (keepsIndicatorsInFooter()) return controlStripCell(strip, 2, 3);
        if (hasQuickActions())
        {
            if (!quickActionsOpen()) return {};
            const auto count = juce::jmax(1, getQuickActionCount());
            return quickActionCell(bounds, count - 1, count);
        }
        if (!temporaryBottomActions.empty()) return {};
    }
    else
    {
        bool bypass = isBypassIndicatorVisible();
        for (auto* child : getChildren())
            if (const auto* box = dynamic_cast<const ValueBoxComponent*>(child))
            { bypass = box->isBypassIndicatorVisible(); break; }
        if (!bypass) return {};
    }
    const auto columns = juce::jmax(1, getBottomComponentCount() + 1);
    return bottomFieldCell(*this, strip, columns - 1, columns);
}

void ParameterField::layoutBottomAccessory(juce::Rectangle<int> bounds)
{
    if (quickButton == nullptr)
        for (auto* child : getChildren())
            if (auto* value = dynamic_cast<ValueBoxComponent*>(child)) { enableQuickActions(*value); break; }
    if (!middleActions.empty())
    {
        auto area = quickValue != nullptr ? quickValue->getValueEditBounds()
            : getControlTextBounds(*this, bounds);
        if (quickValue != nullptr && bool(getProperties().getWithDefault("compactMiddleAction", false)))
        {
            const auto text = getControlTextBounds(*quickValue, quickValue->getValueBounds());
            const auto x = area.getRight() + controlInnerGap;
            area = juce::Rectangle<int>(x, area.getY(), juce::jmax(0, text.getRight() - x), area.getHeight());
        }
        if (bool(getProperties().getWithDefault("middleActionsInName", false)) && quickValue != nullptr)
            area = quickValue->getSelectionNameBounds();
        if (quickValue != nullptr && !bool(getProperties().getWithDefault("middleActionsInName", false)))
            if (const auto readout = quickValue->getLeadingReadoutBounds(); !readout.isEmpty()) area = readout;
        for (int i = 0; i < getMiddleActionCount(); ++i)
        {
            auto& button = *middleActions[size_t(i)];
            button.setBounds(controlStripCell(area, i, getMiddleActionCount()));
            button.setVisible(!quickActionsOpen());
            button.toFront(false);
        }
    }
    // Every extra button of such a tile lives in the menu cell only.
    if (bool(getProperties().getWithDefault("menuOnlyFooter", false)))
    {
        quickOpen = false;
        if (quickButton != nullptr) quickButton->setVisible(false);
        if (bottomAccessory != nullptr) bottomAccessory->setVisible(false);
        for (auto& button : bottomActions) button->setVisible(false);
        return;
    }
    const bool showQ = hasQuickButton();
    const bool canOpen = hasQuickActions();
    if (!canOpen) quickOpen = false;
    const bool open = showQ && quickOpen;
    if (quickButton != nullptr)
    {
        quickButton->setVisible(canOpen);
        quickButton->setEnabled(canOpen && !quickEditing);
        // MENU takes the whole footer unless a value or readout stays beside it.
        const auto strip = getInternalControlStrip(*this, bounds);
        quickButton->setBounds(!quickSharesFooter() ? strip
            : keepsIndicatorsInFooter() || std::any_of(bottomActions.begin(), bottomActions.end(), [](const auto& button)
                  { return bool(button->getProperties().getWithDefault("pinnedBottomAction", false)); })
              ? controlStripCell(strip, 0, 3).getUnion(controlStripCell(strip, 1, 3))
            : controlStripCell(strip, 0, 2));
    }
    const auto& actions = temporaryBottomActions.empty() ? bottomActions : temporaryBottomActions;
    if (menuValue != nullptr)
    {
        // The top row of the MENU page.
        menuValue->setBounds(quickActionCell(bounds, 0, 1));
        menuValue->setVisible(canOpen && open);
        if (menuValue->isVisible()) menuValue->toFront(false);
    }
    if (!canOpen)
    {
        const bool editingFooter = !temporaryBottomActions.empty();
        const bool middleAccessory = bottomAccessory != nullptr
            && bool(getProperties().getWithDefault("middleBandSolo", false));
        if (bottomAccessory != nullptr)
        {
            bottomAccessory->setVisible(!editingFooter || middleAccessory);
            if (middleAccessory && quickValue != nullptr)
            {
                bottomAccessory->setBounds(quickValue->getValueEditBounds());
                bottomAccessory->toFront(false);
            }
            else if (quickValue != nullptr && quickValue->valueInFooter())
            {
                bottomAccessory->setBounds(quickValue->getMiddleRowBounds());
                bottomAccessory->toFront(false);
            }
            else if (!editingFooter) bottomAccessory->placeIn(bounds);
        }
        if (editingFooter)
            for (auto& button : bottomActions) button->setVisible(false);
        const auto count = getBottomComponentCount();
        for (int i = 0; i < int(actions.size()); ++i)
        {
            auto& button = actions[size_t(i)];
            button->setBounds(getBottomTextZone(bounds, int(bottomAccessory != nullptr && !middleAccessory && !editingFooter) + i, count));
            button->setVisible(true); button->toFront(false);
        }
        if (bottomComponent != nullptr)
        {
            const auto area = secondBottomValue != nullptr
                ? getBottomTextZone(bounds, juce::jmax(0, count - 2), count)
                : bottomComponent == ownedBottomValue.get() && showQ
                    ? secondaryTextBounds(bounds) : getBottomTextZone(bounds, count - 1, count);
            bottomComponent->getProperties().set("quickActionsOpen", false);
            bottomComponent->setBounds(area);
            bottomComponent->setVisible(!editingFooter); bottomComponent->toFront(false);
        }
        if (secondBottomValue != nullptr)
        {
            secondBottomValue->setBounds(getBottomTextZone(bounds, count - 1, count));
            secondBottomValue->setVisible(!editingFooter);
            secondBottomValue->toFront(false);
        }
        return;
    }

    const auto strip = getInternalControlStrip(*this, bounds);
    // Under a MENU value the buttons take the second row.
    const auto total = menuValue != nullptr ? 2 : juce::jmax(1, getQuickActionCount());
    int slot = menuValue != nullptr ? 1 : 0;
    if (bottomAccessory != nullptr)
    {
        bottomAccessory->setBounds(quickActionCell(bounds, slot++, total));
        bottomAccessory->setVisible(open);
    }
    const auto footer = controlStripCell(strip, 1, 2);
    const auto passiveCount = int(std::count_if(bottomActions.begin(), bottomActions.end(), [](const auto& button)
        { return bool(button->getProperties().getWithDefault("passiveBottomAction", false)); }));
    int footerSlot = 0;
    for (auto& button : bottomActions)
    {
        const bool passive = bool(button->getProperties().getWithDefault("passiveBottomAction", false));
        const bool pinned = bool(button->getProperties().getWithDefault("pinnedBottomAction", false));
        button->setBounds(pinned ? controlStripCell(strip, 2, 3) // MENU needs two thirds
                          : passive ? controlStripCell(footer, footerSlot++, passiveCount)
                                    : quickActionCell(bounds, slot++, total));
        button->setVisible(temporaryBottomActions.empty() && (pinned || (passive ? !open : open)));
        if (button->isVisible()) button->toFront(false);
    }
    if (bottomComponent != nullptr)
    {
        if (bottomComponent == ownedBottomValue.get())
        {
            // A footer value stays in row three; Q replaces only rows one and two.
            bottomComponent->setBounds(secondaryTextBounds(bounds));
            bottomComponent->setVisible(!open || bool(getProperties().getWithDefault("footerValue", false)));
        }
        else if (dynamic_cast<juce::Button*>(bottomComponent.getComponent()) != nullptr)
        {
            bottomComponent->setBounds(quickActionCell(bounds, slot, total));
            bottomComponent->setVisible(open);
        }
        else
        {
            bottomComponent->setBounds(footer);
            bottomComponent->setVisible(!open);
        }
        if (bottomComponent->isVisible()) bottomComponent->toFront(false);
    }
    quickButton->toFront(false);
}

void ParameterField::setMiddleAction(BottomAction action)
{
    setMiddleActions({std::move(action)});
}

void ParameterField::setMiddleActions(std::initializer_list<BottomAction> actions)
{
    middleActions.clear();
    for (const auto& action : actions)
    {
        auto button = std::make_unique<InternalControlButton>(action.label,
            action.passive ? InternalControlButton::Mode::indicator : InternalControlButton::Mode::action);
        button->setButtonText(action.label);
        button->onClick = action.action;
        button->readActive = action.isActive;
        if (action.slotTarget.isNotEmpty())
            button->slotAssignment = [this, target = action.slotTarget] { return parameter_control_support::makeSlotAssignment(*this, target); };
        if (action.help.isNotEmpty()) button->getProperties().set("controlHelp", action.help);
        addAndMakeVisible(*button);
        middleActions.push_back(std::move(button));
    }
    resized();
}

void ParameterField::setMiddleActionText(int index, const juce::String& text)
{
    if (!juce::isPositiveAndBelow(index, int(middleActions.size()))) return;
    auto& button = *middleActions[size_t(index)];
    if (button.getButtonText() == text) return;
    button.setButtonText(text);
    button.repaint();
}

void ParameterField::setPermanentFooterActions(bool enabled)
{
    if (permanentFooterActions == enabled) return;
    permanentFooterActions = enabled;
    resized();
    repaint();
}

void ParameterField::setBottomActions(std::initializer_list<BottomAction> actions)
{
    if (bottomActions.size() == actions.size()
        && std::equal(actions.begin(), actions.end(), bottomActions.begin(),
            [](const auto& action, const auto& button) { return action.label == button->getButtonText()
                && action.passive == bool(button->getProperties().getWithDefault("passiveBottomAction", false))
                && action.pinned == bool(button->getProperties().getWithDefault("pinnedBottomAction", false)); }))
    {
        size_t index = 0;
        for (const auto& action : actions)
        {
            auto& button = static_cast<InternalControlButton&>(*bottomActions[index]);
            button.getProperties().set("actionSlot", action.slot >= 0 ? action.slot : int(index));
            ++index;
            button.onClick = action.action;
            button.readActive = action.isActive;
            button.getProperties().set("hostSlotActionTarget", action.slotTarget);
            button.slotAssignment = action.slotTarget.isNotEmpty()
                ? std::function<HostSlotGesture::Assignment()>([this, target = action.slotTarget] { return parameter_control_support::makeSlotAssignment(*this, target); })
                : std::function<HostSlotGesture::Assignment()>{};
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
        button->getProperties().set("pinnedBottomAction", action.pinned);
        button->setComponentID("sort-" + action.label);
        if (action.passive) button->getProperties().set("embeddedControlButton", true);
        button->getProperties().set("actionSlot", action.slot >= 0 ? action.slot : int(bottomActions.size()));
        button->onClick = action.action;
        button->readActive = action.isActive;
        button->getProperties().set("hostSlotActionTarget", action.slotTarget);
        if (action.slotTarget.isNotEmpty())
            button->slotAssignment = [this, target = action.slotTarget] { return parameter_control_support::makeSlotAssignment(*this, target); };
        if (action.help.isNotEmpty()) button->getProperties().set("controlHelp", action.help);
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
