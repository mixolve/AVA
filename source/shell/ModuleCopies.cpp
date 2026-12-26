#include "Processor.h"
#include "../modules/shared/StateText.h"
#include "../modules/ana/Processor.h"
#include "Editor.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dyn/Processor.h"
#include "../modules/eql/RangeBank.h"
#include "ModuleCopyTargets.h"
#include "AnaHostSlotTargets.h"
#include "ModuleSlotTargets.h"
#include "ModuleStackState.h"
#include "../routing/State.h"

#include <algorithm>
#include "../crossover/ParameterAccess.h"

namespace {
using Slot=ava::module_stack::Slot;

void moveSlotToShownIndex(ava::module_stack::Order& slots, int uid, size_t shownIndex)
{
    const auto source = std::find_if(slots.begin(), slots.end(), [uid](const Slot& slot) { return slot.uid == uid; });
    if (source == slots.end()) return;
    const auto slot = *source;
    slots.erase(source);
    auto destination = slots.end();
    for (auto it = slots.begin(); it != slots.end(); ++it)
        if (it->shown && shownIndex-- == 0)
        {
            destination = it;
            break;
        }
    slots.insert(destination, slot);
}

juce::var asObject() { return juce::var(new juce::DynamicObject()); }
void put(juce::var& object, const juce::Identifier& name, const juce::var& value) {
    if(auto* ptr=object.getDynamicObject())ptr->setProperty(name,value);
}
}

std::vector<Slot> AvaAudioProcessor::getModuleStackForRange(const size_t band) const
{
    const juce::ScopedLock lock(processingLock);
    return band<moduleStacks.size() ? moduleStacks[band] : ava::module_stack::Order{};
}

void AvaAudioProcessor::initializeModuleStacks()
{
    for(size_t band=0;band<moduleStacks.size();++band) {
        moduleStacks[band]=ava::module_stack::initial();
        lastCreatedModuleNumbers[band].fill(1);
    }
    nextModuleCopyUid=ava::module_stack::originalCount;
}

std::shared_ptr<ava::modules::ana_module::Processor> AvaAudioProcessor::createAnaProcessor()
{
    auto result = std::make_shared<ava::modules::ana_module::Processor>();
    if (currentSampleRate > 0.0 && preparedBlockSize > 0)
        result->prepareToPlay(currentSampleRate, preparedBlockSize);
    return result;
}

std::shared_ptr<ava::modules::ana_module::Processor> AvaAudioProcessor::getAnaProcessor(size_t band, int uid) const
{
    const juce::ScopedLock lock(processingLock);
    if (band >= anaOriginals.size()) return {};
    const auto* slot = ava::module_stack::find(moduleStacks[band], uid);
    if (slot == nullptr || slot->type != module_order::ana) return {};
    if (uid == ava::module_stack::originalUid(module_order::ana)) return anaOriginals[band];
    const auto it = moduleCopies.find(uid);
    return it != moduleCopies.end() && it->second->range == int(band) ? it->second->ana : nullptr;
}

std::shared_ptr<AvaAudioProcessor::ModuleCopy> AvaAudioProcessor::makeModuleCopy(
    int type, int band)
{
    if(!ava::module_stack::typeExists(type)||band<0||band>=int(moduleStacks.size()))return {};
    auto result=std::make_shared<ModuleCopy>();
    result->type = type;
    result->range = band;
    const auto requiredCount=juce::jmax(size_t(band+1),size_t(getCrossoverSettings().activeSplitCount+1));
    if(module_order::isChain(type)) {
        result->blocks=std::make_shared<BlockChainProcessor>(*this);
        result->blocks->ensureRangeCount(requiredCount);
        result->blocks->syncParameters(true);
    } else if(module_order::isDyn(type)) {
        result->dyn=std::make_shared<DynModuleProcessor>(*this, type==module_order::dynSpectral);
        result->dyn->ensureRangeCount(requiredCount);
        result->dyn->syncParameters(true);
    } else if(type==module_order::ana) {
        result->ana=createAnaProcessor();
    } else {
        result->eql=std::make_shared<EqlProcessorBank>();
        result->eql->ensureRangeCount(requiredCount);
    }
    if(currentSampleRate>0.0&&preparedBlockSize>0) {
        if(result->blocks) result->blocks->prepareToPlay(currentSampleRate,preparedBlockSize);
        if(result->dyn) result->dyn->prepareToPlay(currentSampleRate,preparedBlockSize);
        if(result->eql) result->eql->prepareToPlay(currentSampleRate,preparedBlockSize);
    }
    return result;
}

