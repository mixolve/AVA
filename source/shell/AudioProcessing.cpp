#include "Processor.h"
#include "../modules/ana/Processor.h"
#include "../modules/eql/RangeBank.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/dyn/Processor.h"
#include "../routing/Runtime.h"
#include "../routing/ParallelWorkerPool.h"

#include <cmath>
#include <thread>

// Native CLAP thread-pool bridge; keep in this translation unit because AVA
// lists shell source files explicitly in some build configurations.
bool AvaAudioProcessor::requestRoutingParallelJobs(ava::routing::Runtime& runtime,
                                                    const uint32_t taskCount) noexcept
{
#if defined(HAS_CLAP_JUCE_EXTENSIONS)
    if (taskCount < 2 || clapHost == nullptr || clapHostThreadPool == nullptr
        || clapHostThreadPool->request_exec == nullptr)
        return false;
    // A CLAP host must invoke the plugin's worker callbacks and finish them
    // before request_exec returns. No nested calls are made on workers.
    activeClapRouting.store(&runtime, std::memory_order_release);
    const auto accepted = clapHostThreadPool->request_exec(clapHost, taskCount);
    activeClapRouting.store(nullptr, std::memory_order_release);
    return accepted;
#else
    juce::ignoreUnused(runtime, taskCount);
    return false; // VST3/AU and unsupported CLAP hosts: exact serial fallback.
#endif
}

#if defined(HAS_CLAP_JUCE_EXTENSIONS)
void AvaAudioProcessor::clapThreadPoolExec(const uint32_t taskIndex) noexcept
{
    if (auto* runtime = activeClapRouting.load(std::memory_order_acquire))
        runtime->processParallelJob(taskIndex);
    else if (auto* batch = activeClapCrossover.load(std::memory_order_acquire))
        executeCrossoverJob(batch, taskIndex);
}
#endif

// The scheduler never launches tasks recursively. This is particularly
// important for a crossover running inside a concurrently rendered route.
void AvaAudioProcessor::executeCrossoverJob(void* opaque, const uint32_t taskIndex) noexcept
{
    auto& batch = *static_cast<CrossoverJobBatch*>(opaque);
    const auto wasFrozen = renderingControlsFrozen;
    renderingControlsFrozen = batch.controlsFrozen;
    ++parallelJobDepth;
    {
        // The parent audio callback has already retained the exact graph.
        // Do not re-read controls or modify AudioBuffers on worker threads.
        RenderingScope scope(*batch.owner, batch.graph, false);
        if (scope)
            batch.callback(batch.context, taskIndex);
    }
    --parallelJobDepth;
    renderingControlsFrozen = wasFrozen;
}

bool AvaAudioProcessor::dispatchCrossoverJobs(const uint32_t count, void* context,
                                              void (*callback)(void*, uint32_t) noexcept,
                                              const int sampleCount) noexcept
{
    if (count < 2 || sampleCount < 64 || parallelJobDepth != 0
        || renderingOwner != this || renderingGraph == nullptr)
        return false;

    CrossoverJobBatch batch { this, renderingGraph, renderingControlsFrozen, context, callback };
    auto& host = getRoutingOwner();
#if defined(HAS_CLAP_JUCE_EXTENSIONS)
    if (host.clapHost != nullptr && host.clapHostThreadPool != nullptr
        && host.clapHostThreadPool->request_exec != nullptr
        && host.activeClapRouting.load(std::memory_order_acquire) == nullptr)
    {
        host.activeClapCrossover.store(&batch, std::memory_order_release);
        const bool accepted = host.clapHostThreadPool->request_exec(host.clapHost, count);
        host.activeClapCrossover.store(nullptr, std::memory_order_release);
        // No local pool competes with a CLAP host that provides one.
        return accepted;
    }
#endif
    // The pointer belongs to the graph retained by the root audio callback.
    // No thread is created and no memory is allocated during processBlock.
    if (sampleCount >= 256 && currentParallelPool != nullptr)
        return currentParallelPool->dispatch(count, &batch, &executeCrossoverJob);
    return false;
}

