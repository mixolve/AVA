#include "Editor.h"
#include "InstanceLink.h"
#include "AnaHostSlotTargets.h"
#include "ValueEditor.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "EditorSetup.h"
#include "ChoiceControl.h"
#include "FilterSection.h"
#include "EditorPreferences.h"
#include "FilterOrderState.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/shared/BlockParameters.h"
#include "../crossover/ParameterIds.h"
#include "../crossover/ModuleBindings.h"
#include "../modules/dyn/Processor.h"
#include "../modules/ana/Processor.h"
#include "../routing/Panel.h"
#include "PresetSection.h"
#include "ParameterControl.h"
#include "TextControl.h"
#include "OscPanel.h"
#include "../modules/nst/DropPanel.h"
#include "../crossover/UiSupport.h"
#include <map>

namespace
{
// Each copied module has its own APVTS but reuses its original's parameter
// IDs. Include the stable copy UID in dock keys, not just the parameter ID.
struct DockModuleIdentity
{
    int uid = -1;
    int band = -1;
    int created = -1;
};

// These controls always belong to the root UNIT APVTS, regardless of which
// routing INSTANCE happens to show its UNIT page.
bool isUnitWideDockParameter(const juce::String& id)
{
    return id == AvaAudioProcessor::paramGlobalBypassId
        || id == AvaAudioProcessor::paramBypassCompensationId;
}

bool isUnitWideDockControl(const juce::Component& control)
{
    if (auto* parameter = dynamic_cast<const ParameterControl*>(&control))
        return isUnitWideDockParameter(parameter->getParameterId());
    return bool(control.getProperties().getWithDefault("unitWideDockControl", false));
}

bool isUnitWideDockMetadata(const juce::var& metadata)
{
    return isUnitWideDockParameter(metadata.getProperty("id", {}).toString())
        || bool(metadata.getProperty("unitWide", false));
}

// Filter-parameter IDs are EQL-specific and remain the same for original
// filters, copied EQL modules and routing instances. Remove any stale filter
// pins and the retired standalone compare-copy and preset action tiles.
void removeObsoleteDockPins(juce::ValueTree& dockState)
{
    const auto orderKey = shell_editor_ui::key("quick_access");
    const auto raw = dockState.getProperty(orderKey).toString();
    auto ordered = juce::StringArray::fromTokens(raw, "|", "");
    for (int index = ordered.size(); --index >= 0;)
    {
        const auto id = ordered[index];
        const auto metadataKey = shell_editor_ui::key("dock.meta." + id);
        const auto metadata = juce::JSON::parse(dockState.getProperty(metadataKey).toString());
        const auto parameterId = metadata.getProperty("id", {}).toString();
        const auto auxiliaryId = metadata.getProperty("auxiliaryId", {}).toString();
        const auto copyA = juce::String("shell:COPY\nA TO B");
        const auto copyB = juce::String("shell:COPY\nB TO A");
        const bool removedCompareCopy = id.endsWithIgnoreCase(juce::String::toHexString(copyA.toRawUTF8(), int(copyA.getNumBytesAsUTF8()), 0))
            || id.endsWithIgnoreCase(juce::String::toHexString(copyB.toRawUTF8(), int(copyB.getNumBytesAsUTF8()), 0));
        bool removedPresetAction = false;
        for (const auto* action : {"ADD", "SAVE", "RENAME", "DEFAULT", "DELETE"})
        {
            const auto suffix = juce::String(":PRESET\n") + action;
            removedPresetAction |= id.endsWithIgnoreCase(juce::String::toHexString(
                suffix.toRawUTF8(), int(suffix.getNumBytesAsUTF8()), 0));
        }
        const auto hexIdentity = [](const juce::String& text)
        {
            return juce::String::toHexString(text.toRawUTF8(), int(text.getNumBytesAsUTF8()), 0);
        };
        // Earlier ANA builds stored the BAND/UID in metadata but omitted
        // them from original-module selection keys. Preserve such pins.
        if (metadata.getProperty("state", {}).toString() == "ANA_PARAMETERS"
            && int(metadata.getProperty("uid", -1)) == ava::module_stack::originalUid(module_order::ana)
            && int(metadata.getProperty("band", -1)) >= 0 && parameterId.isNotEmpty())
        {
            const auto plain = juce::String("parameter:") + parameterId;
            const auto qualified = juce::String("module-uid:") + metadata.getProperty("uid", -1).toString()
                + ":band:" + metadata.getProperty("band", -1).toString() + ":" + plain;
            const auto routingPrefix = juce::String("routing-instance:")
                + metadata.getProperty("instance", 0).toString() + ":";
            juce::String target;
            if (id == hexIdentity(plain)) target = hexIdentity(qualified);
            else if (id == hexIdentity(routingPrefix + plain)) target = hexIdentity(routingPrefix + qualified);
            if (target.isNotEmpty() && target != id)
            {
                if (!ordered.contains(target))
                {
                    dockState.setProperty(shell_editor_ui::key("dock.meta." + target),
                        juce::JSON::toString(metadata, false), nullptr);
                    dockState.setProperty(shell_editor_ui::key("selected." + target), true, nullptr);
                    ordered.set(index, target);
                }
                else ordered.remove(index);
                dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
                dockState.removeProperty(metadataKey, nullptr);
                continue;
            }
        }
        juce::String combined;
        if (id.endsWithIgnoreCase(hexIdentity("shell:IN-PORT"))
            || id.endsWithIgnoreCase(hexIdentity("shell:OUT-PORT"))
            || id.endsWithIgnoreCase(hexIdentity("shell:HOST")))
            combined = hexIdentity("shell:HOST");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:routing"))
            || id.endsWithIgnoreCase(hexIdentity("shell:slots"))
            || id.endsWithIgnoreCase(hexIdentity("shell:opens-2")))
            combined = hexIdentity("shell:opens-1");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:colors"))
            || id.endsWithIgnoreCase(hexIdentity("shell:linking")))
            combined = hexIdentity("shell:opens-1");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:SEND"))
            || id.endsWithIgnoreCase(hexIdentity("shell:RECEIVE"))
            || id.endsWithIgnoreCase(hexIdentity("shell:UNIT\nNUMBER")))
            combined = hexIdentity("shell:UNIT\nNUMBER");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:WINDOW\nWIDTH")))
            combined = hexIdentity("shell:WINDOW\nWIDTH");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:WINDOW\nHEIGHT")))
            combined = hexIdentity("shell:WINDOW\nWIDTH");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:UNDO"))
            || id.endsWithIgnoreCase(hexIdentity("shell:REDO")))
            combined = hexIdentity("shell:UNDO");
        else if (id.endsWithIgnoreCase(hexIdentity("shell:status"))
            || id.endsWithIgnoreCase(hexIdentity("shell:OSC")))
            combined = hexIdentity("shell:OSC");
        if (combined.isNotEmpty())
        {
            // Normalize root UNIT pin aliases, including the combined PORTS and WIN-S tiles.
            // Retain the existing selection and its order.
            const auto targetKey = shell_editor_ui::key("dock.meta." + combined);
            if (id != combined && ordered.contains(combined))
            {
                dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
                dockState.removeProperty(metadataKey, nullptr);
                ordered.remove(index);
            }
            else if (id != combined || !bool(metadata.getProperty("unitWide", false)))
            {
                auto* data = new juce::DynamicObject();
                data->setProperty("kind", "action");
                data->setProperty("unitWide", true);
                data->setProperty("instance", ava::routing::readState(dockState).rootInstanceId);
                data->setProperty("uid", -1);
                data->setProperty("band", -1);
                dockState.setProperty(targetKey, juce::JSON::toString(juce::var(data), false), nullptr);
                dockState.setProperty(shell_editor_ui::key("selected." + combined), true, nullptr);
                if (id != combined)
                {
                    dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
                    dockState.removeProperty(metadataKey, nullptr);
                    ordered.set(index, combined);
                }
            }
            continue;
        }
        // Migrate a standalone COMPENS pin to the combined root BYPASS tile.
        if (parameterId == AvaAudioProcessor::paramBypassCompensationId)
        {
            const auto target = hexIdentity(juce::String("parameter:") + AvaAudioProcessor::paramGlobalBypassId);
            if (!ordered.contains(target))
            {
                auto* data = new juce::DynamicObject();
                data->setProperty("kind", "parameter");
                data->setProperty("id", AvaAudioProcessor::paramGlobalBypassId);
                data->setProperty("title", "BYPASS");
                data->setProperty("decimals", 0);
                data->setProperty("unitWide", true);
                data->setProperty("instance", ava::routing::readState(dockState).rootInstanceId);
                data->setProperty("uid", -1);
                data->setProperty("created", -1);
                data->setProperty("band", -1);
                data->setProperty("state", dockState.getType().toString());
                data->setProperty("bottom0", false);
                data->setProperty("bottom1", false);
                dockState.setProperty(shell_editor_ui::key("dock.meta." + target), juce::JSON::toString(juce::var(data), false), nullptr);
                dockState.setProperty(shell_editor_ui::key("selected." + target), true, nullptr);
                ordered.set(index, target);
            }
            else ordered.remove(index);
            dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
            dockState.removeProperty(metadataKey, nullptr);
            continue;
        }
        // Fold retired standalone INSTANCE controls into their new parent.
        juce::String targetParameter, targetTitle;
        if (parameterId == AvaAudioProcessor::paramOutputMuteId || parameterId == AvaAudioProcessor::paramSoloChannelId)
        {
            targetParameter = AvaAudioProcessor::paramProcessingInputId;
            targetTitle = "CH-IN";
        }
        if (parameterId == AvaAudioProcessor::paramBpmId)
        {
            targetParameter = AvaAudioProcessor::paramSyncTypeId;
            targetTitle = "NOTE-S";
        }
        const bool autoSolo = parameterId == AvaAudioProcessor::getCrossoverParameterId("auto-solo");
        if (targetParameter.isNotEmpty() || autoSolo)
        {
            const auto oldSuffix = hexIdentity("parameter:" + parameterId);
            if (id.endsWithIgnoreCase(oldSuffix))
            {
                const auto target = id.dropLastCharacters(oldSuffix.length())
                    + hexIdentity(autoSolo ? juce::String("shell:SOLO-MODE") : "parameter:" + targetParameter);
                if (!ordered.contains(target))
                {
                    auto* data = new juce::DynamicObject();
                    data->setProperty("kind", autoSolo ? "action" : "choice");
                    data->setProperty("id", targetParameter);
                    data->setProperty("title", autoSolo ? juce::String("MODE-S") : targetTitle);
                    for (const auto* property : {"instance", "unitWide", "uid", "created", "band", "state"})
                        data->setProperty(property, metadata.getProperty(property, {}));
                    data->setProperty("bottom0", false);
                    data->setProperty("bottom1", false);
                    dockState.setProperty(shell_editor_ui::key("dock.meta." + target), juce::JSON::toString(juce::var(data), false), nullptr);
                    dockState.setProperty(shell_editor_ui::key("selected." + target), true, nullptr);
                    ordered.set(index, target);
                }
                else ordered.remove(index);
                dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
                dockState.removeProperty(metadataKey, nullptr);
                continue;
            }
        }
        const bool removedAbout = id.endsWithIgnoreCase(hexIdentity("shell:info"));
        const bool removedLinks = id.endsWithIgnoreCase(hexIdentity("shell:LINKS"));
        if (!parameterId.startsWith("filter-") && !auxiliaryId.startsWith("filter-")
            && !removedCompareCopy && !removedPresetAction && !removedAbout && !removedLinks)
            continue;
        dockState.removeProperty(shell_editor_ui::key("selected." + id), nullptr);
        dockState.removeProperty(metadataKey, nullptr);
        ordered.remove(index);
    }
    if (ordered.joinIntoString("|") != raw)
        dockState.setProperty(orderKey, ordered.joinIntoString("|"), nullptr);
}