bool AvaAudioProcessor::isModuleSlotBypassed(const size_t band, const int uid) const
{
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size()) return true;
    const auto* slot = ava::module_stack::find(moduleStacks[band], uid);
    return slot == nullptr || !slot->enabled;
}

int AvaAudioProcessor::insertModuleAt(size_t band, int type, int cell)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size() || !juce::isPositiveAndBelow(cell, ava::module_stack::maximumSlotsPerBand)) return -1;
    auto& stack = moduleStacks[band];
    if (std::any_of(stack.begin(), stack.end(), [cell](const Slot& slot) { return slot.shown && slot.cell == cell; })) return -1;
    const auto shownIndex = size_t(std::count_if(stack.begin(), stack.end(),
        [cell](const Slot& slot) { return slot.shown && slot.cell < cell; }));
    const auto inactive = std::find_if(stack.begin(), stack.end(), [type](const Slot& slot)
    {
        return slot.type == type && !slot.shown;
    });
    if (inactive != stack.end())
    {
        const auto uid = inactive->uid;
        inactive->cell = cell;
        moveSlotToShownIndex(stack, uid, shownIndex);
        return setModuleSlotShown(band, uid, true) ? uid : -1;
    }
    return addModuleCopy(band, type, shownIndex, cell);
}

int AvaAudioProcessor::addModuleCopy(size_t band, int sourceType, std::optional<size_t> shownIndex, int cell)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size() || !ava::module_stack::typeExists(sourceType)
        || moduleStacks[band].size() >= ava::module_stack::maximumSlotsPerBand)
        return -1;
    if (nextModuleCopyUid >= ava::module_stack::state::maximumSavedSerial
        || lastCreatedModuleNumbers[band][size_t(sourceType)] >= ava::module_stack::state::maximumSavedSerial)
        return -1;
    const auto id=nextModuleCopyUid;
    // Also account for the serials already present in the stack, so a copy
    // can never be assigned the original module's serial (1).
    const auto serial=ava::module_stack::nextSerial(
        moduleStacks[band], sourceType, lastCreatedModuleNumbers[band][size_t(sourceType)]);
    auto copy=makeModuleCopy(sourceType, int(band));
    if(copy==nullptr||!ava::module_stack::insertCopy(moduleStacks[band],sourceType,id,serial))return -1;
    if (shownIndex) moveSlotToShownIndex(moduleStacks[band], id, *shownIndex);
    if (auto* slot = ava::module_stack::find(moduleStacks[band], id)) slot->cell = cell;
    ava::module_stack::normaliseCells(moduleStacks[band]);
    nextModuleCopyUid++;
    lastCreatedModuleNumbers[band][size_t(sourceType)]=serial;
    moduleCopies.emplace(id,std::move(copy));
    registerModuleSlotBypassTarget(band, id, sourceType);
    registerLoadedModuleStateListeners();
    publishRenderGraph();
    updateShellLatency();
    notifyHostOfStateChange();
    return id;
}