void AvaAudioProcessor::prepareToPlay(const double sampleRate, const int samplesPerBlock)
{
    processingPrepared.store(false, std::memory_order_release);
    const juce::ScopedLock lock(processingLock);
    const auto wasRestoring = restoringModel.exchange(true);
    const juce::ScopeGuard preparedModel {[this, wasRestoring] { restoringModel.store(wasRestoring); }};

    maximumHostWorkerTasks = juce::jlimit(2u, ava::routing::maximumScheduledWorkers,
                                          std::thread::hardware_concurrency());
    currentSampleRate = sampleRate;
    resetRenderTransition();
    preparedBlockSize = juce::jmax(1, samplesPerBlock);
    preparedNumChannels = static_cast<int>(maxSupportedChannels);
    if (eqlProcessorBank != nullptr)
        eqlProcessorBank->prepareToPlay(sampleRate, preparedBlockSize);

    if (blockChainModuleProcessor != nullptr)
        blockChainModuleProcessor->prepareToPlay(sampleRate, preparedBlockSize);
    if (dynModuleProcessor != nullptr)
        dynModuleProcessor->prepareToPlay(sampleRate, preparedBlockSize);
    for (auto& ana : anaOriginals) if (ana) ana->prepareToPlay(sampleRate, preparedBlockSize);
    for (auto& [uid, copy] : moduleCopies) {
        juce::ignoreUnused(uid);
        if (copy->ana) copy->ana->prepareToPlay(sampleRate, preparedBlockSize);
        if (copy->blocks) copy->blocks->prepareToPlay(sampleRate, preparedBlockSize);
        if (copy->dyn) copy->dyn->prepareToPlay(sampleRate, preparedBlockSize);
        if (copy->eql) copy->eql->prepareToPlay(sampleRate, preparedBlockSize);
    }

    if (getRenderRouting() != nullptr)
        getRenderRouting()->prepare(sampleRate, preparedBlockSize, routingChannelCount);

    publishRenderGraph(true);
    // REAPER may replace/restore render-side DSP objects when changing
    // between offline and realtime operation. Re-resolve the saved slot IDs
    // against the current processors before processing resumes.
    if (!routingInstance)
    {
        queueCurrentHostSlotValues();
        refreshHostSlotTargets();
    }
    updateShellLatency();
    processingPrepared.store(true, std::memory_order_release);
}

void AvaAudioProcessor::releaseResources()
{
    processingPrepared.store(false, std::memory_order_release);
    const juce::ScopedLock lock(processingLock);

    if (eqlProcessorBank != nullptr)
        eqlProcessorBank->releaseResources();

    if (blockChainModuleProcessor != nullptr)
        blockChainModuleProcessor->releaseResources();
    if (dynModuleProcessor != nullptr)
        dynModuleProcessor->releaseResources();
    for (auto& ana : anaOriginals) if (ana) ana->releaseResources();
    for (auto& [uid, copy] : moduleCopies) {
        juce::ignoreUnused(uid);
        if (copy->ana) copy->ana->releaseResources();
        if (copy->blocks) copy->blocks->releaseResources();
        if (copy->dyn) copy->dyn->releaseResources();
        if (copy->eql) copy->eql->releaseResources();
    }

    if (getRenderRouting() != nullptr)
        getRenderRouting()->release();

    if (const RenderingScope scope(*this); scope) audioBuffers().crossoverRouter.reset();

    resetRenderTransition();
    requestLatencySamples(0);
    currentSampleRate = 0.0;
}

void AvaAudioProcessor::reset()
{
    const RenderingScope scope(*this);
    if (!scope) return;

    if (auto* processor = getEqlProcessorBank())
        processor->resetProcessingState();

    if (auto* processor = getBlockChainProcessor())
        processor->resetProcessingState();
    if (auto* processor = getDynModuleProcessor())
        processor->resetProcessingState();
    if (renderingGraph != nullptr) {
        for (const auto& ana : renderingGraph->anaOriginals) if (ana) ana->resetRealtimeAnalysis();
        for (const auto& [uid, copy] : renderingGraph->moduleCopies) {
            juce::ignoreUnused(uid);
            if (copy->blocks) copy->blocks->resetProcessingState();
            if (copy->dyn) copy->dyn->resetProcessingState();
            if (copy->eql) copy->eql->resetProcessingState();
            if (copy->ana) copy->ana->resetRealtimeAnalysis();
        }
    }

    if (getRenderRouting() != nullptr)
        getRenderRouting()->reset();

    audioBuffers().crossoverRouter.reset();
    audioBuffers().unselectedDelay.clear();
    audioBuffers().unselectedDelayPosition = 0;
    audioBuffers().hostBypassDelay.clear();
    audioBuffers().hostBypassDelayPosition = 0;
    audioBuffers().lastProcessingMask = 0;

}

