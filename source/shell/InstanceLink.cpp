#include "InstanceLink.h"
#include "Processor.h"
#include "Editor.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "ABCompareSerialization.h"
#include "UnitSyncDelta.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/sibil/Synchronization.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <utility>

// The access shim is the only part of LINK allowed to inspect processor-owned
// module stores. It never exposes an internal pointer to the UI or registry.
class InstanceLinkAccess
{
public:
    static juce::ValueTree captureUnit(AvaAudioProcessor&);
    static bool applyUnit(AvaAudioProcessor&, const juce::ValueTree&);
};

namespace
{
constexpr const char* unitSyncProperties[] {
    AvaAudioProcessor::linkUuidStateKey, AvaAudioProcessor::linkCountStateKey,
    AvaAudioProcessor::linkTargetsStateKey, AvaAudioProcessor::linkSendStateKey,
    AvaAudioProcessor::linkReceiveStateKey,
    AvaAudioProcessor::linkUnitNumberStateKey, AvaAudioProcessor::hostBypassStateKey,
    shell_editor_ui::controlTextureSeedProperty
};

int readUnitNumber(const juce::ValueTree& state)
{
    return juce::jlimit(1, InstanceLinkRegistry::maxUnitNumber,
                        int(state.getProperty(AvaAudioProcessor::linkUnitNumberStateKey, 1)));
}

bool canTransfer(const juce::ValueTree& state, const char* direction)
{
    return bool(state.getProperty(direction, false));
}
}

juce::ValueTree InstanceLinkAccess::captureUnit(AvaAudioProcessor& processor)
{
    juce::MemoryBlock data;
    processor.getStateInformation(data);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), static_cast<int>(data.getSize()));
    if (xml == nullptr) return {};
    auto state = juce::ValueTree::fromXml(*xml);
    for (const auto* key : unitSyncProperties) state.removeProperty(key, nullptr);
    shell_state_serialization::removeABCompareStateProperties(state);
    return state;
}

bool InstanceLinkAccess::applyUnit(AvaAudioProcessor& target, const juce::ValueTree& state)
{
    const auto xml = state.createXml();
    if (xml == nullptr) return false;
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary(*xml, data);
    return target.restoreStateInformation(data.getData(), static_cast<int>(data.getSize()), false, false);
}