bool AvaAudioProcessor::deleteModuleSlot(size_t band,int uid)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size()) return false;
    const auto* target = ava::module_stack::find(moduleStacks[band], uid);
    if (target == nullptr) return false;
    const auto type = target->type;
    if (!ava::module_stack::remove(moduleStacks[band], uid)) return false;
    // All presentations of this processor may have live attachments to the
    // removed module, including the original window and borrowed UNIT views.
    if (uid >= ava::module_stack::originalCount || type == module_order::ana)
        for (auto* editor : getContentEditors()) editor->prepareForProcessorStateRestore();
    // Unbind the owner's automation source before a slot's BP proxy can die.
    invalidateHostSlotTargets();
    if(uid>=ava::module_stack::originalCount) {
        // Slots and module-state observers may point to the copied APVTS.
        // Both listener sets must be detached before destroying the copy.
        clearLoadedModuleStateListeners();
        moduleCopies.erase(uid);
    } else if (type == module_order::ana) {
        clearLoadedModuleStateListeners();
        anaOriginals[band].reset();
    }
    // A deleted tile also loses its host-slot BP binding.  Do this for both
    // originals and copies, without touching any other module or instance.
    auto& owner = getRoutingOwner();
    for (int index = 0; index < assignableHostSlotCount; ++index)
    {
        const auto assigned = owner.getHostSlotTargetId(index);
        int instanceId = 0;
        juce::String local;
        const auto qualified = ava::routing::parseParameterTarget(assigned, instanceId, local);
        if (qualified && instanceId != getRoutingInstanceId()) continue;
        if (!qualified && routingInstance) continue;
        if (!qualified) local = assigned;
        int copyUid = -1;
        juce::String copyParameter;
        size_t moduleBand = 0;
        int moduleUid = -1;
        const bool isDeletedCopyParameter = uid >= ava::module_stack::originalCount
            && ava::module_copy_targets::parse(local, copyUid, copyParameter) && copyUid == uid;
        const bool isDeletedModuleBypass = ava::module_slot_targets::parse(local, moduleBand, moduleUid)
            && moduleBand == band && moduleUid == uid;
        size_t anaBand = 0;
        juce::String anaParameter;
        const bool isDeletedOriginalAnaParameter = uid == ava::module_stack::originalUid(module_order::ana)
            && ava::ana_host_slot_targets::parseOriginal(local, anaBand, anaParameter) && anaBand == band;
        if (isDeletedCopyParameter || isDeletedModuleBypass || isDeletedOriginalAnaParameter)
            owner.clearHostSlotAssignment(index);
    }
    moduleSlotBypassTargets.erase(std::make_pair(band, uid));
    registerLoadedModuleStateListeners();
    publishRenderGraph();
    refreshHostSlotTargets();
    updateShellLatency();
    notifyHostOfStateChange();
    return true;
}

// The MODULES tile activates/deactivates the module AND shows/hides its editor.
// BP remains independent: hiding must not modify slot.enabled or its host target.
// Re-publish the graph and update PDC so switched-off modules do not process audio.
bool AvaAudioProcessor::setModuleSlotShown(size_t band, int uid, bool shown)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size()) return false;
    auto* slot = ava::module_stack::find(moduleStacks[band], uid);
    if (slot == nullptr || slot->shown == shown) return false;
    if (shown && slot->type == module_order::ana && uid < ava::module_stack::originalCount && !anaOriginals[band])
    {
        anaOriginals[band] = createAnaProcessor();
        registerLoadedModuleStateListeners();
        refreshHostSlotTargets();
    }
    slot->shown = shown;
    ava::module_stack::normaliseCells(moduleStacks[band]);
    publishRenderGraph();
    updateShellLatency();
    notifyHostOfStateChange();
    return true;
}

bool AvaAudioProcessor::setModuleSlotEnabled(size_t band,int uid,bool enabled)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if(band>=moduleStacks.size())return false;
    auto* slot=ava::module_stack::find(moduleStacks[band],uid);
    if(slot==nullptr)return false;
    if (slot->enabled == enabled) return false;
    slot->enabled=enabled;
    publishRenderGraph();
    updateShellLatency();
    if (auto target = moduleSlotBypassTargets.find(std::make_pair(band, uid));
        target != moduleSlotBypassTargets.end())
        target->second->sendValueChangedMessageToListeners(target->second->getValue());
    notifyHostOfStateChange();
    return true;
}

bool AvaAudioProcessor::moveModuleSlots(size_t band,const std::vector<int>& order)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if(band>=moduleStacks.size()||!ava::module_stack::reorder(moduleStacks[band],order))return false;
    ava::module_stack::normaliseCells(moduleStacks[band]);
    publishRenderGraph();
    updateShellLatency();
    notifyHostOfStateChange();
    return true;
}

bool AvaAudioProcessor::moveModuleToCell(size_t band, int uid, int cell)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const juce::ScopedLock lock(processingLock);
    if (band >= moduleStacks.size() || !juce::isPositiveAndBelow(cell, ava::module_stack::maximumSlotsPerBand)) return false;
    auto& stack = moduleStacks[band];
    auto* source = ava::module_stack::find(stack, uid);
    if (source == nullptr || !source->shown || source->cell == cell) return false;
    for (auto& slot : stack)
        if (slot.shown && slot.cell == cell)
        {
            slot.cell = source->cell;
            break;
        }
    source->cell = cell;
    std::vector<Slot> visible;
    for (const auto& slot : stack)
        if (slot.shown) visible.push_back(slot);
    std::sort(visible.begin(), visible.end(), [](const Slot& a, const Slot& b) { return a.cell < b.cell; });
    size_t index = 0;
    for (auto& slot : stack)
        if (slot.shown) slot = visible[index++];
    publishRenderGraph();
    updateShellLatency();
    notifyHostOfStateChange();
    return true;
}

