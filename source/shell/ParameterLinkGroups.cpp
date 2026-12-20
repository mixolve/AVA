#include "Processor.h"
#include "EditorStateSchema.h"
#include "ParameterLinkResolve.h"

// A link group exposed as a host slot target moves its members by the change
// of its own value. The host thread only records the change; the members are
// moved on the message thread.
juce::String AvaAudioProcessor::getLinkGroupName(const int group) const
{
    const auto data = juce::JSON::parse(getRoutingOwner().parameters.state
        .getProperty(shell_editor_ui::key("plink")).toString());
    const auto name = data.getProperty("groups", {})[group].getProperty("name", {}).toString();
    return name.isNotEmpty() ? name : juce::String(group + 1).paddedLeft('0', 2);
}

void AvaAudioProcessor::applyPendingLinkGroups()
{
    if (routingInstance || !linkGroupsPending.exchange(false, std::memory_order_acq_rel)) return;
    const auto data = juce::JSON::parse(parameters.state.getProperty(shell_editor_ui::key("plink")).toString());
    const auto groups = data.getProperty("groups", {});
    for (int group = 0; group < linkGroupCount; ++group)
    {
        const auto delta = pendingLinkGroupDeltas[size_t(group)].exchange(0.0f, std::memory_order_acq_rel);
        if (delta == 0.0f || !groups.isArray() || group >= groups.size()) continue;
        const auto item = groups[group];
        if (bool(item.getProperty("off", false)) || !item.getProperty("members", {}).isArray()) continue;
        for (const auto& member : *item.getProperty("members", {}).getArray())
        {
            std::shared_ptr<AvaAudioProcessor> handle;
            auto* parameter = ava::links::resolve(*this,
                juce::JSON::parse(member.getProperty("meta", {}).toString()), handle);
            if (parameter == nullptr) continue;
            lastLinkGroupMove.store(juce::jmax(juce::uint32(1), juce::Time::getMillisecondCounter()), std::memory_order_relaxed);
            const auto next = juce::jlimit(0.0f, 1.0f,
                parameter->getValue() + (int(member.getProperty("dir", 1)) < 0 ? -delta : delta));
            if (juce::exactlyEqual(next, parameter->getValue())) continue;
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(next);
            parameter->endChangeGesture();
        }
    }
}

float AvaAudioProcessor::getLinkGroupValue(const int group) const
{
    if (!juce::isPositiveAndBelow(group, linkGroupCount)) return 0.0f;
    const auto* value = parameters.getRawParameterValue(getLinkGroupParameterId(group));
    return value != nullptr ? value->load() : 0.0f;
}

void AvaAudioProcessor::setLinkGroupValue(const int group, const float value)
{
    if (!juce::isPositiveAndBelow(group, linkGroupCount)) return;
    auto* parameter = parameters.getParameter(getLinkGroupParameterId(group));
    if (parameter == nullptr) return;
    // The remembered value is set first, so the change is not taken for a movement.
    lastLinkGroupValues[size_t(group)].store(value, std::memory_order_relaxed);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}