bool AvaAudioProcessor::shouldProcessModuleSlot(size_t band, const ava::module_stack::Slot& slot,
                                                unsigned bypassMask) const noexcept
{
    if (!ava::module_stack::processingActive(slot) || slot.type == module_order::nst)
        return false;
    if (slot.type == module_order::ana) return true; // ANA has independent per-slot BP and no DSP bypass mask.
    if (module_order::isChain(slot.type)) return (bypassMask & 1u) == 0;

    const auto moduleMask = slot.type == module_order::eql ? 2u : 4u;
    return (bypassMask & moduleMask) == 0
        && (slot.uid >= ava::module_stack::originalCount || !isOriginalModuleBypassed(band, slot.type));
}

ava::crossover::BufferRouter::RangeLatencies AvaAudioProcessor::getModuleChainRangeLatencies(unsigned bypassMask) const noexcept
{
    ava::crossover::BufferRouter::RangeLatencies result {};
    if (bypassMask == ~0u) bypassMask = getModuleBypassMask();
    const auto& stacks = renderingOwner == this && renderingGraph != nullptr ? renderingGraph->moduleStacks : moduleStacks;
    const auto& copies = renderingOwner == this && renderingGraph != nullptr ? renderingGraph->moduleCopies : moduleCopies;
    for (size_t band = 0; band < stacks.size(); ++band)
        for (const auto& slot : stacks[band])
        {
            if (!shouldProcessModuleSlot(band, slot, bypassMask)) continue;
            const auto id = slot.type;
            const bool original = slot.uid < ava::module_stack::originalCount;
            const auto found = original ? copies.end() : copies.find(slot.uid);
            if (!original && found == copies.end()) continue;

            if (module_order::isChain(id))
            {
                const auto* chain = original ? getBlockChainProcessor() : found->second->blocks.get();
                if (chain != nullptr)
                    result[band] += chain->getBlockRangeLatency(band, ava::modules::chain::blocks::Id(module_order::chainIndex(id)));
            }
            else if (id == module_order::eql)
            {
                const auto* eql = original ? getEqlProcessorBank() : found->second->eql.get();
                if (eql != nullptr) result[band] += eql->getRangeLatency(band);
            }
            else if (id == module_order::dyn)
            {
                const auto* dyn = original ? getDynModuleProcessor() : found->second->dyn.get();
                if (dyn != nullptr) result[band] += dyn->getRangeLatency(band);
            }
        }
    return result;
}

int AvaAudioProcessor::getModuleChainLatencySamples() const noexcept
{
    const auto latencies = getModuleChainRangeLatencies();
    const auto ranges = getCrossoverSettings().activeSplitCount + 1;
    return *std::max_element(latencies.begin(), latencies.begin() + static_cast<std::ptrdiff_t>(ranges));
}

void AvaAudioProcessor::requestLatencySamples(const int latencySamples) noexcept
{
    const auto constrainedLatency = juce::jmax(0, latencySamples);
    const auto previousRequest = requestedLatencySamples.exchange(constrainedLatency, std::memory_order_acq_rel);

    if (previousRequest == constrainedLatency)
        return;

    if (parentStateChanged != nullptr)
        parentStateChanged();

    if (auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
        messageManager != nullptr && messageManager->isThisTheMessageThread())
    {
        applyPendingShellUpdates();
        return;
    }

    triggerAsyncUpdate();
}