BlockChainProcessor* AvaAudioProcessor::getCopiedBlockChainProcessor(int uid) noexcept
{
    const auto it=moduleCopies.find(uid);
    return it!=moduleCopies.end()?it->second->blocks.get():nullptr;
}
DynModuleProcessor* AvaAudioProcessor::getCopiedDynProcessor(int uid) noexcept
{
    const auto it=moduleCopies.find(uid);
    return it!=moduleCopies.end()?it->second->dyn.get():nullptr;
}
EqlModuleProcessor* AvaAudioProcessor::getCopiedEqlProcessor(int uid, size_t band) noexcept
{
    const auto it = moduleCopies.find(uid);
    return it != moduleCopies.end() && it->second->eql
        ? it->second->eql->getProcessor(band) : nullptr;
}

juce::MemoryBlock AvaAudioProcessor::ModuleCopy::saveState() const
{
    juce::MemoryBlock state;
    if (blocks) blocks->getStateInformation(state);
    else if (dyn) dyn->getStateInformation(state);
    else if (eql) eql->getStateInformation(state);
    else if (ana) ana->getStateInformation(state);
    return state;
}

bool AvaAudioProcessor::ModuleCopy::restoreState(const juce::MemoryBlock& state)
{
    if (state.isEmpty()) return false;
    const auto* bytes = state.getData();
    const auto size = int(state.getSize());
    if (blocks) return blocks->setStateInformation(bytes, size);
    if (dyn) return dyn->setStateInformation(bytes, size);
    if (ana) return ana->setStateInformation(bytes, size);
    return eql != nullptr && eql->setStateInformation(bytes, size);
}

void AvaAudioProcessor::saveModuleCopies(juce::ValueTree& state) const
{
    juce::var root=asObject();
    put(root,"nextId",nextModuleCopyUid);
    juce::Array<juce::var> bands;
    for(size_t band=0;band<moduleStacks.size();++band) {
        juce::var range=asObject();
        juce::Array<juce::var> slots;
        for(const auto& slot:moduleStacks[band]) {
            juce::var value=asObject();
            put(value,"id",slot.uid);put(value,"type",slot.type);
            put(value,"created",slot.created);put(value,"enabled",slot.enabled);put(value,"shown",slot.shown);
            if (slot.shown) put(value, "cell", slot.cell);
            slots.add(value);
        }
        juce::Array<juce::var> serials;
        for (const auto serial : lastCreatedModuleNumbers[band]) serials.add(serial);
        if (anaOriginals[band]) {
            juce::MemoryBlock bytes;
            anaOriginals[band]->getStateInformation(bytes);
            if (!bytes.isEmpty()) put(range, "anaState", ava::state_text::toBase64(bytes));
        }
        put(range, "slots", juce::var(slots));
        put(range, "lastCreated", juce::var(serials));
        bands.add(range);
    }
    put(root,"bands",juce::var(bands));
    juce::Array<juce::var> copies;
    for(const auto& [id,copy]:moduleCopies) {
        juce::var value=asObject();
        put(value,"id",id);
        put(value,"state",ava::state_text::toBase64(copy->saveState()));
        copies.add(value);
    }
    put(root,"copies",juce::var(copies));
    state.setProperty(moduleStackStateKey,juce::JSON::toString(root,true),nullptr);
}

