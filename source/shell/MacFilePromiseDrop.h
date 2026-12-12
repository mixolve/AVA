#pragma once
#include <JuceHeader.h>
#include <functional>

// macOS REAPER item drags deliver file promises, not immediately existing URLs.
// This adapter runs on the JUCE message thread and only handles promises
// dropped inside the specified NST component; ordinary file drops stay in JUCE.
#if JUCE_MAC
namespace ava::modules::nst_drop
{
void installMacFilePromiseDrop(juce::Component& target,
    std::function<void(const juce::File&, const juce::String&)> onFile);
void uninstallMacFilePromiseDrop(juce::Component& target);
}
#endif