DockModuleIdentity dockModuleIdentity(const juce::Component& control)
{
    static const juce::Identifier slotUidKey("moduleSlotUid"), slotBandKey("moduleSlotBand"),
        slotCreatedKey("moduleSlotCreated"), copyUidKey("moduleCopyUid"), copyBandKey("moduleCopyBand");
    for (auto* part = &control; part != nullptr; part = part->getParentComponent())
    {
        const auto slotUid = int(part->getProperties().getWithDefault(slotUidKey, -1));
        if (slotUid != -1)
            return {slotUid,
                int(part->getProperties().getWithDefault(slotBandKey, -1)),
                int(part->getProperties().getWithDefault(slotCreatedKey, 1))};
        const auto uid = int(part->getProperties().getWithDefault(copyUidKey, -1));
        if (uid >= ava::module_stack::originalCount)
            return {uid, int(part->getProperties().getWithDefault(copyBandKey, -1)), -1};
    }
    return {};
}

bool isAnaDockControl(const juce::Component& control)
{
    for (auto* part = &control; part != nullptr; part = part->getParentComponent())
        if (bool(part->getProperties().getWithDefault("anaDockControl", false))) return true;
    return false;
}

// A saved dock tile must be reconstructable when the editor which originally
// supplied it has been closed. All UI-only metadata lives in the owner's state;
// the sound parameter itself remains in its owning routing instance.
const AccessoryButton* dockEmbeddedAccessory(const juce::Component& source)
{
    const auto* field = dynamic_cast<const ParameterField*>(&source);
    return field != nullptr ? field->getBottomAccessory() : nullptr;
}

juce::Identifier dockMetadataKey(const juce::String& id)
{
    return shell_editor_ui::key("dock.meta." + id);
}

juce::var dockMetadata(const juce::Component& source, int instanceId, int selectedBand)
{
    const auto module = dockModuleIdentity(source);
    auto* data = new juce::DynamicObject();
    data->setProperty("instance", instanceId);
    data->setProperty("unitWide", isUnitWideDockControl(source));
    if (isAnaDockControl(source)) data->setProperty("anaControl", true);
    data->setProperty("uid", module.uid);
    data->setProperty("created", module.created);
    data->setProperty("band", module.band >= 0 ? module.band : selectedBand);
    if (const auto* param = dynamic_cast<const ParameterControl*>(&source))
    {
        data->setProperty("kind", "parameter");
        data->setProperty("id", param->getParameterId());
        data->setProperty("title", param->getTitleText());
        data->setProperty("decimals", param->getEditorDecimals());
        if (auto* state = param->getBoundState())
            data->setProperty("state", state->state.getType().toString());
    }
    else if (const auto* choice = dynamic_cast<const ChoiceControl*>(&source))
    {
        data->setProperty("kind", "choice");
        data->setProperty("id", choice->getParameterId());
        data->setProperty("title", choice->getTitleText());
        if (auto* state = choice->getBoundState())
            data->setProperty("state", state->state.getType().toString());
    }
    else if (const auto* accessory = dynamic_cast<const AccessoryButton*>(&source))
    {
        data->setProperty("kind", "accessory");
        data->setProperty("id", accessory->getParameterId());
        data->setProperty("title", accessory->getButtonText());
        if (auto* state = accessory->getBoundState())
            data->setProperty("state", state->state.getType().toString());
    }
    else if (const auto* label = dynamic_cast<const SquareTextLabel*>(&source))
    {
        data->setProperty("kind", "readout");
        const auto name = label->getName();
        data->setProperty("id", name == "sample-rate" || name == "unit-clippn" || name == "instance-clippn" || name == "unit-link-status"
            ? name : juce::String("position-readout"));
        data->setProperty("readoutParam", label->getProperties()["oscParameterId"].toString());
        data->setProperty("readoutFlip", label->getProperties()["oscParameterId2"].toString());
        data->setProperty("state", label->getProperties()["readoutStateType"].toString());
    }
    else if (const auto* button = dynamic_cast<const BoxTextButton*>(&source);
             button != nullptr && bool(button->getProperties().getWithDefault("informationalReadout", false)))
    {
        data->setProperty("kind", "readout");
        data->setProperty("id", button->getComponentID());
    }
    else data->setProperty("kind", "action");
    if (const auto* field = dynamic_cast<const ParameterField*>(&source))
    {
        data->setProperty("range", field->areRangeIndicatorsVisible());
        data->setProperty("bottom0", field->isBottomIndicatorVisible(0));
        data->setProperty("bottom1", field->isBottomIndicatorVisible(1));
        if (const auto* accessory = dockEmbeddedAccessory(*field))
        {
            data->setProperty("auxiliaryId", accessory->getParameterId());
            data->setProperty("auxiliaryTitle", accessory->getButtonText());
            if (auto* state = accessory->getBoundState())
                data->setProperty("auxiliaryState", state->state.getType().toString());
        }
    }
    return juce::var(data);
}

std::shared_ptr<ava::modules::ana_module::Processor> dockAnaProcessor(
    AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto band = int(metadata.getProperty("band", -1));
    const auto uid = int(metadata.getProperty("uid", -1));
    if (!juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges)) || uid == -1)
        return {};
    return processor.getAnaProcessor(size_t(band), uid);
}

juce::AudioProcessorValueTreeState* dockParameterState(AvaAudioProcessor& processor,
                                                        const juce::var& metadata,
                                                        const juce::String& auxiliaryId = {},
                                                        const juce::String& auxiliaryState = {})
{
    const auto uid = int(metadata.getProperty("uid", -1));
    const auto band = int(metadata.getProperty("band", -1));
    const auto stateType = auxiliaryState.isNotEmpty() ? auxiliaryState
        : metadata.getProperty("state", {}).toString();
    const auto parameterId = auxiliaryId.isNotEmpty() ? auxiliaryId
        : metadata.getProperty("id", {}).toString();
    if (parameterId.isEmpty()) return nullptr;
    auto matching = [&](juce::AudioProcessorValueTreeState* state)
    {
        return state != nullptr && state->state.getType().toString() == stateType
            && state->getParameter(parameterId) != nullptr ? state : nullptr;
    };
    if (stateType == "ANA_PARAMETERS")
    {
        if (auto ana = dockAnaProcessor(processor, metadata))
            return matching(&ana->getParameters());
        return nullptr;
    }
    if (uid >= ava::module_stack::originalCount)
    {
        // An INSTANCE can reuse another INSTANCE's module UID: the owning
        // processor is resolved first, before considering that local UID.
        if (auto* chain = processor.getCopiedBlockChainProcessor(uid))
            if (auto* result = matching(&chain->getValueTreeState())) return result;
        if (auto* dyn = processor.getCopiedDynProcessor(uid))
            if (auto* result = matching(&dyn->getValueTreeState())) return result;
        if (band >= 0)
            if (auto* eql = processor.getCopiedEqlProcessor(uid, size_t(band)))
                if (auto* result = matching(&eql->getValueTreeState())) return result;
        return nullptr;
    }
    if (auto* result = matching(&processor.getValueTreeState())) return result;
    if (auto* chain = processor.getBlockChainProcessor())
        if (auto* result = matching(&chain->getValueTreeState())) return result;
    if (auto* dyn = processor.getDynModuleProcessor())
        if (auto* result = matching(&dyn->getValueTreeState())) return result;
    if (band >= 0)
        if (auto* bank = processor.getEqlProcessorBank())
            if (auto* eql = bank->getProcessor(size_t(band)))
                if (auto* result = matching(&eql->getValueTreeState())) return result;
    if (auto* eql = processor.getEqlModuleProcessor())
        if (auto* result = matching(&eql->getValueTreeState())) return result;
    // UNIT-level controls such as global BYPASS belong to the routing owner,
    // including when they were pinned from a nested instance's UNIT page.
    if (&processor != &processor.getRoutingOwner())
        if (auto* result = matching(&processor.getRoutingOwner().getValueTreeState())) return result;
    return nullptr;
}

// A dock pin is owned by the INSTANCE and module recorded in its metadata,
// not by whatever INSTANCE happens to be visible when this editor refreshes.
// Never mirror a different module's identically named parameter.
bool matchesDockSourceOwner(const juce::Component* source, const juce::var& metadata,
                            AvaAudioProcessor& routingOwner, const int editorInstanceId)
{
    if (source == nullptr) return false;
    if (metadata.isVoid()) return false;
    const auto kind = metadata.getProperty("kind", {}).toString();
    const auto topology = ava::routing::readState(routingOwner.getValueTreeState().state);
    const auto unitWide = isUnitWideDockMetadata(metadata);
    const auto ownerId = unitWide ? topology.rootInstanceId
        : int(metadata.getProperty("instance", topology.rootInstanceId));
    // UI-only buttons cannot be bound through APVTS. A live callback must
    // belong to the editor that supplied it, not the currently selected peer.
    if (kind != "parameter" && kind != "choice" && kind != "accessory")
    {
        if (bool(metadata.getProperty("anaControl", false)))
        {
            const auto module = dockModuleIdentity(*source);
            if (!isAnaDockControl(*source)
                || module.uid != int(metadata.getProperty("uid", -1))
                || module.band != int(metadata.getProperty("band", -1))) return false;
        }
        return unitWide || ownerId == (editorInstanceId != 0 ? editorInstanceId : topology.rootInstanceId);
    }
    auto* processor = &routingOwner;
    std::shared_ptr<AvaAudioProcessor> instanceHandle;
    if (ownerId != topology.rootInstanceId)
    {
        instanceHandle = routingOwner.getRoutingInstanceHandle(ownerId);
        if (instanceHandle == nullptr) return false;
        processor = instanceHandle.get();
    }
    const auto* expected = dockParameterState(*processor, metadata);
    if (expected == nullptr) return false;
    const auto parameterId = metadata.getProperty("id", {}).toString();
    if (const auto* parameter = dynamic_cast<const ParameterControl*>(source))
        return parameter->getBoundState() == expected && parameter->getParameterId() == parameterId;
    if (const auto* choice = dynamic_cast<const ChoiceControl*>(source))
        return choice->getBoundState() == expected && choice->getParameterId() == parameterId;
    if (const auto* accessory = dynamic_cast<const AccessoryButton*>(source))
        return accessory->getBoundState() == expected && accessory->getParameterId() == parameterId;
    return false;
}

// A bottom-row accessory is a genuine APVTS parameter. Display it as an
// independent full-size dock tile, keeping the same APVTS attachment when the
// originating editor is closed or another routing INSTANCE is selected.
std::unique_ptr<juce::Component> makeDockAccessoryControl(
    juce::AudioProcessorValueTreeState& state, const juce::String& parameterId,
    const juce::String& title)
{
    auto* parameter = state.getParameter(parameterId);
    if (parameter == nullptr) return {};
    if (dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr)
        return std::make_unique<ChoiceControl>(state, parameterId, title);
    return std::make_unique<ParameterControl>(state, parameterId, title, 0);
}

BlockChainProcessor* dockReadoutChain(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto uid = int(metadata.getProperty("uid", -1));
    const auto band = int(metadata.getProperty("band", -1));
    if (!juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges))) return nullptr;
    if (uid >= 0)
    {
        const auto slots = processor.getModuleStackForRange(size_t(band));
        const auto* slot = ava::module_stack::find(slots, uid);
        if (slot == nullptr || (int(metadata.getProperty("created", -1)) >= 0
            && int(metadata.getProperty("created", -1)) != slot->created)) return nullptr;
    }
    return uid >= ava::module_stack::originalCount ? processor.getCopiedBlockChainProcessor(uid)
                                                  : processor.getBlockChainProcessor();
}