void AvaAudioProcessor::updateShellLatency() noexcept
{
    if (processingPrepared.load(std::memory_order_acquire) && renderingOwner != this) return;
    auto totalLatencySamples = getRenderRouting() != nullptr && getRenderRouting()->hasMultipleInstances()
        ? getRenderRouting()->getLatencySamples() : getModuleChainLatencySamples();

    if (isGlobalBypassed()) totalLatencySamples = 0;
    else if ((getRenderRouting() == nullptr || !getRenderRouting()->hasMultipleInstances()) && isInstanceBypassed()) totalLatencySamples = 0;

    if (abCompareLatencyLocked.load(std::memory_order_acquire))
    {
        totalLatencySamples = juce::jmax(totalLatencySamples,
                                         abCompareLatencyFloorSamples.load(std::memory_order_acquire));
    }

    requestLatencySamples(totalLatencySamples);
}

bool AvaAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainInput = layouts.getMainInputChannelSet();
    const auto mainOutput = layouts.getMainOutputChannelSet();

    if (mainInput != mainOutput)
        return false;

    if (layouts.outputBuses.size() != 1 || layouts.inputBuses.size() != routingChannelCount / 2)
        return false;
    for (int bus = 1; bus < layouts.inputBuses.size(); ++bus)
    {
        const auto channels = layouts.getChannelSet(true, bus);
        if (!channels.isDisabled() && channels != juce::AudioChannelSet::mono()
            && channels != juce::AudioChannelSet::stereo()) return false;
    }
    return mainInput == juce::AudioChannelSet::mono()
        || mainInput == juce::AudioChannelSet::stereo();
}

juce::StringArray AvaAudioProcessor::getProcessingInputChoices()
{
    return ava::channels::choices();
}

bool AvaAudioProcessor::isProcessingInputAvailable(const int choiceIndex) const
{
    const auto* host = routingOwner != nullptr ? routingOwner : this;
    return ava::channels::isAvailable(*host, choiceIndex);
}

std::array<int, 2> AvaAudioProcessor::getProcessingInputChannels() const noexcept
{
    const auto choice = renderingOwner == this && renderingGraph != nullptr && renderingGraph->buffers != nullptr
        ? audioBuffers().inputChoice : processingInputParam != nullptr ? juce::roundToInt(processingInputParam->load()) : 0;
    return ava::channels::decode(choice);
}

void AvaAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (!processingPrepared.load(std::memory_order_acquire)) return;
    // Read the actual host parameters even if REAPER's offline-render worker
    // did not dispatch the normal APVTS callback or a GUI AsyncUpdater. This
    // must happen before any DSP processing in this block.
    if (!routingInstance)
    {
        pollHostSlotValuesFromAudioCallback();
        if (hostSlotAutomationPending.load(std::memory_order_acquire))
            syncHostSlotValues(true);
    }
    auto output = getBusBuffer(buffer, false, 0);
    const bool hostBypassed = isHostBypassed();
    for (int offset = 0; offset < buffer.getNumSamples(); offset += preparedBlockSize) {
        const RenderingScope scope(*this);
        if (!scope) return;
        auto* const previousPool = currentParallelPool;
        auto* runtimeForPool = getRenderRouting();
        currentParallelPool = runtimeForPool != nullptr ? runtimeForPool->getWorkerPool() : nullptr;
        const juce::ScopeGuard restorePool {[previousPool] { currentParallelPool = previousPool; }};
        const auto samples = juce::jmin(audioBuffers().blockSize, buffer.getNumSamples() - offset);
        // Always retain dry input history, including during normal processing.
        // A host bypass passes only the main bus, with the reported PDC delay;
        // no routing, module, internal bypass compensation, mute or solo DSP.
        if (hostBypassParameter != nullptr)
        {
            auto& dry = audioBuffers().hostBypassDelay;
            auto& position = audioBuffers().hostBypassDelayPosition;
            const auto length = dry.getNumSamples();
            auto input = getBusBuffer(buffer, true, 0);
            if (length > 0)
            {
                const auto latency = juce::jlimit(0, length - 1, getLatencySamples());
                for (int sample = 0; sample < samples; ++sample)
                {
                    const auto read = (position + length - latency) % length;
                    for (int channel = 0; channel < output.getNumChannels(); ++channel)
                    {
                        const auto value = channel < input.getNumChannels()
                            ? input.getSample(channel, offset + sample) : 0.0f;
                        dry.setSample(channel, position, value);
                        if (hostBypassed)
                            output.setSample(channel, offset + sample, dry.getSample(channel, read));
                    }
                    position = (position + 1) % length;
                }
            }
            if (hostBypassed) continue;
        }
        auto& channels = audioBuffers().routingChannels;
        channels.setSize(2 * routingChannelCount, samples, false, false, true);
        channels.clear();
        for (int bus = 0; bus < getBusCount(true); ++bus) {
            auto input = getBusBuffer(buffer, true, bus);
            for (int channel = 0; channel < input.getNumChannels(); ++channel)
                channels.copyFrom(bus * 2 + channel, 0, input, channel, offset, samples);
        }
        juce::AudioBuffer<float> routing(channels.getArrayOfWritePointers(), routingChannelCount, samples);
        auto outputMask = processChannelBlock(routing, midi, &channels);
        applyRenderTransition(channels);
        auto sourceOffset = routingChannelCount;
        auto* runtime = getRenderRouting();
        auto* monitor = runtime != nullptr ? runtime->getSoloProcessor(true)
            : soloChannelParam != nullptr && soloChannelParam->load() >= 0.5f ? this : nullptr;
        if (monitor != nullptr && !isGlobalBypassed())
        {
            const auto selected = monitor->getProcessingInputChannels();
            outputMask = (1u << selected[0]) | (selected[1] >= 0 ? 1u << selected[1] : 0u);
            sourceOffset = 0;
        }

        // Keep buses separate inside the graph, then mix each routed pair once
        // into the host's main output. A lone channel is heard on both sides.
        output.clear(offset, samples);
        for (int bus = 0; bus < getBusCount(true); ++bus)
        {
            const auto left = bus * 2;
            const auto right = left + 1;
            const auto inputChannels = getChannelCountOfBus(true, bus);
            const auto hasLeft = inputChannels > 0 && (outputMask & (1u << left)) != 0;
            const auto hasRight = inputChannels > 1 && (outputMask & (1u << right)) != 0;
            if (hasLeft && hasRight)
            {
                if (output.getNumChannels() == 1)
                {
                    output.addFrom(0, offset, channels, sourceOffset + left, 0, samples, 0.5f);
                    output.addFrom(0, offset, channels, sourceOffset + right, 0, samples, 0.5f);
                }
                else
                {
                    output.addFrom(0, offset, channels, sourceOffset + left, 0, samples);
                    output.addFrom(1, offset, channels, sourceOffset + right, 0, samples);
                }
            }
            else if (hasLeft || hasRight)
            {
                for (int channel = 0; channel < output.getNumChannels(); ++channel)
                    output.addFrom(channel, offset, channels, sourceOffset + (hasLeft ? left : right), 0, samples);
            }
        }
    }

}

unsigned AvaAudioProcessor::processChannelBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                                                juce::AudioBuffer<float>* routingAndOutput)
{
    juce::ScopedNoDenormals noDenormals;
    const RenderingScope scope(*this);
    if (!scope) return 0;

    if (! processingPrepared.load(std::memory_order_acquire)) return 0;
    if (isGlobalBypassed()) {
        requestLatencySamples(0);
        // Global bypass keeps the input dry. Compensate its level only here,
        // before the early return, so this gain cannot affect wet processing.
        if (!routingInstance && bypassCompensationParam != nullptr)
        {
            const auto gainDb = juce::jlimit(-96.0f, 96.0f,
                bypassCompensationParam->load(std::memory_order_relaxed));
            if (gainDb != 0.0f)
            {
                const auto gain = juce::Decibels::decibelsToGain(gainDb);
                for (int channel = 0; channel < juce::jmin(2, buffer.getNumChannels()); ++channel)
                    buffer.applyGain(channel, 0, buffer.getNumSamples(), gain);
            }
        }
        if (routingInstance) {
            const auto selected = getProcessingInputChannels();
            const auto mask = (1u << selected[0]) | (selected[1] >= 0 ? 1u << selected[1] : 0u);
            applyInstanceMute(buffer, mask);
            return mask;
        }
        if (routingAndOutput != nullptr) writeOutputChannels(*routingAndOutput, 0b11u, false);
        return 0b11u;
    }

    if (routingAndOutput != nullptr && getRenderRouting() != nullptr && getRenderRouting()->hasMultipleInstances())
    {
        const auto mask = getRenderRouting()->process(*routingAndOutput, midi);
        juce::AudioBuffer<float> audible(routingAndOutput->getArrayOfWritePointers() + routingChannelCount,
                                         routingChannelCount, buffer.getNumSamples());
        recordClippedBlock(audible);

        updateShellLatency();
        return mask;
    }

    const auto mask = processOwnChannels(buffer);
    if (routingAndOutput != nullptr) writeOutputChannels(*routingAndOutput, mask, audioBuffers().outputMuted);
    return mask;
}

