#pragma once

#include <JuceHeader.h>
#include <cstddef>
#include <cstdint>
#include <memory>

class BlockChainProcessor;

namespace ava::modules::declick {
std::unique_ptr<juce::Component> makeRepairCountControl(BlockChainProcessor& processor, size_t band);
}