namespace
{
using NodeMap = std::map<int, int>;
using RoutingState = ava::routing::State;

NodeMap matchRouting(const RoutingState& from, const RoutingState& to)
{
    NodeMap result {{from.rootInstanceId, to.rootInstanceId}};
    NodeMap byPosition;
    const auto match = [&](const auto& self, int source, int target) -> bool
    {
        if (source == 0 || target == 0) return source == target;
        const auto* a = ava::routing::findStateNode(from.nodes, source);
        const auto* b = ava::routing::findStateNode(to.nodes, target);
        if (a == nullptr || b == nullptr || a->container != b->container) return false;
        byPosition.emplace(source, target);
        return self(self, a->serialNext, b->serialNext)
            && self(self, a->parallelNext, b->parallelNext)
            && self(self, a->groupNext, b->groupNext);
    };
    if (match(match, from.entryInstanceId, to.entryInstanceId)
        && byPosition.at(from.rootInstanceId) == to.rootInstanceId)
        return byPosition;

    // A name is a useful identity across differently arranged units only
    // when it identifies exactly one node in each of them.
    for (const auto& [id, name] : from.names)
    {
        if (id == from.rootInstanceId
            || std::count_if(from.names.begin(), from.names.end(),
                [&](const auto& node) { return node.second == name; }) != 1)
            continue;
        int candidate = 0;
        for (const auto& [local, localName] : to.names)
            if (localName == name)
            {
                if (candidate != 0) { candidate = 0; break; }
                candidate = local;
            }
        if (candidate != 0 && candidate != to.rootInstanceId) result.emplace(id, candidate);
    }
    return result;
}

int nodeOnTarget(const NodeMap& mapping, const RoutingState& from, const RoutingState& to, int id)
{
    if (id == 0) return 0;
    if (const auto found = mapping.find(id); found != mapping.end()
        && ava::routing::findStateNode(to.nodes, found->second) != nullptr) return found->second;
    const auto* node = ava::routing::findStateNode(from.nodes, id);
    if (node == nullptr || !node->container) return 0;
    const auto child = nodeOnTarget(mapping, from, to, node->serialNext);
    for (const auto& local : to.nodes)
        if (local.container && local.serialNext == child) return local.id;
    return 0;
}

int findNamedInstance(const RoutingState& state, const juce::String& name)
{
    if (name.isEmpty()) return 0;
    int result = 0;
    for (const auto& node : state.nodes)
        if (!node.container && ava::routing::getDisplayName(state, node.id) == name)
        {
            if (result != 0) return 0;
            result = node.id;
        }
    return result;
}

int namedRoutingTarget(const RoutingState& from, const RoutingState& to, int id)
{
    const auto* node = ava::routing::findStateNode(from.nodes, id);
    if (node == nullptr) return 0;
    if (!node->container)
        return findNamedInstance(to, ava::routing::getDisplayName(from, id));
    const auto child = namedRoutingTarget(from, to, node->serialNext);
    for (const auto& candidate : to.nodes)
        if (candidate.container && candidate.serialNext == child) return candidate.id;
    return 0;
}

juce::ValueTree routingProcessors(const juce::ValueTree& unit)
{
    const auto xml = juce::XmlDocument::parse(unit.getProperty(ava::routing::processorStatesKey).toString());
    return xml != nullptr ? juce::ValueTree::fromXml(*xml) : juce::ValueTree("routing_processors");
}

bool isLocalUnitProperty(const juce::Identifier& key)
{
    const auto name = key.toString();
    return name.startsWith("ava.routing.") || name.startsWith("ava.link.")
        || name.startsWith("ava.host_slot.");
}

juce::ValueTree processorSettings(const juce::ValueTree& unit, const juce::ValueTree& children, int id, int root)
{
    auto state = id == root ? unit.createCopy() : ava::unit_sync::decode(
        children.getChildWithProperty("id", juce::String(id)).getProperty("state").toString());
    if (!state.isValid()) return {};
    for (int i = state.getNumProperties(); --i >= 0;)
        if (const auto name = state.getPropertyName(i); isLocalUnitProperty(name))
            state.removeProperty(name, nullptr);
    shell_state_serialization::removeABCompareStateProperties(state);
    for (int i = state.getNumChildren(); --i >= 0;)
        if (state.getChild(i).getProperty("id").toString().startsWith(AvaAudioProcessor::paramHostSlotPrefix))
            state.removeChild(i, nullptr);
    return state;
}

bool mergeUnit(const juce::ValueTree& before, const juce::ValueTree& after,
               juce::ValueTree& target, const NodeMap& mapping)
{
    const auto previous = ava::routing::readState(before);
    const auto fresh = ava::routing::readState(after);
    const auto local = ava::routing::readState(target);
    const auto oldChildren = routingProcessors(before);
    const auto newChildren = routingProcessors(after);
    auto localChildren = routingProcessors(target);
    bool changed = false;
    bool childrenChanged = false;
    for (const auto& [id, dest] : mapping)
    {
        const auto* oldNode = ava::routing::findStateNode(previous.nodes, id);
        const auto* nextNode = ava::routing::findStateNode(fresh.nodes, id);
        const auto* localNode = ava::routing::findStateNode(local.nodes, dest);
        if (oldNode == nullptr || nextNode == nullptr || localNode == nullptr
            || oldNode->container || nextNode->container || localNode->container) continue;

        const auto oldState = processorSettings(before, oldChildren, id, previous.rootInstanceId);
        const auto newState = processorSettings(after, newChildren, id, fresh.rootInstanceId);
        if (dest == local.rootInstanceId)
            changed |= ava::unit_sync::merge(oldState, newState, target);
        else
        {
            auto item = localChildren.getChildWithProperty("id", juce::String(dest));
            if (!item.isValid()) continue;
            auto state = ava::unit_sync::decode(item.getProperty("state").toString());
            if (ava::unit_sync::merge(oldState, newState, state))
            {
                item.setProperty("state", ava::unit_sync::encode(state), nullptr);
                childrenChanged = true;
            }
        }
    }
    if (childrenChanged)
        if (const auto xml = localChildren.createXml())
        {
            target.setProperty(ava::routing::processorStatesKey, xml->toString(), nullptr);
            changed = true;
        }
    return changed;
}
}