// Apply saved stack changes without discarding unchanged module processors.
// The same implementation handles project load, host Undo and pasted states:
// new UIDs are created, removed UIDs are released, existing UIDs retain their
// processors and editor attachments.
bool AvaAudioProcessor::restoreModuleCopies(const juce::ValueTree& state)
{
    const auto decoded = ava::module_stack::state::decode(
        state.getProperty(moduleStackStateKey).toString(), moduleStacks.size());
    if (!decoded.has_value()) return false;

    const auto& nextStacks = decoded->stacks;
    const auto& nextCreatedNumbers = decoded->lastCreated;
    const auto nextId = decoded->nextUid;

    // Stage additions before touching live stacks. Reuse the old processor
    // whenever its UID, band and module type are unchanged.
    std::map<int, std::shared_ptr<ModuleCopy>> nextCopies;
    for (const auto& [uid, saved] : decoded->copies)
    {
        const auto found = moduleCopies.find(uid);
        const bool reuse = found != moduleCopies.end()
            && found->second->type == saved.slot.type && found->second->range == saved.band;
        auto copy = reuse ? found->second
            : makeModuleCopy(saved.slot.type, saved.band);
        if (copy == nullptr) return false;
        nextCopies.emplace(uid, std::move(copy));
    }
    for (const auto& [uid, saved] : decoded->copies)
    {
        auto& copy = *nextCopies.at(uid);
        if (const auto previous = moduleCopies.find(uid);
            previous != moduleCopies.end() && previous->second.get() == &copy
            && !saved.state.isEmpty() && saved.state == copy.saveState())
            continue;
        if (!copy.restoreState(saved.state))
            juce::Logger::writeToLog("AVA: retaining settings for module copy " + juce::String(uid));
    }

    // Observers and slot targets must be detached before removed UIDs die.
    // No original module is recreated, and unchanged copies keep their UID.
    const bool copySetChanged = [&]
    {
        if (nextCopies.size() != moduleCopies.size()) return true;
        for (const auto& [uid, copy] : nextCopies)
            if (auto it = moduleCopies.find(uid); it == moduleCopies.end() || it->second != copy)
                return true;
        return false;
    }();
    const auto removesBypassTarget = [&](const auto& entry)
    {
        const auto [band, uid] = entry.first;
        const auto* previous = ava::module_stack::find(moduleStacks[band], uid);
        const auto* next = ava::module_stack::find(nextStacks[band], uid);
        return previous == nullptr || next == nullptr || previous->type != next->type;
    };

    const bool anaSetChanged = [&]
    {
        for (size_t band = 0; band < nextStacks.size(); ++band)
        {
            const auto* slot = ava::module_stack::find(nextStacks[band], ava::module_stack::originalUid(module_order::ana));
            const bool needsProcessor = slot != nullptr && (slot->shown || !decoded->anaOriginalStates[band].isEmpty());
            if (needsProcessor != bool(anaOriginals[band])) return true;
        }
        return false;
    }();
    if (copySetChanged || anaSetChanged)
    {
        for (auto* editor : getContentEditors()) editor->prepareForProcessorStateRestore();
        clearLoadedModuleStateListeners();
    }
    if (copySetChanged || anaSetChanged || std::any_of(moduleSlotBypassTargets.begin(), moduleSlotBypassTargets.end(), removesBypassTarget))
        invalidateHostSlotTargets();
    std::erase_if(moduleSlotBypassTargets, removesBypassTarget);
    for (size_t band = 0; band < nextStacks.size(); ++band)
        moduleStacks[band] = nextStacks[band];
    for (size_t band = 0; band < moduleStacks.size(); ++band)
        for (const auto& slot : moduleStacks[band])
            registerModuleSlotBypassTarget(band, slot.uid, slot.type);
    for (size_t band = 0; band < nextCreatedNumbers.size(); ++band)
        lastCreatedModuleNumbers[band] = nextCreatedNumbers[band];
    clearLoadedModuleStateListeners();
    for (size_t band = 0; band < nextStacks.size(); ++band) {
        const auto* slot = ava::module_stack::find(nextStacks[band], ava::module_stack::originalUid(module_order::ana));
        const auto& bytes = decoded->anaOriginalStates[band];
        if (slot == nullptr || (!slot->shown && bytes.isEmpty())) { anaOriginals[band].reset(); continue; }
        if (!anaOriginals[band]) anaOriginals[band] = createAnaProcessor();
        if (!bytes.isEmpty()) {
            juce::MemoryBlock previous;
            anaOriginals[band]->getStateInformation(previous);
            if (previous != bytes && !anaOriginals[band]->setStateInformation(bytes.getData(), int(bytes.getSize())))
                juce::Logger::writeToLog("AVA: invalid original ANA state");
        }
    }
    moduleCopies = std::move(nextCopies);
    nextModuleCopyUid = nextId;
    return true;
}
