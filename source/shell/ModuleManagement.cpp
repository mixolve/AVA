#include "Processor.h"
#include "../modules/ana/Processor.h"
#include "../modules/ana/View.h"
#include "Editor.h"
#include "HostChangeDetails.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dyn/Processor.h"
#include "../routing/Runtime.h"
#include "EditorPreferences.h"
#include "EditorStateSchema.h"
#include "ModuleCopyTargets.h"
#include "AnaHostSlotTargets.h"
#include "../crossover/UiStateSchema.h"
#include "../crossover/ParameterAccess.h"
#include "../modules/eql/Processor.h"

#include <algorithm>

thread_local AvaAudioProcessor* AvaAudioProcessor::updatingSoloOwner = nullptr;

juce::AudioProcessorValueTreeState& AvaAudioProcessor::getValueTreeState() noexcept
{
    return parameters;
}

const juce::AudioProcessorValueTreeState& AvaAudioProcessor::getValueTreeState() const noexcept
{
    return parameters;
}

void AvaAudioProcessor::registerLoadedModuleStateListeners()
{
    clearLoadedModuleStateListeners();
    const auto observeModule = [this](auto* processor)
    {
        if (processor == nullptr) return;
        ObservedModuleState observed;
        observed.parameters = &processor->getValueTreeState();
        for (auto* parameter : observed.parameters->processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            {
                const auto id = ranged->getParameterID();
                observed.parameters->addParameterListener(id, this);
                observed.parameterIds.push_back(id);
            }
        // JUCE listeners belong to the ValueTree handle and do not follow a moved copy.
        // Observe the APVTS handle so replaceState() keeps the listener connected.
        observed.parameters->state.addListener(this);
        observedModuleStates.push_back(std::move(observed));
    };
    observeModule(getBlockChainProcessor());
    observeModule(getDynModuleProcessor());
    for (const auto& ana : anaOriginals) observeModule(ana.get());
    for (const auto& [uid, copy] : moduleCopies) {
        observeModule(copy->blocks.get());
        observeModule(copy->dyn.get());
        observeModule(copy->ana.get());
        if (copy->eql)
            for (size_t band = 0; band < copy->eql->getCreatedRangeCount(); ++band)
            {
                auto* processor = copy->eql->getProcessor(band);
                if (processor == nullptr) continue;
                // Every copied EQL has its own filter count. It must publish
                // an updated render graph just like the original EQL when
                // filters are added, removed, pasted or restored. Otherwise
                // the host can continue rendering the old filter limit.
                processor->onLayoutChanged = [this]
                {
                    publishRenderGraph();
                    notifyHostOfStateChange();
                };
                processor->onFilterRemapped = [this, uid, band](const auto& mapping)
                {
                    remapEqlFilterTargets(band, mapping, uid);
                };
                observeModule(processor);
            }
    }
    if (eqlProcessorBank != nullptr)
        for (size_t range = 0; range < eqlProcessorBank->getCreatedRangeCount(); ++range)
        {
            auto* processor = eqlProcessorBank->getProcessor(range);
            processor->onLayoutChanged = [this] { publishRenderGraph(); notifyHostOfStateChange(); };
            processor->onFilterRemapped = [this, range](const auto& mapping) { remapEqlFilterTargets(range, mapping); };
            observeModule(processor);
        }
}

void AvaAudioProcessor::clearLoadedModuleStateListeners()
{
    for (auto& observed : observedModuleStates)
    {
        for (const auto& id : observed.parameterIds)
            observed.parameters->removeParameterListener(id, this);
        observed.parameters->state.removeListener(this);
    }
    observedModuleStates.clear();
}

void AvaAudioProcessor::parameterChanged(const juce::String& parameterID, const float newValue)
{
    if (!routingInstance && parameterID.startsWith(paramLinkGroupPrefix))
    {
        const auto group = parameterID.fromFirstOccurrenceOf(paramLinkGroupPrefix, false, false).getIntValue() - 1;
        if (!juce::isPositiveAndBelow(group, linkGroupCount)) return;
        const auto previous = lastLinkGroupValues[size_t(group)].exchange(newValue, std::memory_order_relaxed);
        // Restoring a state or preset brings members and group value along together.
        if (isRestoringState() || suppressHostStateNotifications.load(std::memory_order_relaxed)
            || juce::exactlyEqual(previous, newValue)) return;
        auto& pending = pendingLinkGroupDeltas[size_t(group)];
        const auto delta = (newValue - previous) / 100.0f;
        auto current = pending.load(std::memory_order_relaxed);
        while (!pending.compare_exchange_weak(current, current + delta, std::memory_order_acq_rel)) {}
        linkGroupsPending.store(true, std::memory_order_release);
        triggerAsyncUpdate();
        return;
    }
    for (int slotIndex = 0; slotIndex < assignableHostSlotCount; ++slotIndex)
    {
        if (parameterID == hostSlotParameterIds[static_cast<size_t>(slotIndex)])
        {
            if (!routingInstance && !suppressHostStateNotifications.load(std::memory_order_relaxed))
                applyHostSlotValue(slotIndex, newValue);
            // The exposed host slot is already a JUCE parameter. Informing
            // the host about non-parameter state here produces an additional
            // Undo event on top of the REAPER envelope-point edit.
            getRoutingOwner().stateRevision.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }

    const auto activeSplits = getCrossoverSettings().activeSplitCount;
    for (size_t index = 0; index < activeSplits; ++index)
    {
        const auto id = getCrossoverParameterId(("split-" + juce::String(int(index + 1))).toRawUTF8());
        if (parameterID != id && parameterID != paramCrossoverActiveSplitCountId) continue;
        if (auto* split = parameters.getParameter(id))
        {
            const auto bounds = ava::crossover::parameters::splitFrequencyBounds(parameters, index,
                activeSplits, [] (const char* suffix) { return getCrossoverParameterId(suffix); });
            const auto current = split->convertFrom0to1(split->getValue());
            const auto constrained = bounds.clipValue(current);
            if (std::abs(current - constrained) > 1.0e-6f)
                split->setValueNotifyingHost(split->convertTo0to1(constrained));
        }
    }
    const auto autoSolo = bool(parameters.state.getProperty(
        crossover_ui::makeStatePropertyId("crossover", "auto_solo_enabled"), false));
    for (size_t band = 0; band < crossoverSoloParams.size(); ++band)
        if (parameterID == getCrossoverSoloParameterId(band) && !autoSolo
            && !suppressHostStateNotifications.load(std::memory_order_relaxed))
        {
            const auto inclusive = bool(parameters.state.getProperty(
                crossover_ui::makeStatePropertyId("crossover", "manual_solo_inclusive"), false));
            if (newValue >= 0.5f && !inclusive)
                for (size_t other = 0; other < crossoverSoloParams.size(); ++other)
                    if (other != band)
                        if (auto* peer = parameters.getParameter(getCrossoverSoloParameterId(other));
                            peer != nullptr && peer->getValue() >= 0.5f)
                            peer->setValueNotifyingHost(0.0f);
            if (!manualSoloStatePending.exchange(true, std::memory_order_acq_rel))
                triggerAsyncUpdate();
            break;
        }

    if (parameterID == paramSoloChannelId)
    {
        auto& owner = getRoutingOwner();
        if (updatingSoloOwner != &owner)
        {
            auto& selected = owner.requestedChannelSolo;
            const auto id = routingInstance ? routingNodeId : 0;
            if (newValue >= 0.5f) selected.store(id, std::memory_order_release);
            else {
                auto expected = id;
                selected.compare_exchange_strong(expected, -2, std::memory_order_acq_rel);
            }
            owner.soloStatePending.store(true, std::memory_order_release);
            owner.triggerAsyncUpdate();
        }
    }

    if (parameterID == paramCrossoverActiveSplitCountId)
    {
        const auto splitCount = juce::jlimit(0,
                                             static_cast<int>(ava::crossover::BufferRouter::numSplits),
                                             juce::roundToInt(newValue));
        requestedCrossoverRangeCount.store(static_cast<size_t>(splitCount + 1), std::memory_order_release);
        triggerAsyncUpdate();
    }

    // Shell APVTS parameters are host-facing: normal JUCE automation already
    // records their edits. Only a child module's parameters are stored as
    // non-parameter chunk state, and need explicit host notification.
    if (!routingInstance && parameters.getParameter(parameterID) != nullptr)
        stateRevision.fetch_add(1, std::memory_order_relaxed);
    else
        notifyHostOfStateChange();
}

void AvaAudioProcessor::handleAsyncUpdate()
{
    applyPendingLinkGroups();
    if (!routingInstance && anaRestorePending.exchange(false, std::memory_order_acq_rel))
    {
        anaHostWaitTicks = 0;
        anaHostReady = false;
        if (!isTimerRunning()) startTimer(250);
    }
    { const juce::ScopedLock lock(processingLock); collectRetiredRenderGraphs(); }
    if (soloStatePending.exchange(false, std::memory_order_acq_rel))
    {
        std::shared_ptr<ava::routing::Runtime> runtime;
        { const juce::ScopedLock lock(processingLock); runtime = routingRuntime; }
        // Parameter callbacks may be running on separate automation threads.
        // Reconcile their buttons outside both callback and processor locks.
        if (runtime != nullptr) runtime->synchronizeSoloSelection();
    }
    if (manualSoloStatePending.exchange(false, std::memory_order_acq_rel)
        && !bool(parameters.state.getProperty(crossover_ui::makeStatePropertyId("crossover", "auto_solo_enabled"), false)))
        for (size_t band = 0; band < crossoverSoloParams.size(); ++band)
            parameters.state.setProperty(crossover_ui::makeStatePropertyId(
                "crossover", "manual_solo." + juce::String(int(band))),
                crossoverSoloParams[band] != nullptr && crossoverSoloParams[band]->load(std::memory_order_relaxed) >= 0.5f, nullptr);
    ensureActiveCrossoverRangeCount(requestedCrossoverRangeCount.load(std::memory_order_acquire));
    if (routingRuntime != nullptr)
    {
        const juce::ScopedLock lock(processingLock);
        if (routingRuntime->needsDelayCapacity()) {
            auto next = std::make_shared<ava::routing::Runtime>(*this, routingRuntime.get());
            next->synchronize(parameters.state);
            if (currentSampleRate > 0.0) next->prepare(currentSampleRate, preparedBlockSize, routingChannelCount);
            routingRuntime = std::move(next);
            publishRenderGraph();
        }
        refreshHostSlotTargets();
        updateShellLatency();
    }
    syncHostSlotValues();
    applyPendingShellUpdates();
}

std::shared_ptr<ava::modules::ana_module::WindowSession> AvaAudioProcessor::getAnaWindowSession(
    size_t band, int uid, std::shared_ptr<ava::modules::ana_module::Processor> module)
{
    auto& root = getRoutingOwner();
    const AnaWindowKey key {getRoutingInstanceId(), band, uid};
    // One native window, offline provider and screenset callback per module,
    // even when AVA creates more than one editor for the same UNIT.
    auto found = root.anaWindows.find(key);
    if (found != root.anaWindows.end() && found->second->identity() == module.get()) return found->second;
    if (found != root.anaWindows.end())
    {
        found->second->retire();
        root.anaWindows.erase(found);
    }
    // A routing root promotion can change a module's instance ID.
    for (auto it = root.anaWindows.begin(); it != root.anaWindows.end(); )
        if (it->second->identity() == module.get())
        {
            it->second->retire();
            it = root.anaWindows.erase(it);
        }
        else ++it;
    auto session = std::make_shared<ava::modules::ana_module::WindowSession>(
        std::move(module), root.hostTrackContext, std::get<0>(key), int(band), uid,
        [owner = &root, instance = std::get<0>(key), band, uid](const juce::String& local)
        { return owner->toggleHostSlotAssignment(ava::routing::parameterTargetId(instance,
            ava::ana_host_slot_targets::make(band, uid, local))); });
    root.anaWindows.emplace(key, session);
    root.anaSessionsActive.store(true, std::memory_order_release);
    if (!root.isTimerRunning()) root.startTimer(250);
    return session;
}

void AvaAudioProcessor::timerCallback()
{
    if (routingInstance || isRestoringState()) return;
    if (!anaHostReady)
    {
        // The VST3 state chunk can arrive before REAPER assigns the FX GUID.
        // Do not open a window for a headless render clone / non-REAPER host.
        const bool reaperAvailable = hostTrackContext.getReaperApi("screenset_registerNew") != nullptr;
        if (reaperAvailable) anaHostReady = hostTrackContext.getFxLocation().fxGuid.isNotEmpty();
        if (!anaHostReady)
        {
            if (!reaperAvailable && ++anaHostWaitTicks >= 40 && anaWindows.empty()) stopTimer();
            return;
        }
    }
    reconcileAnaWindows();
}

void AvaAudioProcessor::reconcileAnaWindows()
{
    // Gather identities without constructing GUI objects under the DSP lock.
    struct Wanted { AvaAudioProcessor* unit; std::shared_ptr<AvaAudioProcessor> hold;
        size_t band; int uid; std::shared_ptr<ava::modules::ana_module::Processor> module; };
    std::map<AnaWindowKey, Wanted> wanted;
    {
        const juce::ScopedLock lock(processingLock);
        const auto topology = ava::routing::readState(parameters.state);
        for (const auto& node : topology.nodes)
        {
            if (node.container) continue;
            auto child = node.id == getRoutingInstanceId() ? nullptr : getRoutingInstanceHandle(node.id);
            auto* unit = node.id == getRoutingInstanceId() ? this : child.get();
            if (unit == nullptr || unit->isRestoringState()) continue;
            const auto count = unit->getCrossoverSettings().activeSplitCount + 1;
            for (size_t band = 0; band < size_t(count); ++band)
                for (const auto& slot : unit->getModuleStackForRange(band))
                    if (slot.shown && slot.type == module_order::ana)
                        if (auto module = unit->getAnaProcessor(band, slot.uid))
                            wanted.emplace(AnaWindowKey{node.id, band, slot.uid},
                                Wanted{unit, child, band, slot.uid, std::move(module)});
        }
    }
    for (auto it = anaWindows.begin(); it != anaWindows.end(); )
    {
        const auto found = wanted.find(it->first);
        if (found == wanted.end() || found->second.module.get() != it->second->identity())
        {
            it->second->retire();
            it = anaWindows.erase(it);
        }
        else ++it;
    }
    for (auto& [key, entry] : wanted)
        if (!anaWindows.contains(key))
            entry.unit->getAnaWindowSession(entry.band, entry.uid, entry.module);
    anaSessionsActive.store(!anaWindows.empty(), std::memory_order_release);
}

void AvaAudioProcessor::clearAnaWindows()
{
    stopTimer();
    for (auto& [key, session] : anaWindows) session->retire();
    anaWindows.clear();
    anaSessionsActive.store(false, std::memory_order_release);
}

void AvaAudioProcessor::applyPendingShellUpdates()
{
    const auto requestedLatency = requestedLatencySamples.load(std::memory_order_acquire);

    if (getLatencySamples() != requestedLatency)
        setLatencySamples(requestedLatency);

    flushHostStateNotification();
}

void AvaAudioProcessor::flushHostStateNotification()
{
    // Keep one host-facing dispatch point for both asynchronous edits and
    // completed mouse gestures. Host Undo grouping is still DAW-dependent.
    if (pendingHostStateNotification.exchange(false, std::memory_order_acq_rel)
        && ! suppressHostStateNotifications.load(std::memory_order_relaxed))
        updateHostDisplay(makeHostStateChangeDetails());
}

void AvaAudioProcessor::ensureActiveCrossoverRangeCount(const size_t rangeCount)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const auto constrainedRangeCount = std::clamp(rangeCount, size_t { 1 }, EqlProcessorBank::numRanges);
    const juce::ScopedLock lock(processingLock);
    const auto selected = juce::jmin(selectedCrossoverRange.load(std::memory_order_relaxed), constrainedRangeCount - 1);
    if (selectedCrossoverRange.exchange(selected, std::memory_order_relaxed) != selected)
    {
        if (eqlProcessorBank != nullptr) eqlProcessorBank->setSelectedRange(selected);
        refreshHostSlotTargets();
    }
    const auto visibleKey = crossover_ui::makeStatePropertyId("crossover", "visible_band_index");
    if (parameters.state.hasProperty(visibleKey))
        parameters.state.setProperty(visibleKey, static_cast<int>(selected), nullptr);
    const auto eqlNeedsRange = eqlProcessorBank != nullptr
        && eqlProcessorBank->getCreatedRangeCount() < constrainedRangeCount;
    const auto blockChainNeedsRange = blockChainModuleProcessor != nullptr
        && blockChainModuleProcessor->getCreatedRangeCount() < constrainedRangeCount;
    const auto dynNeedsRange = dynModuleProcessor != nullptr
        && dynModuleProcessor->getCreatedRangeCount() < constrainedRangeCount;

    if (! eqlNeedsRange && ! blockChainNeedsRange && ! dynNeedsRange)
        return;

    const auto wasProcessingPrepared = processingPrepared.load(std::memory_order_acquire);

    if (eqlNeedsRange)
        eqlProcessorBank->ensureRangeCount(constrainedRangeCount);

    if (blockChainNeedsRange)
        blockChainModuleProcessor->ensureRangeCount(constrainedRangeCount);

    if (dynNeedsRange)
        dynModuleProcessor->ensureRangeCount(constrainedRangeCount);

    registerLoadedModuleStateListeners();
    publishRenderGraph();
    updateShellLatency();

    if (wasProcessingPrepared && currentSampleRate > 0.0)
        processingPrepared.store(true, std::memory_order_release);
}

void AvaAudioProcessor::valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property)
{
    // UI metadata is serialized alongside audio parameters. Inform the host
    // about those changes too, or reopening the plugin can restore an older
    // snapshot even though the APVTS currently contains the newer UI state.
    // isEditorViewProperty still excludes navigation/collapse from audio undo.
    if (!tree.hasType("PARAM"))
    {
        if (isEditorViewProperty(property))
        {
            notifyHostOfViewChange();
            // The final native ANA geometry is project state, not a DSP edit.
            // REAPER can keep an older chunk until a non-parameter change is
            // announced. Notify once per completed move/resize (one bounds property),
            // but do not increment the audio/history revision. WIND must be
            // announced too, otherwise REAPER may retain a closed chunk.
            if ((property == juce::Identifier(ava::modules::ana_module::Processor::editorBoundsStateKey)
                 || property == juce::Identifier(ava::modules::ana_module::Processor::editorWindowOpenStateKey))
                && !suppressHostStateNotifications.load(std::memory_order_relaxed))
            {
                auto& owner = getRoutingOwner();
                if (!owner.suppressHostStateNotifications.load(std::memory_order_relaxed))
                    owner.queueHostStateNotification();
            }
        }
        else notifyHostOfStateChange();
    }
}