void AvaAudioProcessor::writeOutputChannels(juce::AudioBuffer<float>& channels, const unsigned mask, const bool muted)
{
    const auto samples = channels.getNumSamples();
    for (int channel = 0; channel < routingChannelCount; ++channel)
        if ((mask & (1u << channel)) != 0)
        {
            const auto output = channel + routingChannelCount;
            if (muted) channels.clear(output, 0, samples);
            else channels.copyFrom(output, 0, channels, channel, 0, samples);
        }
}

void AvaAudioProcessor::applyInstanceMute(juce::AudioBuffer<float>& buffer, const unsigned channelMask)
{
    auto& gain = audioBuffers().instanceMuteGain;
    const auto target = audioBuffers().instanceMuted ? 0.0f : 1.0f;
    if (gain < 0.0f) gain = target;
    if (gain == 1.0f && target == 1.0f) return;
    const auto step = 1.0f / float(juce::jmax(1, juce::roundToInt(currentSampleRate * 0.0025)));
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        gain = target > gain ? juce::jmin(target, gain + step) : juce::jmax(target, gain - step);
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            if ((channelMask & (1u << channel)) != 0)
                buffer.setSample(channel, sample, buffer.getSample(channel, sample) * gain);
    }
}

unsigned AvaAudioProcessor::processOwnChannels(juce::AudioBuffer<float>& channels)
{
    const auto selected = getProcessingInputChannels();
    const auto mask = (1u << selected[0]) | (selected[1] >= 0 ? 1u << selected[1] : 0u);
    const auto samples = channels.getNumSamples();
    audioBuffers().selectedInputBuffer.setSize(preparedNumChannels, samples, false, false, true);
    audioBuffers().routingInputSnapshot.setSize(routingChannelCount, samples, false, false, true);
    const auto* host = routingOwner != nullptr ? routingOwner : this;
    const auto secondAvailable = selected[1] >= 0
        && host->getChannelCountOfBus(true, selected[1] / 2) > selected[1] % 2;
    for (int channel = 0; channel < preparedNumChannels; ++channel)
        audioBuffers().selectedInputBuffer.copyFrom(channel, 0, channels,
            channel == 0 || !secondAvailable ? selected[0] : selected[1], 0, samples);
    for (int channel = 0; channel < routingChannelCount; ++channel)
        audioBuffers().routingInputSnapshot.copyFrom(channel, 0, channels, channel, 0, samples);

    if (audioBuffers().lastProcessingMask != 0 && mask != audioBuffers().lastProcessingMask)
    {
        if (auto* processor = getEqlProcessorBank()) processor->resetProcessingState();
        if (auto* processor = getBlockChainProcessor()) processor->resetProcessingState();
        if (auto* processor = getDynModuleProcessor()) processor->resetProcessingState();
        audioBuffers().crossoverRouter.reset();
        audioBuffers().unselectedDelay.clear();
        audioBuffers().unselectedDelayPosition = 0;
    }
    audioBuffers().lastProcessingMask = mask;
    processOwnBlock(audioBuffers().selectedInputBuffer, &audioBuffers().routingInputSnapshot);
    applyInstanceMute(audioBuffers().selectedInputBuffer, ~0u);
    channels.copyFrom(selected[0], 0, audioBuffers().selectedInputBuffer, 0, 0, samples);
    if (selected[1] >= 0 && secondAvailable)
        channels.copyFrom(selected[1], 0, audioBuffers().selectedInputBuffer, preparedNumChannels > 1 ? 1 : 0, 0, samples);
    else if (selected[1] < 0 && preparedNumChannels > 1)
    {
        channels.applyGain(selected[0], 0, samples, 0.5f);
        channels.addFrom(selected[0], 0, audioBuffers().selectedInputBuffer, 1, 0, samples, 0.5f);
    }
    delayUnselectedChannels(channels, mask, isInstanceBypassed() ? 0 : getModuleChainLatencySamples());
    return mask;
}