juce::String dockReadoutText(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto id = metadata.getProperty("id", {}).toString();
    if (id == "unit-clippn")
        return juce::String(static_cast<juce::int64>(processor.getRoutingOwner().getGlobalClipCount()));
    if (id == "instance-clippn")
        return juce::String(static_cast<juce::int64>(processor.getInstanceClipCount()));
    if (id == "unit-link-status") return "RCVED\nSENT";
    if (id == "sample-rate")
    {
        const auto rate = processor.getRoutingOwner().getSampleRate();
        if (rate <= 0.0 || !std::isfinite(rate)) return "—";
        return juce::String(juce::roundToInt(rate)) + "\n"
            + juce::String(processor.getRoutingOwner().getLatencySamples());
    }
    if (id == "position-readout")
    {
        const auto degreeId = metadata.getProperty("readoutParam", {}).toString();
        const auto flipId = metadata.getProperty("readoutFlip", {}).toString();
        if (auto* state = dockParameterState(processor, metadata, degreeId))
        {
            const auto degree = crossover_ui::readRawParameter(*state, degreeId, 0.0f);
            const auto flip = crossover_ui::readRawParameter(*state, flipId, 0.0f) >= 0.5f
                && crossover_ui::readRawParameter(*state, flipId + ".bypass", 0.0f) < 0.5f;
            return crossover_ui::getOrthogonalPositionDescription(degree, flip);
        }
        return "—";
    }
    const auto band = int(metadata.getProperty("band", -1));
    if (!juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges))) return "—";
    if (auto* chain = dockReadoutChain(processor, metadata))
    {
        if (id == "dcl-repaired-count")
            return juce::String("COUNTER\n") + juce::String(static_cast<juce::int64>(chain->getDclRepairedClickCount(size_t(band))));
        if (id == "nst-render-progress")
            if (auto session = chain->getNstSession(size_t(band)))
                return ava::modules::nst_drop::getProgressText(*session);
    }
    return "—";
}

std::unique_ptr<juce::Component> makeDockReadout(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto id = metadata.getProperty("id", {}).toString();
    if (id == "sample-rate" || id == "position-readout" || id == "unit-clippn" || id == "instance-clippn" || id == "unit-link-status")
    {
        auto control = std::make_unique<SquareTextLabel>();
        control->setText(dockReadoutText(processor, metadata), juce::dontSendNotification);
        control->setFont(makeUiFont());
        control->setJustificationType(juce::Justification::centred);
        control->setColour(juce::Label::outlineColourId, uiGreyLight);
        control->setWantsKeyboardFocus(false);
        if (id == "sample-rate")
        {
            control->getProperties().set("multilineStatusText", true);
            control->getProperties().set("controlHelpIdentity", "sample-rate");
        }
        else if (id == "position-readout")
        {
            control->setStatusTitle("INFO");
            control->getProperties().set("controlHelpIdentity", "position-readout");
        }
        else if (id == "unit-clippn" || id == "instance-clippn" || id == "unit-link-status")
        {
            control->setName(id);
            control->setStatusTitle(id == "unit-clippn" ? "CL-UNIT" : id == "instance-clippn" ? "CL-INS" : "LSTATE");
            control->getProperties().set("unitWideDockControl", id != "instance-clippn");
            if (id == "unit-clippn")
                control->setStatusClearAction([root = &processor.getRoutingOwner()] { root->clearGlobalClipCount(); },
                    [root = &processor.getRoutingOwner()] { return HostSlotGesture::Assignment([root] { return root->toggleHostSlotAssignment(AvaAudioProcessor::paramClearUnitClipsId); }); });
            else if (id == "instance-clippn")
                control->setStatusClearAction([instance = &processor] { instance->clearInstanceClipCount(); },
                    [instance = &processor] { return HostSlotGesture::Assignment([instance] { return instance->toggleHostSlotAssignment(AvaAudioProcessor::paramClearInstanceClipsId); }); });
        }
        return control;
    }
    if (id != "dcl-repaired-count" && id != "nst-render-progress") return {};
    auto control = std::make_unique<BoxTextButton>();
    control->setButtonText(dockReadoutText(processor, metadata));
    control->getProperties().set("informationalReadout", true);
    control->setClickOnRelease(BoxTextButton::ClickOnRelease::none);
    control->setInteractionOutlineEnabled(false);
    control->setComponentID(id);
    control->getProperties().set("rowReadout", true);
    if (id == "nst-render-progress") control->getProperties().set("rowReadoutBottomValue", true);
    else
    {
        const auto band = int(metadata.getProperty("band", -1));
        control->setBottomIndicator(0, {
            [&processor, metadata, band]
            {
                return juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges))
                    && dockReadoutChain(processor, metadata) != nullptr ? 0 : -1;
            },
            [&processor, metadata, band](bool)
            {
                if (!juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges))) return;
                if (auto* chain = dockReadoutChain(processor, metadata)) chain->clearDclRepairedClickCount(size_t(band));
            }
        }, "CLEAR");
    }
    return control;
}

struct DockModuleStatus
{
    bool identified = false;
    bool enabled = true;
    int created = -1;
    int ordinal = 0;
    int type = -1;
    size_t position = 0;
};

DockModuleStatus dockModuleStatus(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto uid = int(metadata.getProperty("uid", -1));
    if (uid == -1) return {}; // UNIT control, not a module in the signal path.
    const auto band = int(metadata.getProperty("band", -1));
    if (band < 0) return {true, false, -1};
    const auto slots = processor.getModuleStackForRange(size_t(band));
    const auto* slot = ava::module_stack::find(slots, uid);
    if (slot == nullptr) return {true, false, -1};
    bool enabled = slot->enabled;
    if (enabled && uid < ava::module_stack::originalCount)
    {
        if (!module_order::isChain(slot->type))
            enabled = !processor.isOriginalModuleBypassed(size_t(band), slot->type);
        else if (auto* chain = processor.getBlockChainProcessor())
        {
            const auto id = ava::crossover::parameters::makeRangeParameterId(size_t(band),
                ava::modules::chain::blocks::descriptions[size_t(module_order::chainIndex(slot->type))].hiddenSuffix);
            if (auto* hidden = chain->getValueTreeState().getParameter(id))
                enabled = hidden->getValue() < 0.5f;
        }
    }
    const auto at = std::find_if(slots.begin(), slots.end(), [uid](const auto& item) { return item.uid == uid; });
    const auto position = std::count_if(slots.begin(), at, [](const auto& item) { return item.shown; });
    return {true, enabled, slot->created, ava::module_stack::displayOrdinal(slots, uid),
        slot->type, size_t(position)};
}



}

void QuickAccessStrip::paintOverChildren(juce::Graphics& graphics)
{
    // Dock indicators share the main renderer, but belong to the dock layer.
    // The scrolling page and the editor's popup clip cannot erase them.
    ValueBoxComponent::paintRangeIndicators(graphics, *this);
}

juce::Identifier AvaAudioProcessorEditor::controlSelectionStateKey(const juce::Component& source) const
{
    static const juce::Identifier disabledKey("disableDockSelection"), independentKey("independentDockSelection"),
        explicitSelectionKey("quickAccessSelectionKey"), oscKey("oscParameterId");
    for (auto* parent = &source; parent != nullptr; parent = parent->getParentComponent())
        if (bool(parent->getProperties().getWithDefault(disabledKey, false))) return {};
    const juce::Component* control = &source;
    if (!bool(source.getProperties().getWithDefault(independentKey, false)))
        if (const auto* field = source.findParentComponentOfClass<ParameterField>()) control = field;
    if (bool(control->getProperties().getWithDefault("embeddedValueRow", false)))
        if (const auto* parent = control->findParentComponentOfClass<ParameterField>()) control = parent;
    const auto explicitKey = control->getProperties()[explicitSelectionKey].toString();
    if (explicitKey.isNotEmpty()) return juce::Identifier(explicitKey);
    juce::String identity;
    if (const auto* parameter = dynamic_cast<const ParameterControl*>(control)) identity = parameter->getParameterId();
    else if (const auto* choice = dynamic_cast<const ChoiceControl*>(control)) identity = choice->getParameterId();
    else identity = control->getProperties()[oscKey].toString();
    if (identity.startsWith("filter-")) return {}; // EQL filter parameters cannot be docked.
    if (identity.isNotEmpty())
    {
        identity = (dynamic_cast<const SquareTextLabel*>(control) != nullptr ? "readout:" : "parameter:") + identity;
    }
    else
    {
        auto label = control->getComponentID();
        if (label.isEmpty()) label = control->getName();
        if (label.isEmpty())
            if (const auto* field = dynamic_cast<const ParameterField*>(control)) label = field->getTitleText();
        if (label.isEmpty())
            if (const auto* button = dynamic_cast<const juce::Button*>(control)) label = button->getButtonText();
        if (label.isEmpty())
            if (const auto* readout = dynamic_cast<const SquareTextLabel*>(control)) label = readout->getText();
        if (label.isEmpty()) return {};
        juce::String scope = "shell";
        for (auto* parent = control->getParentComponent(); parent != nullptr && parent != this; parent = parent->getParentComponent())
            if (parent->getName().startsWith("module-") || parent->getName() == "about")
            { scope = parent->getName(); break; }
        identity = scope + ":" + label;
    }
    // Copies of CHAIN/DYN/EQL in the same BAND otherwise collapse into
    // one marked control; a UID stays stable after reordering the stack.
    const auto module = dockModuleIdentity(*control);
    if (module.uid >= ava::module_stack::originalCount
        || (module.uid != -1 && isAnaDockControl(*control))
        || (module.uid >= 0 && bool(control->getProperties().getWithDefault("informationalReadout", false))))
        identity = "module-uid:" + juce::String(module.uid)
            + ":band:" + juce::String(module.band) + ":" + identity;
    // Routing instances have their own processors and repeat parameter IDs
    // and module-copy UIDs. Qualify the identity by the routing node first.
    if (routingInstanceId != 0 && !isUnitWideDockControl(*control))
        identity = "routing-instance:" + juce::String(routingInstanceId) + ":" + identity;
    // Intern only on a miss. Key the bounded cache by the complete current
    // identity, not a Component pointer: rebinding, renaming and routing
    // changes therefore cannot leave a stale selection key behind.
    static std::map<juce::String, juce::Identifier> keys;
    if (const auto found = keys.find(identity); found != keys.end()) return found->second;
    const auto key = shell_editor_ui::key("selected." + juce::String::toHexString(
        identity.toRawUTF8(), int(identity.getNumBytesAsUTF8()), 0));
    if (keys.size() >= 4096) keys.clear();
    keys.emplace(identity, key);
    return key;
}

bool AvaAudioProcessorEditor::isControlManuallySelected(const juce::Component& component) const
{
    const auto key = controlSelectionStateKey(component);
    return key.isValid() && bool(audioProcessor.getRoutingOwner().getValueTreeState().state.getProperty(key, false));
}

void AvaAudioProcessorEditor::toggleControlManualSelection(juce::Component& component)
{
    const auto key = controlSelectionStateKey(component);
    if (!key.isValid()) return;
    auto& state = audioProcessor.getRoutingOwner().getValueTreeState().state;
    const auto selected = bool(state.getProperty(key, false));
    if (selected) state.removeProperty(key, nullptr);
    else
    {
        state.setProperty(key, true, nullptr);
        auto* source = &component;
        if (!bool(component.getProperties().getWithDefault("independentDockSelection", false)))
            if (auto* field = component.findParentComponentOfClass<ParameterField>()) source = field;
        if (bool(source->getProperties().getWithDefault("embeddedValueRow", false)))
            if (auto* parent = source->findParentComponentOfClass<ParameterField>()) source = parent;
        const auto topology = ava::routing::readState(state);
        const auto instanceId = isUnitWideDockControl(*source) ? topology.rootInstanceId
            : routingInstanceId != 0 ? routingInstanceId : topology.rootInstanceId;
        const auto prefix = shell_editor_ui::key("selected.").toString();
        state.setProperty(dockMetadataKey(key.toString().substring(prefix.length())),
            juce::JSON::toString(dockMetadata(*source, instanceId, int(audioProcessor.getSelectedCrossoverRange())), false), nullptr);
    }

    // Order lives beside the existing Ctrl+click selection flags; neither
    // has a second toggle/selection implementation.
    const auto prefix = shell_editor_ui::key("selected.").toString();
    const auto id = key.toString().substring(prefix.length());
    auto ordered = juce::StringArray::fromTokens(
        state.getProperty(shell_editor_ui::key("quick_access")).toString(), "|", "");
    ordered.removeString(id);
    if (selected) state.removeProperty(dockMetadataKey(id), nullptr);
    else ordered.add(id);
    state.setProperty(shell_editor_ui::key("quick_access"), ordered.joinIntoString("|"), nullptr);

    // The originating control may be destroyed by a mouse-up callback. Rebuild
    // the row after that gesture has completed, never in the mouse-up stack.
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            if (safe == nullptr) return;
            safe->refreshQuickAccessControls();
            if (auto* root = safe->getUnitView())
                if (root != safe.getComponent()) root->refreshQuickAccessControls();
        });
}