struct InstanceLinkRegistry::Impl
{
    // The processor destructor detaches before touching its owned state.
    // Protect that interval without holding the registry lock while acquiring
    // routing/runtime handles or processor locks.
    struct RootLifetime
    {
        std::mutex mutex;
        AvaAudioProcessor* processor = nullptr;
    };
    struct Entry
    {
        AvaAudioProcessor* processor = nullptr;
        std::shared_ptr<RootLifetime> lifetime;
        uint64_t observedRevision = 0;
        uint64_t observedViewRevision = 0;
        Activity activity;
        ava::host::FxLocation hostLocation;
        juce::String pluginUuid() const
        {
            return processor->getValueTreeState().state.getProperty(AvaAudioProcessor::linkUuidStateKey).toString();
        }
        juce::String hostUuid() const
        {
            return hostLocation.project != 0 && hostLocation.fxGuid.isNotEmpty()
                ? "fx:" + hostLocation.fxGuid : juce::String();
        }
        bool acceptsPeer(const Entry& other) const
        {
            return hostLocation.project == 0 || other.hostLocation.project == 0
                || hostLocation.project == other.hostLocation.project;
        }
        juce::String linkIdentity(const Entry& other) const
        {
            const auto guid = other.hostUuid();
            return hostLocation.project != 0 && guid.isNotEmpty() ? guid : other.pluginUuid();
        }
        struct Destination
        {
            juce::ValueTree unitBaseline;
            NodeMap nodes;
            struct PendingRoutingEdit
            {
                RoutingEdit edit;
                RoutingState before;
                int first = 0, second = 0, added = 0;
                bool removed = false;
                juce::String addedName;
            };
            std::vector<PendingRoutingEdit> routingEdits;
        };
        std::map<uint64_t, Destination> linked;
    };
    mutable std::mutex mutex;
    uint32_t lastHostRefresh = 0;
    uint64_t nextId = 1;
    std::map<uint64_t, Entry> entries;
    struct DetachedUnit
    {
        ava::host::FxLocation location;
        int number = 1;
        uint32_t detachedAt = 0;
        juce::String uuid;
    };
    std::map<uint64_t, DetachedUnit> detachedUnits;
};

InstanceLinkRegistry::InstanceLinkRegistry() : impl(std::make_unique<Impl>()) {}

InstanceLinkRegistry::~InstanceLinkRegistry()
{
    stopTimer();
}

void InstanceLinkRegistry::refreshHostLocations()
{
    const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages == nullptr || !messages->isThisTheMessageThread()) return;
    std::vector<std::pair<uint64_t, std::shared_ptr<Impl::RootLifetime>>> roots;
    {
        std::lock_guard lock(impl->mutex);
        for (const auto& [id, entry] : impl->entries)
            if (entry.lifetime) roots.emplace_back(id, entry.lifetime);
    }
    for (const auto& [id, root] : roots)
    {
        std::lock_guard lifetimeLock(root->mutex);
        if (root->processor == nullptr) continue;
        const auto& context = root->processor->getHostTrackContext();
        auto location = context.getFxLocation();
        std::vector<std::pair<uint64_t, Impl::DetachedUnit>> detached;
        {
            std::lock_guard lock(impl->mutex);
            if (const auto entry = impl->entries.find(id); entry != impl->entries.end())
                entry->second.hostLocation = location;
            for (auto it = impl->detachedUnits.begin(); it != impl->detachedUnits.end();)
            {
                const auto& saved = it->second.location;
                if (location.project != 0 && location.project == saved.project
                    && location.fxGuid.isNotEmpty() && location.fxGuid == saved.fxGuid)
                    it = impl->detachedUnits.erase(it);
                else
                {
                    if (location.project != 0 && location.project == saved.project)
                        detached.emplace_back(it->first, it->second);
                    ++it;
                }
            }
        }
        for (const auto& [detachedId, saved] : detached)
        {
            auto number = saved.location.trackNumber;
            auto position = saved.location.chainPosition;
            const auto status = context.getFxStatus(saved.location, &number, &position);
            std::lock_guard lock(impl->mutex);
            if (const auto it = impl->detachedUnits.find(detachedId); it != impl->detachedUnits.end())
            {
                it->second.location.status = status;
                it->second.location.trackNumber = number;
                it->second.location.chainPosition = position;
                if (status.offline != 1 && juce::Time::getMillisecondCounter() - saved.detachedAt >= 2000)
                    impl->detachedUnits.erase(it);
            }
        }
    }
    impl->lastHostRefresh = juce::Time::getMillisecondCounter();
}

void InstanceLinkRegistry::timerCallback()
{
    if (juce::Time::getMillisecondCounter() - impl->lastHostRefresh >= 500)
        refreshHostLocations();
    std::vector<std::shared_ptr<Impl::RootLifetime>> roots;
    {
        std::lock_guard lock(impl->mutex);
        for (const auto& [id, entry] : impl->entries)
        {
            juce::ignoreUnused(id);
            if (entry.lifetime) roots.push_back(entry.lifetime);
        }
    }
    for (const auto& root : roots)
    {
        std::lock_guard lifetimeLock(root->mutex);
        if (root->processor == nullptr) continue;
        poll(root->processor->getLinkSessionId());
        ava::modules::sibil::syncRouting(*root->processor);
    }
}

InstanceLinkRegistry& InstanceLinkRegistry::instance()
{
    static InstanceLinkRegistry registry;
    return registry;
}

uint64_t InstanceLinkRegistry::attach(AvaAudioProcessor& processor)
{
    std::lock_guard lock(impl->mutex);
    const auto id = impl->nextId++;
    Impl::Entry entry;
    entry.processor = &processor;
    entry.lifetime = std::make_shared<Impl::RootLifetime>();
    entry.lifetime->processor = &processor;
    impl->entries.emplace(id, std::move(entry));
    if (!isTimerRunning()) startTimerHz(60);
    return id;
}