void AvaAudioProcessor::delayUnselectedChannels(juce::AudioBuffer<float>& channels,
                                                const unsigned mask, const int latency)
{
    const auto length = audioBuffers().unselectedDelay.getNumSamples();
    if (length == 0) return;
    const auto delay = juce::jlimit(0, length - 1, latency);
    if (delay != audioBuffers().unselectedLatency)
    {
        audioBuffers().unselectedDelay.clear();
        audioBuffers().unselectedDelayPosition = 0;
        audioBuffers().unselectedLatency = delay;
    }
    if (delay == 0) return;
    for (int sample = 0; sample < channels.getNumSamples(); ++sample)
    {
        const auto read = (audioBuffers().unselectedDelayPosition + length - delay) % length;
        for (int channel = 0; channel < channels.getNumChannels(); ++channel)
        {
            if ((mask & (1u << channel)) != 0) continue;
            const auto input = channels.getSample(channel, sample);
            const auto output = audioBuffers().unselectedDelay.getSample(channel, read);
            audioBuffers().unselectedDelay.setSample(channel, audioBuffers().unselectedDelayPosition, input);
            channels.setSample(channel, sample, output);
        }
        audioBuffers().unselectedDelayPosition = (audioBuffers().unselectedDelayPosition + 1) % length;
    }
}

