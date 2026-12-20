#include "EqlCopyEditor.h"
#include "ViewportScrollControl.h"
#include "Editor.h"
#include "UiPixelContext.h"
#include "ModuleCatalog.h"
#include "InstanceLink.h"
#include "EditorStateSchema.h"
#include "ClipboardTransfer.h"
#include "WindowMoveGesture.h"
#include "LookAndFeel.h"
#include "FilterSection.h"
#include "PresetSection.h"
#include "EditorSetup.h"
#include "../routing/Panel.h"
#include "../crossover/Editor.h"
#include "../routing/State.h"
#include "OscPanel.h"
#include "Prompt.h"
#include "../modules/eql/Processor.h"

#include <algorithm>
#include <cmath>

namespace
{
// Both link directions use the same read-only, framed three-row control.
juce::String linkReadoutText(const juce::String& peerName)
{
    const auto split = peerName.indexOfChar('\n');
    const auto number = split < 0 ? peerName : peerName.substring(0, split);
    const auto track = split < 0 ? juce::String() : peerName.substring(split + 1);
    return number + "\n" + (track.isEmpty() ? juce::String::charToString(0x2014) : track);
}

std::unique_ptr<SquareTextLabel> makeLinkReadout(const juce::String& title)
{
    auto label = std::make_unique<SquareTextLabel>();
    label->setStatusTitle(title);
    label->setColour(juce::Label::outlineColourId, uiGreyLight);
    label->setJustificationType(juce::Justification::centred);
    label->getProperties().set("disableDockSelection", true);
    label->setWantsKeyboardFocus(false);
    return label;
}

// Component mouse listeners also receive the synthetic right-click that macOS
// creates from Ctrl+click, so modifier gestures placed on buttons stay reliable.
class SidebarFocusHandle final : public juce::Component
{
public:
    // Only the top margin moves the window; the other margins pass through.
    bool hitTest(int, int y) override
    {
        const auto margin = getUiGap(*this);
        return y >= 0 && y < margin;
    }
    void mouseDown(const juce::MouseEvent&) override
    {
        if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
            editor->grabKeyboardFocus();
    }
};

// Observe actual edit gestures across all nested controls, including routing
// instances. Mouse-up is deferred until component handlers have committed
// their values (many push/toggle controls act on release).
class HostStateActionTracker final : public juce::MouseListener
{
public:
    HostStateActionTracker(AvaAudioProcessorEditor& editorIn, AvaAudioProcessor& processorIn)
        : editor(editorIn), processor(processorIn.getRoutingOwner()) {}
    ~HostStateActionTracker() override
    {
        if (gestureId != 0) processor.endHostStateEdit(gestureId);
        if (deferredEndId != 0) processor.endHostStateEdit(deferredEndId);
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown() || ava::manual_text::isPresentationTarget(event.originalComponent)) return;
        if (event.eventComponent != nullptr)
        {
            auto* origin = dynamic_cast<AvaAudioProcessorEditor*>(event.eventComponent);
            if (origin == nullptr) origin = event.eventComponent->findParentComponentOfClass<AvaAudioProcessorEditor>();
            if (origin != nullptr && &static_cast<AvaAudioProcessor*>(origin->getAudioProcessor())->getRoutingOwner() != &processor)
                return;
        }
        gestureId = processor.beginHostStateEdit();
        deferredEndId = 0;
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        const auto finished = std::exchange(gestureId, uint64_t { 0 });
        if (finished == 0) return;
        deferredEndId = finished;
        juce::MessageManager::callAsync(
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(&editor), finished]
            {
                if (safe != nullptr)
                    static_cast<AvaAudioProcessor*>(safe->getAudioProcessor())->getRoutingOwner()
                        .endHostStateEdit(finished);
            });
    }
private:
    AvaAudioProcessorEditor& editor;
    AvaAudioProcessor& processor;
    uint64_t gestureId = 0;
    uint64_t deferredEndId = 0;
};

juce::MemoryBlock makeNoModuleSnapshotFrom(const juce::MemoryBlock& sourceSnapshot, const AvaAudioProcessor& processor)
{
    juce::MemoryBlock noModuleSnapshot;
    auto stateXml = AvaAudioProcessor::getXmlFromBinary(sourceSnapshot.getData(),
                                                       static_cast<int>(sourceSnapshot.getSize()));

    if (stateXml == nullptr)
        return noModuleSnapshot;

    auto state = juce::ValueTree::fromXml(*stateXml);
    processor.removeModuleStateProperties(state);

    if (auto noModuleXml = state.createXml())
        AvaAudioProcessor::copyXmlToBinary(*noModuleXml, noModuleSnapshot);

    return noModuleSnapshot;
}

}