void AvaAudioProcessorEditor::syncQuickAccessScrollControl()
{
    if (quickAccessScrollControl == nullptr) return;
    const bool vertical = isDockOnly()
        && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto maximum = juce::jmax(0, vertical
        ? quickAccessContent.getHeight() - quickAccessViewport.getHeight()
        : quickAccessContent.getWidth() - quickAccessViewport.getWidth());
    const auto position = juce::jlimit(0, maximum, vertical
        ? quickAccessViewport.getViewPositionY() : quickAccessViewport.getViewPositionX());
    quickAccessScrollControl->setValue(maximum > 0 ? double(position) / double(maximum) : 0.0, false);
    quickAccessScrollControl->setInteractionEnabled(quickAccessScrollControl->isVisible() && maximum > 0);
}

AvaAudioProcessorEditor::DockControls::DockControls()
{
    setInterceptsMouseClicks(false, true);
    sort.setTitle("Sort dock");
    sort.setButtonText("S");
    collapse.setTitle("Collapse or expand dock");
    collapse.setButtonText("C");
    vertical.setTitle("Vertical dock");
    vertical.setButtonText("V");
    addAndMakeVisible(sort);
    addAndMakeVisible(collapse);
    addAndMakeVisible(vertical);
}

void AvaAudioProcessorEditor::DockControls::resized()
{
    const auto bounds = getLocalBounds();
    sort.setVisible(true); vertical.setVisible(true); collapse.setVisible(true);
    sort.setBounds(controlStripCell(bounds, 0, 3));
    vertical.setBounds(controlStripCell(bounds, 1, 3));
    collapse.setBounds(controlStripCell(bounds, 2, 3));
}

void AvaAudioProcessorEditor::layoutQuickAccessStrip()
{
    const auto gap = getUiGap(*this);
    const auto configuredCount = shell_editor_ui::dockControlCount(getRootWindowState());
    const auto side = getSquareControlSize(*this);
    if (!shouldShowDock())
    {
        // The content viewport uses the strip's top edge as its lower bound.
        quickAccessStrip.setBounds(0, getHeight() - gap, 0, 0);
        if (quickAccessScrollControl != nullptr) quickAccessScrollControl->setVisible(false);
        return;
    }

    const auto inset = gap;
    const auto height = getDockStripHeight();
    const bool vertical = isDockOnly() && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto layoutHeight = vertical ? getWidth() : getHeight();
    const auto rotate = [vertical, layoutHeight](juce::Rectangle<int> r)
    {
        return vertical ? juce::Rectangle<int>(layoutHeight - r.getBottom(),
                                              r.getX(), r.getHeight(), r.getWidth()) : r;
    };
    // Reserve the configured slots in a collapsed dock, even when fewer are pinned.
    const auto count = isDockOnly() ? configuredCount : shell_editor_ui::editorColumns(getWindowGeometryState());
    const auto visibleSlots = count + (isDockOnly() ? 1 : 0);
    const auto visibleLength = visibleSlots * side + (visibleSlots - 1) * gap;
    const juce::Rectangle<int> strip(0, layoutHeight - height,
        visibleLength + 2 * inset, height);
    const auto dockBounds = strip.reduced(inset);
    quickAccessStrip.setBounds(rotate(strip));
    const auto scrollStep = side + gap;
    const auto scrollBounds = rotate(dockBounds.withWidth(side));
    const auto viewportBounds = rotate(dockBounds.withTrimmedLeft(scrollStep));
    const auto toStrip = [this](juce::Rectangle<int> bounds)
    {
        return bounds.translated(-quickAccessStrip.getX(), -quickAccessStrip.getY());
    };
    quickAccessViewport.setBounds(toStrip(viewportBounds));
    quickAccessScrollControl->setBounds(toStrip(scrollBounds));
    quickAccessScrollControl->setVisible(true);

    dockControls.vertical.setEnabled(isDockOnly());
    dockSortOverlay.setBounds(viewportBounds);
    const auto occupied = int(quickAccessItems.size());
    quickAccessContent.layoutTrailingSlots(occupied,
        vertical ? viewportBounds.getHeight() : viewportBounds.getWidth(), configuredCount, vertical);
    const auto step = side + gap;
    if (vertical)
    {
        for (size_t i = 0; i < quickAccessItems.size(); ++i)
            if (auto* control = quickAccessItems[i].control.get()) control->setBounds(0, int(i) * step, side, side);
        const auto actualLength = juce::jmax(0, occupied * step - gap);
        if (actualLength <= quickAccessViewport.getHeight()) quickAccessViewport.setViewPosition(0, 0);
        else quickAccessViewport.setViewPosition(0, juce::jlimit(0,
            juce::jmax(0, quickAccessContent.getHeight() - quickAccessViewport.getHeight()),
            quickAccessViewport.getViewPositionY()));
        syncQuickAccessScrollControl();
        quickAccessScrollControl->toFront(false);
        return;
    }

    const auto width = quickAccessContent.getWidth();
    for (size_t index = 0; index < quickAccessItems.size(); ++index)
        if (auto* control = quickAccessItems[index].control.get())
            control->setBounds(int(index) * step, 0, side, side);

    const auto actualLength = juce::jmax(0, occupied * step - gap);
    quickAccessViewport.setViewPosition(
        actualLength <= quickAccessViewport.getWidth() ? 0
            : juce::jlimit(0, juce::jmax(0, width - quickAccessViewport.getWidth()),
                          quickAccessViewport.getViewPositionX()), 0);
    syncQuickAccessScrollControl();
    quickAccessScrollControl->toFront(false);
}

