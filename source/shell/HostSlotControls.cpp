#include "Editor.h"
#include "../routing/Panel.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "ClipboardTransfer.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "PinnedRoutingOrder.h"

#include <algorithm>
#include <array>
#include <limits>

void AvaAudioProcessorEditor::clearHostSlot(const int slotIndex)
{
    if (hostSlotMoveSourceIndex == slotIndex) cancelHostSlotMove();
    audioProcessor.clearHostSlotAssignment(slotIndex);
    refreshHostSlotButtons();
}

void AvaAudioProcessorEditor::moveHostSlotAssignment(const int slotIndex, const int offset)
{
    const auto destination = slotIndex + offset;
    if (!juce::isPositiveAndBelow(slotIndex,AvaAudioProcessor::assignableHostSlotCount)
        || !juce::isPositiveAndBelow(destination,AvaAudioProcessor::assignableHostSlotCount)
        || audioProcessor.getHostSlotTargetId(slotIndex).isEmpty()) return;
    audioProcessor.swapHostSlotAssignments(slotIndex, destination);
    refreshHostSlotButtons();
    updateSectionStates();
    scheduleHistorySnapshot();
}

void AvaAudioProcessorEditor::armHostSlotMove(const int slotIndex)
{
    if (! juce::isPositiveAndBelow(slotIndex,AvaAudioProcessor::assignableHostSlotCount)
        || audioProcessor.getHostSlotTargetId(slotIndex).isEmpty())
    {
        cancelHostSlotMove();
        return;
    }
    hostSlotMoveSourceIndex = slotIndex;
    juce::Component::beginDragAutoRepeat(30);
    grabKeyboardFocus();
    updateHostSlotMoveTargets();
}

void AvaAudioProcessorEditor::updateHostSlotMoveTargets()
{
    if (selectedHostSlot >= 0 && audioProcessor.getHostSlotTargetId(selectedHostSlot).isEmpty())
        selectedHostSlot = -1;
    for (int index = 0; index < static_cast<int>(hostSlotButtons.size()); ++index)
    {
        const bool assigned = audioProcessor.getHostSlotTargetId(index).isNotEmpty();
        const auto target = assigned && hostSlotMoveSourceIndex >= 0 && index != hostSlotMoveSourceIndex;
        const auto source = index == hostSlotMoveSourceIndex;
        for(auto* cell:{hostSlotButtons[size_t(index)].get()})
        {
            if(cell==nullptr)continue;
            cell->setEnabled(assigned);
            cell->setSelectionHighlighted(assigned && index == selectedHostSlot);
            const auto highlighted=assigned && (source || (target && bool(cell->getProperties().getWithDefault("osc.move.hovered",false))));
            if(!target)cell->getProperties().set("osc.move.hovered",false);
            cell->getProperties().set("osc.move.highlighted", highlighted);
            cell->setDragTargetHighlighted(highlighted);
            cell->setMoveTargetAvailable(target);
            cell->setInteractionOutlineEnabled(assigned);
            cell->setState(highlighted?juce::Button::buttonOver:juce::Button::buttonNormal);
        }
    }
    slotsRow.setScrollActionEnabled("CP-OSC", juce::isPositiveAndBelow(selectedHostSlot, AvaAudioProcessor::hostAutomationSlotCount)
        && audioProcessor.getHostSlotTargetId(selectedHostSlot).isNotEmpty());
    refreshHostSlotClipboardState();
}

void AvaAudioProcessorEditor::refreshHostSlotClipboardState()
{
    lastHostSlotClipboardCheckMs = juce::Time::getMillisecondCounter();
    bool matches = false;
    // Never read the system clipboard during audio processing or from a paint
    // callback. Only the visible CONNECT page with an assigned slot needs it.
    if (linkingViewport.isShowing()
        && juce::isPositiveAndBelow(selectedHostSlot, AvaAudioProcessor::hostAutomationSlotCount))
    {
        const auto address = audioProcessor.getHostSlotOscAddress(selectedHostSlot);
        matches = address.isNotEmpty() && juce::SystemClipboard::getTextFromClipboard() == address;
    }
    if (hostSlotClipboardMatches != matches)
    {
        hostSlotClipboardMatches = matches;
        slotsRow.repaintScrollAction("CP-OSC");
    }
}

void AvaAudioProcessorEditor::cancelHostSlotMove()
{
    hostSlotMoveSourceIndex = -1;
    juce::Component::beginDragAutoRepeat(0);
    updateHostSlotMoveTargets();
}

