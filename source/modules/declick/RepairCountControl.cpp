#include "RepairCountControl.h"

#include "../shared/BlockChainProcessor.h"
#include "../../shell/Controls.h"

namespace ava::modules::declick {
namespace {
class RepairCountControl final : public juce::Component, private juce::Timer
{
public:
    RepairCountControl(BlockChainProcessor& processorIn, const size_t bandIn)
        : processor(processorIn), band(bandIn)
    {
        addAndMakeVisible(tile);
        tile.setComponentID("dcl-repaired-count");
        tile.getProperties().set("informationalReadout", true);
        tile.getProperties().set("rowReadout", true);
        // Two rows: the name and the number; CLEAR is in the menu.
        tile.getProperties().set("tileRows", 2);
        tile.getProperties().set("menuOnlyFooter", true);
        tile.setClickOnRelease(BoxTextButton::ClickOnRelease::none);
        tile.setInteractionOutlineEnabled(false);
        // The number is read-only; the embedded CLEAR button is clickable.
        tile.setBottomIndicator(0,
            { [] { return 0; }, [this](bool) { clearCount(); } }, "CLEAR");
        timerCallback();
        startTimerHz(8);
    }

    void resized() override { tile.setBounds(getLocalBounds()); }

private:
    void clearCount()
    {
        processor.clearDclRepairedClickCount(band);
        // Refresh immediately rather than waiting for the next timer tick.
        previousCount = static_cast<std::uint64_t>(-1);
        timerCallback();
    }

    void timerCallback() override
    {
        const auto count = processor.getDclRepairedClickCount(band);
        if (count == previousCount) return;
        previousCount = count;
        tile.setButtonText(juce::String("COUNTER\n") + juce::String(static_cast<juce::int64>(count)));
    }

    BlockChainProcessor& processor;
    size_t band;
    std::uint64_t previousCount = static_cast<std::uint64_t>(-1);
    BoxTextButton tile;
};
}

std::unique_ptr<juce::Component> makeRepairCountControl(BlockChainProcessor& processor, const size_t band)
{
    return std::make_unique<RepairCountControl>(processor, band);
}
}
