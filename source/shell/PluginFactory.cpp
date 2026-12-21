#include "UnitPresets.h"
#include "Processor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    auto* unit = new AvaAudioProcessor();
    ava::unit_presets::rememberFactoryState(*unit);
    ava::unit_presets::applyDefault(*unit);
    return unit;
}