void AvaAudioProcessorEditor::applyHostSlotMove(const int destinationIndex)
{
    const auto sourceIndex = hostSlotMoveSourceIndex;
    if (sourceIndex < 0) return;
    cancelHostSlotMove();
    selectedHostSlot = destinationIndex;
    if (sourceIndex != destinationIndex)
        moveHostSlotAssignment(sourceIndex, destinationIndex - sourceIndex);
    else updateHostSlotMoveTargets();
    clearKeyboardFocus(*this);
}

void AvaAudioProcessorEditor::handleHostSlotControlDrag(const juce::MouseEvent& event, const bool released)
{
    if (hostSlotMoveSourceIndex < 0) return;
    // The captured source moves with the scrolled content. Use the pointer's
    // screen position so repeated drag events do not drift with that component.
    const auto screenPosition=event.source.getScreenPosition();
    const auto viewportPosition=slotsRow.viewport.getLocalPoint(nullptr,screenPosition);
    if(!released)
    {
        const auto edge=getUiGap(*this)*2;
        slotsRow.viewport.autoScroll(juce::roundToInt(viewportPosition.x),juce::roundToInt(viewportPosition.y),
            edge,getUiGap(*this));
    }
    const auto position=slotsRow.content.getLocalPoint(nullptr,screenPosition);
    const auto inViewport=slotsRow.viewport.getLocalBounds().toFloat().contains(viewportPosition);
    auto destination = -1;
    for (int index = 0; index < static_cast<int>(hostSlotButtons.size()); ++index)
    {
        auto* button = hostSlotButtons[static_cast<size_t>(index)].get();
        if (button == nullptr) continue;
        const auto hovered = inViewport && index != hostSlotMoveSourceIndex
            && button->getDockNameBounds().translated(button->getX(), button->getY()).toFloat().contains(position);
        const auto highlighted=audioProcessor.getHostSlotTargetId(index).isNotEmpty()
            && (index == hostSlotMoveSourceIndex || hovered);
        for(auto* cell:{button})
        {
            cell->getProperties().set("osc.move.hovered",hovered && highlighted);
            cell->getProperties().set("osc.move.highlighted", highlighted);
            cell->setDragTargetHighlighted(highlighted);
            cell->setState(highlighted?juce::Button::buttonOver:juce::Button::buttonNormal);
        }
        if (hovered) destination = index;
    }
    if (released)
    {
        if (destination >= 0) applyHostSlotMove(destination);
        else cancelHostSlotMove();
    }
}

void AvaAudioProcessorEditor::refreshHostSlotButtons()
{
    for (int slotIndex = 0; slotIndex < AvaAudioProcessor::hostAutomationSlotCount; ++slotIndex)
    {
        auto* slotButton = hostSlotButtons[static_cast<size_t>(slotIndex)].get();

        if (slotButton == nullptr)
            continue;

        const auto assignment = audioProcessor.getHostSlotTargetId(slotIndex);
        slotButton->setTooltip({});

        slotButton->setAlpha(1.0f);

        juce::String instanceName, parameterName;
        if (assignment.isNotEmpty())
        {
            parameterName = audioProcessor.getHostSlotDisplayName(slotIndex, &instanceName);
            if (parameterName.isEmpty()) parameterName = assignment;
        }
        slotButton->getProperties().set("hostSlotInstanceName", instanceName.toUpperCase());
        slotButton->setButtonText(parameterName.replace(" / ", " ").replaceCharacter('/', ' ').toUpperCase());
        slotButton->repaint();
    }
    updateHostSlotMoveTargets();
    repaint();
}

bool AvaAudioProcessorEditor::isHostSlotAssigned(const juce::String& parameterId) const
{
    // UNIT BYPASS always belongs to the root processor, including inside a
    // nested routing-instance editor. Other parameters use their own instance.
    if (parameterId == AvaAudioProcessor::paramGlobalBypassId || parameterId == AvaAudioProcessor::paramBypassCompensationId)
        return audioProcessor.getRoutingOwner().isHostParameterAssigned(parameterId);
    return audioProcessor.isHostParameterAssigned(parameterId);
}

ava::HostSlotAssignmentResult AvaAudioProcessorEditor::handleHostSlotAssignRequest(const juce::String& parameterId)
{
    const auto assigned = (parameterId == AvaAudioProcessor::paramGlobalBypassId || parameterId == AvaAudioProcessor::paramBypassCompensationId)
        ? audioProcessor.getRoutingOwner().toggleHostSlotAssignment(parameterId)
        : audioProcessor.toggleHostSlotAssignment(parameterId);
    if (assigned != ava::HostSlotAssignmentResult::unchanged) refreshHostSlotButtons();
    return assigned;
}