void AvaAudioProcessor::processOwnBlock(juce::AudioBuffer<float>& buffer,
                                        const juce::AudioBuffer<float>* routingInputs)
{
    auto crossoverSettings = getCrossoverSettings();

    if (isInstanceBypassed()) {
        requestLatencySamples(0);
        return;
    }
    const auto bypassMask = getModuleBypassMask();
    const auto changed = bypassMask ^ audioBuffers().lastModuleBypassMask;
    if ((changed & 1u) != 0)
        if (auto* processor = getBlockChainProcessor()) processor->resetProcessingState();
    if ((changed & 2u) != 0)
        if (auto* processor = getEqlProcessorBank()) processor->resetProcessingState();
    if ((changed & 4u) != 0)
        if (auto* processor = getDynModuleProcessor()) processor->resetProcessingState();
    audioBuffers().lastModuleBypassMask = bypassMask;
    syncAudioModuleParameters();

    auto availableRangeCount = ava::crossover::BufferRouter::numRanges;
    if (auto* processor = getBlockChainProcessor())
    {
        availableRangeCount = std::min(availableRangeCount, processor->getCreatedRangeCount());
    }
    if (auto* processor = getDynModuleProcessor())
    {
        availableRangeCount = std::min(availableRangeCount, processor->getCreatedRangeCount());
    }
    if (auto* processor = getEqlProcessorBank()) {
        availableRangeCount = std::min(availableRangeCount, processor->getCreatedRangeCount());
    }

    crossoverSettings.activeSplitCount = availableRangeCount > 0
        ? std::min(crossoverSettings.activeSplitCount, availableRangeCount - 1)
        : 0;
    audioBuffers().crossoverRouter.setSettings(crossoverSettings);
    audioBuffers().crossoverRouter.setRangeLatencies(getModuleChainRangeLatencies(bypassMask));
    updateShellLatency();

    bool crossoverParallelSafe = true;
    if (crossoverSettings.activeSplitCount > 0)
        for (size_t range = 0; range <= crossoverSettings.activeSplitCount; ++range)
            for (const auto& slot : renderingGraph->moduleStacks[range])
                if (shouldProcessModuleSlot(range, slot, bypassMask)
                    && (slot.type == module_order::sibil || slot.type == 11)) // 11 = VARISPEED
                    crossoverParallelSafe = false;

    // The host worker pool is only used from the owning audio callback.
    // Nested Routing/Crossover work is included in its parent's measured cost
    // and remains serial to avoid recursive host requests.
    const auto& hostForPool = getRoutingOwner();
    bool hasHostPool = false;
#if defined(HAS_CLAP_JUCE_EXTENSIONS)
    hasHostPool = hostForPool.clapHost != nullptr && hostForPool.clapHostThreadPool != nullptr
        && hostForPool.clapHostThreadPool->request_exec != nullptr;
#endif
    uint32_t availableWorkers = 0;
    if (crossoverParallelSafe && parallelJobDepth == 0)
        availableWorkers = hasHostPool ? hostForPool.maximumHostWorkerTasks
            : currentParallelPool != nullptr ? currentParallelPool->workerCount() + 1 : 0;
    audioBuffers().crossoverRouter.setParallelScheduling(availableWorkers, hasHostPool);

    int anaTransport = -1;
    double anaTempo = 0.0;
    if (const auto* playHead = getRoutingOwner().getPlayHead())
        if (const auto pos = playHead->getPosition()) {
            anaTransport = pos->getIsPlaying() ? 1 : 0;
            if (const auto bpm = pos->getBpm()) anaTempo = *bpm;
        }
    audioBuffers().crossoverRouter.process(buffer, [this, routingInputs, bypassMask, anaTransport, anaTempo] (const size_t rangeIndex,
                                                   juce::AudioBuffer<float>& rangeBuffer, const int blockStart)
    {
        // Each crossover BAND has its own chain: the selected editor band does
        // not alter processing order for any other range.
        const auto& stacks = renderingGraph->moduleStacks;
        for (const auto& slot : stacks[rangeIndex])
        {
            if (!shouldProcessModuleSlot(rangeIndex, slot, bypassMask)) continue;
            const auto id = slot.type;
            const bool original = slot.uid < ava::module_stack::originalCount;
            const auto& copies = renderingGraph->moduleCopies;
            const auto found = original ? copies.end() : copies.find(slot.uid);
            if (!original && found == copies.end()) continue;

            if (module_order::isChain(id))
            {
                if (auto* chain = original ? getBlockChainProcessor() : found->second->blocks.get())
                    chain->processBlockRange(rangeIndex, ava::modules::chain::blocks::Id(module_order::chainIndex(id)), rangeBuffer);
            }
            else if (id == module_order::ana)
            {
                auto* ana = original ? renderingGraph->anaOriginals[rangeIndex].get() : found->second->ana.get();
                if (ana != nullptr) { ana->setHostTempo(anaTempo); ana->analyse(rangeBuffer, anaTransport); }
            }
            else if (id == module_order::dyn)
            {
                if (auto* dyn = original ? getDynModuleProcessor() : found->second->dyn.get())
                    dyn->processRange(rangeIndex, rangeBuffer, routingInputs, blockStart);
            }
            else if (id == module_order::eql)
            {
                if (auto* eql = original ? getEqlProcessorBank() : found->second->eql.get())
                    eql->processRange(rangeIndex, rangeBuffer);
            }
        }
    }, [this, crossoverParallelSafe] (const uint32_t count, void* context,
                                      void (*run)(void*, uint32_t) noexcept,
                                      const int sampleCount) noexcept
    {
        return crossoverParallelSafe
            && dispatchCrossoverJobs(count, context, run, sampleCount);
    });

    recordClippedBlock(buffer);
    updateShellLatency();
}

void AvaAudioProcessor::recordClippedBlock(const juce::AudioBuffer<float>& buffer) noexcept
{
    for (int channel = 0; channel < juce::jmin(buffer.getNumChannels(), preparedNumChannels); ++channel)
        if (buffer.getMagnitude(channel, 0, buffer.getNumSamples()) >= 1.0f)
        {
            // Keep the stored count within seven decimal digits. A concurrent
            // CLEAR must not be overwritten by a stale audio-thread increment.
            constexpr uint64_t maxClipCount = 9999999;
            auto count = globalClipCount.load(std::memory_order_relaxed);
            while (!globalClipCount.compare_exchange_weak(count,
                count >= maxClipCount ? uint64_t{0} : count + 1,
                std::memory_order_relaxed, std::memory_order_relaxed)) {}
            globalClipEventCount.fetch_add(1, std::memory_order_relaxed);
            return;
        }
}
