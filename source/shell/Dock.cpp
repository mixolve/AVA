#include "ViewportScrollControl.h"
#include "Editor.h"
#include "ParameterLinkResolve.h"
#include "InstanceLink.h"
#include "AnaHostSlotTargets.h"
#include "ValueEditor.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "EditorSetup.h"
#include "ChoiceControl.h"
#include "EditorPreferences.h"
#include "FilterOrderState.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/shared/BlockParameters.h"
#include "../crossover/ParameterIds.h"
#include "../crossover/ModuleBindings.h"
#include "../crossover/Editor.h"
#include "../modules/dyn/Processor.h"
#include "../modules/ana/Processor.h"
#include "../modules/ana/View.h"
#include "../routing/Panel.h"
#include "ParameterControl.h"
#include "TextControl.h"
#include "OscPanel.h"
#include "ToggleGridControl.h"
#include "../modules/nst/DropPanel.h"
#include "../crossover/UiSupport.h"
#include <map>
#include <set>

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
// Every name inside a composite module tile stands for the whole tile. Its
// independently pinnable accessory buttons keep their own identity.
const juce::Component& dockTileSource(const juce::Component& source)
{
    if (!bool(source.getProperties().getWithDefault("independentDockSelection", false)))
        for (auto* part = &source; part != nullptr; part = part->getParentComponent())
            if (part->getProperties().contains("customTile")) return *part;
    return source;
}

// The whole field a pinned part belongs to, unless the part is pinned on its own.
const juce::Component* dockSourceField(const juce::Component& component)
{
    const auto* source = &dockTileSource(component);
    if (source == &component
        && !bool(component.getProperties().getWithDefault("independentDockSelection", false)))
        if (const auto* field = component.findParentComponentOfClass<ParameterField>()) return field;
    return source;
}

// The SNAPS page can be open in the editor of another INSTANCE than its module's.
int dockInstanceOf(const juce::Component& control, int editorInstance, int rootInstance)
{
    for (auto* part = &control; part != nullptr; part = part->getParentComponent())
        if (part->getProperties().contains("dockInstance"))
        {
            const auto instance = int(part->getProperties()["dockInstance"]);
            return instance == rootInstance ? 0 : instance;
        }
    return editorInstance;
}

// The bands of an INSTANCE: BCHOOSE picks one, BSOLOS plays the chosen ones.
std::unique_ptr<juce::Component> makeDockBandGrid(AvaAudioProcessor& processor, const juce::String& id, juce::Component* source)
{
    const bool solo = id == "bands.solo";
    auto grid = std::make_unique<ToggleGridControl>(solo ? "BSOLOS" : "BCHOOSE",
        solo ? "Plays only the chosen frequency bands" : "Chooses which frequency band the modules below belong to", 3);
    const auto safe = juce::Component::SafePointer<ToggleGridControl>(dynamic_cast<ToggleGridControl*>(source));
    auto& state = processor.getValueTreeState();
    for (size_t range = 0; range < ava::crossover::Splitter::numRanges; ++range)
    {
        auto button = std::make_unique<AccessoryButton>(juce::String(int(range + 1)));
        std::function<void()> fallback;
        if (solo)
        {
            button->bindParameter(state, AvaAudioProcessor::getCrossoverSoloParameterId(range));
            fallback = button->onClick;
            button->getProperties().set("independentDockSelection", false);
        }
        else
        {
            button->getProperties().set("disableDockSelection", true);
            button->activeProvider = [&processor, range] { return processor.getSelectedCrossoverRange() == range; };
            fallback = [&processor, range] { processor.setSelectedCrossoverRange(range); };
        }
        // The open page knows more than the parameter: the auto solo and the picture of the bands.
        button->onClick = [safe, range, fallback]
        {
            if (safe != nullptr) { if (const auto& click = safe->getButtons()[range]->onClick) click(); }
            else if (fallback) fallback();
        };
        grid->add(std::move(button));
    }
    return grid;
}

void syncDockBandGrid(AvaAudioProcessor& processor, ToggleGridControl& grid, const juce::Component* source)
{
    const auto* original = dynamic_cast<const ToggleGridControl*>(source);
    const auto count = size_t(juce::roundToInt(crossover_ui::readRawParameter(processor.getValueTreeState(),
        AvaAudioProcessor::paramCrossoverActiveSplitCountId, 0.0f))) + 1;
    for (size_t range = 0; range < grid.getButtons().size(); ++range)
    {
        auto& button = *grid.getButtons()[range];
        button.setEnabled(original != nullptr ? original->getButtons()[range]->isEnabled()
                                              : count > 1 && range < count);
        button.repaint();
    }
}

// The menu value of a tile, so DOCK can rebuild it without its page.
juce::var dockValueMetadata(const ParameterField* field)
{
    if (field == nullptr) return {};
    auto* data = new juce::DynamicObject();
    const juce::var result(data);
    const juce::AudioProcessorValueTreeState* state = nullptr;
    if (const auto* value = dynamic_cast<const ParameterControl*>(field))
    {
        state = value->getBoundState();
        data->setProperty("id", value->getParameterId());
        data->setProperty("decimals", value->getEditorDecimals());
    }
    else if (const auto* list = dynamic_cast<const ChoiceControl*>(field))
    {
        state = list->getBoundState();
        data->setProperty("id", list->getParameterId());
    }
    else if (const auto* pair = dynamic_cast<const LocalChoiceControl*>(field);
             pair != nullptr && pair->getProperties().contains("switchParameter"))
    {
        // It belongs to the control that shows it, and has the same state.
        data->setProperty("id", pair->getProperties()["switchParameter"]);
        data->setProperty("switch", pair->getChoiceItems().joinIntoString("|"));
    }
    else return {};
    data->setProperty("title", field->getTitleText());
    if (state != nullptr) data->setProperty("state", state->state.getType().toString());
    data->setProperty("prefix", field->getProperties()["valueDisplayPrefix"]);
    return result;
}

// The menu value of a DOCK tile, bound to the same parameter as the original.
std::unique_ptr<ParameterField> makeDockMenuValue(juce::AudioProcessorValueTreeState& state, const juce::var& saved)
{
    const auto id = saved["id"].toString(), title = saved["title"].toString();
    const auto pair = juce::StringArray::fromTokens(saved["switch"].toString(), "|", "");
    std::unique_ptr<ParameterField> value;
    if (pair.size() == 2) value = makeSwitchList(*state.getParameter(id), title, pair);
    else if (dynamic_cast<juce::AudioParameterChoice*>(state.getParameter(id)) != nullptr)
        value = std::make_unique<ChoiceControl>(state, id, title);
    else value = std::make_unique<ParameterControl>(state, id, title, int(saved.getProperty("decimals", 2)));
    value->getProperties().set("valueDisplayPrefix", saved["prefix"]);
    return value;
}

const AccessoryButton* dockEmbeddedAccessory(const juce::Component& source)
{
    const auto* field = dynamic_cast<const ParameterField*>(&source);
    return field != nullptr ? field->getAccessory() : nullptr;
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
    if (source.getProperties().contains("customTile"))
    {
        data->setProperty("kind", "custom");
        data->setProperty("id", source.getProperties()["customTile"]);
        data->setProperty("band", source.getProperties()["customBand"]);
        return juce::var(data);
    }
    if (source.getProperties().contains("anaTile"))
    {
        data->setProperty("kind", "anaTile");
        data->setProperty("id", source.getComponentID());
        data->setProperty("state", "ANA_PARAMETERS");
        return juce::var(data);
    }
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
        data->setProperty("bypassVisible", field->isBypassIndicatorVisible());
        data->setProperty("menu", dockValueMetadata(field->getMenuValue()));
        data->setProperty("prefix", field->getProperties()["valueDisplayPrefix"]);
        data->setProperty("actions", field->describeParameterActions());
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

// False when the snapshot of an ANA tile is gone.
bool dockAnaTileExists(AvaAudioProcessor& processor, const juce::var& metadata)
{
    if (metadata.getProperty("kind", {}).toString() != "anaTile") return true;
    const auto ana = dockAnaProcessor(processor, metadata);
    return ana != nullptr && processor.getAnaWindowSession(size_t(int(metadata.getProperty("band", -1))),
        int(metadata.getProperty("uid", -1)), ana)->hasTile(metadata.getProperty("id", {}).toString());
}

BlockChainProcessor* dockReadoutChain(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto uid = int(metadata.getProperty("uid", -1));
    const auto band = int(metadata.getProperty("band", -1));
    if (!juce::isPositiveAndBelow(band, int(ava::crossover::Splitter::numRanges))) return nullptr;
    if (uid != -1)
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
    if (id == "unit-link-status") return "RCV\nSNT";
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
            const auto flip = crossover_ui::readRawParameter(*state, flipId, 0.0f) >= 0.5f;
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
            control->setStatusTitle("INFO");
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
            if (id == "unit-link-status") control->getProperties().set("splitValueRow", true);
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
    if (id != "dcl-repaired-count") return {};
    auto control = std::make_unique<BoxTextButton>();
    control->setButtonText(dockReadoutText(processor, metadata));
    control->getProperties().set("informationalReadout", true);
    control->setClickOnRelease(BoxTextButton::ClickOnRelease::none);
    control->setInteractionOutlineEnabled(false);
    control->setComponentID(id);
    control->getProperties().set("rowReadout", true);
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
    return control;
}

struct DockModuleStatus
{
    bool enabled = true;
    int type = -1;
    size_t position = 0;
};

DockModuleStatus dockModuleStatus(AvaAudioProcessor& processor, const juce::var& metadata)
{
    const auto uid = int(metadata.getProperty("uid", -1));
    if (uid == -1) return {}; // UNIT control, not a module in the signal path.
    const auto band = int(metadata.getProperty("band", -1));
    if (band < 0) return {false};
    const auto slots = processor.getModuleStackForRange(size_t(band));
    const auto* slot = ava::module_stack::find(slots, uid);
    if (slot == nullptr) return {false};
    const bool enabled = slot->enabled;
    const auto at = std::find_if(slots.begin(), slots.end(), [uid](const auto& item) { return item.uid == uid; });
    const auto position = std::count_if(slots.begin(), at, [](const auto& item) { return item.shown; });
    return {enabled, slot->type, size_t(position)};
}



}

