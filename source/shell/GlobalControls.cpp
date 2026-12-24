#include "Editor.h"
#include "../routing/Panel.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "PinnedRoutingOrder.h"

#include <algorithm>
#include <array>
#include <limits>

void AvaAudioProcessorEditor::setupShellControls()
{
    // This control is plugin-wide even inside an embedded routing-instance editor.
    // Binding it to the instance APVTS would bypass only the currently edited node.
    // Per-instance bypass remains available in the routing panel.
    globalBypassButton = std::make_unique<ParameterControl>(
        audioProcessor.getRoutingOwner().getValueTreeState(),
        AvaAudioProcessor::paramGlobalBypassId, "BYPASS", 0);
    globalBypassButton->getProperties().set(juce::Identifier("oscParameterId"), AvaAudioProcessor::paramGlobalBypassId);
    globalBypassButton->setBypassIndicatorVisible(false);
    // COMPENS lives in the menu of BYPASS, under its value.
    auto compensation = std::make_unique<ParameterControl>(
        audioProcessor.getRoutingOwner().getValueTreeState(),
        AvaAudioProcessor::paramBypassCompensationId, "COMPENS", 2);
    compensation->getProperties().set(juce::Identifier("oscParameterId"),
        AvaAudioProcessor::paramBypassCompensationId);
    compensation->setBypassIndicatorVisible(false);
    compensation->setRangeIndicatorsVisible(false);
    globalCompensationControl = compensation.get();
    globalBypassButton->setMenuValue(std::move(compensation));

    globalBypassButton->onValueChanged = [this] {
        const auto bypassActive = globalBypassButton->getValue() >= 0.5;
        globalBypassButton->setSelectionHighlighted(bypassActive);
    };
    globalBypassButton->onValueChanged();
    unitMainRow.content.addAndMakeVisible(*globalBypassButton);

    historyControl = std::make_unique<PushControl>("HISTORY", false);
    historyControl->getProperties().set("unitWideDockControl", true);
    historyControl->setName("HISTORY");
    historyControl->getProperties().set("menuStackedRows", true);
    historyControl->getProperties().set("pushActionLabel", "UNDO");
    historyControl->setBypassIndicatorVisible(false);
    historyControl->onTrigger = [this]
    {
        performHistoryStep(HistoryAction::undo);
        clearKeyboardFocus(*this);
    };
    historyControl->setBottomActions({{"REDO", [this]
    {
        performHistoryStep(HistoryAction::redo);
        clearKeyboardFocus(*this);
    }}});
    unitMainRow.content.addAndMakeVisible(*historyControl);

    // COMPARE is an ordinary two-position discrete choice.
    abControl = std::make_unique<LocalChoiceControl>("COMPARE", juce::StringArray { "A", "B" },
        audioProcessor.getABCompareActiveSlot());
    abControl->setName("COMPARE");
    abControl->setToggleAppearance(false);
    abControl->setBypassIndicatorVisible(false);
    abControl->onValueChanged = [this]
    {
        if (abControl->getSelectedChoiceIndex() != audioProcessor.getABCompareActiveSlot())
            switchABState();
    };
    unitMainRow.content.addAndMakeVisible(*abControl);

    refreshABCompareCopyAction(*abControl);

    unitZoomControl = std::make_unique<LocalChoiceControl>("ZOOM", shell_editor_ui::zoomChoices(),
        shell_editor_ui::zoomChoiceIndex(shell_editor_ui::zoomStep(getWindowGeometryState())));
    unitZoomControl->setBypassIndicatorVisible(false);
    unitZoomControl->onValueChanged = [this]
    {
        getWindowGeometryState().setProperty(shell_editor_ui::key("zoom_step"),
            shell_editor_ui::zoomStepForChoice(unitZoomControl->getSelectedChoiceIndex()), nullptr);
    };
    unitMainRow.content.addAndMakeVisible(*unitZoomControl);

    juce::StringArray dockSizes;
    for (int size = 1; size <= 12; ++size) dockSizes.add(juce::String(size));
    unitDockSizeControl = std::make_unique<LocalChoiceControl>("DOCK", dockSizes,
        shell_editor_ui::dockControlCount(getRootWindowState()) - 1);
    unitDockSizeControl->setName("DOCK\nSIZE"); // Preserve existing dock pins.
    unitDockSizeControl->setBypassIndicatorVisible(false);
    unitDockSizeControl->onValueChanged = [this]
    {
        const auto size = unitDockSizeControl->getSelectedChoiceIndex() + 1;
        getRootWindowState().setProperty(shell_editor_ui::key("dock_count"), size, nullptr);
    };
    unitDockSizeControl->setBottomActions({{"HID",
        [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            // A pinned DOCK can also be clicked in compact mode. Expand first
            // so hiding never strands the user in an empty compact window.
            juce::MessageManager::callAsync([safe]
            {
                if (safe == nullptr) return;
                auto* host = safe->getNavigationHost();
                const auto key = shell_editor_ui::key("dock_hidden");
                const bool hide = !bool(host->getWindowGeometryState().getProperty(key, false));
                if (hide && host->isDockOnly()) host->setDockOnly(false);
                if (hide) host->getWindowGeometryState().setProperty(shell_editor_ui::key("dock_only"), false, nullptr);
                host->getWindowGeometryState().setProperty(key, hide, nullptr);
            });
        },
        [this] { return bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_hidden"), false)); }},
        {"VRT", [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
        {
            // Kept while the window is expanded and applied by the compact DOCK.
            juce::MessageManager::callAsync([safe]
            {
                if (safe == nullptr) return;
                auto* host = safe->getNavigationHost();
                const auto key = shell_editor_ui::key("dock_vertical");
                const bool vertical = !bool(host->getWindowGeometryState().getProperty(key, false));
                host->getWindowGeometryState().setProperty(key, vertical, nullptr);
                if (!host->isDockOnly()) return;
                host->applyDockWindowSize(getEditorWidth(*host), host->getMinimumEditorHeight());
                host->resized();
            });
        },
        [this] { return bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false)); }}});
    unitMainRow.content.addAndMakeVisible(*unitDockSizeControl);


    unitSampleRateLabel = std::make_unique<SquareTextLabel>();
    unitSampleRateLabel->setName("sample-rate");
    unitSampleRateLabel->setStatusTitle("INFO");
    unitSampleRateLabel->getProperties().set("unitWideDockControl", true);
    unitSampleRateLabel->setColour(juce::Label::outlineColourId, uiGreyLight);
    unitSampleRateLabel->getProperties().set("multilineStatusText", true);
    unitSampleRateLabel->setJustificationType(juce::Justification::centred);
    unitSampleRateLabel->setText("—", juce::dontSendNotification);
    unitSampleRateLabel->setWantsKeyboardFocus(false);
    unitMainRow.content.addAndMakeVisible(*unitSampleRateLabel);

    clipCountControl = std::make_unique<SquareTextLabel>();
    clipCountControl->setName("unit-clippn");
    clipCountControl->setStatusTitle("CL-UNIT");
    clipCountControl->getProperties().set("unitWideDockControl", true);
    clipCountControl->setColour(juce::Label::outlineColourId, uiGreyLight);
    clipCountControl->setJustificationType(juce::Justification::centred);
    clipCountControl->setWantsKeyboardFocus(false);
    clipCountControl->setText(juce::String(static_cast<juce::int64>(audioProcessor.getRoutingOwner().getGlobalClipCount())), juce::dontSendNotification);
    clipCountControl->setStatusClearAction([this]
    {
        audioProcessor.getRoutingOwner().clearGlobalClipCount();
    }, [this] { return HostSlotGesture::Assignment([this] { return audioProcessor.getRoutingOwner().toggleHostSlotAssignment(AvaAudioProcessor::paramClearUnitClipsId); }); });
    unitMainRow.content.addAndMakeVisible(*clipCountControl);

    instanceClipCountControl = std::make_unique<SquareTextLabel>();
    instanceClipCountControl->setName("instance-clippn");
    instanceClipCountControl->setStatusTitle("CL-INS");
    instanceClipCountControl->setColour(juce::Label::outlineColourId, uiGreyLight);
    instanceClipCountControl->setJustificationType(juce::Justification::centred);
    instanceClipCountControl->setWantsKeyboardFocus(false);
    instanceClipCountControl->setText(juce::String(static_cast<juce::int64>(audioProcessor.getInstanceClipCount())), juce::dontSendNotification);
    instanceClipCountControl->setStatusClearAction([this] { audioProcessor.clearInstanceClipCount(); },
        [this] { return HostSlotGesture::Assignment([this] { return audioProcessor.toggleHostSlotAssignment(AvaAudioProcessor::paramClearInstanceClipsId); }); });
    instanceMainRow.content.addAndMakeVisible(*instanceClipCountControl);

    for (int slotIndex = 0; slotIndex < static_cast<int>(hostSlotButtons.size()); ++slotIndex)
    {
        const auto slotTitle = juce::String::formatted("%02d-",slotIndex+1)+AvaAudioProcessor::getHostSlotLetterLabel(slotIndex);
        auto slotButton = std::make_unique<BoxTextButton>();
        slotButton->setComponentID("host-slot-name-" + juce::String(slotIndex + 1));
        slotButton->getProperties().set("hostSlotTileTitle", slotTitle);
        slotButton->getProperties().set("disableDockSelection", true);
        slotButton->getProperties().set("tileRows", 2);
        slotButton->getProperties().set("menuOnlyFooter", true);
        slotButton->setTextJustification(juce::Justification::centred);
        slotButton->setButtonText({});
        slotButton->onClick = [this, slotIndex]
        {
            if (hostSlotMoveSourceIndex >= 0) applyHostSlotMove(slotIndex);
            else if (audioProcessor.getHostSlotTargetId(slotIndex).isNotEmpty())
                { selectedHostSlot = slotIndex; updateHostSlotMoveTargets(); }
        };
        for (auto* button : { slotButton.get() })
        {
            button->getProperties().set("preserveCtrlClick", true);
            button->setDragRequiresControl(false);
            button->setDragFromNameOnly(true);
            button->onControlDragStarted = [this, slotIndex] { armHostSlotMove(slotIndex); };
            button->onControlDrag = [this] (const juce::MouseEvent& event, const bool released)
            {
                handleHostSlotControlDrag(event, released);
            };
        }

        auto& [remove, address] = hostSlotMenuButtons[static_cast<size_t>(slotIndex)];
        remove = std::make_unique<InternalControlButton>("delete-slot");
        remove->setButtonText("DELETE");
        remove->getProperties().set("controlHelp", "Clears this slot");
        remove->onClick = [this, slotIndex] { clearHostSlot(slotIndex); };
        address = std::make_unique<InternalControlButton>("copy-slot-osc");
        address->setButtonText("ADDRESS");
        address->getProperties().set("controlHelp", "Copies the OSC address of this slot to the clipboard");
        address->onClick = [this, slotIndex]
        {
            const auto text = audioProcessor.getHostSlotOscAddress(slotIndex);
            if (text.isEmpty()) return;
            selectedHostSlot = slotIndex;
            juce::SystemClipboard::copyTextToClipboard(text);
            refreshHostSlotClipboardState();
        };
        address->readActive = [this, slotIndex] { return hostSlotClipboardMatches && selectedHostSlot == slotIndex; };
        slotButton->addMenuButton(*remove);
        slotButton->addMenuButton(*address);

        slotsRow.content.addAndMakeVisible(*slotButton);
        hostSlotButtons[static_cast<size_t>(slotIndex)] = std::move(slotButton);
    }
}

