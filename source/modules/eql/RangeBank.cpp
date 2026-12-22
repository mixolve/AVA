#include "RangeBank.h"
#include "../../crossover/UiStateSchema.h"

#include <algorithm>
#include <optional>
#include <vector>

namespace
{
constexpr auto bankStateType = "eql_bank_state";
constexpr auto rangeStateType = "band";
constexpr auto rangeCountKey = "band_count";
constexpr auto rangeIndexKey = "index";

juce::ValueTree copySerializableState(EqlModuleProcessor& processor)
{
    auto state = processor.getValueTreeState().copyState();
    state.setProperty(EqlModuleProcessor::activeFilterCountStateKey, processor.getActiveFilterCount(), nullptr);
    return state;
}
}

EqlProcessorBank::EqlProcessorBank()
    : ranges([] { return std::make_unique<EqlModuleProcessor>(); })
{
}

EqlProcessorBank::~EqlProcessorBank() = default;

void EqlProcessorBank::prepareToPlay(const double sampleRate, const int samplesPerBlock)
{
    ranges.prepareToPlay(sampleRate, samplesPerBlock);
}

void EqlProcessorBank::releaseResources()
{
    ranges.releaseResources();
}

void EqlProcessorBank::resetProcessingState() noexcept
{
    ranges.resetProcessingState();
}

void EqlProcessorBank::syncParameters(const std::array<int, numRanges>& limits, bool acceptModel) noexcept
{
    for (size_t band = 0; band < ranges.getCreatedRangeCount(); ++band) {
        auto* processor = ranges.getProcessor(band);
        processor->setProcessingFilterLimit(limits[band], acceptModel);
        processor->syncParameters();
    }
}

void EqlProcessorBank::processRange(const size_t rangeIndex, juce::AudioBuffer<float>& buffer)
{
    ranges.processRange(rangeIndex, buffer);
}

int EqlProcessorBank::getRangeLatency(size_t band) const noexcept
{
    if (const auto* processor = ranges.getProcessor(band)) return processor->getLatencySamples();
    return 0;
}

size_t EqlProcessorBank::ensureRangeCount(const size_t rangeCount)
{
    return ranges.ensureRangeCount(rangeCount);
}

size_t EqlProcessorBank::getCreatedRangeCount() const noexcept
{
    return ranges.getCreatedRangeCount();
}

void EqlProcessorBank::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree bankState(bankStateType);
    const auto rangeCount = ranges.getCreatedRangeCount();
    bankState.setProperty(rangeCountKey, static_cast<int>(rangeCount), nullptr);

    for (size_t rangeIndex = 0; rangeIndex < rangeCount; ++rangeIndex)
    {
        auto* processor = ranges.getProcessor(rangeIndex);

        if (processor == nullptr)
            return;

        juce::ValueTree rangeState(rangeStateType);
        rangeState.setProperty(rangeIndexKey, static_cast<int>(rangeIndex), nullptr);
        rangeState.appendChild(copySerializableState(*processor), nullptr);
        bankState.appendChild(rangeState, nullptr);
    }

    if (auto bankXml = bankState.createXml())
        juce::AudioProcessor::copyXmlToBinary(*bankXml, destData);
}

static std::optional<std::vector<juce::ValueTree>> readBankState(
    const juce::ValueTree& bankState, const juce::Identifier& parameterType)
{
    if (!bankState.hasType(bankStateType)
        || !bankState.hasProperty(rangeCountKey)
        || !crossover_ui::hasExactIntegerValue(bankState.getProperty(rangeCountKey), 1,
                                               static_cast<int>(EqlProcessorBank::numRanges)))
        return std::nullopt;

    const auto rangeCount = static_cast<int>(bankState.getProperty(rangeCountKey));
    if (rangeCount != bankState.getNumChildren()) return std::nullopt;

    std::vector<juce::ValueTree> states;
    states.reserve(static_cast<size_t>(rangeCount));
    for (int range = 0; range < rangeCount; ++range)
    {
        const auto wrapper = bankState.getChild(range);
        if (!wrapper.hasType(rangeStateType)
            || wrapper.getProperty(rangeIndexKey).toString() != juce::String(range)
            || wrapper.getNumChildren() != 1
            || !wrapper.getChild(0).hasType(parameterType))
            return std::nullopt;
        states.push_back(wrapper.getChild(0));
    }
    return states;
}

bool EqlProcessorBank::setStateInformation(const void* data, const int sizeInBytes)
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data, sizeInBytes);
    auto* schema = ranges.getProcessor(0);
    if (xml == nullptr || schema == nullptr) return false;
    const auto states = readBankState(juce::ValueTree::fromXml(*xml), schema->getValueTreeState().state.getType());
    if (!states.has_value() || ranges.ensureRangeCount(states->size()) < states->size()) return false;

    // Retained render graphs and parameter attachments keep pointers to the
    // existing bands. A smaller snapshot does not release those processors.

    for (size_t range = 0; range < states->size(); ++range)
        if (!ranges.getProcessor(range)->restoreState((*states)[range].createCopy())) return false;

    return true;
}

void EqlProcessorBank::setSelectedRange(const size_t rangeIndex) noexcept
{
    ranges.setSelectedRange(rangeIndex);
}

EqlModuleProcessor* EqlProcessorBank::getProcessor(const size_t rangeIndex) noexcept
{
    return ranges.getProcessor(rangeIndex);
}

const EqlModuleProcessor* EqlProcessorBank::getProcessor(const size_t rangeIndex) const noexcept
{
    return ranges.getProcessor(rangeIndex);
}

EqlModuleProcessor* EqlProcessorBank::getSelectedProcessor() noexcept
{
    return ranges.getSelectedProcessor();
}

const EqlModuleProcessor* EqlProcessorBank::getSelectedProcessor() const noexcept
{
    return ranges.getSelectedProcessor();
}