void InstanceLinkRegistry::detach(uint64_t id)
{
    if (id == 0) return;
    std::shared_ptr<Impl::RootLifetime> lifetime;
    {
        std::lock_guard lock(impl->mutex);
        const auto it = impl->entries.find(id);
        if (it == impl->entries.end()) return;
        lifetime = it->second.lifetime;
    }
    std::unique_lock<std::mutex> lifetimeLock;
    if (lifetime) lifetimeLock = std::unique_lock(lifetime->mutex);
    std::lock_guard lock(impl->mutex);
    if (const auto it = impl->entries.find(id); it != impl->entries.end()
        && it->second.hostLocation.project != 0
        && it->second.hostLocation.fxGuid.isNotEmpty())
        impl->detachedUnits[id] = {it->second.hostLocation,
            readUnitNumber(it->second.processor->getValueTreeState().state), juce::Time::getMillisecondCounter(),
            it->second.pluginUuid()};
    if (lifetime) lifetime->processor = nullptr;
    impl->entries.erase(id);
    ava::modules::sibil::forgetRouting(id);
    for (auto& [peerId, peer] : impl->entries)
    {
        juce::ignoreUnused(peerId);
        peer.linked.erase(id);
    }
    if (impl->entries.empty())
    {
        impl->detachedUnits.clear();
        stopTimer();
    }
}

bool InstanceLinkRegistry::visitUnit(uint64_t source, uint64_t target,
                                     const std::function<void(AvaAudioProcessor&)>& visitor)
{
    std::shared_ptr<Impl::RootLifetime> lifetime;
    {
        std::lock_guard lock(impl->mutex);
        const auto from = impl->entries.find(source), to = impl->entries.find(target);
        if (from == impl->entries.end() || to == impl->entries.end()
            || !from->second.acceptsPeer(to->second) || !to->second.lifetime
            || to->second.hostLocation.status.offline == 1) return false;
        lifetime = to->second.lifetime;
    }
    std::lock_guard lock(lifetime->mutex);
    if (lifetime->processor == nullptr) return false;
    visitor(*lifetime->processor);
    return true;
}

std::vector<InstanceLinkRegistry::NavigationUnit> InstanceLinkRegistry::navigationUnits(uint64_t source)
{
    std::vector<NavigationUnit> result;
    std::lock_guard lock(impl->mutex);
    const auto from = impl->entries.find(source);
    if (from == impl->entries.end()) return result;
    const auto append = [&](uint64_t id, const Impl::Entry& entry)
    {
        const auto& status = entry.hostLocation.status;
        const bool fallback = entry.hostLocation.project == 0 && status.bypass < 0
            && entry.processor->getBypassParameter() != nullptr;
        result.push_back({id, readUnitNumber(entry.processor->getValueTreeState().state),
            fallback ? int(entry.processor->isHostBypassed()) : status.bypass,
            status.offline == 1, status.offline != 1 && (fallback || (status.canSetBypass && status.offline == 0)),
            entry.pluginUuid(), entry.hostLocation.trackNumber, entry.hostLocation.chainPosition});
    };
    append(source, from->second);
    for (const auto& [id, entry] : impl->entries)
        if (id != source && from->second.acceptsPeer(entry)) append(id, entry);
    const auto project = from->second.hostLocation.project;
    if (project != 0)
        for (const auto& [id, saved] : impl->detachedUnits)
            if (saved.location.project == project && saved.location.status.offline == 1)
            {
                const auto duplicate = std::any_of(impl->entries.begin(), impl->entries.end(), [&](const auto& item)
                {
                    const auto& location = item.second.hostLocation;
                    return location.project == project && location.fxGuid == saved.location.fxGuid;
                });
                if (!duplicate) result.push_back({id, saved.number, saved.location.status.bypass, true, false, saved.uuid, saved.location.trackNumber, saved.location.chainPosition});
            }
    return result;
}

bool InstanceLinkRegistry::isUnitOffline(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    if (const auto it = impl->entries.find(unit); it != impl->entries.end())
        return it->second.hostLocation.status.offline == 1;
    return impl->detachedUnits.contains(unit);
}

int InstanceLinkRegistry::unitHostBypass(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    if (const auto it = impl->entries.find(unit); it != impl->entries.end())
    {
        const auto& location = it->second.hostLocation;
        if (location.project == 0 && location.status.bypass < 0
            && it->second.processor->getBypassParameter() != nullptr)
            return int(it->second.processor->isHostBypassed());
        return location.status.bypass;
    }
    if (const auto it = impl->detachedUnits.find(unit); it != impl->detachedUnits.end())
        return it->second.location.status.bypass;
    return -1;
}