void AvaAudioProcessorEditor::refreshQuickAccessControls()
{
    auto& dockState = audioProcessor.getRoutingOwner().getValueTreeState().state;
    removeObsoleteDockPins(dockState);
    const auto rawOrder = dockState.getProperty(
        shell_editor_ui::key("quick_access")).toString();
    auto ordered = juce::StringArray::fromTokens(rawOrder, "|", "");
    const auto prefix = shell_editor_ui::key("selected.").toString();
    std::map<juce::String, juce::Component*> sources;
    bool metadataChanged = false;
    const auto scan = [&](const auto& self, juce::Component& component) -> void
    {
        const bool isParameterField = dynamic_cast<ParameterField*>(&component) != nullptr;
        if (isParameterField || dynamic_cast<AccessoryButton*>(&component) != nullptr)
        {
            {
                const auto id = controlSelectionStateKey(component).toString();
                if (id.startsWith(prefix)
                    && bool(dockState.getProperty(juce::Identifier(id), false)))
                {
                    const auto suffix = id.substring(prefix.length());
                    const auto saved = juce::JSON::parse(
                        dockState.getProperty(dockMetadataKey(suffix)).toString());
                    const auto module = dockModuleIdentity(component);
                    const auto* embedded = dockEmbeddedAccessory(component);
                    const auto auxiliaryId = embedded != nullptr ? embedded->getParameterId() : juce::String();
                    if (matchesDockSourceOwner(&component, saved, audioProcessor.getRoutingOwner(), routingInstanceId)
                        && ((module.uid != -1
                         && (int(saved.getProperty("uid", -1)) != module.uid
                             || int(saved.getProperty("created", -1)) != module.created))
                        || (embedded != nullptr
                            && saved.getProperty("auxiliaryId", {}).toString() != auxiliaryId)))
                    {
                        const auto topology = ava::routing::readState(dockState);
                        dockState.setProperty(dockMetadataKey(suffix),
                            juce::JSON::toString(dockMetadata(component,
                                isUnitWideDockControl(component) ? topology.rootInstanceId
                                    : routingInstanceId != 0 ? routingInstanceId : topology.rootInstanceId,
                                int(audioProcessor.getSelectedCrossoverRange())), false), nullptr);
                        metadataChanged = true;
                    }
                    // Prefer the currently visible presentation when a module
                    // has alternate synced/time controls with the same ID.
                    const auto found = sources.find(suffix);
                    if (matchesDockSourceOwner(&component, saved, audioProcessor.getRoutingOwner(), routingInstanceId)
                        && (found == sources.end() || (component.isVisible() && !found->second->isVisible())))
                        sources[suffix] = &component;
                }
            }
            // Embedded auxiliary buttons are selectable parameters in their
            // own right. A field and its accessory may both be pinned.
            if (isParameterField)
                for (auto* child : component.getChildren())
                    if (dynamic_cast<AccessoryButton*>(child) != nullptr)
                        self(self, *child);
            return;
        }
        if (dynamic_cast<BoxTextButton*>(&component) != nullptr
            || dynamic_cast<SquareTextLabel*>(&component) != nullptr)
        {
            {
                const auto id = controlSelectionStateKey(component).toString();
                if (id.startsWith(prefix)
                    && bool(dockState.getProperty(juce::Identifier(id), false)))
                    sources[id.substring(prefix.length())] = &component;
            }
            return;
        }
        for (auto* child : component.getChildren()) self(self, *child);
    };
    scan(scan, moduleContent);
    // The page can be closed, but its active selectors must remain valid DOCK sources.
    for (auto* child : linkingContent.getChildren())
        if (child->isVisible()) scan(scan, *child);
    bool changed = metadataChanged || rawOrder != quickAccessOrderCache;
    if (!changed)
    {
        size_t displayed = 0;
        for (const auto& id : ordered)
        {
            const auto source = sources.find(id);
            const auto metadata = juce::JSON::parse(dockState.getProperty(dockMetadataKey(id)).toString());
            const auto* found = source == sources.end()
                || !matchesDockSourceOwner(source->second, metadata, audioProcessor.getRoutingOwner(), routingInstanceId)
                ? nullptr : source->second;
            if (found == nullptr && (metadata.isVoid()
                || (bool(metadata.getProperty("anaControl", false))
                    && metadata.getProperty("kind", {}).toString() == "action"))) continue;
            if (found == nullptr && metadata.getProperty("state", {}).toString() == "ANA_PARAMETERS")
            {
                auto& owner = audioProcessor.getRoutingOwner();
                const auto topology = ava::routing::readState(owner.getValueTreeState().state);
                const auto instanceId = int(metadata.getProperty("instance", topology.rootInstanceId));
                auto instance = instanceId == topology.rootInstanceId
                    ? nullptr : owner.getRoutingInstanceHandle(instanceId);
                auto* processor = instanceId == topology.rootInstanceId ? &owner : instance.get();
                if (processor == nullptr || dockAnaProcessor(*processor, metadata) == nullptr) continue;
            }
            if (displayed >= quickAccessItems.size()
                || quickAccessItems[displayed].key != id
                || quickAccessItems[displayed].source.getComponent() != found)
            { changed = true; break; }
            ++displayed;
        }
        if (displayed != quickAccessItems.size()) changed = true;
    }
    if (!changed) return;
    // A floating value editor keeps a SafePointer to its source tile. Do not
    // destroy that tile in the middle of an edit when layout refreshes.
    for (const auto& item : quickAccessItems)
        if (item.control != nullptr
            && bool(item.control->getProperties().getWithDefault("dockValueEditing", false)))
            return;

    // Drop old APVTS attachments before constructing replacements. This is
    // essential when a selected module has been rebound to another BAND.
    quickAccessContent.removeAllChildren();
    quickAccessItems.clear();
    quickAccessOrderCache = rawOrder;
    for (const auto& id : ordered)
    {
        const auto found = sources.find(id);
        const auto metadata = juce::JSON::parse(dockState.getProperty(dockMetadataKey(id)).toString());
        auto* source = found != sources.end()
            && matchesDockSourceOwner(found->second, metadata, audioProcessor.getRoutingOwner(), routingInstanceId)
            ? found->second : nullptr;
        if (source == nullptr && metadata.isVoid()) continue;
        auto& rootProcessor = audioProcessor.getRoutingOwner();
        const auto topology = ava::routing::readState(rootProcessor.getValueTreeState().state);
        const bool unitWide = isUnitWideDockMetadata(metadata);
        const auto instanceId = unitWide ? topology.rootInstanceId
            : int(metadata.getProperty("instance",
                routingInstanceId != 0 ? routingInstanceId : topology.rootInstanceId));
        std::shared_ptr<AvaAudioProcessor> instanceHandle;
        auto* instanceProcessor = &rootProcessor;
        if (instanceId != topology.rootInstanceId)
        {
            instanceHandle = rootProcessor.getRoutingInstanceHandle(instanceId);
            if (instanceHandle == nullptr) continue; // The routing node was deleted.
            instanceProcessor = instanceHandle.get();
        }
        // ANA controls bind to a slot-specific APVTS, which can disappear
        // when a module is removed or its routing instance is replaced.
        auto anaHandle = metadata.getProperty("state", {}).toString() == "ANA_PARAMETERS"
            ? dockAnaProcessor(*instanceProcessor, metadata) : nullptr;
        std::unique_ptr<juce::Component> copy;
        // Mirrored parameter controls bind directly to their owning APVTS,
        // even while another routing INSTANCE is the currently open page.
        if (metadata.getProperty("kind", {}).toString() == "readout")
            copy = makeDockReadout(*instanceProcessor, metadata);
        else if (source == nullptr || metadata.getProperty("kind", {}).toString() == "parameter"
            || metadata.getProperty("kind", {}).toString() == "choice"
            || metadata.getProperty("kind", {}).toString() == "accessory")
        {
            if (auto* state = dockParameterState(*instanceProcessor, metadata))
            {
                const auto kind = metadata.getProperty("kind", {}).toString();
                const auto paramId = metadata.getProperty("id", {}).toString();
                auto title = metadata.getProperty("title", {}).toString();
                // Older dock metadata stores the pre-rename caption.
                if (paramId == AvaAudioProcessor::paramGlobalBypassId) title = "BYPASS";
                if (paramId == AvaAudioProcessor::paramBypassCompensationId) title = "COMPENS";
                if (paramId == AvaAudioProcessor::paramSyncTypeId) title = "NOTE-S";
                static constexpr const char* renamedSingleCellCaptions[][2] {
                    {"NOTE S", "NOTE-S"},
                    {"MODE S", "MODE-S"},
                    {"CH IN", "CH-IN"},
                    {"CH SOLO", "CH-SOLO"},
                    {"AUTO S", "AUTO-S"},
                    {"L TO C", "L-TO-C"},
                    {"R TO C", "R-TO-C"},
                    {"M TO C", "M-TO-C"},
                    {"S TO C", "S-TO-C"},
                    {"L TO L", "L-TO-L"},
                    {"R TO R", "R-TO-R"},
                    {"S TO S", "S-TO-S"},
                    {"SIDE LR", "SIDE-LR"},
                    {"SIDE MS", "SIDE-MS"},
                    {"SEED 1", "SEED-1"},
                    {"SEED 2", "SEED-2"},
                    {"UNIT N", "UNIT-N"},
                    {"DOCK S", "DOCK-S"},
                    {"ON TOP", "ON-TOP"},
                    {"L TO R", "L-TO-R"},
                    {"CROP Y", "CROP-Y"},
                    {"IN GAIN", "IN-GAIN"},
                    {"IN\nGAIN", "IN-GAIN"},
                };
                for (const auto& rename : renamedSingleCellCaptions)
                    if (title == rename[0]) { title = rename[1]; break; }
                if (state->state.hasType("chain_state"))
                {
                    const auto suffix = paramId.fromFirstOccurrenceOf("_", false, false);
                    for (const auto& spec : crossover_configs::makeBlockRangeControls())
                        if (suffix == spec.suffix) { title = spec.label; break; }
                }
                if (state->state.hasType("dyn_state"))
                {
                    static constexpr const char* renamedCaptions[][2] {
                        {"COMP-KNEE", "CP-KNEE"},
                        {"CLIP-KNEE", "CL-KNEE"},
                        {"TRUE PEAK", "TRUE-P"},
                        {"TRANS-GAIN", "TRANS-G"},
                        {"SUST-GAIN", "SUST-G"},
                        {"WIN-SIZE", "SIZE-W"},
                        {"SC-CHANNEL", "SC-CH"},
                        {"THRESH-HYST", "TH-HYST"},
                        {"ADAP THRESH", "ADAP-TH"},
                        {"ADAP-TIME", "ADAP-TM"},
                        {"ADAP-OFFSET", "ADAP-OS"},
                        {"ADAP-OFS", "ADAP-OS"},
                        {"PEAK/RMS", "PK/RMS"},
                        {"PEAK-CREST", "P-CREST"},
                        {"RMS-TIME", "RMS-TM"},
                        {"TENSION-FLOOR", "TEN-FL"},
                        {"TENSION-HYST", "TEN-HYS"},
                        {"TEN-HYST", "TEN-HYS"},
                        {"LOOK AHEAD", "LA"},
                        {"LOOK-CURVE", "LA-CRV"},
                        {"ATTACK-CURVE", "AT-CRV"},
                        {"RELEASE-PEAK", "REL-PK"},
                        {"RELEASE-RMS", "REL-RMS"},
                        {"RELEASE-CURVE", "REL-CRV"},
                        {"AUTO RELEASE", "REL-AT"},
                        {"REL-MEMORY", "REL-MEM"},
                        {"REL-DEPTH", "REL-DEP"},
                        {"TRUE\nPEAK", "TRUE-P"},
                        {"ONE", "1"}
                    };
                    for (const auto& rename : renamedCaptions)
                        if (title == rename[0]) { title = rename[1]; break; }
                }
                if (state->state.hasType("ANA_PARAMETERS"))
                {
                    static constexpr const char* renamedCaptions[][2] {
                        {"FFT-SIZE", "FFT-SZ"},
                        {"AVG-TIME", "AVG-TM"},
                        {"1ST-TYPE", "1ST-TYP"},
                        {"2ND-TYPE", "2ND-TYP"},
                        {"CLR-PLAY", "CLR-PL"},
                        {"RST-CLICK", "RST-CL"},
                        {"CUR-NOTE", "CUR-NT"},
                        {"TIMEBASE", "TIMEBAS"},
                        {"TIME-OVR", "TM-OVR"},
                        {"PEAK-HLD", "PK-HOLD"},
                        {"PEAK/RMS", "PK/RMS"},
                        {"LOUDNESS", "LDNESS"},
                        {"BAND MON", "BAND-MN"},
                    };
                    for (const auto& rename : renamedCaptions)
                        if (title == rename[0]) { title = rename[1]; break; }
                }
                if (state->state.hasType("dyn_state") && paramId.endsWith("_clip-qual")) title = "QL";
                if (state->state.hasType("chain_state") && paramId.endsWith("_varispeed.units")) title = "RP";
                if (kind == "parameter")
                    copy = std::make_unique<ParameterControl>(*state, paramId, title,
                        (paramId.endsWith("_shift.freq") || paramId.endsWith("_adap-time")
                            || (state->state.hasType("ANA_PARAMETERS") && paramId.startsWith("scop/cross-")
                                && paramId != "scop/cross-count"))
                            ? 1 : int(metadata.getProperty("decimals", 2)));
                else if (kind == "choice")
                    copy = std::make_unique<ChoiceControl>(*state, paramId, title);
                else if (kind == "accessory")
                    copy = makeDockAccessoryControl(*state, paramId, title);
                if (auto* field = dynamic_cast<ParameterField*>(copy.get()))
                {
                    field->setBottomIndicatorsVisible(bool(metadata.getProperty("bottom0", false)),
                                                      bool(metadata.getProperty("bottom1", false)));
                    field->setRangeIndicatorsVisible(bool(metadata.getProperty("range", true)));
                }
            }
        }
        else
        {
        if (auto* parameter = dynamic_cast<ParameterControl*>(source))
        {
            if (auto* state = parameter->getBoundState())
            {
                auto control = std::make_unique<ParameterControl>(*state,
                    parameter->getParameterId(), parameter->getTitleText(), parameter->getEditorDecimals());
                control->setValuePresentation(parameter->getValuePresentation());
                control->setBottomIndicatorsVisible(parameter->isBottomIndicatorVisible(0),
                                                    parameter->isBottomIndicatorVisible(1));
                control->setRangeIndicatorsVisible(parameter->areRangeIndicatorsVisible());
                copy = std::move(control);
            }
        }
        else if (auto* choice = dynamic_cast<ChoiceControl*>(source))
        {
            if (auto* state = choice->getBoundState())
            {
                auto control = std::make_unique<ChoiceControl>(*state,
                    choice->getParameterId(), choice->getTitleText());
                control->setBottomIndicatorsVisible(choice->isBottomIndicatorVisible(0),
                                                    choice->isBottomIndicatorVisible(1));
                control->setRangeIndicatorsVisible(choice->areRangeIndicatorsVisible());
                copy = std::move(control);
            }
        }
        else if (auto* accessory = dynamic_cast<AccessoryButton*>(source))
        {
            if (auto* state = accessory->getBoundState())
                copy = makeDockAccessoryControl(*state, accessory->getParameterId(),
                    accessory->getButtonText());
        }
        else if (auto* local = dynamic_cast<LocalChoiceControl*>(source))
        {
            auto control = std::make_unique<LocalChoiceControl>(local->getTitleText(),
                local->getChoiceItems(), local->getSelectedChoiceIndex());
            control->setAlwaysUseChoiceList(local->usesChoiceListWithTwoOptions());
            control->setToggleAppearance(local->hasToggleAppearance());
            if (local == abControl.get()) refreshABCompareCopyAction(*control);
            if (local == unitNumberControl.get()) configureUnitLinkActions(*control);
            if (local->getTitleText() == "OSC" && oscPanel != nullptr) oscPanel->refreshStatusRow(*control);
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            auto* proxy = control.get();
            control->onValueChanged = [safe, proxy]
            {
                if (auto* original = dynamic_cast<LocalChoiceControl*>(safe.getComponent()))
                    original->setSelectedChoiceIndex(proxy->getSelectedChoiceIndex(), true);
            };
            control->setBottomIndicatorsVisible(false, false);
            copy = std::move(control);
        }
        else if (auto* push = dynamic_cast<PushControl*>(source))
        {
            auto control = std::make_unique<PushControl>(push->getTitleText(), push->hasTopInternalControls());
            control->setRestingState(push->getRestingState());
            for (const auto* property : {"pageCornerArrow", "unitPageBack", "pushOpensWindow", "pushPicksItem"})
                if (bool(push->getProperties().getWithDefault(property, false)))
                    control->getProperties().set(property, true);
            if (bool(control->getProperties().getWithDefault("pushPicksItem", false)))
                control->setSelectionHighlighted(push->isSelectionHighlighted());
            if (bool(push->getProperties().getWithDefault("plainActionRows", false)))
            {
                control->getProperties().set("plainActionRows", true);
                control->setNameAction([this] { if (isDockOnly()) setDockOnly(false); showUnitPage(UnitPage::routing); });
            }
            if (push == historyControl.get())
            {
                control->getProperties().set("pushActionLabel", "UNDO");
                control->mirrorBottomActions(*push);
                control->setInteractionEnabled(push->isInteractionEnabled());
            }
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            control->onTrigger = [safe]
            {
                if (auto* original = dynamic_cast<PushControl*>(safe.getComponent()))
                    if (original->onTrigger) original->onTrigger();
            };
            control->setBottomIndicatorsVisible(false, false);
            copy = std::move(control);
        }
        else if (auto* text = dynamic_cast<TextControl*>(source))
        {
            auto control = std::make_unique<TextControl>(text->getTitleText(), text->getValue(), text->isEditable());
            control->setBottomIndicatorsVisible(text->isBottomIndicatorVisible(0), text->isBottomIndicatorVisible(1));
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            control->onValueChanged = [safe](const juce::String& entered)
            {
                if (auto* original = dynamic_cast<TextControl*>(safe.getComponent()))
                    return original->setValue(entered, true);
                return false;
            };
            copy = std::move(control);
        }
        else if (auto* readout = dynamic_cast<SquareTextLabel*>(source))
        {
            auto control = std::make_unique<SquareTextLabel>();
            control->setText(readout->getText(), juce::dontSendNotification);
            control->setFont(readout->getFont());
            control->setJustificationType(readout->getJustificationType());
            control->setColour(juce::Label::outlineColourId, readout->findColour(juce::Label::outlineColourId));
            control->setColour(juce::Label::backgroundColourId, readout->findColour(juce::Label::backgroundColourId));
            if (readout->getStatusTitle().isNotEmpty())
                control->setStatusTitle(readout->getStatusTitle());
            else if (bool(readout->getProperties().getWithDefault("multilineStatusText", false)))
                control->getProperties().set("multilineStatusText", true);
            copy = std::move(control);
        }
        else if (auto* button = dynamic_cast<BoxTextButton*>(source); button != nullptr
            && bool(button->getProperties().getWithDefault("informationalReadout", false)))
        {
            auto control = std::make_unique<BoxTextButton>();
            control->setButtonText(button->getButtonText());
            control->getProperties().set("informationalReadout", true);
            for (const auto* property : {"threeLineStatusText", "rowReadout", "rowReadoutBottomValue"})
                if (bool(button->getProperties().getWithDefault(property, false)))
                    control->getProperties().set(property, true);
            control->setClickOnRelease(BoxTextButton::ClickOnRelease::none);
            control->setInteractionOutlineEnabled(false);
            control->mirrorReadoutIndicators(*button);
            copy = std::move(control);
        }
        else if (auto* sourceButton = dynamic_cast<BoxTextButton*>(source))
        {
            auto control = std::make_unique<PushControl>(sourceButton->getButtonText(), false);
            for (const auto* property : {"pageCornerArrow", "pushOpensWindow", "pushPicksItem"})
                if (bool(sourceButton->getProperties().getWithDefault(property, false)))
                    control->getProperties().set(property, true);
            if (bool(sourceButton->getProperties().getWithDefault("routingPinnedTile", false)))
                control->getProperties().set("pushPicksItem", true);
            if (bool(control->getProperties().getWithDefault("pushPicksItem", false)))
                control->setSelectionHighlighted(sourceButton->hasActiveHighlight());
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            control->onTrigger = [safe]
            {
                if (auto* original = dynamic_cast<BoxTextButton*>(safe.getComponent()))
                    original->triggerClick();
            };
            control->setBottomIndicatorsVisible(false, false);
            copy = std::move(control);
        }
        }
        if (copy == nullptr) continue;
        // A combined UNIT tile keeps its independently editable footer in DOCK.
        if (auto* mirror = dynamic_cast<ParameterField*>(copy.get()))
        {
            if (auto* bypass = dynamic_cast<ParameterControl*>(mirror);
                bypass != nullptr && bypass->getParameterId() == AvaAudioProcessor::paramGlobalBypassId)
            {
                auto compensation = std::make_unique<ParameterControl>(*bypass->getBoundState(),
                    AvaAudioProcessor::paramBypassCompensationId, "COMPENS", 2);
                compensation->setRangeIndicatorsVisible(false);
                mirror->getProperties().set("sharedValueTitle", true);
                mirror->getProperties().set("footerValue", true);
                mirror->setBottomValue(std::move(compensation));
            }
            else if (auto* sync = dynamic_cast<ChoiceControl*>(mirror);
                     sync != nullptr && sync->getParameterId() == AvaAudioProcessor::paramSyncTypeId)
            {
                auto bpm = std::make_unique<ParameterControl>(*sync->getBoundState(),
                    AvaAudioProcessor::paramBpmId, "BPM", 2);
                bpm->setRangeIndicatorsVisible(false);
                bpm->setInteractionEnabled(sync->getSelectedChoiceIndex() == 1);
                mirror->getProperties().set("sharedValueTitle", true);
                mirror->getProperties().set("footerValue", true);
                mirror->setBottomValue(std::move(bpm));
            }
            else if (auto* original = dynamic_cast<ParameterField*>(source);
                     original != nullptr && original->getBottomValue() != nullptr)
            {
                auto* footer = original->getBottomValue();
                std::unique_ptr<ParameterField> footerCopy;
                if (auto* choice = dynamic_cast<LocalChoiceControl*>(footer))
                {
                    auto control = std::make_unique<LocalChoiceControl>(choice->getTitleText(),
                        choice->getChoiceItems(), choice->getSelectedChoiceIndex());
                    control->onValueChanged = [safe = juce::Component::SafePointer<LocalChoiceControl>(choice), proxy = control.get()]
                    {
                        if (safe != nullptr) safe->setSelectedChoiceIndex(proxy->getSelectedChoiceIndex(), true);
                    };
                    footerCopy = std::move(control);
                }
                else if (auto* text = dynamic_cast<TextControl*>(footer))
                {
                    auto control = std::make_unique<TextControl>(text->getTitleText(), text->getValue(), text->isEditable());
                    control->onValueChanged = [safe = juce::Component::SafePointer<TextControl>(text)](const juce::String& entered)
                    { return safe != nullptr && safe->setValue(entered, true); };
                    footerCopy = std::move(control);
                }
                if (footerCopy != nullptr)
                {
                    for (const auto* property : {"sharedValueTitle", "footerValue", "valueDisplayPrefix"})
                        if (original->getProperties().contains(property))
                            mirror->getProperties().set(property, original->getProperties()[property]);
                    footerCopy->getProperties().set("valueDisplayPrefix", footer->getProperties()["valueDisplayPrefix"]);
                    footerCopy->setRangeIndicatorsVisible(footer->areRangeIndicatorsVisible());
                    mirror->setBottomValue(std::move(footerCopy));
                }
                if (auto* text = dynamic_cast<TextControl*>(original->getSecondBottomValue()))
                {
                    auto control = std::make_unique<TextControl>(text->getTitleText(), text->getValue(), text->isEditable());
                    control->onValueChanged = [safe = juce::Component::SafePointer<TextControl>(text)](const juce::String& entered)
                    { return safe != nullptr && safe->setValue(entered, true); };
                    mirror->setSecondBottomValue(std::move(control));
                }
            }
        }
        if (auto* numeric = dynamic_cast<ParameterControl*>(copy.get()))
            if (auto* state = numeric->getBoundState(); state != nullptr && state->state.hasType("chain_state")
                && ava::modules::nst_drop::isSeedParameter(numeric->getParameterId()))
                ava::modules::nst_drop::configureSeed(*numeric, *state);
        if (anaHandle != nullptr)
        {
            using Ana = ava::modules::ana_module::Processor;
            // The ANA APVTS now owns semantic actions. These callbacks only
            // forward view-specific refresh work when the source is available.
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            if (auto* numeric = dynamic_cast<ParameterControl*>(copy.get()))
            {
                const auto paramId = numeric->getParameterId();
                if (paramId == Ana::scopOverallFullParameterId)
                    numeric->setBinaryToggleAction([ana = anaHandle]
                    {
                        ana->setScopFullSourceView(!ana->isScopFullSourceView());
                    });
                numeric->onValueChanged = [safe, ana = anaHandle, paramId]
                {
                    if (auto* original = dynamic_cast<ParameterControl*>(safe.getComponent()))
                        if (original->getBoundState() == &ana->getParameters()
                            && original->getParameterId() == paramId && original->onValueChanged)
                        { original->onValueChanged(); return; }
                };
            }
            if (auto* choice = dynamic_cast<ChoiceControl*>(copy.get()))
            {
                const auto paramId = choice->getParameterId();
                choice->onValueChanged = [safe, ana = anaHandle, paramId]
                {
                    if (auto* original = dynamic_cast<ChoiceControl*>(safe.getComponent()))
                        if (original->getBoundState() == &ana->getParameters()
                            && original->getParameterId() == paramId && original->onValueChanged)
                        { original->onValueChanged(); return; }
                };
                if (paramId == Ana::specFirstGraphTypeParameterId)
                    choice->setBottomActions({{"AOF", [ana = anaHandle] {
                        ana->setPlainParameter(Ana::specFirstGraphAofParameterId,
                            ana->isParameterEnabled(Ana::specFirstGraphAofParameterId) ? 0.0f : 1.0f);
                    }, [ana = anaHandle] { return ana->isParameterEnabled(Ana::specFirstGraphAofParameterId); }, -1, false, Ana::specFirstGraphAofParameterId}});
            }
        }
        if (source != nullptr)
        {
            const auto identity = source->getComponentID().isNotEmpty() ? source->getComponentID() : source->getName();
            if (identity.isNotEmpty()) copy->getProperties().set("controlHelpIdentity", identity);
            if (source->getProperties().contains("controlHelp"))
                copy->getProperties().set("controlHelp", source->getProperties()["controlHelp"]);
            if (auto* original = dynamic_cast<ChoiceField*>(source))
                if (auto* mirror = dynamic_cast<ChoiceField*>(copy.get()))
                    mirror->displayFormatter = [safe = juce::Component::SafePointer<ChoiceField>(original)]
                        (int index, const juce::String& label)
                    {
                        return safe != nullptr && safe->displayFormatter != nullptr
                            ? safe->displayFormatter(index, label) : label;
                    };
        }
        if (auto* mirror = dynamic_cast<ChoiceControl*>(copy.get());
            mirror != nullptr && mirror->getParameterId().endsWith("_sc-channel"))
            configureReaperSidechainControl(*mirror);
        if (auto* field = dynamic_cast<ChoiceControl*>(copy.get()); field != nullptr && field->getBoundState() != nullptr)
        {
            auto& state = *field->getBoundState();
            if (field->getParameterId() == AvaAudioProcessor::paramProcessingInputId)
            {
                const auto active = [&state](const char* parameterId) { auto* p = state.getParameter(parameterId); return p != nullptr && p->getValue() >= 0.5f; };
                const auto toggle = [&state, active](const char* parameterId) { if (auto* p = state.getParameter(parameterId)) { p->beginChangeGesture(); p->setValueNotifyingHost(active(parameterId) ? 0.0f : 1.0f); p->endChangeGesture(); } };
                field->setBottomActions({{"MUT", [toggle] { toggle(AvaAudioProcessor::paramOutputMuteId); }, [active] { return active(AvaAudioProcessor::paramOutputMuteId); }, -1, false, AvaAudioProcessor::paramOutputMuteId},
                    {"SOL", [toggle] { toggle(AvaAudioProcessor::paramSoloChannelId); }, [active] { return active(AvaAudioProcessor::paramSoloChannelId); }, -1, false, AvaAudioProcessor::paramSoloChannelId}});
            }
        }
        if (auto* field = dynamic_cast<LocalChoiceControl*>(copy.get()); field != nullptr
            && (field->getTitleText() == "MODE-S" || field->getTitleText() == "DOCK-S"))
            if (auto* original = dynamic_cast<ParameterField*>(source)) field->mirrorBottomActions(*original);
        std::unique_ptr<AccessoryButton> accessoryCopy;
        if (auto* mirror = dynamic_cast<ParameterField*>(copy.get()))
        {
            const auto* original = source != nullptr ? dockEmbeddedAccessory(*source) : nullptr;
            auto auxiliaryId = metadata.getProperty("auxiliaryId", {}).toString();
            auto auxiliaryTitle = metadata.getProperty("auxiliaryTitle", {}).toString();
            if (original != nullptr)
            {
                auxiliaryId = original->getParameterId();
                auxiliaryTitle = original->getButtonText();
            }
            if (auxiliaryId.isNotEmpty())
            {
                const auto auxiliaryState = original != nullptr && original->getBoundState() != nullptr
                    ? original->getBoundState()->state.getType().toString()
                    : metadata.getProperty("auxiliaryState", {}).toString();
                if (auto* state = dockParameterState(*instanceProcessor, metadata, auxiliaryId, auxiliaryState))
                    if (auto* parameter = state->getParameter(auxiliaryId))
                    {
                        if (state->state.hasType("dyn_state") && auxiliaryId.endsWith("_one-shot"))
                            auxiliaryTitle = "1";
                        if (state->state.hasType("dyn_state") && auxiliaryId.endsWith("_clip-qual"))
                            auxiliaryTitle = "QL";
                        if (state->state.hasType("chain_state") && auxiliaryId.endsWith("_varispeed.units"))
                            auxiliaryTitle = "RP";
                        accessoryCopy = std::make_unique<AccessoryButton>(auxiliaryTitle);
                        accessoryCopy->bindParameter(*state, auxiliaryId,
                            dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr);
                        // Unpin the mirror from its name row, not its accessory.
                        // Independently pin a named auxiliary parameter from its original button.
                        accessoryCopy->getProperties().set("independentDockSelection", false);
                        // Reuse the original action when available. This also
                        // preserves auxiliary behaviour such as GAIN's mute
                        // threshold and SOLO's manual selection path.
                        if (original != nullptr)
                        {
                            auto safe = juce::Component::SafePointer<AccessoryButton>(
                                const_cast<AccessoryButton*>(original));
                            const auto fallback = accessoryCopy->onClick;
                            accessoryCopy->onClick = [safe, fallback]
                            {
                                if (auto* sourceAccessory = safe.getComponent())
                                {
                                    if (sourceAccessory->onClick) sourceAccessory->onClick();
                                }
                                else if (fallback) fallback();
                            };
                        }
                        if (source != nullptr && bool(source->getProperties().getWithDefault("middleBandSolo", false)))
                        {
                            mirror->getProperties().set("middleBandSolo", true);
                            if (auto* band = dynamic_cast<PushControl*>(mirror))
                            {
                                band->getProperties().set("dockHostSlotTarget", ava::routing::parameterTargetId(instanceId, auxiliaryId));
                                band->bindParameterIndicators(state, auxiliaryId);
                            }
                        }
                        mirror->setBottomAccessory(accessoryCopy.get());
                    }
            }
        }
        if (auto* original = dynamic_cast<ParameterField*>(source))
            if (auto* mirror = dynamic_cast<ParameterField*>(copy.get()))
            {
                mirror->setRangeIndicatorsVisible(original->areRangeIndicatorsVisible());
                mirror->setBottomIndicatorsVisible(original->isBottomIndicatorVisible(0), original->isBottomIndicatorVisible(1));
                mirror->setBottomIndicatorSize(original->getBottomIndicatorSize());
                // Keep APVTS-backed actions independent of a source view's lifetime.
                const auto* choice = dynamic_cast<const ChoiceControl*>(mirror);
                const auto* numeric = dynamic_cast<const ParameterControl*>(mirror);
                const bool boundActions = (choice != nullptr
                    && (choice->getParameterId() == AvaAudioProcessor::paramProcessingInputId
                        || (anaHandle != nullptr && choice->getParameterId() == ava::modules::ana_module::Processor::specFirstGraphTypeParameterId)))
                    || (numeric != nullptr && ava::modules::nst_drop::isSeedParameter(numeric->getParameterId()));
                if (original->getBottomValue() == nullptr && !boundActions)
                    mirror->mirrorBottomActions(*original);
                for (const auto* property : {"middleBandSolo", "pushActionLabel"})
                    if (original->getProperties().contains(property))
                        mirror->getProperties().set(property, original->getProperties()[property]);
                mirror->resized();
            }
        // With SL restored in DOCK, resolve the same target as the source,
        // even if the active editor belongs to another routing instance.
        if (dynamic_cast<ParameterControl*>(copy.get()) != nullptr || dynamic_cast<ChoiceControl*>(copy.get()) != nullptr)
        {
            auto target = metadata.getProperty("id", {}).toString();
            const int uid = int(metadata.getProperty("uid", -1));
            const int band = int(metadata.getProperty("band", -1));
            if (anaHandle != nullptr && band >= 0)
                target = ava::ana_host_slot_targets::make(size_t(band), uid, target);
            else
            {
                if (target.startsWith("filter-") && band >= 0)
                    target = "band-" + juce::String(band + 1) + "_" + target;
                if (uid >= ava::module_stack::originalCount)
                    target = ava::module_copy_targets::make(uid, target);
            }
            if (target.isNotEmpty() && target != AvaAudioProcessor::paramGlobalBypassId)
                target = ava::routing::parameterTargetId(instanceId, target);
            copy->getProperties().set("dockHostSlotTarget", target);
        }
        if (source != nullptr && bool(source->getProperties().getWithDefault("readOnlyControl", false)))
            copy->getProperties().set("readOnlyControl", true);
        for (auto* child : copy->getChildren())
            if (auto* accessory = dynamic_cast<AccessoryButton*>(child))
                accessory->getProperties().set("independentDockSelection", false);
        copy->getProperties().set("quickAccessSelectionKey", prefix + id);
        quickAccessContent.addAndMakeVisible(*copy);
        quickAccessItems.push_back({ id, juce::Component::SafePointer<juce::Component>(source),
                                     std::move(instanceHandle), std::move(anaHandle), std::move(copy),
                                     std::move(accessoryCopy) });
    }
    layoutQuickAccessStrip();
    syncQuickAccessControls();
    repaint();
}