// PLINK: groups of parameters that move together. A change the user makes to one
// member is added, in the parameter's own units, to every other member.
struct AvaAudioProcessorEditor::ParameterLinks final : juce::MouseListener
{
    static constexpr int groupCount = AvaAudioProcessor::linkGroupCount;
    struct Tracked { float value = 0.0f; double target = 0.0; };

    std::array<std::unique_ptr<ParameterControl>, groupCount> cells;
    int dragged = -1;
    std::set<juce::String> activeMembers;
    std::set<juce::String> invertedMembers;
    std::map<juce::String, Tracked> tracked;
    juce::String raw;
    juce::var data;
    juce::uint32 lastInput = 0;

    void touch() { lastInput = juce::jmax(juce::uint32(1), juce::Time::getMillisecondCounter()); }
    void mouseDown(const juce::MouseEvent&) override { touch(); }
    void mouseDrag(const juce::MouseEvent&) override { touch(); }
    void mouseUp(const juce::MouseEvent&) override { touch(); }
    void mouseDoubleClick(const juce::MouseEvent&) override { touch(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override { touch(); }

    static juce::DynamicObject* object(const juce::var& value) { return value.getDynamicObject(); }
    juce::Array<juce::var>& groups() { return *data.getProperty("groups", {}).getArray(); }
    juce::Array<juce::var>& members(int group) { return *groups().getReference(group).getProperty("members", {}).getArray(); }
    int count() const { return data.getProperty("groups", {}).size(); }
    int active() const { return juce::jlimit(0, juce::jmax(0, count() - 1), int(data.getProperty("active", 0))); }
    juce::String freeName()
    {
        for (int number = 1; number < 100; ++number)
        {
            const auto candidate = juce::String(number).paddedLeft('0', 2);
            bool used = false;
            for (int group = 0; group < count(); ++group)
                used = used || groups().getReference(group).getProperty("name", {}).toString() == candidate;
            if (!used) return candidate;
        }
        return "00";
    }
    void addGroup()
    {
        auto* item = new juce::DynamicObject();
        item->setProperty("off", false);
        item->setProperty("name", freeName());
        item->setProperty("members", juce::Array<juce::var>());
        groups().add(juce::var(item));
        object(data)->setProperty("active", count() - 1);
    }

    // Rebuilds the model from the saved text when it changed.
    void load(const juce::String& saved)
    {
        if (!data.isVoid() && saved == raw) return;
        raw = saved;
        data = juce::JSON::parse(saved);
        bool valid = object(data) != nullptr && data.getProperty("groups", {}).isArray()
            && data.getProperty("groups", {}).size() <= groupCount;
        for (int group = 0; valid && group < count(); ++group)
            valid = data.getProperty("groups", {})[group].getProperty("members", {}).isArray();
        if (!valid)
        {
            juce::Array<juce::var> fresh;
            {
                auto* item = new juce::DynamicObject();
                item->setProperty("off", false);
                item->setProperty("members", juce::Array<juce::var>());
                fresh.add(juce::var(item));
            }
            auto* root = new juce::DynamicObject();
            root->setProperty("active", 0);
            root->setProperty("groups", fresh);
            data = juce::var(root);
        }
        for (int group = 0; group < count(); ++group)
        {
            auto* item = object(groups().getReference(group));
            const auto name = item->getProperty("name").toString();
            item->setProperty("name", name.isEmpty() ? juce::String(group + 1).paddedLeft('0', 2)
                                                              : name.substring(0, 7));
        }
        activeMembers.clear();
        invertedMembers.clear();
        if (count() > 0)
            for (const auto& member : members(active()))
            {
                const auto key = member.getProperty("key", {}).toString();
                activeMembers.insert(key);
                if (int(member.getProperty("dir", 1)) < 0) invertedMembers.insert(key);
            }
        tracked.clear();
    }

    void store(AvaAudioProcessor& owner)
    {
        const auto saved = juce::JSON::toString(data, true);
        owner.getValueTreeState().state.setProperty(shell_editor_ui::key("plink"), saved, nullptr);
        owner.notifyHostOfStateChange();
        data = juce::var();
        load(saved);
    }

    static juce::RangedAudioParameter* resolve(AvaAudioProcessor& owner, const juce::var& metadata,
                                              std::shared_ptr<AvaAudioProcessor>& handle)
    {
        return ava::links::resolve(owner, metadata, handle);
    }

    void update(AvaAudioProcessor& owner, bool userIsEditing)
    {
        const auto lastGroupMove = owner.lastLinkGroupMove.load(std::memory_order_relaxed);
        load(owner.getValueTreeState().state.getProperty(shell_editor_ui::key("plink")).toString());
        const auto mods = juce::ModifierKeys::getCurrentModifiers();
        for (int group = 0; group < count(); ++group)
        {
            if (bool(groups().getReference(group).getProperty("off", false))) continue;
            struct Live
            {
                juce::String id;
                juce::RangedAudioParameter* parameter;
                std::shared_ptr<AvaAudioProcessor> handle;
            };
            std::vector<Live> live;
            std::vector<size_t> changed;
            std::vector<double> sign;
            for (const auto& member : members(group))
            {
                Live item { juce::String(group) + ":" + member.getProperty("key", {}).toString(), nullptr, {} };
                item.parameter = resolve(owner, juce::JSON::parse(member.getProperty("meta", {}).toString()), item.handle);
                if (item.parameter == nullptr) { tracked.erase(item.id); continue; }
                const auto value = item.parameter->getValue();
                const auto found = tracked.find(item.id);
                if (found == tracked.end())
                    tracked[item.id] = { value, double(item.parameter->convertFrom0to1(value)) };
                else if (std::abs(found->second.value - value) > 1.0e-6f)
                    changed.push_back(live.size());
                live.push_back(std::move(item));
                sign.push_back(int(member.getProperty("dir", 1)) < 0 ? -1.0 : 1.0);
            }
            if (changed.empty()) continue;
            // Several members changing at once is a restore or a paste, not a turn of one knob.
            const bool movedByGroup = lastGroupMove != 0 && juce::Time::getMillisecondCounter() - lastGroupMove < 300;
            const bool propagate = userIsEditing && !movedByGroup && changed.size() == 1;
            const auto& source = live[changed.front()];
            auto& state = tracked[source.id];
            const auto value = source.parameter->getValue();
            const auto delta = double(source.parameter->convertFrom0to1(value))
                - double(source.parameter->convertFrom0to1(state.value));
            const bool reset = mods.isCtrlDown() && std::abs(value - source.parameter->getDefaultValue()) < 1.0e-6f;
            for (const auto index : changed)
            {
                auto* parameter = live[index].parameter;
                tracked[live[index].id] = { parameter->getValue(),
                    double(parameter->convertFrom0to1(parameter->getValue())) };
            }
            if (!propagate) continue;
            for (size_t index = 0; index < live.size(); ++index)
            {
                if (index == changed.front()) continue;
                auto* parameter = live[index].parameter;
                auto& other = tracked[live[index].id];
                // The target keeps the offset while the parameter sits at a limit.
                // Members with opposite directions move opposite ways.
                other.target += delta * sign[changed.front()] * sign[index];
                const auto& range = parameter->getNormalisableRange();
                const auto next = reset ? parameter->getDefaultValue()
                    : parameter->convertTo0to1(juce::jlimit(range.start, range.end, float(other.target)));
                if (reset) other.target = double(parameter->convertFrom0to1(next));
                if (std::abs(next - parameter->getValue()) > 1.0e-6f)
                {
                    parameter->beginChangeGesture();
                    parameter->setValueNotifyingHost(next);
                    parameter->endChangeGesture();
                }
                other.value = parameter->getValue();
            }
        }
    }
};

void DockStrip::paintOverChildren(juce::Graphics& graphics)
{
    // Dock indicators share the main renderer, but belong to the dock layer.
    // The scrolling page and the editor's popup clip cannot erase them.
    ValueBoxComponent::paintRangeIndicators(graphics, *this);
}

int AvaAudioProcessorEditor::dockEditorInstance(const juce::Component& control) const
{
    const auto* editor = control.findParentComponentOfClass<AvaAudioProcessorEditor>();
    return editor != nullptr ? editor->routingInstanceId : routingInstanceId;
}

int AvaAudioProcessorEditor::dockInstanceId(const juce::Component& control) const
{
    return dockInstanceOf(control, dockEditorInstance(control), audioProcessor.getRoutingOwner().getRoutingInstanceId());
}

juce::Identifier AvaAudioProcessorEditor::controlSelectionStateKey(const juce::Component& component) const
{
    const auto& source = dockTileSource(component);
    static const juce::Identifier disabledKey("disableDockSelection"), independentKey("independentDockSelection"),
        explicitSelectionKey("dockSelectionKey"), oscKey("oscParameterId");
    // A composite tile's own parts opt out; only its surroundings can veto it.
    const bool composite = source.getProperties().contains("customTile");
    for (auto* parent = composite ? source.getParentComponent() : &source; parent != nullptr; parent = parent->getParentComponent())
        if (bool(parent->getProperties().getWithDefault(disabledKey, false))) return {};
    const juce::Component* control = &source;
    if (!bool(source.getProperties().getWithDefault(independentKey, false)))
        if (const auto* field = source.findParentComponentOfClass<ParameterField>()) control = field;
    // A link works on one value, so a value embedded in a control keeps its own key.
    const auto* linkHost = getNavigationHost();
    const bool ownValue = linkHost->linkNavigation && linkHost->parameterLinks != nullptr;
    if (!ownValue && bool(control->getProperties().getWithDefault("embeddedValueRow", false)))
        if (const auto* parent = control->findParentComponentOfClass<ParameterField>()) control = parent;
    auto explicitKey = control->getProperties()[explicitSelectionKey].toString();
    // An ANA tile in DOCK is inside the view that has the key.
    if (explicitKey.isEmpty() && isAnaDockControl(*control))
        for (auto* parent = control->getParentComponent(); explicitKey.isEmpty() && parent != nullptr; parent = parent->getParentComponent())
            explicitKey = parent->getProperties()[explicitSelectionKey].toString();
    if (explicitKey.isNotEmpty()) return juce::Identifier(explicitKey);
    juce::String identity = control->getProperties()["dockIdentity"].toString();
    if (identity.isNotEmpty()) {}
    else if (const auto* parameter = dynamic_cast<const ParameterControl*>(control)) identity = parameter->getParameterId();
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
        || (module.uid != -1 && (composite
            || bool(control->getProperties().getWithDefault("informationalReadout", false)))))
        identity = "module-uid:" + juce::String(module.uid)
            + ":band:" + juce::String(module.band) + ":" + identity;
    // Routing instances have their own processors and repeat parameter IDs
    // and module-copy UIDs. Qualify the identity by the routing node first.
    if (const auto instance = dockInstanceId(*control); instance != 0 && !isUnitWideDockControl(*control))
        identity = "routing-instance:" + juce::String(instance) + ":" + identity;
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

bool AvaAudioProcessorEditor::isControlLinkMember(const juce::Component& component) const
{
    const auto* host = getNavigationHost();
    return host->linkNavigation && host->parameterLinks != nullptr && isControlManuallySelected(component);
}

bool AvaAudioProcessorEditor::isControlLinkInverted(const juce::Component& component) const
{
    const auto* host = getNavigationHost();
    if (!host->linkNavigation || host->parameterLinks == nullptr) return false;
    const auto key = controlSelectionStateKey(component);
    return key.isValid() && host->parameterLinks->invertedMembers.contains(
        key.toString().substring(shell_editor_ui::key("selected.").toString().length()));
}

bool AvaAudioProcessorEditor::isControlManuallySelected(const juce::Component& component) const
{
    const auto key = controlSelectionStateKey(component);
    // In PLK the highlight shows the members of the selected link group.
    if (auto* host = getNavigationHost(); host->linkNavigation && host->parameterLinks != nullptr)
        return key.isValid() && host->parameterLinks->activeMembers.contains(
            key.toString().substring(shell_editor_ui::key("selected.").toString().length()));
    return key.isValid() && bool(audioProcessor.getRoutingOwner().getValueTreeState().state.getProperty(key, false));
}

void AvaAudioProcessorEditor::toggleControlManualSelection(juce::Component& component)
{
    if (getNavigationHost()->linkNavigation)
    {
        toggleParameterLink(component);
        return;
    }
    const auto key = controlSelectionStateKey(component);
    if (!key.isValid()) return;
    auto& state = audioProcessor.getRoutingOwner().getValueTreeState().state;
    const auto selected = bool(state.getProperty(key, false));
    if (!selected && juce::StringArray::fromTokens(state.getProperty(shell_editor_ui::key("quick_access")).toString(), "|", "").size()
            >= shell_editor_ui::dockTileLimit) return;
    if (selected) state.removeProperty(key, nullptr);
    else
    {
        state.setProperty(key, true, nullptr);
        const auto* source = dockSourceField(component);
        if (bool(source->getProperties().getWithDefault("embeddedValueRow", false)))
            if (auto* parent = source->findParentComponentOfClass<ParameterField>()) source = parent;
        const auto topology = ava::routing::readState(state);
        const auto ownInstance = dockInstanceId(*source);
        const auto instanceId = isUnitWideDockControl(*source) || ownInstance == 0 ? topology.rootInstanceId : ownInstance;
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
            safe->refreshDockControls();
            if (auto* root = safe->getUnitView())
                if (root != safe.getComponent()) root->refreshDockControls();
        });
}

void AvaAudioProcessorEditor::syncDockScrollControl()
{
    if (dockScrollControl == nullptr) return;
    const bool vertical = isDockOnly()
        && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto& shown = activeDockViewport();
    viewport_scroll::sync(*dockScrollControl, shown,
        vertical ? viewport_scroll::Axis::vertical : viewport_scroll::Axis::horizontal,
        vertical ? viewport_scroll::Cells {tileHeightForRows(2) + uiGap, uiGap} : viewport_scroll::Cells {});
}

void AvaAudioProcessorEditor::layoutDockStrip()
{
    const auto gap = getUiGap(*this);
    const auto configuredCount = shell_editor_ui::dockControlCount(getRootWindowState());
    const auto side = getSquareControlSize(*this);
    if (!shouldShowDock())
    {
        // The content viewport uses the strip's top edge as its lower bound.
        dockStrip.setBounds(0, getHeight() - gap, 0, 0);
        if (dockScrollControl != nullptr) dockScrollControl->setVisible(false);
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
    const auto count = isDockOnly() ? configuredCount : viewportControlColumns;
    // The DCK tile, then the pinned controls.
    const auto visibleSlots = count + (isDockOnly() ? 1 : 0);
    const auto line = tileHeightForRows(2);
    const auto along = vertical ? line : side; // a tile's length along the dock
    const auto visibleLength = visibleSlots * along + (visibleSlots - 1) * gap;
    const auto thickness = vertical ? side + 2 * gap : height;
    const juce::Rectangle<int> strip(0, layoutHeight - thickness,
        visibleLength + 2 * inset, thickness);
    const auto dockBounds = strip.reduced(inset);
    dockStrip.setBounds(rotate(strip));
    const auto scrollStep = along + gap;
    const auto scrollBounds = rotate(dockBounds.withWidth(along));
    const auto viewportBounds = rotate(dockBounds.withTrimmedLeft(scrollStep));
    const auto toStrip = [this](juce::Rectangle<int> bounds)
    {
        return bounds.translated(-dockStrip.getX(), -dockStrip.getY());
    };
    dockViewport.setBounds(toStrip(viewportBounds));
    dockScrollControl->setBounds(toStrip(scrollBounds));
    dockScrollControl->setVisible(true);

    dockViewport.setVisible(!linkNavigation);
    linkViewport.setVisible(linkNavigation && parameterLinks != nullptr);
    if (parameterLinks != nullptr)
    {
        // The groups scroll in their own viewport, like the dock tiles.
        const auto cells = toStrip(viewportBounds);
        linkViewport.setBounds(cells);
        const auto groups = parameterLinks->count();
        const auto length = vertical ? cells.getHeight() : cells.getWidth();
        // A full page of groups gets an empty one after it, to add more there.
        const auto fit = juce::jmax(1, linkSlotContent.countFittingSlots(length, along));
        const auto cellsShown = groups < ParameterLinks::groupCount ? (groups / fit + 1) * fit : 0;
        linkSlotContent.layoutTrailingSlots(groups, length, cellsShown, vertical, line);
        if (isDockOnly() || groups >= ParameterLinks::groupCount) linkSlotContent.onEmptyClick = nullptr;
        else linkSlotContent.onEmptyClick = [this] { addParameterLink(); };
        for (int group = 0; group < ParameterLinks::groupCount; ++group)
        {
            auto& cell = *parameterLinks->cells[size_t(group)];
            cell.setBounds(vertical ? 0 : group * (side + gap), vertical ? group * (line + gap) : 0, side, line);
            cell.setVisible(group < groups);
        }
        const auto maximum = juce::jmax(0, (vertical ? linkSlotContent.getHeight() : linkSlotContent.getWidth()) - length);
        linkViewport.setViewPosition(vertical ? 0 : juce::jmin(maximum, linkViewport.getViewPositionX()),
                                     vertical ? juce::jmin(maximum, linkViewport.getViewPositionY()) : 0);
    }

    const auto occupied = int(dockItems.size());
    // The configured count is the collapsed size; expanded, cells follow the pinned controls
    // and empty ones only fill the width.
    dockContent.layoutTrailingSlots(occupied,
        vertical ? viewportBounds.getHeight() : viewportBounds.getWidth(),
        isDockOnly() ? configuredCount : 0, vertical, line);
    const auto step = along + gap;
    if (vertical)
    {
        for (size_t i = 0; i < dockItems.size(); ++i)
            if (auto* control = dockItems[i].control.get()) control->setBounds(0, int(i) * step, side, line);
        const auto actualLength = juce::jmax(0, occupied * step - gap);
        if (actualLength <= dockViewport.getHeight()) dockViewport.setViewPosition(0, 0);
        else dockViewport.setViewPosition(0, juce::jlimit(0,
            juce::jmax(0, dockContent.getHeight() - dockViewport.getHeight()),
            dockViewport.getViewPositionY()));
        syncDockScrollControl();
        dockScrollControl->toFront(false);
        return;
    }

    const auto width = dockContent.getWidth();
    for (size_t index = 0; index < dockItems.size(); ++index)
        if (auto* control = dockItems[index].control.get())
            control->setBounds(int(index) * step, 0, side, line);

    const auto actualLength = juce::jmax(0, occupied * step - gap);
    dockViewport.setViewPosition(
        actualLength <= dockViewport.getWidth() ? 0
            : juce::jlimit(0, juce::jmax(0, width - dockViewport.getWidth()),
                          dockViewport.getViewPositionX()), 0);
    syncDockScrollControl();
    dockScrollControl->toFront(false);
}

void AvaAudioProcessorEditor::refreshDockControls()
{
    // The refresh ends with a sync, and a sync can ask for a refresh.
    if (refreshingDock) return;
    const juce::ScopedValueSetter<bool> guard(refreshingDock, true);
    auto& dockState = audioProcessor.getRoutingOwner().getValueTreeState().state;
    const auto rawOrder = dockState.getProperty(
        shell_editor_ui::key("quick_access")).toString();
    auto ordered = juce::StringArray::fromTokens(rawOrder, "|", "");
    const auto prefix = shell_editor_ui::key("selected.").toString();
    const auto savedMetadata = [&dockState](const juce::String& suffix)
    { return juce::JSON::parse(dockState.getProperty(dockMetadataKey(suffix)).toString()); };
    std::map<juce::String, juce::Component*> sources;
    bool metadataChanged = false;
    const auto scan = [&](const auto& self, juce::Component& component) -> void
    {
        if (component.getProperties().contains("anaTile") || component.getProperties().contains("customTile"))
        {
            const auto id = controlSelectionStateKey(component).toString();
            if (id.startsWith(prefix) && bool(dockState.getProperty(juce::Identifier(id), false)))
            {
                const auto suffix = id.substring(prefix.length());
                const auto saved = savedMetadata(suffix);
                if (matchesDockSourceOwner(&component, saved, audioProcessor.getRoutingOwner(), dockEditorInstance(component)))
                    sources[suffix] = &component;
            }
            // Accessory buttons inside a composite tile stay pinnable on their own.
            const std::function<void(juce::Component&)> accessories = [&](juce::Component& part)
            {
                if (dynamic_cast<AccessoryButton*>(&part) != nullptr) { self(self, part); return; }
                for (auto* child : part.getChildren()) accessories(*child);
            };
            for (auto* child : component.getChildren()) accessories(*child);
            return;
        }
        const bool isParameterField = dynamic_cast<ParameterField*>(&component) != nullptr;
        if (isParameterField || dynamic_cast<AccessoryButton*>(&component) != nullptr)
        {
            {
                const auto id = controlSelectionStateKey(component).toString();
                if (id.startsWith(prefix)
                    && bool(dockState.getProperty(juce::Identifier(id), false)))
                {
                    const auto suffix = id.substring(prefix.length());
                    const auto saved = savedMetadata(suffix);
                    const auto module = dockModuleIdentity(component);
                    const auto* embedded = dockEmbeddedAccessory(component);
                    const auto auxiliaryId = embedded != nullptr ? embedded->getParameterId() : juce::String();
                    if (matchesDockSourceOwner(&component, saved, audioProcessor.getRoutingOwner(), dockEditorInstance(component))
                        && ((module.uid != -1
                         && (int(saved.getProperty("uid", -1)) != module.uid
                             || int(saved.getProperty("created", -1)) != module.created))
                        || (embedded != nullptr
                            && saved.getProperty("auxiliaryId", {}).toString() != auxiliaryId)
                        || [&component, &saved]
                        {
                            const auto* field = dynamic_cast<const ParameterField*>(&component);
                            if (field == nullptr) return false;
                            const auto live = dockValueMetadata(field->getMenuValue());
                            return (!live.isVoid() && saved.getProperty("menu", {}).getProperty("id", {}).toString()
                                    != live.getProperty("id", {}).toString())
                                || juce::JSON::toString(saved["actions"]) != juce::JSON::toString(juce::var(field->describeParameterActions()));
                        }()))
                    {
                        const auto topology = ava::routing::readState(dockState);
                        dockState.setProperty(dockMetadataKey(suffix),
                            juce::JSON::toString(dockMetadata(component,
                                isUnitWideDockControl(component) || dockInstanceId(component) == 0
                                    ? topology.rootInstanceId : dockInstanceId(component),
                                int(audioProcessor.getSelectedCrossoverRange())), false), nullptr);
                        metadataChanged = true;
                    }
                    // Prefer the currently visible presentation when a module
                    // has alternate synced/time controls with the same ID.
                    const auto found = sources.find(suffix);
                    if (matchesDockSourceOwner(&component, saved, audioProcessor.getRoutingOwner(), dockEditorInstance(component))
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
    const auto scanEditor = [&scan](AvaAudioProcessorEditor& editor)
    {
        scan(scan, editor.moduleContent);
        for (auto* row : editor.getHeaderRows())
            if (row != nullptr) scan(scan, *row);
        // The page can be closed, but its active selectors must remain valid DOCK sources.
        for (auto* child : editor.linkingContent.getChildren())
            if (child->isVisible()) scan(scan, *child);
    };
    scanEditor(*this);
    // The dock belongs to the unit, the open page to one of its instances.
    if (activeInstanceEditor != nullptr) scanEditor(*activeInstanceEditor);
    bool changed = metadataChanged || rawOrder != dockOrderCache;
    if (!changed)
    {
        size_t displayed = 0;
        for (const auto& id : ordered)
        {
            const auto source = sources.find(id);
            const auto metadata = juce::JSON::parse(dockState.getProperty(dockMetadataKey(id)).toString());
            const auto* found = source == sources.end()
                || !matchesDockSourceOwner(source->second, metadata, audioProcessor.getRoutingOwner(), dockEditorInstance(*source->second))
                ? nullptr : source->second;
            if (found == nullptr && (metadata.isVoid()
                || metadata.getProperty("kind", {}).toString() == "action")) continue;
            if (found == nullptr && metadata.getProperty("state", {}).toString() == "ANA_PARAMETERS")
            {
                auto& owner = audioProcessor.getRoutingOwner();
                const auto topology = ava::routing::readState(owner.getValueTreeState().state);
                const auto instanceId = int(metadata.getProperty("instance", topology.rootInstanceId));
                auto instance = instanceId == topology.rootInstanceId
                    ? nullptr : owner.getRoutingInstanceHandle(instanceId);
                auto* processor = instanceId == topology.rootInstanceId ? &owner : instance.get();
                if (processor == nullptr || dockAnaProcessor(*processor, metadata) == nullptr
                    || !dockAnaTileExists(*processor, metadata)) continue;
            }
            if (displayed >= dockItems.size()
                || dockItems[displayed].key != id
                || dockItems[displayed].source.getComponent() != found)
            { changed = true; break; }
            ++displayed;
        }
        if (displayed != dockItems.size()) changed = true;
    }
    if (!changed) return;
    // A floating value editor keeps a SafePointer to its source tile. Do not
    // destroy that tile in the middle of an edit when layout refreshes.
    const std::function<bool(const juce::Component&)> editing = [&](const juce::Component& control)
    {
        if (bool(control.getProperties().getWithDefault("dockValueEditing", false))) return true;
        for (auto* child : control.getChildren())
            if (editing(*child)) return true;
        return false;
    };
    for (const auto& item : dockItems)
        if (item.control != nullptr && editing(*item.control))
            return;

    // Drop old APVTS attachments before constructing replacements. This is
    // essential when a selected module has been rebound to another BAND.
    dockContent.removeAllChildren();
    dockItems.clear();
    dockOrderCache = rawOrder;
    for (const auto& id : ordered)
    {
        const auto found = sources.find(id);
        const auto metadata = juce::JSON::parse(dockState.getProperty(dockMetadataKey(id)).toString());
        auto* source = found != sources.end()
            && matchesDockSourceOwner(found->second, metadata, audioProcessor.getRoutingOwner(), dockEditorInstance(*found->second))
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
        else if (const auto grid = metadata.getProperty("id", {}).toString();
                 metadata.getProperty("kind", {}).toString() == "custom" && grid.startsWith("bands."))
            copy = makeDockBandGrid(*instanceProcessor, grid, source);
        else if (metadata.getProperty("kind", {}).toString() == "custom")
        {
            // Module removal tears the DOCK down first, so this chain outlives the tile.
            if (auto* chain = dockReadoutChain(*instanceProcessor, metadata))
            {
                const auto suffixName = metadata.getProperty("id", {}).toString();
                const auto band = size_t(int(metadata.getProperty("band", -1)));
                const auto config = crossover_configs::makeBlockChainCrossoverConfig(*chain);
                if (config.makeCustomControl) copy = config.makeCustomControl(band, suffixName);
                if (copy != nullptr)
                {
                    copy->getProperties().set("customTile", suffixName);
                    copy->getProperties().set("customBand", int(band));
                }
            }
        }
        else if (metadata.getProperty("kind", {}).toString() == "anaTile")
        {
            if (anaHandle != nullptr)
            {
                auto view = std::make_unique<ava::modules::ana_module::View>(instanceProcessor->getAnaWindowSession(
                    size_t(int(metadata.getProperty("band", -1))), int(metadata.getProperty("uid", -1)), anaHandle));
                const auto& faces = view->showOnlyTile(metadata.getProperty("id", {}).toString());
                for (auto* face : faces) face->getProperties().set("dockSelectionKey", prefix + id);
                if (!faces.empty()) copy = std::move(view);
            }
        }
        else if (source == nullptr || metadata.getProperty("kind", {}).toString() == "parameter"
            || metadata.getProperty("kind", {}).toString() == "choice"
            || metadata.getProperty("kind", {}).toString() == "accessory")
        {
            if (auto* state = dockParameterState(*instanceProcessor, metadata))
            {
                const auto kind = metadata.getProperty("kind", {}).toString();
                const auto paramId = metadata.getProperty("id", {}).toString();
                const auto title = metadata.getProperty("title", {}).toString();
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
                    field->setBypassIndicatorVisible(bool(metadata.getProperty("bypassVisible", true)));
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
                control->setBypassIndicatorVisible(parameter->isBypassIndicatorVisible());
                copy = std::move(control);
            }
        }
        else if (auto* choice = dynamic_cast<ChoiceControl*>(source))
        {
            if (auto* state = choice->getBoundState())
            {
                auto control = std::make_unique<ChoiceControl>(*state,
                    choice->getParameterId(), choice->getTitleText());
                control->setBypassIndicatorVisible(choice->isBypassIndicatorVisible());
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
            control->setBypassIndicatorVisible(false);
            copy = std::move(control);
        }
        else if (auto* push = dynamic_cast<PushControl*>(source))
        {
            auto control = std::make_unique<PushControl>(push->getTitleText(), false);
            control->setRestingState(push->getRestingState());
            for (const auto* property : {"pageCornerArrow", "unitPageBack", "pushPicksItem", "namePicked"})
                if (bool(push->getProperties().getWithDefault(property, false)))
                    control->getProperties().set(property, true);
            control->setSelectionHighlighted(push->isSelectionHighlighted());
            if (push == historyControl.get())
            {
                control->getProperties().set("pushActionLabel", "UNDO");
                control->mirrorActions(*push);
                control->setInteractionEnabled(push->isInteractionEnabled());
            }
            auto safe = juce::Component::SafePointer<juce::Component>(source);
            control->onTrigger = [safe]
            {
                if (auto* original = dynamic_cast<PushControl*>(safe.getComponent()))
                    if (original->onTrigger) original->onTrigger();
            };
            if (push->hasNameAction()) control->setNameAction(push->getNameAction());
            control->setBypassIndicatorVisible(false);
            copy = std::move(control);
        }
        else if (auto* text = dynamic_cast<TextControl*>(source))
        {
            auto control = std::make_unique<TextControl>(text->getTitleText(), text->getValue(), text->isEditable());
            control->setBypassIndicatorVisible(text->isBypassIndicatorVisible());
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
            if (bool(readout->getProperties().getWithDefault("splitValueRow", false)))
                control->getProperties().set("splitValueRow", true);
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
            for (const auto* property : {"rowReadout", "splitValueRow"})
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
            for (const auto* property : {"pageCornerArrow", "pushPicksItem"})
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
            control->setBypassIndicatorVisible(false);
            copy = std::move(control);
        }
        }
        if (copy == nullptr) continue;
        // The menu value comes from the saved metadata.
        if (auto* mirror = dynamic_cast<ParameterField*>(copy.get()))
        {
            const auto saved = metadata.getProperty("menu", {});
            const auto paramId = saved.getProperty("id", {}).toString();
            if (auto* state = paramId.isEmpty() ? nullptr : dockParameterState(*instanceProcessor, metadata, paramId,
                    saved.getProperty("state", {}).toString()))
                mirror->setMenuValue(makeDockMenuValue(*state, saved));
            // So do the menu buttons that switch a parameter.
            if (metadata["actions"].size() > 0)
                if (auto* state = dockParameterState(*instanceProcessor, metadata))
                    mirror->restoreParameterActions(metadata["actions"], *state);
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
            // The control on the page reacts to edits of its docked copy.
            const auto forwardValueChanges = [&]<typename Control>(Control& docked)
            {
                docked.onValueChanged = [safe, ana = anaHandle, paramId = docked.getParameterId()]
                {
                    if (auto* original = dynamic_cast<Control*>(safe.getComponent()))
                        if (original->getBoundState() == &ana->getParameters()
                            && original->getParameterId() == paramId && original->onValueChanged)
                            original->onValueChanged();
                };
            };
            if (auto* numeric = dynamic_cast<ParameterControl*>(copy.get()))
            {
                const auto paramId = numeric->getParameterId();
                if (paramId == Ana::scopOverallFullParameterId)
                    numeric->setBinaryToggleAction([ana = anaHandle]
                    {
                        ana->setScopFullSourceView(!ana->isScopFullSourceView());
                    });
                forwardValueChanges(*numeric);
            }
            if (auto* choice = dynamic_cast<ChoiceControl*>(copy.get()))
            {
                const auto paramId = choice->getParameterId();
                forwardValueChanges(*choice);
                if (paramId == Ana::specFirstGraphTypeParameterId)
                    choice->setActions({{"AOF", [ana = anaHandle] {
                        ana->setPlainParameter(Ana::specFirstGraphAofParameterId,
                            ana->isParameterEnabled(Ana::specFirstGraphAofParameterId) ? 0.0f : 1.0f);
                    }, [ana = anaHandle] { return ana->isParameterEnabled(Ana::specFirstGraphAofParameterId); }, {}, Ana::specFirstGraphAofParameterId}});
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
                using parameter_control_support::makeToggleAction;
                field->setActions({makeToggleAction(*state.getParameter(AvaAudioProcessor::paramOutputMuteId), "MUT"),
                                   makeToggleAction(*state.getParameter(AvaAudioProcessor::paramSoloChannelId), "SOL")});
            }
        }
        if (auto* field = dynamic_cast<LocalChoiceControl*>(copy.get()); field != nullptr
            && (field->getTitleText() == "BSMODE" || field->getTitleText() == "DOCK"))
            if (auto* original = dynamic_cast<ParameterField*>(source)) field->mirrorActions(*original);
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
                        if (state->state.hasType("dyn_state") && auxiliaryId.endsWith("_clip-equal-peaks"))
                            auxiliaryTitle = "EQUAL";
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
                        mirror->setAccessory(accessoryCopy.get());
                    }
            }
        }
        if (auto* original = dynamic_cast<ParameterField*>(source))
            if (auto* mirror = dynamic_cast<ParameterField*>(copy.get()))
            {
                mirror->setBypassIndicatorVisible(original->isBypassIndicatorVisible());
                // Keep APVTS-backed actions independent of a source view's lifetime.
                const auto* choice = dynamic_cast<const ChoiceControl*>(mirror);
                const auto* numeric = dynamic_cast<const ParameterControl*>(mirror);
                const bool boundActions = (choice != nullptr
                    && (choice->getParameterId() == AvaAudioProcessor::paramProcessingInputId
                        || (anaHandle != nullptr && choice->getParameterId() == ava::modules::ana_module::Processor::specFirstGraphTypeParameterId)))
                    || (numeric != nullptr && ava::modules::nst_drop::isSeedParameter(numeric->getParameterId()))
                    || ((choice != nullptr || numeric != nullptr) && metadata["actions"].size() > 0);
                if (!boundActions)
                    mirror->mirrorActions(*original);
                if (original->getProperties().contains("pushActionLabel"))
                    mirror->getProperties().set("pushActionLabel", original->getProperties()["pushActionLabel"]);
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
        copy->getProperties().set("dockSelectionKey", prefix + id);
        copy->getProperties().set("tileRows", 2);
        copy->getProperties().set("menuOnlyFooter", true);
        // A composite tile keeps its control one level down.
        if (metadata.getProperty("kind", {}).toString() == "custom")
            for (auto* child : copy->getChildren())
            {
                child->getProperties().set("tileRows", 2);
                child->getProperties().set("menuOnlyFooter", true);
            }
        dockContent.addAndMakeVisible(*copy);
        auto nameDrag = bindDockNameDrag(*copy);
        dockItems.push_back({ id, juce::Component::SafePointer<juce::Component>(source),
                                     std::move(instanceHandle), std::move(anaHandle), std::move(copy),
                                     std::move(accessoryCopy), std::move(nameDrag), source != nullptr });
    }
    layoutDockStrip();
    syncDockControls();
    repaint();
}

void AvaAudioProcessorEditor::syncDockControls()
{
    const auto& rootState = getRootWindowState();
    if (rootState.getProperty(
            shell_editor_ui::key("quick_access")).toString() != dockOrderCache)
    {
        refreshDockControls();
        return;
    }
    if (dockItems.empty()) return;
    for (auto& item : dockItems)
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
                dockOrderCache.clear();
                refreshDockControls();
                return;
            }
        }
        auto* source = item.source.getComponent();
        auto* copy = item.control.get();
        // The control this tile followed was closed: show what works without it.
        if (item.hadSource && source == nullptr)
        {
            dockOrderCache.clear();
            refreshDockControls();
            return;
        }
        auto* processor = item.instanceHandle != nullptr ? item.instanceHandle.get()
            : &audioProcessor.getRoutingOwner();
        if (item.anaHandle != nullptr && (dockAnaProcessor(*processor, metadata) != item.anaHandle
                || !dockAnaTileExists(*processor, metadata)))
        {
            dockOrderCache.clear();
            refreshDockControls();
            return;
        }
        // A composite tile keeps no parameter in its metadata.
        const auto kind = metadata.getProperty("kind", {}).toString();
        const bool bound = kind == "parameter" || kind == "choice" || kind == "accessory";
        if (auto* param = dynamic_cast<ParameterControl*>(copy); param != nullptr && bound)
        {
            if (dockParameterState(*processor, metadata) != param->getBoundState())
            {
                dockOrderCache.clear();
                refreshDockControls();
                return;
            }
        }
        else if (auto* choice = dynamic_cast<ChoiceControl*>(copy); choice != nullptr && bound)
        {
            if (dockParameterState(*processor, metadata) != choice->getBoundState())
            {
                dockOrderCache.clear();
                refreshDockControls();
                return;
            }
        }
        if (copy == nullptr) continue;
        if (auto* grid = dynamic_cast<ToggleGridControl*>(copy); grid != nullptr && grid->getButtons().size() == ava::crossover::Splitter::numRanges
            && metadata["id"].toString().startsWith("bands."))
        {
            syncDockBandGrid(*processor, *grid, source);
            continue;
        }
        if (auto* field = dynamic_cast<ParameterField*>(copy))
            if (auto* pair = dynamic_cast<LocalChoiceControl*>(field->getMenuValue());
                pair != nullptr && pair->getProperties().contains("switchParameter"))
                if (auto* state = dockParameterState(*processor, metadata))
                    if (auto* on = state->getParameter(pair->getProperties()["switchParameter"].toString()))
                        pair->setSelectedChoiceIndex(int(parameter_control_support::isOn(*on)), false);
        const auto module = dockModuleStatus(*processor, metadata);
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
                if (auto* bpm = dynamic_cast<ParameterControl*>(field->getMenuValue()))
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
        }
        // An unopened routing instance has no source component. Its parameter
        // mirror nevertheless stays live via the owning APVTS attachment.
        if (source == nullptr || !matchesDockSourceOwner(source, metadata,
                audioProcessor.getRoutingOwner(), dockEditorInstance(*source))) continue;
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
        if (auto* original = dynamic_cast<LocalChoiceControl*>(source))
            if (auto* mirror = dynamic_cast<LocalChoiceControl*>(copy))
            {
                if (original == abControl.get()) refreshABCompareCopyAction(*mirror);
                if (original->getTitleText() == "BSMODE" || original->getTitleText() == "DOCK")
                    mirror->mirrorActions(*original);
                if (original->getTitleText() == "OSC" && oscPanel != nullptr) oscPanel->refreshStatusRow(*mirror);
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
                if (original == historyControl.get()) mirror->mirrorActions(*original);
                if (mirror->isSelectionHighlighted() != original->isSelectionHighlighted())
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

std::shared_ptr<juce::MouseListener> AvaAudioProcessorEditor::bindDockNameDrag(juce::Component& tile)
{
    // Dock tiles are sorted like the others: drag one by its name.
    const auto drag = [this, control = &tile](const juce::MouseEvent& event, bool released)
    { dragDockControl(*control, event, released); };
    if (auto* button = dynamic_cast<BoxTextButton*>(&tile))
    {
        button->setDragRequiresControl(false);
        button->setDragFromNameOnly(true);
        button->onControlDrag = drag;
        return {};
    }
    for (auto* child : tile.getChildren())
        if (auto* value = dynamic_cast<ValueBoxComponent*>(child))
        {
            if (value->isMomentary()) value->onMomentaryDrag = drag;
            else value->onNameDrag = drag;
            return {};
        }
    // Plain readouts have no name row of their own; composite tiles have it on top.
    struct Listener final : juce::MouseListener
    {
        std::function<void(const juce::MouseEvent&, bool)> drag;
        juce::Component* composite = nullptr;
        bool dragging = false;
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (event.mods.isAnyModifierKeyDown() || (!dragging && event.getDistanceFromDragStart() < 4)) return;
            if (composite != nullptr && !dragging && composite->getLocalPoint(event.eventComponent,
                    event.getMouseDownPosition()).y >= composite->getHeight() / 2) return;
            dragging = true;
            drag(event, false);
        }
        void mouseUp(const juce::MouseEvent& event) override
        {
            if (std::exchange(dragging, false)) drag(event, true);
        }
    };
    auto listener = std::make_shared<Listener>();
    listener->drag = drag;
    if (dynamic_cast<SquareTextLabel*>(&tile) == nullptr) listener->composite = &tile;
    tile.addMouseListener(listener.get(), true);
    return listener;
}

void AvaAudioProcessorEditor::dragDockControl(juce::Component& control, const juce::MouseEvent& event, bool released)
{
    const auto count = int(dockItems.size());
    int source = 0;
    while (source < count && dockItems[size_t(source)].control.get() != &control) ++source;
    if (source == count || isDockOnly()) return;
    const auto side = getSquareControlSize(*this);
    const auto step = side + getUiGap(*this);
    const bool vertical = isDockOnly() && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto point = dockViewport.getLocalPoint(event.eventComponent, event.getPosition());
    const auto x = vertical ? point.y : point.x;
    if (!released)
    {
        auto scroll = vertical ? dockViewport.getViewPositionY() : dockViewport.getViewPositionX();
        if (x < uiGap) scroll -= uiGap;
        else if (x >= (vertical ? dockViewport.getHeight() : dockViewport.getWidth()) - uiGap) scroll += uiGap;
        if (vertical) dockViewport.setViewPosition(0, juce::jlimit(0, juce::jmax(0, dockContent.getHeight() - dockViewport.getHeight()), scroll));
        else dockViewport.setViewPosition(juce::jlimit(0, juce::jmax(0, dockContent.getWidth() - dockViewport.getWidth()), scroll), 0);
        const auto target = juce::jlimit(0, count - 1, (x + (vertical ? dockViewport.getViewPositionY() : dockViewport.getViewPositionX())) / step);
        if (source < target)
            std::rotate(dockItems.begin() + source,
                dockItems.begin() + source + 1, dockItems.begin() + target + 1);
        else if (source > target)
            std::rotate(dockItems.begin() + target,
                dockItems.begin() + source, dockItems.begin() + source + 1);
        source = target;
        layoutDockStrip();
    }
    for (int index = 0; index < count; ++index)
    {
        auto& item = *dockItems[size_t(index)].control;
        item.getProperties().set("arrangementDragging", !released && index == source);
        for (auto* child : item.getChildren()) child->repaint();
        item.repaint();
    }
    if (!released) return;
    juce::StringArray shown;
    for (const auto& item : dockItems) shown.add(item.key);
    auto& dockState = audioProcessor.getRoutingOwner().getValueTreeState().state;
    const auto saved = dockState.getProperty(shell_editor_ui::key("quick_access")).toString();
    auto ordered = juce::StringArray::fromTokens(saved, "|", "");
    int next = 0;
    for (int index = 0; index < ordered.size(); ++index)
        if (shown.contains(ordered[index])) ordered.set(index, shown[next++]);
    const auto reordered = ordered.joinIntoString("|");
    if (reordered == saved) return;
    dockState.setProperty(shell_editor_ui::key("quick_access"), reordered, nullptr);
    // The refresh may replace the tile that is still handling this mouse-up.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        { if (safe != nullptr) safe->refreshDockControls(); });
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

void AvaAudioProcessorEditor::setDockOnly(bool dockOnly)
{
    auto* root = this;
    while (auto* parent = root->findParentComponentOfClass<AvaAudioProcessorEditor>()) root = parent;
    if (dockOnly && bool(root->getWindowGeometryState().getProperty(shell_editor_ui::key("dock_hidden"), false))) return;
    if (root->isDockOnly() == dockOnly) return;

    // Compact DOCK has its own dimensions; never infer the expanded row count
    // from its size. The full window has a fixed height.
    if (dockOnly) root->storeEditorUiState();
    const auto expandedHeight = expandedHeightForRows(
        editorRows);

    dismissTextPrompt();
    if (root != this) root->dismissTextPrompt();
    {
        root->getWindowGeometryState().setProperty(shell_editor_ui::key("dock_only"), dockOnly, nullptr);
        const auto targetWidth = getEditorWidth(*root);
        const auto targetHeight = dockOnly ? root->getMinimumEditorHeight() : expandedHeight;
        root->applyDockWindowSize(targetWidth, targetHeight);
        root->updateSectionStates();
        if (root->getVisibleEditor() != root) root->getVisibleEditor()->updateSectionStates();
        root->resized();
    }
    root->storeEditorUiState();
}

void AvaAudioProcessorEditor::ensureParameterLinks()
{
    if (parameterLinks != nullptr) return;
    parameterLinks = std::make_shared<ParameterLinks>();
    addMouseListener(parameterLinks.get(), true);
    linkViewport.setViewedComponent(&linkSlotContent, false);
    linkViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    linkViewport.setWantsKeyboardFocus(false);
    dockStrip.addChildComponent(linkViewport);
    for (int group = 0; group < ParameterLinks::groupCount; ++group)
    {
        auto& cell = parameterLinks->cells[size_t(group)];
        cell = std::make_unique<ParameterControl>(audioProcessor.getRoutingOwner().getValueTreeState(),
            AvaAudioProcessor::getLinkGroupParameterId(group), juce::String(group + 1).paddedLeft('0', 2), 2);
        cell->setBypassIndicatorVisible(false);
        cell->getProperties().set("disableDockSelection", true);
        cell->getProperties().set("tileRows", 2);
        cell->getProperties().set("menuOnlyFooter", true);
        cell->getProperties().set("controlHelp", "Name: picks the group, drag to reorder. Value: moves every member");
        // The name picks the group that ctrl+click on names adds to.
        cell->getProperties().set("namePicked", true);
        // A separate information plate for the member count, before the value (1:2).
        cell->getProperties().set("leadingReadout", true);
        cell->setTileButtons({{"00", {}, {}, "How many parameters are in this group", {}, true}});
        const auto edit = [this, group](auto change)
        {
            auto& links = *parameterLinks;
            if (!juce::isPositiveAndBelow(group, links.count())) return;
            change(links, group);
            links.store(getDisplayedUnitView()->audioProcessor.getRoutingOwner());
            syncParameterLinkCells();
            repaint();
        };
        cell->setNameAction([edit] { edit([](ParameterLinks& links, int index)
            { ParameterLinks::object(links.data)->setProperty("active", index); }); });
        cell->setActions({
            {"RENAME", [this, group] { renameParameterLink(group); }, {}, "Renames this group"},
            {"BP", [edit] { edit([](ParameterLinks& links, int index)
                  {
                      auto item = links.groups().getReference(index);
                      ParameterLinks::object(item)->setProperty("off", !bool(item.getProperty("off", false)));
                  }); },
             [this, group] { return juce::isPositiveAndBelow(group, parameterLinks->count())
                 && bool(parameterLinks->groups().getReference(group).getProperty("off", false)); }, "Switches this link group off"},
            {"DEL", [this, group] { removeParameterLink(group); }, {}, "Deletes this link group"}
        });
        cell->getProperties().set("menuFirstRow", 1); // RENAME, then BP and DEL
        for (auto* child : cell->getChildren())
            if (auto* value = dynamic_cast<ValueBoxComponent*>(child))
            {
                value->onNameDrag = [this, group](const juce::MouseEvent& event, bool released)
                { dragParameterLink(group, event, released); };
                break;
            }
        linkSlotContent.addChildComponent(*cell);
    }
}

void AvaAudioProcessorEditor::syncParameterLinkCells()
{
    if (parameterLinks == nullptr) return;
    parameterLinks->load(getDisplayedUnitView()->audioProcessor.getRoutingOwner().getValueTreeState()
        .state.getProperty(shell_editor_ui::key("plink")).toString());
    const auto groups = parameterLinks->count();
    for (int group = 0; group < ParameterLinks::groupCount; ++group)
    {
        if (group >= groups) { parameterLinks->cells[size_t(group)]->setVisible(false); continue; }
        auto& cell = *parameterLinks->cells[size_t(group)];
        cell.setTitleText(parameterLinks->groups().getReference(group).getProperty("name", {}).toString());
        cell.setTileButtonText(0, juce::String(parameterLinks->members(group).size()).paddedLeft('0', 2));
        cell.setSelectionHighlighted(parameterLinks->active() == group);
        cell.repaint();
    }
}

void AvaAudioProcessorEditor::renameParameterLink(int group)
{
    if (!juce::isPositiveAndBelow(group, parameterLinks->count())) return;
    auto& cell = *parameterLinks->cells[size_t(group)];
    juce::Component* value = nullptr;
    for (auto* child : cell.getChildren())
        if (dynamic_cast<ValueBoxComponent*>(child) != nullptr) { value = child; break; }
    if (value == nullptr) return;
    // The editor opens over the name row, not over the count.
    value->getProperties().set("editControlCaption", true);
    showTextPrompt(parameterLinks->groups().getReference(group).getProperty("name", {}).toString(),
        [this, group](const juce::String& entered)
        {
            auto& links = *parameterLinks;
            if (!juce::isPositiveAndBelow(group, links.count())) return true;
            const auto name = entered.trim().substring(0, 7);
            ParameterLinks::object(links.groups().getReference(group))->setProperty("name",
                name.isNotEmpty() ? name : juce::String(group + 1).paddedLeft('0', 2));
            links.store(getDisplayedUnitView()->audioProcessor.getRoutingOwner());
            syncParameterLinkCells();
            refreshHostSlotButtons();
            return true;
        },
        getLocalArea(value, value->getLocalBounds()), {}, {}, true, nullptr, {}, {}, {}, value);
}

void AvaAudioProcessorEditor::dragParameterLink(int cellIndex, const juce::MouseEvent& event, bool released)
{
    auto& links = *parameterLinks;
    if (links.dragged < 0) links.dragged = cellIndex;
    const auto& first = *links.cells.front();
    const auto point = linkSlotContent.getLocalPoint(event.eventComponent, event.getPosition());
    const bool vertical = isDockOnly()
        && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
    const auto step = (vertical ? tileHeightForRows(2) : getSquareControlSize(*this)) + getUiGap(*this);
    const auto shown = links.count();
    const auto target = juce::jlimit(0, juce::jmax(0, shown - 1),
        (vertical ? point.y - first.getY() : point.x - first.getX()) / juce::jmax(1, step));
    if (!released && target != links.dragged)
    {
        const auto active = links.active();
        const auto from = links.dragged;
        auto& groups = links.groups();
        const auto moved = groups[from];
        groups.remove(from);
        groups.insert(target, moved);
        // The value shown on a tile belongs to its group, so it moves along.
        auto& owner = getDisplayedUnitView()->audioProcessor.getRoutingOwner();
        std::vector<float> values;
        for (int index = 0; index < ParameterLinks::groupCount; ++index) values.push_back(owner.getLinkGroupValue(index));
        const auto value = values[size_t(from)];
        values.erase(values.begin() + from);
        values.insert(values.begin() + target, value);
        for (int index = 0; index < ParameterLinks::groupCount; ++index) owner.setLinkGroupValue(index, values[size_t(index)]);
        const auto follow = active == from ? target
            : from < active && active <= target ? active - 1
            : target <= active && active < from ? active + 1 : active;
        ParameterLinks::object(links.data)->setProperty("active", follow);
        links.dragged = target;
        links.tracked.clear();
        syncParameterLinkCells();
    }
    for (int group = 0; group < ParameterLinks::groupCount; ++group)
    {
        links.cells[size_t(group)]->getProperties().set("arrangementDragging", !released && group == links.dragged);
        for (auto* child : links.cells[size_t(group)]->getChildren()) child->repaint();
    }
    if (!released) return;
    links.dragged = -1;
    links.store(getDisplayedUnitView()->audioProcessor.getRoutingOwner());
    syncParameterLinkCells();
    refreshHostSlotButtons();
}

void AvaAudioProcessorEditor::addParameterLink()
{
    if (parameterLinks == nullptr || parameterLinks->count() >= ParameterLinks::groupCount) return;
    auto& owner = getDisplayedUnitView()->audioProcessor.getRoutingOwner();
    auto& links = *parameterLinks;
    links.addGroup();
    owner.setLinkGroupValue(links.count() - 1, 0.0f);
    links.store(owner);
    syncParameterLinkCells();
    layoutDockStrip();
    refreshHostSlotButtons();
    repaint();
}

void AvaAudioProcessorEditor::removeParameterLink(int removed)
{
    if (parameterLinks == nullptr || !juce::isPositiveAndBelow(removed, parameterLinks->count())) return;
    auto& owner = getDisplayedUnitView()->audioProcessor.getRoutingOwner();
    auto& links = *parameterLinks;
    const auto active = links.active();
    std::vector<float> values;
    for (int index = 0; index < ParameterLinks::groupCount; ++index) values.push_back(owner.getLinkGroupValue(index));
    values.erase(values.begin() + removed);
    values.push_back(0.0f);
    links.groups().remove(removed);
    ParameterLinks::object(links.data)->setProperty("active", juce::jmax(0, juce::jmin(active > removed ? active - 1 : active, links.count() - 1)));
    for (int index = 0; index < ParameterLinks::groupCount; ++index) owner.setLinkGroupValue(index, values[size_t(index)]);
    links.store(owner);
    syncParameterLinkCells();
    layoutDockStrip();
    refreshHostSlotButtons();
    repaint();
}

void AvaAudioProcessorEditor::showDockTab(bool links)
{
    if (getNavigationHost() != this) return;
    ensureParameterLinks();
    linkNavigation = links;
    syncParameterLinkCells();
    layoutDockStrip();
    repaint();
}

void AvaAudioProcessorEditor::updateParameterLinks()
{
    if (getNavigationHost() != this) return;
    // Groups work from the start of the session, not only after PLK was opened.
    ensureParameterLinks();
    auto& links = *parameterLinks;
    if (getVisibleEditor()->hasActiveTextPrompt()) links.touch();
    const bool editing = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()
        || (links.lastInput != 0 && juce::Time::getMillisecondCounter() - links.lastInput < 400);
    links.update(getDisplayedUnitView()->audioProcessor.getRoutingOwner(), editing);
}

void AvaAudioProcessorEditor::detachParameterLinks()
{
    if (parameterLinks != nullptr) removeMouseListener(parameterLinks.get());
}

void AvaAudioProcessorEditor::rebaseParameterLinks()
{
    if (auto* host = getNavigationHost(); host->parameterLinks != nullptr) host->parameterLinks->tracked.clear();
}

void AvaAudioProcessorEditor::toggleParameterLink(juce::Component& component)
{
    auto* host = getNavigationHost();
    host->ensureParameterLinks();
    const auto key = controlSelectionStateKey(component);
    if (!key.isValid()) return;
    const auto* source = dockSourceField(component);
    auto& owner = audioProcessor.getRoutingOwner();
    const auto topology = ava::routing::readState(owner.getValueTreeState().state);
    const auto ownInstance = dockInstanceId(*source);
    const auto instanceId = isUnitWideDockControl(*source) || ownInstance == 0 ? topology.rootInstanceId : ownInstance;
    const auto metadata = dockMetadata(*source, instanceId, int(audioProcessor.getSelectedCrossoverRange()));
    const auto kind = metadata.getProperty("kind", {}).toString();
    if (kind != "parameter" && kind != "choice" && kind != "accessory") return;

    auto& links = *host->parameterLinks;
    links.load(owner.getValueTreeState().state.getProperty(shell_editor_ui::key("plink")).toString());
    const auto suffix = key.toString().substring(shell_editor_ui::key("selected.").toString().length());
    if (links.count() == 0) links.addGroup();
    const bool wasMember = links.activeMembers.contains(suffix);
    // Ctrl+click on a member cycles its direction: + then - then removed.
    const bool wasInverted = links.invertedMembers.contains(suffix);
    // A parameter belongs to one group only, so groups cannot chase each other.
    for (int group = 0; group < links.count(); ++group)
    {
        auto& list = links.members(group);
        for (int index = list.size(); --index >= 0;)
            if (list.getReference(index).getProperty("key", {}).toString() == suffix) list.remove(index);
    }
    if (!wasMember || !wasInverted)
    {
        auto* member = new juce::DynamicObject();
        member->setProperty("key", suffix);
        member->setProperty("dir", wasMember ? -1 : 1);
        member->setProperty("meta", juce::JSON::toString(metadata, true));
        links.members(links.active()).add(juce::var(member));
    }
    links.store(owner);
    host->syncParameterLinkCells();
    host->repaint();
}

juce::RangedAudioParameter* ava::links::resolve(AvaAudioProcessor& owner, const juce::var& metadata,
                                                std::shared_ptr<AvaAudioProcessor>& handle)
{
    const auto topology = ava::routing::readState(owner.getValueTreeState().state);
    const auto instanceId = isUnitWideDockMetadata(metadata) ? topology.rootInstanceId
        : int(metadata.getProperty("instance", topology.rootInstanceId));
    auto* processor = &owner;
    if (instanceId != topology.rootInstanceId)
    {
        handle = owner.getRoutingInstanceHandle(instanceId);
        processor = handle.get();
    }
    if (processor == nullptr) return nullptr;
    auto* state = dockParameterState(*processor, metadata);
    return state != nullptr ? state->getParameter(metadata.getProperty("id", {}).toString()) : nullptr;
}