void InstanceLinkRegistry::setUnitHostBypass(AvaAudioProcessor& source, uint64_t target, bool bypass)
{
    ava::host::FxLocation location;
    {
        std::lock_guard lock(impl->mutex);
        const auto from = impl->entries.find(source.getLinkSessionId());
        const auto to = impl->entries.find(target);
        if (from == impl->entries.end() || to == impl->entries.end()
            || !from->second.acceptsPeer(to->second) || to->second.hostLocation.status.offline == 1) return;
        location = to->second.hostLocation;
    }
    if (location.project == 0 && location.status.bypass < 0)
    {
        // Standard parameter edits use the selected live processor, not the
        // window owner's processor. visitUnit pins its lifetime during the edit.
        visitUnit(source.getLinkSessionId(), target,
                  [bypass](AvaAudioProcessor& processor) { processor.setHostBypassed(bypass); });
        return;
    }
    // Native REAPER setters may synchronously change the plugin lifecycle.
    // Never call them with the registry/lifetime mutex held.
    if (location.status.offline == 0 && location.status.canSetBypass)
        source.getHostTrackContext().setFxBypass(location, bypass);
}

std::vector<InstanceLinkRegistry::Peer> InstanceLinkRegistry::peers(uint64_t source)
{
    std::vector<Peer> result;
    std::lock_guard lock(impl->mutex);
    reconcileSavedLinks();
    const auto sender = impl->entries.find(source);
    if (sender == impl->entries.end()) return result;
    for (const auto& [id, entry] : impl->entries)
        if (id != source && sender->second.acceptsPeer(entry))
        {
            const auto& state = entry.processor->getValueTreeState().state;
            auto name = formatUnitNumber(readUnitNumber(state));
            const auto track = entry.hostLocation.trackName.replaceCharacters("\r\n", "  ").trim();
            if (entry.hostLocation.project != 0 && track.isNotEmpty())
                name += "\n" + track.toUpperCase();
            result.push_back({id, std::move(name), sender->second.linked.contains(id),
                sender->second.linkIdentity(entry), entry.pluginUuid(), entry.linked.contains(source)});
        }
    return result;
}

namespace
{
juce::StringArray readUnitLinkTargets(const juce::ValueTree& state)
{
    const auto text = state.getProperty(AvaAudioProcessor::linkTargetsStateKey).toString();
    juce::StringArray targets;
    int start = 0;
    for (;;)
    {
        const auto end = text.indexOfChar(start, ';');
        targets.add(end < 0 ? text.substring(start) : text.substring(start, end));
        if (end < 0) break;
        start = end + 1;
    }
    return targets;
}
int readUnitLinkCount(const juce::ValueTree& state)
{
    return juce::jlimit(1, InstanceLinkRegistry::maxUnitLinks,
        int(state.getProperty(AvaAudioProcessor::linkCountStateKey, readUnitLinkTargets(state).size())));
}
juce::StringArray sizedUnitLinkTargets(const juce::ValueTree& state, int count)
{
    auto targets = readUnitLinkTargets(state);
    while (targets.size() < count) targets.add(juce::String());
    if (targets.size() > count) targets.removeRange(count, targets.size() - count);
    return targets;
}
}

int InstanceLinkRegistry::unitLinkCount(uint64_t source)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(source);
    return it == impl->entries.end() ? 1 : readUnitLinkCount(it->second.processor->getValueTreeState().state);
}

juce::StringArray InstanceLinkRegistry::unitLinkTargets(uint64_t source)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(source);
    if (it == impl->entries.end()) return { juce::String() };
    const auto& state = it->second.processor->getValueTreeState().state;
    return sizedUnitLinkTargets(state, readUnitLinkCount(state));
}