void AvaAudioProcessorEditor::syncQuickAccessControls()
{
    const auto& rootState = getRootWindowState();
    if (rootState.getProperty(
            shell_editor_ui::key("quick_access")).toString() != quickAccessOrderCache)
    {
        refreshQuickAccessControls();
        return;
    }
    if (quickAccessItems.empty()) return;
    const auto palette = module_colours::read(rootState);
    for (auto& item : quickAccessItems)
    {
        const auto metadata = juce::JSON::parse(rootState.getProperty(dockMetadataKey(item.key)).toString());
        const auto topology = ava::routing::readState(rootState);
        const bool unitWide = isUnitWideDockMetadata(metadata);
        const auto instanceId = unitWide ? topology.rootInstanceId
            : int(metadata.getProperty("instance", topology.rootInstanceId));
        if (instanceId != topology.rootInstanceId)
        {
            const auto currentHandle = audioProcessor.getRoutingOwner().getRoutingInstanceHandle(instanceId);
            if (currentHandle != item.instanceHandle)
            {
                quickAccessOrderCache.clear();
                refreshQuickAccessControls();
                return;
            }
        }
        auto* source = item.source.getComponent();
        auto* copy = item.control.get();
        auto* processor = item.instanceHandle != nullptr ? item.instanceHandle.get()
            : &audioProcessor.getRoutingOwner();
        if (item.anaHandle != nullptr && dockAnaProcessor(*processor, metadata) != item.anaHandle)
        {
            quickAccessOrderCache.clear();
            refreshQuickAccessControls();
            return;
        }
        if (auto* param = dynamic_cast<ParameterControl*>(copy))
        {
            if (dockParameterState(*processor, metadata) != param->getBoundState())
            {
                quickAccessOrderCache.clear();
                refreshQuickAccessControls();
                return;
            }
        }
        else if (auto* choice = dynamic_cast<ChoiceControl*>(copy))
        {
            if (dockParameterState(*processor, metadata) != choice->getBoundState())
            {
                quickAccessOrderCache.clear();
                refreshQuickAccessControls();
                return;
            }
        }
        if (copy == nullptr) continue;
        const auto module = dockModuleStatus(*processor, metadata);
        const auto sourceAccent = unitWide ? palette.groupAccent(module_colours::Group::unit)
            : source != nullptr ? ControlAppearance::inheritedRangeAccent(*source) : palette.groupAccent(module_colours::Group::instance);
        ControlAppearance::setGroupRangeAccent(*copy, module.type >= 0
            ? palette.accent(module.type, module.position) : sourceAccent);
        // OFF is a DSP bypass, not a removal from the dock. Both visible
        // source controls and controls of unopened routing instances use the
        // same per-band module stack state to disable their mirrored tile.
        // Use the normal control-interaction policy rather than disabling the
        // entire Component: an inactive tile still needs Ctrl+click to unpin it.
        const bool readout = metadata.getProperty("kind", {}).toString() == "readout";
        copy->setEnabled(readout || source == nullptr || source->isEnabled());
        if (readout)
        {
            const auto text = dockReadoutText(*processor, metadata);
            if (auto* label = dynamic_cast<SquareTextLabel*>(copy))
            {
                if (label->getText() != text) label->setText(text, juce::dontSendNotification);
                const auto id = metadata.getProperty("id", {}).toString();
                if (id == "unit-clippn") label->setStatusActivity(clipIndicatorShown);
                else if (id == "instance-clippn") label->setStatusActivity(processor->isInstanceClipActive(juce::Time::getMillisecondCounter()));
                else if (id == "unit-link-status")
                {
                    const auto traffic = InstanceLinkRegistry::instance().activity(processor->getRoutingOwner().getLinkSessionId());
                    const auto now = juce::Time::getMillisecondCounter();
                    constexpr uint32_t activityReleaseMs = 100;
                    label->setStatusActivity(traffic.receivedAt != 0 && now - traffic.receivedAt < activityReleaseMs,
                                             traffic.sentAt != 0 && now - traffic.sentAt < activityReleaseMs);
                }
            }
            else if (auto* button = dynamic_cast<BoxTextButton*>(copy))
            {
                if (button->getButtonText() != text) button->setButtonText(text);
                button->refreshBottomIndicatorStates();
            }
            continue;
        }
        const auto parameterAllowed = module.enabled && (item.anaHandle == nullptr
            || item.anaHandle->isControlParameterInteractionEnabled(metadata.getProperty("id", {}).toString()));
        if (auto* parameter = dynamic_cast<ParameterControl*>(copy))
        {
            bool allowed = parameterAllowed;
            if (parameter->getParameterId() == AvaAudioProcessor::paramBpmId)
                if (auto* state = parameter->getBoundState())
                    if (auto* syncType = state->getRawParameterValue(AvaAudioProcessor::paramSyncTypeId))
                        allowed = allowed && syncType->load() >= 0.5f;
            parameter->setInteractionEnabled(allowed);
            if (ava::modules::nst_drop::isSeedParameter(parameter->getParameterId()))
                ava::modules::nst_drop::refreshSeed(*parameter, allowed);
        }
        else if (auto* choice = dynamic_cast<ChoiceField*>(copy))
            choice->setInteractionEnabled(parameterAllowed);
        else if (!module.enabled)
            copy->setEnabled(false);
        if (item.accessory != nullptr)
        {
            const auto* original = source != nullptr ? dockEmbeddedAccessory(*source) : nullptr;
            item.accessory->setEnabled(module.enabled
                && (original == nullptr || original->isEnabled()));
        }
        if (auto* field = dynamic_cast<ChoiceControl*>(copy))
        {
            if (field->getParameterId() == AvaAudioProcessor::paramSyncTypeId)
                if (auto* bpm = dynamic_cast<ParameterControl*>(field->getBottomValue()))
                    bpm->setInteractionEnabled(parameterAllowed && field->getSelectedChoiceIndex() == 1);
            using Ana = ava::modules::ana_module::Processor;
            if (item.anaHandle != nullptr && field->getParameterId() == Ana::specFirstGraphTypeParameterId)
            {
                const auto forced = item.anaHandle->isOfflineMode()
                    && item.anaHandle->isParameterEnabled(Ana::specFirstGraphAofParameterId);
                field->setChoiceEnabled(1, !forced);
                if (forced != bool(field->getProperties().getWithDefault("anaAofForced", false)))
                {
                    field->getProperties().set("anaAofForced", forced);
                    if (forced) field->setOverrideText("AVG");
                    else field->clearOverrideText();
                }
            }
            for (auto* child : field->getChildren())
                if (auto* button = dynamic_cast<InternalControlButton*>(child); button != nullptr && button->readActive)
                {
                    const auto active = button->readActive();
                    if (button->getToggleState() != active) button->setActive(active);
                }
        }
        // An unopened routing instance has no source component. Its parameter
        // mirror nevertheless stays live via the owning APVTS attachment.
        if (source == nullptr || !matchesDockSourceOwner(source, metadata,
                audioProcessor.getRoutingOwner(), routingInstanceId)) continue;
        const auto base = source->getProperties().getWithDefault("textButtonBaseColour", juce::int64(0xffbbbbbb));
        if (copy->getProperties()["textButtonBaseColour"] != base)
        {
            copy->getProperties().set("textButtonBaseColour", base);
            copy->repaint();
        }
        if (auto* original = dynamic_cast<SquareTextLabel*>(source))
            if (auto* mirror = dynamic_cast<SquareTextLabel*>(copy))
                if (mirror->getText() != original->getText())
                    mirror->setText(original->getText(), juce::dontSendNotification);
        if (auto* original = dynamic_cast<BoxTextButton*>(source))
        {
            if (auto* mirror = dynamic_cast<BoxTextButton*>(copy))
            {
                if (mirror->getButtonText() != original->getButtonText()) mirror->setButtonText(original->getButtonText());
                mirror->refreshBottomIndicatorStates();
            }
            else if (auto* pushMirror = dynamic_cast<PushControl*>(copy))
            {
                pushMirror->setTitleText(original->getButtonText());
                if (bool(pushMirror->getProperties().getWithDefault("pushPicksItem", false)))
                    pushMirror->setSelectionHighlighted(original->hasActiveHighlight());
            }
        }
        if (auto* original = dynamic_cast<ParameterControl*>(source))
            if (auto* mirror = dynamic_cast<ParameterControl*>(copy))
            {
                const bool allowed = parameterAllowed && original->isInteractionEnabled();
                mirror->setInteractionEnabled(allowed);
                if (ava::modules::nst_drop::isSeedParameter(mirror->getParameterId()))
                    ava::modules::nst_drop::refreshSeed(*mirror, allowed);
                mirror->setTitleText(original->getTitleText());
                mirror->setValuePresentation(original->getValuePresentation());
            }
        if (auto* original = dynamic_cast<ChoiceControl*>(source))
            if (auto* mirror = dynamic_cast<ChoiceControl*>(copy))
            {
                mirror->setInteractionEnabled(parameterAllowed && original->isInteractionEnabled());
                mirror->setTitleText(original->getTitleText());
                mirror->setChoices(original->getChoiceItems());
            }
        if (auto* original = dynamic_cast<ParameterField*>(source))
            if (auto* mirror = dynamic_cast<ParameterField*>(copy))
            {
                auto* originalFooter = original->getBottomValue();
                auto* mirrorFooter = mirror->getBottomValue();
                if (auto* choice = dynamic_cast<LocalChoiceControl*>(originalFooter))
                    if (auto* proxy = dynamic_cast<LocalChoiceControl*>(mirrorFooter))
                    {
                        if (proxy->getChoiceItems() != choice->getChoiceItems()) proxy->setChoices(choice->getChoiceItems());
                        if (proxy->getSelectedChoiceIndex() != choice->getSelectedChoiceIndex())
                            proxy->setSelectedChoiceIndex(choice->getSelectedChoiceIndex(), false);
                    }
                if (auto* text = dynamic_cast<TextControl*>(originalFooter))
                    if (auto* proxy = dynamic_cast<TextControl*>(mirrorFooter))
                        if (proxy->getValue() != text->getValue()) proxy->setValue(text->getValue());
                if (auto* text = dynamic_cast<TextControl*>(original->getSecondBottomValue()))
                    if (auto* proxy = dynamic_cast<TextControl*>(mirror->getSecondBottomValue()))
                        if (proxy->getValue() != text->getValue()) proxy->setValue(text->getValue());
            }
        if (auto* original = dynamic_cast<LocalChoiceControl*>(source))
            if (auto* mirror = dynamic_cast<LocalChoiceControl*>(copy))
            {
                if (original == abControl.get()) refreshABCompareCopyAction(*mirror);
                if (original->getTitleText() == "MODE-S" || original->getTitleText() == "DOCK-S")
                    mirror->mirrorBottomActions(*original);
                if (original->getTitleText() == "OSC" && oscPanel != nullptr) oscPanel->refreshStatusRow(*mirror);
                if (original == unitNumberControl.get())
                    for (auto* child : mirror->getChildren())
                        if (auto* button = dynamic_cast<InternalControlButton*>(child); button != nullptr && button->readActive)
                        {
                            const auto active = button->readActive();
                            if (button->getToggleState() != active) button->setActive(active);
                        }
                if (mirror->getChoiceItems() != original->getChoiceItems())
                    mirror->setChoices(original->getChoiceItems());
                mirror->setInteractionEnabled(module.enabled && original->isInteractionEnabled());
                if (mirror->getSelectedChoiceIndex() != original->getSelectedChoiceIndex())
                    mirror->setSelectedChoiceIndex(original->getSelectedChoiceIndex(), false);
                mirror->setTitleText(original->getTitleText());
            }
        if (auto* original = dynamic_cast<PushControl*>(source))
            if (auto* mirror = dynamic_cast<PushControl*>(copy))
            {
                mirror->setInteractionEnabled(module.enabled && original->isInteractionEnabled());
                mirror->setTitleText(original->getTitleText());
                if (original == historyControl.get()) mirror->mirrorBottomActions(*original);
                if (bool(mirror->getProperties().getWithDefault("pushPicksItem", false)))
                    mirror->setSelectionHighlighted(original->isSelectionHighlighted());
                if (mirror->getRestingState() != original->getRestingState())
                    mirror->setRestingState(original->getRestingState());
            }
        if (auto* original = dynamic_cast<TextControl*>(source))
            if (auto* mirror = dynamic_cast<TextControl*>(copy))
            {
                mirror->setTitleText(original->getTitleText());
                if (mirror->getValue() != original->getValue()) mirror->setValue(original->getValue());
            }
    }
}