void AvaAudioProcessor::valueTreeRedirected(juce::ValueTree&)
{
    notifyHostOfStateChange();
}

BlockChainProcessor* AvaAudioProcessor::getBlockChainProcessor() noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->blocks.get() : blockChainModuleProcessor.get();
}

const BlockChainProcessor* AvaAudioProcessor::getBlockChainProcessor() const noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->blocks.get() : blockChainModuleProcessor.get();
}

DynModuleProcessor* AvaAudioProcessor::getDynModuleProcessor() noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->dyn.get() : dynModuleProcessor.get();
}

const DynModuleProcessor* AvaAudioProcessor::getDynModuleProcessor() const noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->dyn.get() : dynModuleProcessor.get();
}

EqlModuleProcessor* AvaAudioProcessor::getEqlModuleProcessor() noexcept
{
    auto* bank = getEqlProcessorBank();
    return bank != nullptr ? bank->getSelectedProcessor() : nullptr;
}

const EqlModuleProcessor* AvaAudioProcessor::getEqlModuleProcessor() const noexcept
{
    auto* bank = getEqlProcessorBank();
    return bank != nullptr ? bank->getSelectedProcessor() : nullptr;
}

EqlProcessorBank* AvaAudioProcessor::getEqlProcessorBank() noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->eql.get() : eqlProcessorBank.get();
}