bool InstanceLinkRegistry::linkDraggedUnit(uint64_t source, uint64_t target)
{
    if (source == target) return false;
    std::lock_guard lock(impl->mutex);
    reconcileSavedLinks();
    const auto from = impl->entries.find(source), to = impl->entries.find(target);
    if (from == impl->entries.end() || to == impl->entries.end()
        || !from->second.acceptsPeer(to->second))
        return false;
    auto& senderState = from->second.processor->parameters.state;
    auto& receiverState = to->second.processor->parameters.state;
    const auto uuid = from->second.linkIdentity(to->second);
    auto targets = sizedUnitLinkTargets(senderState, readUnitLinkCount(senderState));
    if (!targets.contains(uuid) && !targets.contains(to->second.pluginUuid()))
    {
        const auto free = targets.indexOf(juce::String());
        if (free >= 0) targets.set(free, uuid);
        else if (targets.size() < maxUnitLinks) targets.add(uuid);
        else return false;
        senderState.setProperty(AvaAudioProcessor::linkCountStateKey, targets.size(), nullptr);
        senderState.setProperty(AvaAudioProcessor::linkTargetsStateKey, targets.joinIntoString(";"), nullptr);
    }
    const bool newSend = !bool(senderState.getProperty(AvaAudioProcessor::linkSendStateKey, false));
    const bool newReceive = !bool(receiverState.getProperty(AvaAudioProcessor::linkReceiveStateKey, false));
    senderState.setProperty(AvaAudioProcessor::linkSendStateKey, true, nullptr);
    receiverState.setProperty(AvaAudioProcessor::linkReceiveStateKey, true, nullptr);
    reconcileSavedLinks();
    if (newSend || newReceive)
        for (auto& [id, entry] : impl->entries)
        {
            for (auto& [destination, relation] : entry.linked)
                if ((newSend && id == source) || (newReceive && destination == target))
                {
                    relation.unitBaseline = InstanceLinkAccess::captureUnit(*entry.processor);
                    relation.routingEdits.clear();
                }
        }
    return true;
}

bool InstanceLinkRegistry::editRouting(AvaAudioProcessor& processor, RoutingEdit edit, int first, int second)
{
    auto& root = processor.getRoutingOwner();
    auto& tree = root.getValueTreeState().state;
    const auto before = ava::routing::readState(tree);
    if (!edit(tree, first, second)) return false;
    const auto after = ava::routing::readState(tree);
    const auto added = after.nextInstanceId != before.nextInstanceId ? before.nextInstanceId : 0;
    const bool removed = ava::routing::findStateNode(after.nodes, first) == nullptr;
    const auto addedName = added != 0 ? ava::routing::getDisplayName(after, added) : juce::String {};
    std::lock_guard lock(impl->mutex);
    const auto entry = impl->entries.find(root.getLinkSessionId());
    if (entry != impl->entries.end() && canTransfer(tree, AvaAudioProcessor::linkSendStateKey))
        for (auto& [id, relation] : entry->second.linked)
            if (const auto target = impl->entries.find(id); target != impl->entries.end()
                && canTransfer(target->second.processor->parameters.state, AvaAudioProcessor::linkReceiveStateKey))
                relation.routingEdits.push_back({edit, before, first, second, added, removed, addedName});
    return true;
}

bool InstanceLinkRegistry::isSendEnabled(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(unit);
    return it != impl->entries.end() && canTransfer(it->second.processor->parameters.state, AvaAudioProcessor::linkSendStateKey);
}

void InstanceLinkRegistry::setSendEnabled(uint64_t unit, bool enabled)
{
    std::lock_guard lock(impl->mutex);
    reconcileSavedLinks();
    const auto it = impl->entries.find(unit);
    if (it == impl->entries.end()) return;
    auto& entry = it->second;
    auto& state = entry.processor->getValueTreeState().state;
    if (bool(state.getProperty(AvaAudioProcessor::linkSendStateKey, false)) == enabled) return;
    state.setProperty(AvaAudioProcessor::linkSendStateKey, enabled, nullptr);
    if (enabled)
        for (auto& [id, relation] : entry.linked)
        {
            juce::ignoreUnused(id);
            relation.unitBaseline = InstanceLinkAccess::captureUnit(*entry.processor);
            relation.routingEdits.clear();
        }
}

InstanceLinkRegistry::Activity InstanceLinkRegistry::activity(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(unit);
    return it != impl->entries.end() ? it->second.activity : Activity {};
}

bool InstanceLinkRegistry::isReceiveEnabled(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(unit);
    return it != impl->entries.end() && canTransfer(it->second.processor->parameters.state, AvaAudioProcessor::linkReceiveStateKey);
}

void InstanceLinkRegistry::setReceiveEnabled(uint64_t unit, bool enabled)
{
    std::lock_guard lock(impl->mutex);
    reconcileSavedLinks();
    const auto it = impl->entries.find(unit);
    if (it == impl->entries.end()) return;
    auto& state = it->second.processor->getValueTreeState().state;
    if (bool(state.getProperty(AvaAudioProcessor::linkReceiveStateKey, false)) == enabled) return;
    state.setProperty(AvaAudioProcessor::linkReceiveStateKey, enabled, nullptr);
    if (enabled)
        for (auto& [source, sender] : impl->entries)
            if (const auto relation = sender.linked.find(unit); relation != sender.linked.end())
            {
                relation->second.unitBaseline = InstanceLinkAccess::captureUnit(*sender.processor);
                relation->second.routingEdits.clear();
            }
}

int InstanceLinkRegistry::unitNumber(uint64_t unit)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(unit);
    return it != impl->entries.end()
        ? readUnitNumber(it->second.processor->parameters.state) : 1;
}