void AvaAudioProcessorEditor::dragDockControl(const juce::MouseEvent& event, int phase)
{
    const auto count = int(quickAccessItems.size());
    const auto side = getSquareControlSize(*this);
    const auto step = side + getUiGap(*this);
    const bool vertical = isDockOnly() && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto x = juce::roundToInt(vertical ? event.position.y : event.position.x);
    const auto hoveredIndex = [&]
    {
        if (!dockSortOverlay.getLocalBounds().contains(event.getPosition())) return -1;
        const auto contentX = x + (vertical ? quickAccessViewport.getViewPositionY() : quickAccessViewport.getViewPositionX());
        return contentX >= 0 && contentX % step < side
            && juce::isPositiveAndBelow(contentX / step, count) ? contentX / step : -1;
    };
    const auto updateHover = [&](int hovered)
    {
        for (int index = 0; index < count; ++index)
        {
            auto& control = *quickAccessItems[size_t(index)].control;
            const bool active = index == hovered;
            if (bool(control.getProperties().getWithDefault("arrangementHover", false)) == active) continue;
            control.getProperties().set("arrangementHover", active);
            control.repaint();
        }
    };
    if (phase == 3 || phase == 4)
    {
        updateHover(phase == 3 ? hoveredIndex() : -1);
        return;
    }
    if (phase == 0)
    {
        dockDragSource = hoveredIndex();
        dockDropTarget = dockDragSource;
        updateHover(-1);
    }
    if (!juce::isPositiveAndBelow(dockDragSource, count)) return;
    if (phase == 1)
    {
        auto scroll = vertical ? quickAccessViewport.getViewPositionY() : quickAccessViewport.getViewPositionX();
        if (x < uiGap) scroll -= uiGap;
        else if (x >= (vertical ? dockSortOverlay.getHeight() : dockSortOverlay.getWidth()) - uiGap) scroll += uiGap;
        if (vertical) quickAccessViewport.setViewPosition(0, juce::jlimit(0, juce::jmax(0, quickAccessContent.getHeight() - quickAccessViewport.getHeight()), scroll));
        else quickAccessViewport.setViewPosition(juce::jlimit(0, juce::jmax(0, quickAccessContent.getWidth() - quickAccessViewport.getWidth()), scroll), 0);
        dockDropTarget = juce::jlimit(0, count - 1, (x + (vertical ? quickAccessViewport.getViewPositionY() : quickAccessViewport.getViewPositionX())) / step);
        if (dockDragSource < dockDropTarget)
            std::rotate(quickAccessItems.begin() + dockDragSource,
                quickAccessItems.begin() + dockDragSource + 1, quickAccessItems.begin() + dockDropTarget + 1);
        else if (dockDragSource > dockDropTarget)
            std::rotate(quickAccessItems.begin() + dockDropTarget,
                quickAccessItems.begin() + dockDragSource, quickAccessItems.begin() + dockDragSource + 1);
        dockDragSource = dockDropTarget;
        layoutQuickAccessStrip();
    }
    for (int index = 0; index < count; ++index)
    {
        auto& control = *quickAccessItems[size_t(index)].control;
        control.getProperties().set("arrangementDragging", phase != 2 && index == dockDragSource);
        control.repaint();
    }
    if (phase != 2) return;
    dockDragSource = dockDropTarget = -1;
    updateHover(hoveredIndex());
    juce::StringArray shown;
    for (const auto& item : quickAccessItems) shown.add(item.key);
    auto& dockState = audioProcessor.getRoutingOwner().getValueTreeState().state;
    const auto saved = dockState.getProperty(shell_editor_ui::key("quick_access")).toString();
    auto ordered = juce::StringArray::fromTokens(saved, "|", "");
    int next = 0;
    for (int index = 0; index < ordered.size(); ++index)
        if (shown.contains(ordered[index])) ordered.set(index, shown[next++]);
    const auto reordered = ordered.joinIntoString("|");
    if (reordered == saved) return;
    dockState.setProperty(shell_editor_ui::key("quick_access"), reordered, nullptr);
    refreshQuickAccessControls();
}

