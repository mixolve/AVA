#pragma once

#include <JuceHeader.h>

#include "BlockDspCore.h"
#include "BlockParameters.h"
#include "ParameterHost.h"
#include "../nst/DropPanel.h"

#include <array>
#include <atomic>

class BlockChainProcessor final : private juce::AudioProcessorValueTreeState::Listener,
                                 private juce::ValueTree::Listener
{
public:
    explicit BlockChainProcessor(juce::AudioProcessor& ownerProcessor);
    ~BlockChainProcessor() override;
    juce::AudioProcessor& getOwnerProcessor() noexcept { return ownerProcessor; }

    std::shared_ptr<ava::modules::nst_drop::Session> getNstSession(size_t band);

    void prepareToPlay(double sampleRate, int samplesPerBlock);
    void releaseResources();
    void resetProcessingState() noexcept;

    void getStateInformation(juce::MemoryBlock& destData) const;
    bool setStateInformation(const void* data, int sizeInBytes);

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept;
    const juce::AudioProcessorValueTreeState& getValueTreeState() const noexcept;
    size_t ensureRangeCount(size_t rangeCount);
    int getMaximumBlockLatencySamples(ava::modules::chain::blocks::Id block, double sampleRate) const noexcept;
    size_t getCreatedRangeCount() const noexcept;
    void processBlockRange(size_t rangeIndex, ava::modules::chain::blocks::Id block, juce::AudioBuffer<float>& buffer, int blockStart = 0);
    int getBlockRangeLatency(size_t rangeIndex, ava::modules::chain::blocks::Id block) const noexcept;
    std::uint64_t getDclRepairedClickCount(size_t rangeIndex) const noexcept;
    void clearDclRepairedClickCount(size_t rangeIndex) noexcept;
    using ActiveBlocks = std::array<unsigned, ava::modules::chain::dsp::ProcessorBank::numRanges>;
    bool syncParameters(bool force = false);
    void syncParameters(const ActiveBlocks& blocks);
    void markParametersDirty() noexcept;
    ava::modules::chain::gain::Order getGainOrder(size_t range) const noexcept;
    void setGainOrder(size_t range, const ava::modules::chain::gain::Order& order);

private:
    static constexpr size_t numRanges = ava::modules::chain::dsp::ProcessorBank::numRanges;
    static constexpr size_t numParameterSlots = ava::modules::chain::parameters::numParameterSlots;

    void cacheParameterPointers();
    void publishGainOrders();
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeRedirected(juce::ValueTree&) override;
    void setParameterListenersEnabled(bool enabled);
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    ava::modules::chain::dsp::DspCore::Parameters readCrossoverRangeParameters(size_t rangeIndex) const;

    juce::AudioProcessor& ownerProcessor;
    ava::ModuleParameterHost moduleParameterHost;
    juce::AudioProcessorValueTreeState valueTreeState;
    ava::modules::chain::dsp::ProcessorBank processorBank;
    std::array<std::shared_ptr<ava::modules::nst_drop::Session>, numRanges> nstSessions;
    std::array<std::array<std::atomic<float>*, numParameterSlots>, numRanges> rawRangeParameters {};
    std::array<ava::modules::chain::dsp::DspCore::Parameters, numRanges> currentRangeParameters {};
    std::array<std::atomic<uint64_t>, numRanges> gainOrders {};
    // All stages can be prepared before a render graph is available.
    ActiveBlocks activeBlocks = [] {
        ActiveBlocks result;
        result.fill((1u << ava::modules::chain::blocks::count) - 1u);
        return result;
    }();
    std::atomic<bool> parametersDirty { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BlockChainProcessor)
};