AvaAudioProcessorEditor::AvaAudioProcessorEditor(AvaAudioProcessor& processorToEdit,
                                                 const int routingInstanceIdIn,
                                                 AvaAudioProcessorEditor* routingViewOwnerIn,
                                                 AvaAudioProcessorEditor* foreignViewHostIn)
    : AudioProcessorEditor(&processorToEdit),
      audioProcessor(processorToEdit),
      valueTreeState(processorToEdit.getValueTreeState()),
      lookAndFeel(std::make_unique<AvaLookAndFeel>()),
      routingViewOwner(routingViewOwnerIn), foreignViewHost(foreignViewHostIn),
      routingInstanceId(routingInstanceIdIn)
{
    // Do not display the fallback colour and replace it half a second later.
    // Normally the processor has already warmed the shared cache. If a host
    // opens the editor immediately, finish the outstanding work first.
    {
        ava::ui_svg::waitForControlTexture();
    }
    lastControlTextureRasterRevision = ava::ui_svg::getControlTextureRasterRevision();
    setName("editor");
    const auto restoredInstanceId = static_cast<int>(valueTreeState.state.getProperty(shell_editor_ui::key("active_instance"), 0));
    audioProcessor.addContentEditor(this, foreignViewHost == nullptr &&
        (routingViewOwner == nullptr || routingViewOwner->foreignViewHost == nullptr));

    setLookAndFeel(lookAndFeel.get());
    // A standard JUCE tooltip is shown only while the pointer is over the
    // read-only instance-number badge of a dock tile.
    dockTooltipWindow = std::make_unique<juce::TooltipWindow>(this, 550);
    setOpaque(true);
   #if JUCE_MAC
    // Composite dirty regions into one backing image before handing the frame
    // to Core Animation. Per-control clips/masks otherwise stall its render
    // queue during scrolling even when JUCE's paint calls complete quickly.
    setCachedComponentImage(new ava::ui_pixel_context::EditorBackingImage(*this));
   #endif
    setResizable(false, false);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    routingPanel = std::make_unique<RoutingPanel>(audioProcessor.getRoutingOwner());
    routingPanel->setOnOpenRoot([this]
    {
        showUnitPage(UnitPage::main);
        if (returnToRoutingAction != nullptr) returnToRoutingAction();
    });
    routingPanel->setOnOpenInstance([this] (const int id)
    {
        showUnitPage(UnitPage::main);
        if (audioProcessor.isRoutingInstance())
        {
            // Switch instances through the owner, asynchronously: replacing
            // the current instance editor synchronously would destroy this
            // routing callback while it is executing.
            if (auto* owner = getUnitView())
                juce::MessageManager::callAsync(
                    [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(owner), id]
                    {
                        if (safe != nullptr) safe->openRoutingInstance(id);
                    });
        }
        else openRoutingInstance(id);
    });
    routingPanel->setOnTopologyChanged([this]
    {
        if (audioProcessor.isRoutingInstance())
        {
            // A nested editor uses the owner's routing graph. Commit changes
            // on the owner *after* this callback returns, in case the edited
            // instance itself was removed from the graph.
            if (auto* owner = getUnitView())
                juce::MessageManager::callAsync(
                    [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(owner)]
                    {
                        if (safe == nullptr) return;
                        const auto topology = ava::routing::readState(safe->valueTreeState.state);
                        const auto selected = safe->activeInstanceId;
                        if (selected != 0
                            && (selected == topology.rootInstanceId
                                || std::none_of(topology.nodes.begin(), topology.nodes.end(),
                                    [selected] (const auto& node) { return node.id == selected; })))
                            safe->closeRoutingInstance();
                        safe->audioProcessor.synchronizeRouting();
                    });
            return;
        }
        const auto topology = ava::routing::readState(valueTreeState.state);
        if (activeInstanceId != 0
            && (activeInstanceId == topology.rootInstanceId
                || std::none_of(topology.nodes.begin(), topology.nodes.end(),
                                [this] (const auto& node) { return node.id == activeInstanceId; })))
            closeRoutingInstance();
        audioProcessor.synchronizeRouting();
    });
    routingPanel->setOnRenameRequest([this] (int id, const juce::String& currentName, juce::Component& anchor)
    {
        showTextPrompt(currentName,
            [this, id] (const juce::String& name)
            {
                return InstanceLinkRegistry::instance().editRouting(audioProcessor,
                    [name](juce::ValueTree& tree, int first, int)
                    { return ava::routing::renameInstance(tree, first, name); }, id);
            },
            getLocalArea(&anchor, anchor.getLocalBounds()), {}, {}, true);
        if (auto* prompt = dynamic_cast<PromptComponent*>(textPromptOverlay.get())) prompt->followAnchor(anchor);
    });
    // A single permanent UNIT row, without nested frames or collapse state.
    unitMainContent.setOpaque(false);
    addAndMakeVisible(unitMainContent);
    unitMainRow.attach("unit-main");
    unitMainRow.setScrollLabel("UNIT");
    unitMainRow.setScrollActions(
        {"CP", "unit-copy-settings", [this]
            { ava::clipboard::copyPlugin(audioProcessor.getRoutingOwner()); }},
        {"PT", "unit-paste-settings", [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
            {
                // A paste can replace the editor: defer until the button callback exits.
                juce::MessageManager::callAsync([safe]
                    { if (safe != nullptr) ava::clipboard::pastePlugin(safe->audioProcessor.getRoutingOwner()); });
            }});
    routingPanel->setName("unit-routing");
    routingPanel->setOnBack([this] { showUnitPage(UnitPage::main); });
    addChildComponent(*routingPanel);

    ControlAppearance::setGroupNameAccent(linkingContent, juce::Colours::transparentBlack);
    linkingRow.attach("unit-links");
    linkingRow.setScrollLabel("LINKING");
    slotsRow.attach("host-slots");
    slotsRow.setScrollLabel("SLOTS");
    slotsRow.setScrollActions({"DEL", "delete-slot", [this]
    {
        if (juce::isPositiveAndBelow(selectedHostSlot, AvaAudioProcessor::assignableHostSlotCount))
            clearHostSlot(selectedHostSlot);
    }}, {"ADR", "copy-slot-osc", [this]
    {
        if (!juce::isPositiveAndBelow(selectedHostSlot, AvaAudioProcessor::hostAutomationSlotCount)) return;
        const auto address = audioProcessor.getHostSlotOscAddress(selectedHostSlot);
        if (address.isNotEmpty())
        {
            juce::SystemClipboard::copyTextToClipboard(address);
            refreshHostSlotClipboardState();
        }
    }, [this] { return hostSlotClipboardMatches; }}, true);
    slotsRow.setScrollActionEnabled("DEL", false);
    slotsRow.setScrollActionEnabled("ADR", false);
    linkingContent.setName("linking-content");
    linkingContent.getProperties().set("searchVisibleChildrenOnly", true);
    linkingViewport.setName("unit-linking");
    linkingViewport.setViewedComponent(&linkingContent, false);
    linkingViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    linkingViewport.setWantsKeyboardFocus(false);
    addChildComponent(linkingViewport);
    linkingBackControl = std::make_unique<PushControl>("BACK");
    linkingBackControl->setComponentID("linking-back");
    linkingBackControl->getProperties().set("unitPageBack", true);
    linkingBackControl->getProperties().set("disableDockSelection", true);
    linkingBackControl->getProperties().set("controlHelp", "Goes back to the main page");
    linkingBackControl->setBottomIndicatorsVisible(false, false);
    linkingBackControl->onTrigger = [this] { showUnitPage(UnitPage::main); };
    addChildComponent(*linkingBackControl);
    linkingVerticalScrollControl = std::make_unique<LocalContinuousControl>("VSCR");
    linkingVerticalScrollControl->setComponentID("linking-vertical-scroll");
    linkingVerticalScrollControl->getProperties().set("disableDockSelection", true);
    linkingVerticalScrollControl->onValueChanged = [this]
    {
        viewport_scroll::scroll(linkingViewport, *linkingVerticalScrollControl, viewport_scroll::Axis::vertical);
    };
    viewport_scroll::enableClickSteps(*linkingVerticalScrollControl, linkingViewport, viewport_scroll::Axis::vertical);
    linkingViewport.onViewChanged = [this] { syncLinkingVerticalScrollControl(); };
    addChildComponent(*linkingVerticalScrollControl);
    OscPanel::Actions oscActions;
    oscActions.getSettings = [this] { return audioProcessor.getOscSettings(); };
    oscActions.setSettings = [this] (const OscSettings& settings)
    {
        return audioProcessor.setOscSettings(settings);
    };
    oscActions.isInputPortBusy = [this] { return audioProcessor.isOscInputPortBusy(); };
    // Keep OSC controls in CONNECT even while that page is closed, so
    // SEARCH and DOCK can resolve the original components.
    oscPanel = std::make_unique<OscPanel>(std::move(oscActions));
    for (auto* control : oscPanel->getControls())
        linkingContent.addAndMakeVisible(*control);
    // INSTANCE LINK belongs to the instance row; UNIT SYNC belongs to the unit row.
    eqlContent.setName("eql-page");
    eqlContent.onBackgroundClick = [this](const juce::MouseEvent& event) { handleEqlBackgroundClick(event); };
    filterContent.onBackgroundClick = eqlContent.onBackgroundClick;
    eqlContent.setOpaque(false);
    eqlContent.addAndMakeVisible(filterContent);
    moduleContent.onBackgroundClick = eqlContent.onBackgroundClick;
    mainContent.onBackgroundClick = eqlContent.onBackgroundClick;
    unitMainContent.onBackgroundClick = eqlContent.onBackgroundClick;
    instanceContent.onBackgroundClick = eqlContent.onBackgroundClick;
    moduleContent.addAndMakeVisible(instanceContent);
    mainContent.setOpaque(false);
    xoverMainContent.setOpaque(false);
    addChildComponent(mainContent);
    addChildComponent(xoverMainContent);
    xoverMainContent.onBackgroundClick = eqlContent.onBackgroundClick;
    xoverMainRow.attach("xover-main");
    xoverMainRow.setScrollLabel("XOVER");
    instanceMainRow.attach("instance-main");
    instanceMainRow.setScrollLabel("INST");
    addMainHeaderTabs(unitMainRow);
    addMainHeaderTabs(instanceMainRow);
    addMainHeaderTabs(xoverMainRow);
    instanceMainRow.setScrollActions(
        {"CP", "instance-copy-all", [this]
            { ava::clipboard::copyInstanceAll(audioProcessor); }},
        {"PT", "instance-paste-all", [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
            {
                // Clipboard state restoration may reconstruct the active instance.
                juce::MessageManager::callAsync([safe]
                    { if (safe != nullptr) ava::clipboard::pasteInstanceAll(safe->audioProcessor); });
            }});
    instanceContent.addAndMakeVisible(eqlContent);
    if (routingInstanceId == 0 && foreignViewHost == nullptr)
    {
        controlSearchPanel = std::make_unique<ControlSearchPanel>();
        controlSearchPanel->getProperties().set("foregroundOccluder", true);
        controlSearchPanel->findMatches = [this](const juce::String& query)
        {
            auto* target = getVisibleEditor();
            return target->findControls(query);
        };
        controlSearchPanel->onChoose = [this](ControlSearchEntry result)
        {
            auto* target = getVisibleEditor();
            target->navigateToSearchResult(std::move(result));
        };
        controlSearchPanel->onDisplayChanged = [this] { updatePinnedSearchPosition(); };
    }
    pinnedRoutingViewport.setOpaque(false);
    pinnedRoutingViewport.setViewedComponent(&pinnedRoutingContent, false);
    pinnedRoutingViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    pinnedRoutingViewport.setWantsKeyboardFocus(false);
    pinnedRoutingViewport.getProperties().set("foregroundOccluder", true);
    addChildComponent(pinnedRoutingViewport);
    pinnedRoutingScrollControl = std::make_unique<LocalContinuousControl>("INSTS");
    pinnedRoutingScrollControl->setName("insts scroll");
    pinnedRoutingScrollControl->setComponentID("pinned-routing-scroll");
    pinnedRoutingScrollControl->getProperties().set("disableDockSelection", true);
    pinnedRoutingScrollControl->getProperties().set("foregroundOccluder", true);
    pinnedRoutingScrollControl->onValueChanged = [this]
    {
        const auto maximum = juce::jmax(0, pinnedRoutingContent.getWidth() - pinnedRoutingViewport.getWidth());
        pinnedRoutingViewport.setViewPosition(
            juce::roundToInt(pinnedRoutingScrollControl->getValue() * double(maximum)), 0);
    };
    viewport_scroll::enableClickSteps(*pinnedRoutingScrollControl, pinnedRoutingViewport,
                                     viewport_scroll::Axis::horizontal);
    pinnedRoutingViewport.onViewChanged = [this] { syncPinnedRoutingScrollControl(); };
    addChildComponent(*pinnedRoutingScrollControl);
    // The vertical page controller is fixed at the right edge of the pinned
    // INSTANCE strip. Its target is the currently displayed editor/instance.
    pinnedVerticalScrollControl = std::make_unique<LocalContinuousControl>("VSCR");
    pinnedVerticalScrollControl->setName("VSCR");
    pinnedVerticalScrollControl->setComponentID("pinned-instance-vertical-scroll");
    pinnedVerticalScrollControl->getProperties().set("disableDockSelection", true);
    pinnedVerticalScrollControl->getProperties().set("foregroundOccluder", true);
    if (controlSearchPanel != nullptr)
    {
        controlSearchPanel->setClipboardActionHost(pinnedVerticalScrollControl.get());
        const auto safeSearch = juce::Component::SafePointer<ControlSearchPanel>(controlSearchPanel.get());
        const auto safeScroll = juce::Component::SafePointer<LocalContinuousControl>(pinnedVerticalScrollControl.get());
        controlSearchPanel->onClipboardActionsChanged = [safeSearch, safeScroll](bool open, bool canCopy, bool canPaste)
        {
            if (safeScroll == nullptr) return;
            if (!open)
            {
                safeScroll->clearTemporaryBottomActions();
                return;
            }
            // Perform actions on the following message-loop turn, after button
            // mouseUp/onClick returns. Closing the menu destroys its temporary
            // buttons, which must not be deleted during their own callback.
            safeScroll->setTemporaryBottomActions({
                {"CP", [safeSearch]
                    {
                        juce::MessageManager::callAsync([safeSearch]
                        {
                            if (safeSearch != nullptr) safeSearch->performClipboardAction(false);
                        });
                    }},
                {"PT", [safeSearch]
                    {
                        juce::MessageManager::callAsync([safeSearch]
                        {
                            if (safeSearch != nullptr) safeSearch->performClipboardAction(true);
                        });
                    }}
            });
            safeScroll->setBottomActionEnabled("CP", canCopy);
            safeScroll->setBottomActionEnabled("PT", canPaste);
        };
    }
    pinnedVerticalScrollControl->setPermanentFooterActions(true);
    pinnedVerticalScrollControl->setBottomActions({
        {"CA", [this]
                  {
                      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
                      {
                          if (safe == nullptr) return;
                          auto* shown = safe->getVisibleEditor();
                          shown->toggleAllModulesCollapsed(shown->audioProcessor.getSelectedCrossoverRange());
                      });
                  },
              [this]
                  {
                      auto* shown = getVisibleEditor();
                      return shown->areAllModulesCollapsed(shown->audioProcessor.getSelectedCrossoverRange());
                  }},
        {"AT", [this]
                  {
                      auto* visibleEditor = getVisibleEditor();
                      visibleEditor->showUnitPage(UnitPage::about);
                  }},
        {"?", [this]
                  {
                      const auto id = shell_editor_ui::key("control_help_enabled");
                      auto& state = getWindowGeometryState();
                      state.setProperty(id, !bool(state.getProperty(id, false)), nullptr);
                  },
              [this] { return bool(getWindowGeometryState().getProperty(
                           shell_editor_ui::key("control_help_enabled"), false)); }}
    });
    pinnedVerticalScrollControl->onValueChanged = [this]
    {
        auto* visibleEditor = getVisibleEditor();
        const int maximum = visibleEditor->getVerticalScrollMaximum();
        visibleEditor->filterViewport.setViewPosition(0,
            juce::roundToInt(pinnedVerticalScrollControl->getValue() * double(maximum)));
    };
    pinnedVerticalScrollControl->onStepRequested = [this] (int direction)
    {
        auto* visibleEditor = getVisibleEditor();
        viewport_scroll::step(visibleEditor->filterViewport, viewport_scroll::Axis::vertical,
                              direction, *pinnedVerticalScrollControl);
    };
    addChildComponent(*pinnedVerticalScrollControl);
    // The selected dock tiles are native controls bound to the source parameters.
    addAndMakeVisible(quickAccessStrip);
    quickAccessStrip.addAndMakeVisible(quickAccessViewport);
    quickAccessViewport.setViewedComponent(&quickAccessContent, false);
    quickAccessViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    quickAccessViewport.setWantsKeyboardFocus(false);
    quickAccessScrollControl = std::make_unique<LocalContinuousControl>("DOCK");
    quickAccessScrollControl->setName("dock scroll");
    quickAccessScrollControl->setComponentID("quick-access-scroll");
    quickAccessScrollControl->getProperties().set("disableDockSelection", true);
    quickAccessScrollControl->onValueChanged = [this]
    {
        const bool vertical = isDockOnly()
            && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
        auto& shown = activeDockViewport();
        const auto& content = activeDockContent();
        const auto maximum = juce::jmax(0, vertical
            ? content.getHeight() - shown.getHeight()
            : content.getWidth() - shown.getWidth());
        const auto offset = juce::roundToInt(quickAccessScrollControl->getValue() * double(maximum));
        shown.setViewPosition(vertical ? 0 : offset, vertical ? offset : 0);
    };
    quickAccessScrollControl->onStepRequested = [this] (int direction)
    {
        const bool vertical = isDockOnly()
            && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_vertical"), false));
        viewport_scroll::step(activeDockViewport(),
            vertical ? viewport_scroll::Axis::vertical : viewport_scroll::Axis::horizontal,
            direction, *quickAccessScrollControl);
    };
    quickAccessViewport.onViewChanged = [this] { syncQuickAccessScrollControl(); };
    linkViewport.onViewChanged = [this] { syncQuickAccessScrollControl(); };
    quickAccessScrollControl->setBottomComponent(dockControls);
    quickAccessScrollControl->getProperties().set("middleActionsInName", true);
    quickAccessScrollControl->setMiddleActions({
        {"DCK", [this] { showDockTab(false); }, [this] { return !linkNavigation; },
         -1, false, {}, false, "Shows the docked controls"},
        {"PLK", [this] { showDockTab(true); }, [this] { return linkNavigation; },
         -1, false, {}, false, "Link groups; ctrl+click a value: +, then -, then off"}});
    quickAccessStrip.addAndMakeVisible(*quickAccessScrollControl);
    // Marking remains visible at the source in the scrolling viewport;
    // mirrored dock controls use their ordinary neutral frame and rail.
    quickAccessContent.getProperties().set("suppressManualSelectionHighlight", true);
    quickAccessStrip.getProperties().set("foregroundOccluder", true);
    dockControls.add.onClick = [this] { addParameterLink(); };
    dockControls.del.onClick = [this] { removeParameterLink(); };
    dockControls.collapse.onClick = [this] { setDockOnly(dockControls.collapse.getToggleState()); };
    dockControls.vertical.onClick = [this]
    {
        auto* root = this;
        while (auto* parent = root->findParentComponentOfClass<AvaAudioProcessorEditor>()) root = parent;
        if (!root->isDockOnly())
        {
            dockControls.vertical.setToggleState(false, juce::dontSendNotification);
            return;
        }
        const bool vertical = dockControls.vertical.getToggleState();
        root->getWindowGeometryState().setProperty(shell_editor_ui::key("dock_vertical"), vertical, nullptr);
        const auto width = getEditorWidth(*root);
        root->applyDockWindowSize(width, root->getMinimumEditorHeight());
        root->resized();
    };
    pinnedRoutingScrollControl->getProperties().set("middleActionsInName", true);
    pinnedRoutingScrollControl->setMiddleActions({
        {"I", [this] { showPinnedTab(false, false); }, [this] { return !presetNavigation && !unitNavigation; },
         -1, false, {}, false, "Shows the instances column"},
        {"U", [this] { showPinnedTab(false, true); }, [this] { return !presetNavigation && unitNavigation; },
         -1, false, {}, false, "Shows the units column"},
        {"P", [this] { showPinnedTab(true, unitNavigation); }, [this] { return presetNavigation; },
         -1, false, {}, false, "Shows the unit presets"}});
    // The search is a fixed overlay, not a child of the scrolling canvas.
    // Its space is still reserved by layoutUnifiedBlocks().
    if (controlSearchPanel != nullptr)
    {
        addAndMakeVisible(*controlSearchPanel);
        addChildComponent(controlSearchPanel->getResultsZone());
    }
    filterViewport.setViewedComponent(&moduleContent, false);
    filterViewport.onViewChanged = [this]
    {
        // The pinned strip is independent of the scrolling canvas. Its geometry
        // is updated by layout/search/visibility events, not by offset changes.
        // Nested INSTANCE editors use the root's fixed vertical controller.
        getNavigationHost()->syncVerticalScrollControl();
        // Skip the temporary scroll reset while DAW Undo rebuilds the page.
        if (canStoreEditorUiState() && !layingOutEditor)
        {
            static const auto key = shell_editor_ui::key("scroll.eql");
            const int y = filterViewport.getViewPositionY();
            if (int(valueTreeState.state.getProperty(key, 0)) != y)
                valueTreeState.state.setProperty(key, y, nullptr);
        }
    };
    filterViewport.onBackgroundClick = [this] { grabKeyboardFocus(); };
    filterViewport.setName("filter-viewport");
    filterContent.setName("filter-content");
    if (auto* holder = eqlContent.getParentComponent()) holder->setName("filter-scroll");
    filterViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    filterViewport.setWantsKeyboardFocus(false);
    addAndMakeVisible(filterViewport);

    juce::StringArray unitNumbers;
    for (int number = 1; number <= InstanceLinkRegistry::maxUnitNumber; ++number)
        unitNumbers.add(InstanceLinkRegistry::formatUnitNumber(number));
    unitNumberControl = std::make_unique<LocalChoiceControl>("UNIT-N", unitNumbers, 0);
    // Retain the previous dock identity when changing the visible caption.
    unitNumberControl->setName("UNIT\nNUMBER");
    unitNumberControl->getProperties().set("unitWideDockControl", true);
    unitNumberControl->setBottomIndicatorsVisible(false, false);
    unitNumberControl->onValueChanged = [this]
    {
        const auto unit = audioProcessor.getRoutingOwner().getLinkSessionId();
        InstanceLinkRegistry::instance().setUnitNumber(unit, unitNumberControl->getSelectedChoiceIndex() + 1);
        refreshInstanceLinkControls();
    };

    configureUnitLinkActions(*unitNumberControl);
    linkingRow.content.addAndMakeVisible(*unitNumberControl);

    linkStatusControl = std::make_unique<SquareTextLabel>();
    linkStatusControl->setName("unit-link-status");
    linkStatusControl->setStatusTitle("LSTATE");
    linkStatusControl->setText("RCVED\nSENT", juce::dontSendNotification);
    linkStatusControl->getProperties().set("unitWideDockControl", true);
    linkStatusControl->setColour(juce::Label::outlineColourId, uiGreyLight);
    linkStatusControl->setJustificationType(juce::Justification::centred);
    linkStatusControl->setWantsKeyboardFocus(false);
    linkingRow.content.addAndMakeVisible(*linkStatusControl);

    for (auto& control : linkToControls)
    {
        control = makeLinkReadout("SENT");
        control->setVisible(false);
    }

    // Internal ROUTING nodes are different from host UNITs. This independent
    // selector always addresses other INSTANCEs inside the same root AVA.
    linkInstanceControl = std::make_unique<LocalChoiceControl>(
        "INSLINK", juce::StringArray { "NONE" }, 0);
    linkInstanceControl->setComponentID("INSTANCE\nLINK");
    linkInstanceControl->setBottomIndicatorsVisible(false, false);
    linkInstanceControl->setAlwaysUseChoiceList(true);
    linkInstanceControl->onValueChanged = [this] { changeRoutingLinkDestination(); };
    instanceMainRow.content.addAndMakeVisible(*linkInstanceControl);
    refreshInstanceLinkControls();

    displayedModule = audioProcessor.getActiveModule();

    setupShellControls();

    setupPresetControls();

    filterDisplayOrder.reserve(EqlModuleProcessor::maxFilterCount);
    for (int filterIndex = 0; filterIndex < EqlModuleProcessor::maxFilterCount; ++filterIndex)
        filterDisplayOrder.push_back(filterIndex);

    if (auto* initialEqlProcessor = audioProcessor.getEqlModuleProcessor())
        setupEqlControls(initialEqlProcessor->getValueTreeState());

    for (size_t index = 0; index < eqlScrollRows.size(); ++index)
    {
        eqlScrollRows[index] = std::make_unique<HeaderControlRow>(eqlContent);
        eqlScrollRows[index]->attach("eql-row-" + juce::String(index == 0 ? 1 : 3));
        eqlScrollRows[index]->setScrollLabel(eqlScrollLabels[index]);
    }
    eqlScrollRows[1]->setScrollMenu(
        {"AD", "eql-filter-add", [this] { if (addFilterButton && addFilterButton->onTrigger) addFilterButton->onTrigger(); }},
        {{{"SR", "eql-sort-filters", [this] { sortFilterSections(); clearKeyboardFocus(*this); }},
          {"DL", "eql-filter-delete", [this] { if (deleteFilterButton && deleteFilterButton->onTrigger) deleteFilterButton->onTrigger(); }},
          {"CP", "eql-filter-copy", [this] { if (copyFilterButton && copyFilterButton->onTrigger) copyFilterButton->onTrigger(); }},
          {"PT", "eql-filter-paste", [this] { if (pasteFilterButton && pasteFilterButton->onTrigger) pasteFilterButton->onTrigger(); }}}});

    restoreEditorStateFromValueTree();

    aboutPanel = makeAboutPanel(shell_setup_support::getMixolveInfoMarkdown(),
        [this] { showUnitPage(UnitPage::main); });
    aboutPanel->setName("about");
    addChildComponent(*aboutPanel);
    coloursPanel = makeModuleColoursPanel([this]() -> juce::ValueTree& { return getRootWindowState(); },
        [this] { showUnitPage(UnitPage::main); });
    addChildComponent(*coloursPanel);
    windowDragHandle = std::make_unique<SidebarFocusHandle>();
    windowDragHandle->setName("window-drag-handle");
    windowDragHandle->setWantsKeyboardFocus(false);
    addAndMakeVisible(*windowDragHandle);
    windowMoveGesture = std::make_unique<WindowMoveGesture>(*windowDragHandle, *this,
        [this] { return isDockOnly(); });
    const auto makeOpen = [this](UnitPage page)
    {
        return [this, page]
        {
            if (isDockOnly()) setDockOnly(false);
            showUnitPage(page);
        };
    };
    opens1Control = std::make_unique<PushControl>("ROUTING", false);
    opens1Control->setName("opens-1");
    opens1Control->getProperties().set("unitWideDockControl", true);
    opens1Control->getProperties().set("plainActionRows", true);
    opens1Control->getProperties().set("controlHelp", "Opens the ROUTING, CONNECT or COLORS page");
    opens1Control->getProperties().set("pushActionLabel", "CONNECT");
    opens1Control->setBottomIndicatorsVisible(false, false);
    opens1Control->setNameAction(makeOpen(UnitPage::routing));
    opens1Control->onTrigger = makeOpen(UnitPage::linking);
    opens1Control->setBottomActions({{"COLORS", makeOpen(UnitPage::colours)}});
    unitMainRow.content.addAndMakeVisible(*opens1Control);

    // Native UNIT MAIN controls use the same Ctrl-click quick-access marking
    // as all module controls (no special treatment for action/toggle controls).

    // A newly opened editor must not flash for clips that occurred before it
    // existed. A nested editor inherits the current UNIT indicator hold.
    lastClipEventCount = audioProcessor.getRoutingOwner().getGlobalClipEventCount();
    if (auto* owner = getUnitView(); owner != nullptr && owner != this)
    {
        lastClipEventCount = owner->lastClipEventCount;
        lastClipIndicatorTimeMs = owner->lastClipIndicatorTimeMs;
    }
    startTimerHz(60);
    registerParameterListeners();

    updateSectionStates();
    setResizeLimits(getEditorWidth(*this), getMinimumEditorHeight(),
                    getEditorWidth(*this), getMaximumEditorHeight());
    getConstrainer()->setFixedAspectRatio(0.0);
    const auto expandedHeight = expandedHeightForRows(shell_editor_ui::editorRows(getWindowGeometryState()));
    const juce::Point<int> editorSize { getEditorWidth(*this),
        isDockOnly() ? getMinimumEditorHeight() : expandedHeight };
    setSize(editorSize.x, editorSize.y);

    restoreEditorUiState();
    restoringEditorUiState = false;

    // Do not resnapshot the entire DSP model on every GUI open. The baseline
    // and both A/B slots are owned by the processor and outlive this editor.
    // Only capture after first creation or if parameters changed while closed.
    auto& historyState = audioProcessor.getHistoryState();
    const bool needsHistoryBaseline = !audioProcessor.isRoutingInstance()
        && (committedHistorySnapshot.isEmpty()
            || (audioProcessor.getContentEditors().size() == 1
                && historyState.committedRevision != audioProcessor.getStateRevision()));
    const bool needsA = !audioProcessor.isABCompareSnapshotValid(0);
    const bool needsB = !audioProcessor.isABCompareSnapshotValid(1);
    if (needsHistoryBaseline || needsA || needsB)
    {
        juce::MemoryBlock initialHistory;
        audioProcessor.getStateInformationForABCompareSnapshot(initialHistory);
        if (needsHistoryBaseline)
        {
            committedHistorySnapshot = initialHistory;
            historyState.committedRevision = audioProcessor.getStateRevision();
        }
        // Missing A/B defaults are UI initialization, not a user action.
        // They must not generate nonParameterStateChanged events in the host.
        if (needsA)
            audioProcessor.setABCompareSnapshot(0, initialHistory, false);
        if (needsB)
            audioProcessor.setABCompareSnapshot(1,
                makeNoModuleSnapshotFrom(initialHistory, audioProcessor), false);
    }

    if (!audioProcessor.isABCompareSnapshotValid(audioProcessor.getABCompareActiveSlot()))
        audioProcessor.setABCompareActiveSlot(0, false);

    // The editor starts with a baseline matching the current processor. A
    // zero revision observer would schedule a redundant full snapshot on the
    // very first timer tick, even without any intervening audio-state edit.
    observedStateRevision = audioProcessor.getStateRevision();
    updateUndoRedoButtons();
    if (routingInstanceId == 0)
    {
        hostStateActionTracker = std::make_unique<HostStateActionTracker>(*this, audioProcessor);
        addMouseListener(hostStateActionTracker.get(), true);
        openRoutingInstance(restoredInstanceId);
    }
}

AvaAudioProcessorEditor* AvaAudioProcessorEditor::getUnitView() const noexcept
{
    return routingViewOwner != nullptr ? routingViewOwner : const_cast<AvaAudioProcessorEditor*>(this);
}

AvaAudioProcessorEditor* AvaAudioProcessorEditor::getNavigationHost() const noexcept
{
    auto* unit = getUnitView();
    return unit->foreignViewHost != nullptr ? unit->foreignViewHost : unit;
}

AvaAudioProcessorEditor* AvaAudioProcessorEditor::getDisplayedUnitView() const noexcept
{
    auto* unit = getUnitView();
    return unit->foreignUnitEditor != nullptr ? unit->foreignUnitEditor.get() : unit;
}

AvaAudioProcessorEditor* AvaAudioProcessorEditor::getVisibleEditor() const noexcept
{
    // An INSTANCE view is already the leaf. During construction it may not
    // yet be installed in its owner's activeInstanceEditor.
    if (routingViewOwner != nullptr) return const_cast<AvaAudioProcessorEditor*>(this);
    auto* unit = getDisplayedUnitView();
    return unit->activeInstanceEditor != nullptr ? unit->activeInstanceEditor.get() : unit;
}

juce::ValueTree& AvaAudioProcessorEditor::getRootWindowState() const
{
    return getUnitView()->valueTreeState.state;
}

juce::ValueTree& AvaAudioProcessorEditor::getWindowGeometryState() const
{
    return getNavigationHost()->valueTreeState.state;
}

int AvaAudioProcessorEditor::getDisplayedDockCount() const
{
    return shell_editor_ui::dockControlCount(getNavigationHost()->getDisplayedUnitView()->getRootWindowState());
}

void AvaAudioProcessorEditor::configureUnitLinkActions(ChoiceField& field)
{
    const auto isActive = [this](bool receive)
    {
        const auto source = audioProcessor.getRoutingOwner().getLinkSessionId();
        auto& registry = InstanceLinkRegistry::instance();
        return receive ? registry.isReceiveEnabled(source) : registry.isSendEnabled(source);
    };
    const auto toggle = [this, isActive](bool receive)
    {
        auto& root = audioProcessor.getRoutingOwner();
        auto& registry = InstanceLinkRegistry::instance();
        const auto source = root.getLinkSessionId();
        if (receive) registry.setReceiveEnabled(source, !isActive(true));
        else registry.setSendEnabled(source, !isActive(false));
        root.notifyHostOfStateChange();
        refreshInstanceLinkControls();
    };
    field.setBottomActions({{"RCV", [toggle] { toggle(true); }, [isActive] { return isActive(true); }},
                            {"SND", [toggle] { toggle(false); }, [isActive] { return isActive(false); }}});
    for (auto* child : field.getChildren())
        if (auto* button = dynamic_cast<InternalControlButton*>(child);
            button != nullptr && button->getButtonText() == "SND")
        {
            button->setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            button->onDrop = [this](juce::Point<int> screen)
            {
                auto* hit = juce::Desktop::getInstance().findComponentAt(screen);
                if (hit == nullptr) return;
                auto* recipient = dynamic_cast<AvaAudioProcessorEditor*>(hit);
                if (recipient == nullptr) recipient = hit->findParentComponentOfClass<AvaAudioProcessorEditor>();
                if (recipient == nullptr) return;
                auto& from = audioProcessor.getRoutingOwner();
                auto& to = recipient->getNavigationHost()->getDisplayedUnitView()->audioProcessor.getRoutingOwner();
                if (InstanceLinkRegistry::instance().linkDraggedUnit(from.getLinkSessionId(), to.getLinkSessionId()))
                {
                    from.notifyHostOfStateChange();
                    to.notifyHostOfStateChange();
                    refreshInstanceLinkControls();
                    recipient->getNavigationHost()->getDisplayedUnitView()->refreshInstanceLinkControls();
                }
            };
        }
}

void AvaAudioProcessorEditor::refreshInstanceLinkControls()
{
    if (unitNumberControl == nullptr) return;
    auto& registry = InstanceLinkRegistry::instance();
    const auto source = audioProcessor.getRoutingOwner().getLinkSessionId();
    const auto number = registry.unitNumber(source);
    unitNumberControl->setSelectedChoiceIndex(number - 1, false);
    unitMainRow.setScrollLabel("UNIT");
    // Repaint only when the state of an embedded toggle actually changes.
    for (auto* child : unitNumberControl->getChildren())
        if (auto* button = dynamic_cast<InternalControlButton*>(child))
        {
            const bool receiving = button->getButtonText() == "RCV";
            const bool active = receiving ? registry.isReceiveEnabled(source) : registry.isSendEnabled(source);
            if (button->getToggleState() != active) button->setActive(active);
        }
    const auto traffic = registry.activity(source);
    const auto now = juce::Time::getMillisecondCounter();
    constexpr uint32_t activityReleaseMs = 100;
    if (linkStatusControl != nullptr)
        linkStatusControl->setStatusActivity(traffic.receivedAt != 0 && now - traffic.receivedAt < activityReleaseMs,
                                             traffic.sentAt != 0 && now - traffic.sentAt < activityReleaseMs);
    const auto peers = registry.peers(source);
    const auto targets = registry.unitLinkTargets(source);
    const auto count = registry.unitLinkCount(source);
    // A saved target is not necessarily a live link. During project loading
    // (or after a UNIT is deleted) its UUID may not resolve to any peer.
    // Keep that saved identity for restoration, but never draw a ghost tile.
    const auto findOutgoingPeer = [&peers](const juce::String& target)
    {
        return std::find_if(peers.begin(), peers.end(), [&target](const auto& candidate)
        {
            return candidate.linked && candidate.matchesTarget(target);
        });
    };
    std::vector<int> outgoing;
    for (int index = 0; index < count; ++index)
        if (findOutgoingPeer(targets[index]) != peers.end()) outgoing.push_back(index);
    juce::StringArray incoming;
    for (const auto& peer : peers)
        if (peer.incoming) incoming.add(peer.name);
    const bool changed = outgoing != visibleOutgoingLinks || incoming != incomingLinkNames;
    visibleOutgoingLinks = std::move(outgoing);
    if (incoming != incomingLinkNames)
    {
        incomingLinkNames = incoming;
        incomingLinkControls.clear();
        for (const auto& name : incomingLinkNames)
        {
            auto label = makeLinkReadout("RCVED");
            label->setText(linkReadoutText(name), juce::dontSendNotification);
            linkingRow.content.addAndMakeVisible(*label);
            incomingLinkControls.push_back(std::move(label));
        }
    }
    for (size_t index = 0; index < linkToControls.size(); ++index)
    {
        auto& control = *linkToControls[index];
        const bool visible = std::find(visibleOutgoingLinks.begin(), visibleOutgoingLinks.end(), int(index)) != visibleOutgoingLinks.end();
        if (visible && control.getParentComponent() != &linkingRow.content)
            linkingRow.content.addAndMakeVisible(control);
        else if (!visible && control.getParentComponent() == &linkingRow.content)
            linkingRow.content.removeChildComponent(&control);
        control.setVisible(visible);
    }
    for (int row : visibleOutgoingLinks)
    {
        auto& control = *linkToControls[size_t(row)];
        const auto peer = findOutgoingPeer(targets[row]);
        // visibleOutgoingLinks was built from this same immutable peer list.
        if (peer == peers.end()) continue;
        const auto text = linkReadoutText(peer->name);
        if (control.getText() != text)
            control.setText(text, juce::dontSendNotification);
    }
    if (changed && !restoringEditorUiState && unitPage == UnitPage::linking) resized();
    refreshRoutingLinkControl();
}

void AvaAudioProcessorEditor::refreshRoutingLinkControl()
{
    if (linkInstanceControl == nullptr) return;
    auto& registry = InstanceLinkRegistry::instance();
    auto& root = audioProcessor.getRoutingOwner();
    const auto sourceId = audioProcessor.getRoutingInstanceId();
    const auto peers = registry.routingPeers(root, sourceId);
    juce::StringArray names { "NONE" };
    std::vector<uint64_t> ids;
    ids.reserve(peers.size());
    for (const auto& peer : peers)
    {
        names.add(peer.name);
        ids.push_back(peer.id);
    }
    if (peers.size() > 1) names.add("LINK-A");
    if (names != routingPeerNames || ids != routingPeerIds)
    {
        routingPeerNames = names;
        routingPeerIds = std::move(ids);
        linkInstanceControl->setChoices(routingPeerNames);
    }
    linkInstanceControl->setInteractionEnabled(!peers.empty());
    int selected = 0;
    if (focusedRoutingAll && peers.size() > 1)
        selected = int(peers.size()) + 1;
    else if (focusedRoutingPeerId != 0)
        for (size_t i = 0; i < peers.size(); ++i)
            if (peers[i].id == focusedRoutingPeerId) { selected = int(i) + 1; break; }
    linkInstanceControl->setSelectedChoiceIndex(selected, false);
    const bool selectedIsLinked = selected == int(peers.size()) + 1 && peers.size() > 1
        ? std::all_of(peers.begin(), peers.end(), [](const auto& peer) { return peer.linked; })
        : selected > 0 && selected <= int(peers.size())
            ? peers[size_t(selected - 1)].linked
            : std::any_of(peers.begin(), peers.end(), [](const auto& peer) { return peer.linked; });
    linkInstanceControl->setSelectionHighlighted(selectedIsLinked);
}

void AvaAudioProcessorEditor::changeRoutingLinkDestination()
{
    if (linkInstanceControl == nullptr) return;
    const auto selected = linkInstanceControl->getSelectedChoiceIndex();
    if (selected <= 0) { focusedRoutingPeerId = 0; focusedRoutingAll = false; return; }
    auto& registry = InstanceLinkRegistry::instance();
    auto& root = audioProcessor.getRoutingOwner();
    const auto sourceId = audioProcessor.getRoutingInstanceId();
    const auto peers = registry.routingPeers(root, sourceId);
    if (selected == int(peers.size()) + 1 && peers.size() > 1)
    {
        const bool allLinked = std::all_of(peers.begin(), peers.end(),
            [](const auto& peer) { return peer.linked; });
        for (const auto& peer : peers)
            registry.setRoutingLinked(root, sourceId, int(peer.id), !allLinked);
        focusedRoutingPeerId = 0;
        focusedRoutingAll = true;
    }
    else if (selected > 0 && selected <= int(peers.size()))
    {
        const auto& peer = peers[size_t(selected - 1)];
        registry.setRoutingLinked(root, sourceId, int(peer.id), !peer.linked);
        focusedRoutingPeerId = peer.id;
        focusedRoutingAll = false;
    }
    refreshRoutingLinkControl();
}