void AvaAudioProcessorEditor::applyDockWindowSize(const int width, const int height)
{
    const juce::ScopedValueSetter<bool> guard(updatingEditorResizeLimits, true);
    if (auto* frame = dynamic_cast<DockWindowResizer*>(getParentComponent()))
    {
        frame->resizeDockContent(width, height);
        return;
    }
    setResizeLimits(juce::jmin(getWidth(), width), juce::jmin(getHeight(), height),
                    juce::jmax(getWidth(), width), juce::jmax(getHeight(), height));
    setSize(width, height);
    setResizeLimits(width, getMinimumEditorHeight(), width, getMaximumEditorHeight());
}

void AvaAudioProcessorEditor::setExpandedWindowRows(int rows)
{
    auto* root = this;
    while (auto* parent = root->findParentComponentOfClass<AvaAudioProcessorEditor>()) root = parent;
    // UNIT pages belonging to a nested INSTANCE use the routing owner's window.
    if (root == this && routingInstanceId != 0)
        if (auto* owner = getUnitView()) root = owner;

    rows = juce::jlimit(minEditorRows, maxEditorRows, rows);
    const auto chosenHeight = expandedHeightForRows(rows);
    auto& windowState = root->getWindowGeometryState();
    windowState.setProperty(shell_editor_ui::key("editor_rows"), rows, nullptr);
    if (!root->isDockOnly())
    {
        if (root->getHeight() != chosenHeight)
            root->applyDockWindowSize(getEditorWidth(*root), chosenHeight);
    }
    // The legacy pixel dimensions remain available for host state serialization;
    // the independent row count is the authoritative expanded height.
    const auto expandedWidth = getExpandedEditorWidth(shell_editor_ui::editorColumns(windowState));
    root->audioProcessor.setLastEditorSize(expandedWidth, chosenHeight);
    windowState.setProperty(AvaAudioProcessor::editorWidthStateKey, expandedWidth, nullptr);
    windowState.setProperty(AvaAudioProcessor::editorHeightStateKey, chosenHeight, nullptr);
    root->storeEditorStateToValueTree();
}

void AvaAudioProcessorEditor::setDockOnly(bool dockOnly)
{
    auto* root = this;
    while (auto* parent = root->findParentComponentOfClass<AvaAudioProcessorEditor>()) root = parent;
    if (dockOnly && bool(root->getWindowGeometryState().getProperty(shell_editor_ui::key("dock_hidden"), false))) return;
    if (root->isDockOnly() == dockOnly) return;

    // Compact DOCK has its own dimensions; never infer the expanded row count
    // from its size. Reopen using the saved WINDOW HEIGHT selection.
    if (dockOnly) root->storeEditorStateToValueTree();
    const auto expandedHeight = expandedHeightForRows(
        shell_editor_ui::editorRows(root->getWindowGeometryState()));

    dismissTextPrompt();
    if (root != this) root->dismissTextPrompt();
    {
        const juce::ScopedValueSetter<bool> saveGuard(root->suppressEditorSizeStateSave, true);
        root->getWindowGeometryState().setProperty(shell_editor_ui::key("dock_only"), dockOnly, nullptr);
        const auto targetWidth = getEditorWidth(*root);
        const auto targetHeight = dockOnly ? root->getMinimumEditorHeight() : expandedHeight;
        root->applyDockWindowSize(targetWidth, targetHeight);
        root->updateSectionStates();
        if (root->getVisibleEditor() != root) root->getVisibleEditor()->updateSectionStates();
        root->resized();
    }
    root->storeEditorStateToValueTree();
}