const EqlProcessorBank* AvaAudioProcessor::getEqlProcessorBank() const noexcept
{
    return renderingOwner == this && renderingGraph != nullptr ? renderingGraph->eql.get() : eqlProcessorBank.get();
}

void AvaAudioProcessor::setSelectedCrossoverRange(const size_t rangeIndex)
{
    const juce::ScopedLock ownerLock(getRoutingOwner().processingLock);
    const auto activeRangeCount = static_cast<size_t>(getCrossoverSettings().activeSplitCount + 1);
    const auto selectedRange = juce::jmin(rangeIndex, activeRangeCount - 1);
    selectedCrossoverRange.store(selectedRange, std::memory_order_relaxed);
    parameters.state.setProperty(crossover_ui::makeStatePropertyId("crossover", "visible_band_index"),
                                 static_cast<int>(selectedRange), nullptr);
    ensureActiveCrossoverRangeCount(activeRangeCount);

    if (eqlProcessorBank != nullptr)
        eqlProcessorBank->setSelectedRange(selectedRange);

    registerLoadedModuleStateListeners();
    refreshHostSlotTargets();
}

size_t AvaAudioProcessor::getSelectedCrossoverRange() const noexcept
{
    return selectedCrossoverRange.load(std::memory_order_relaxed);
}