juce::String InstanceLinkRegistry::formatUnitNumber(int number)
{
    return juce::String(number).paddedLeft('0', 2);
}

void InstanceLinkRegistry::setUnitNumber(uint64_t unit, int number)
{
    std::lock_guard lock(impl->mutex);
    const auto it = impl->entries.find(unit);
    if (it == impl->entries.end()) return;
    auto& state = it->second.processor->parameters.state;
    const auto next = juce::jlimit(1, maxUnitNumber, number);
    if (readUnitNumber(state) != next)
        state.setProperty(AvaAudioProcessor::linkUnitNumberStateKey, next, nullptr);
}

void InstanceLinkRegistry::linkUnlocked(uint64_t source, uint64_t target)
{
    auto from = impl->entries.find(source), to = impl->entries.find(target);
    if (from == impl->entries.end() || to == impl->entries.end()
        || from->second.linked.contains(target)) return;
    auto& relation = from->second.linked[target];
    relation.unitBaseline = InstanceLinkAccess::captureUnit(*from->second.processor);
    relation.nodes = matchRouting(ava::routing::readState(from->second.processor->parameters.state),
                                  ava::routing::readState(to->second.processor->parameters.state));
}

void InstanceLinkRegistry::reconcileSavedLinks()
{
    std::map<juce::String, uint64_t> byUuid;
    std::map<std::pair<uintptr_t, juce::String>, uint64_t> byHostUuid;
    for (auto& [id, entry] : impl->entries)
    {
        auto& state = entry.processor->getValueTreeState().state;
        auto uuid = state.getProperty(AvaAudioProcessor::linkUuidStateKey).toString();
        if (uuid.isEmpty() || byUuid.contains(uuid))
        {
            // Host track duplication can clone the entire plugin state.
            // Never let two live AVAs share the same routing identity.
            const bool clonedUnit = uuid.isNotEmpty();
            uuid = juce::Uuid().toString();
            state.setProperty(AvaAudioProcessor::linkUuidStateKey, uuid, nullptr);
            // Host duplication copies the entire chunk. A detected new UNIT
            // gets a new texture seed; repairing a missing UUID does not.
            if (clonedUnit)
                state.setProperty(shell_editor_ui::controlTextureSeedKey,
                                  shell_editor_ui::newControlTextureSeed(), nullptr);
            state.removeProperty(AvaAudioProcessor::linkTargetsStateKey, nullptr);
        }
        byUuid[uuid] = id;
        if (const auto guid = entry.hostUuid(); guid.isNotEmpty())
        {
            const auto [peer, inserted] = byHostUuid.emplace(std::make_pair(entry.hostLocation.project, guid), id);
            if (!inserted) peer->second = 0;
        }
    }

    for (auto& [id, entry] : impl->entries)
    {
        auto& state = entry.processor->getValueTreeState().state;
        const auto uuids = sizedUnitLinkTargets(state, readUnitLinkCount(state));
        std::set<uint64_t> desired;
        for (const auto& saved : uuids)
        {
            const auto uuid = saved.trim();
            uint64_t target = 0;
            if (uuid.startsWith("fx:"))
            {
                if (const auto peer = byHostUuid.find({entry.hostLocation.project, uuid}); peer != byHostUuid.end())
                    target = peer->second;
            }
            else if (const auto peer = byUuid.find(uuid); peer != byUuid.end())
                target = peer->second;
            if (target != 0 && target != id && entry.acceptsPeer(impl->entries.at(target)))
                desired.insert(target);
        }
        std::erase_if(entry.linked, [&desired](const auto& link) { return !desired.contains(link.first); });
        for (auto target : desired)
            linkUnlocked(id, target);
    }
}

void InstanceLinkRegistry::poll(uint64_t source)
{
    // The processor-lifetime registry timer runs on the message thread,
    // independently of plugin windows. No dispatch runs on the audio thread.
    std::lock_guard lock(impl->mutex);
    reconcileSavedLinks();
    const auto sender = impl->entries.find(source);
    if (sender == impl->entries.end() || sender->second.processor == nullptr) return;
    if (sender->second.linked.empty()) return;
    auto& entry = sender->second;
    const auto revision = entry.processor->getStateRevision();
    const auto viewRevision = entry.processor->getRoutingOwner().viewStateRevision.load(std::memory_order_relaxed);
    const bool audioChanged = revision != entry.observedRevision;
    const bool viewEdited = viewRevision != entry.observedViewRevision;
    const bool pending = std::any_of(entry.linked.begin(), entry.linked.end(),
        [] (const auto& link) { return !link.second.routingEdits.empty(); });
    if (!audioChanged && !viewEdited && !pending) return;
    entry.observedRevision = revision;
    entry.observedViewRevision = viewRevision;

    juce::ValueTree unitSnapshot;
    for (auto& [receiverId, relation] : entry.linked)
    {
        const auto receiver = impl->entries.find(receiverId);
        if (receiver == impl->entries.end() || !receiver->second.processor) continue;
        auto& recipient = receiver->second;
        if (!audioChanged && !viewEdited && relation.routingEdits.empty()) continue;
        if (!unitSnapshot.isValid()) unitSnapshot = InstanceLinkAccess::captureUnit(*entry.processor);
        if (!unitSnapshot.isValid()) continue;
        const auto previous = std::exchange(relation.unitBaseline, unitSnapshot);
        auto routingEdits = std::exchange(relation.routingEdits, {});
        if (!canTransfer(entry.processor->parameters.state, AvaAudioProcessor::linkSendStateKey)
            || !canTransfer(recipient.processor->parameters.state, AvaAudioProcessor::linkReceiveStateKey))
            continue;

        auto& target = *recipient.processor;
        bool routingChanged = false;
        for (const auto& action : routingEdits)
        {
            auto& tree = target.parameters.state;
            const auto local = ava::routing::readState(tree);
            if (action.added != 0)
                if (const auto existing = findNamedInstance(local, action.addedName); existing != 0)
                {
                    relation.nodes[action.added] = existing;
                    continue;
                }
            const auto resolve = [&](int id)
            {
                return action.added != 0 || action.removed
                    ? namedRoutingTarget(action.before, local, id)
                    : nodeOnTarget(relation.nodes, action.before, local, id);
            };
            const auto first = resolve(action.first);
            const auto second = resolve(action.second);
            if (first == 0 || (second == 0 && action.second != 0)) continue;
            if (!action.edit(tree, first, second)) continue;
            routingChanged = true;
            if (action.removed) relation.nodes.erase(action.first);
            if (action.added != 0)
            {
                relation.nodes[action.added] = local.nextInstanceId;
                ava::routing::renameInstance(tree, local.nextInstanceId, action.addedName, true);
            }
            target.synchronizeRouting();
            for (auto* editor : target.getContentEditors()) editor->requestStructureRestoreResync();
        }

        if (previous.isValid())
        {
            const auto oldRouting = ava::routing::readState(previous);
            const auto newRouting = ava::routing::readState(unitSnapshot);
            if (oldRouting.rootBypassed != newRouting.rootBypassed)
            {
                const auto root = nodeOnTarget(relation.nodes, newRouting,
                    ava::routing::readState(target.parameters.state), newRouting.rootInstanceId);
                if (root != 0)
                    target.setRoutingInstanceBypassValue(root, newRouting.rootBypassed);
            }
            if (routingEdits.empty())
                for (const auto& node : newRouting.nodes)
                {
                    const auto* old = ava::routing::findStateNode(oldRouting.nodes, node.id);
                    if (old == nullptr || old->compensated == node.compensated) continue;
                    const auto local = nodeOnTarget(relation.nodes, newRouting,
                        ava::routing::readState(target.parameters.state), node.id);
                    if (local != 0)
                        routingChanged |= ava::routing::setGroupCompensated(target.parameters.state, local, node.compensated);
                }
            if (routingChanged && routingEdits.empty()) target.synchronizeRouting();
        }

        auto merged = InstanceLinkAccess::captureUnit(target);
        // Capture omits local SYNC settings for comparison. Restore them
        // from the recipient before passing the merged result to APVTS.
        for (const auto* key : unitSyncProperties)
            if (target.parameters.state.hasProperty(key))
                merged.setProperty(key, target.parameters.state.getProperty(key), nullptr);
        const bool stateChanged = mergeUnit(previous, unitSnapshot, merged, relation.nodes);
        if (stateChanged && InstanceLinkAccess::applyUnit(target, merged))
        {
            if (audioChanged) target.notifyHostOfStateChange();
            else target.notifyHostOfViewChange();
        }
        if (routingChanged || stateChanged)
        {
            const auto now = juce::Time::getMillisecondCounter();
            entry.activity.sentAt = now;
            recipient.activity.receivedAt = now;
            rebaseRecipient(receiverId);
        }
    }
}

void InstanceLinkRegistry::rebaseRecipient(uint64_t recipient)
{
    auto& entry = impl->entries.at(recipient);
    auto& target = *entry.processor;
    juce::ValueTree unitSnapshot;
    for (auto& [outgoingId, outgoing] : entry.linked)
    {
        juce::ignoreUnused(outgoingId);
        if (!unitSnapshot.isValid()) unitSnapshot = InstanceLinkAccess::captureUnit(target);
        outgoing.unitBaseline = unitSnapshot;
    }
    entry.observedRevision = target.getStateRevision();
    entry.observedViewRevision = target.getRoutingOwner().viewStateRevision.load(std::memory_order_relaxed);
}