void AvaAudioProcessor::remapEqlFilterTargets(size_t band, const std::array<int, 36>& mapping, int copyUid)
{
    auto& owner = getRoutingOwner();
    const juce::ScopedLock lock(owner.processingLock);
    owner.invalidateHostSlotTargets();
    const auto prefix = "band-" + juce::String(int(band) + 1) + "_filter-";
    const auto remap = [&](const juce::String& id) -> juce::String {
        auto parameter = id;
        int uid = -1;
        juce::String suffixLocal;
        const auto copied = ava::module_copy_targets::parse(id, uid, suffixLocal);
        if (copied)
        {
            if (uid != copyUid) return id;
            parameter = suffixLocal;
        }
        else if (copyUid >= ava::module_stack::originalCount) return id;
        if (!parameter.startsWith(prefix)) return id;
        const auto suffix = parameter.substring(prefix.length());
        const auto separator = suffix.indexOfChar('_');
        if (separator < 1) return id;
        const auto index = suffix.substring(0, separator).getIntValue() - 1;
        if (!juce::isPositiveAndBelow(index, int(mapping.size()))) return id;
        const auto destination = mapping[size_t(index)];
        if (destination < 0) return {};
        const auto changed = prefix + juce::String(destination + 1) + suffix.substring(separator);
        return copied ? ava::module_copy_targets::make(uid, changed) : changed;
    };
    for (int slot = 0; slot < assignableHostSlotCount; ++slot) {
        const auto key = getHostSlotTargetStateKey(slot);
        const auto assigned = owner.parameters.state.getProperty(key).toString();
        int instance = 0; juce::String local;
        const auto qualified = ava::routing::parseParameterTarget(assigned, instance, local);
        if (qualified && instance != getRoutingInstanceId()) continue;
        if (!qualified && routingInstance) continue;
        const auto target = remap(qualified ? local : assigned);
        if (target.isEmpty()) owner.clearHostSlotAssignment(slot);
        else owner.parameters.state.setProperty(key,
            qualified ? ava::routing::parameterTargetId(instance, target) : target, nullptr);
    }
    const auto selectionKey = [](const juce::String& id) {
        const auto identity = "parameter:" + id;
        return shell_editor_ui::key("selected." + juce::String::toHexString(
            identity.toRawUTF8(), int(identity.getNumBytesAsUTF8()), 0));
    };
    juce::StringArray selected;
    if (copyUid < ava::module_stack::originalCount)
    for (int i = 0; i < int(mapping.size()); ++i)
        for (const auto* suffix : {"type", "phase", "freq", "bw", "order", "gain", "bp"}) {
            const auto id = prefix + juce::String(i + 1) + "_" + suffix;
            const auto key = selectionKey(id);
            if (bool(parameters.state.getProperty(key, false))) selected.add(remap(id));
            parameters.state.removeProperty(key, nullptr);
        }
    for (const auto& id : selected) if (id.isNotEmpty()) parameters.state.setProperty(selectionKey(id), true, nullptr);
    owner.refreshHostSlotTargets();
    notifyHostOfStateChange();
}
