#include "EqlCopyEditor.h"
#include "ModuleList.h"
#include "Editor.h"
#include "ControlHelp.h"
#include "EditorStateSchema.h"
#include "LookAndFeel.h"
#include "FilterSection.h"
#include "PresetSection.h"
#include "../crossover/Editor.h"
#include "../routing/Panel.h"
#include "OscPanel.h"
#include "../modules/eql/PresetStorage.h"
#include "../modules/shared/BlockChainProcessor.h"
#include "../modules/nst/DropPanel.h"

#include <cmath>

AvaAudioProcessorEditor::~AvaAudioProcessorEditor()
{
    if (pinnedRoutingDragSourceId != 0) juce::Component::beginDragAutoRepeat(0);
    detachAnaSnapshotsPage(anaSnapshotsPanel.getComponent());
    foreignUnitEditor.reset();
    activeInstanceEditor.reset();
    activeInstanceProcessor.reset();
    if (controlSearchPanel != nullptr)
        controlSearchPanel->onClipboardActionsChanged = {};
    // A deferred mouse-up may still be pending when the editor closes.
    if (hostStateActionTracker != nullptr)
    {
        removeMouseListener(hostStateActionTracker.get());
        hostStateActionTracker.reset();
    }
    cancelFilterDrag();
    audioProcessor.removeContentEditor(this);
    commitPendingHistorySnapshot(true);
    unregisterParameterListeners();
    storeEditorStateToValueTree();
    stopTimer();
    pinnedRoutingViewport.onViewChanged = {};
    quickAccessViewport.onViewChanged = {};
    pinnedRoutingViewport.setViewedComponent(nullptr, false);
    slotsViewport.setViewedComponent(nullptr, false);
    setLookAndFeel(nullptr);
}

void AvaAudioProcessorEditor::timerCallback()
{
    // The vector background is rendered once on a worker, not on the paint
    // thread. Reveal it as soon as the cached 1064x1064 result is published.
    const auto backgroundRevision = ava::ui_svg::getBackgroundRasterRevision();
    const auto textureRevision = ava::ui_svg::getControlTextureRasterRevision();
    if (lastBackgroundRasterRevision != backgroundRevision
        || lastControlTextureRasterRevision != textureRevision)
    {
        lastBackgroundRasterRevision = backgroundRevision;
        lastControlTextureRasterRevision = textureRevision;
        repaint();
        if (activeInstanceEditor != nullptr)
        {
            activeInstanceEditor->repaint();
        }
    }
    // The host may open the plugin without focusing any JUCE component.
    // Claim focus once after attachment, without interrupting an active child
    // editor, prompt, or an already focused search box.
    if (initialKeyboardFocusPending && isShowing()
        && shell_editor_ui::hasPluginKeyboardFocus(*this))
    {
        if (!hasKeyboardFocus(true) && (textPromptOverlay == nullptr || !textPromptOverlay->isVisible()))
            grabKeyboardFocus();
        // A DAW can deny the first focus request before its plugin window is
        // activated; retry only while this editor is the active plugin window.
        initialKeyboardFocusPending = hasKeyboardFocus(true) == false;
    }
    refreshInstanceLinkControls();
    refreshReaperSidechainControls();
    refreshPinnedRoutingStrip();
    if (unitSampleRateLabel != nullptr)
    {
        const auto sampleRate = audioProcessor.getRoutingOwner().getSampleRate();
        juce::String value = "—";
        if (sampleRate > 0.0 && std::isfinite(sampleRate))
        {
            const auto latencySamples = audioProcessor.getRoutingOwner().getLatencySamples();
            value = juce::String(juce::roundToInt(sampleRate)) + "\n"
                  + juce::String(latencySamples);
        }
        if (unitSampleRateLabel->getText() != value)
            unitSampleRateLabel->setText(value, juce::dontSendNotification);
    }
    if (unitWidthControl != nullptr)
        unitWidthControl->setSelectedChoiceIndex(
            shell_editor_ui::editorColumns(getWindowGeometryState()) - shell_editor_ui::minEditorColumns, false);
    if (unitWidthControl != nullptr)
        if (auto* height = dynamic_cast<LocalChoiceControl*>(unitWidthControl->getBottomValue()))
        {
            const auto index = shell_editor_ui::editorRows(getWindowGeometryState()) - minEditorRows;
            if (height->getSelectedChoiceIndex() != index)
                height->setSelectedChoiceIndex(index, false);
        }
    if (unitDockSizeControl != nullptr)
        unitDockSizeControl->setSelectedChoiceIndex(shell_editor_ui::dockControlCount(getRootWindowState()) - 1, false);
    if (unitZoomControl != nullptr)
    {
        const auto zoom = shell_editor_ui::zoomChoiceIndex(shell_editor_ui::zoomStep(getWindowGeometryState()));
        if (unitZoomControl->getSelectedChoiceIndex() != zoom)
            unitZoomControl->setSelectedChoiceIndex(zoom, false);
    }
    if (activeInstanceId != 0
        && audioProcessor.getRoutingInstanceHandle(activeInstanceId) == nullptr)
        closeRoutingInstance();

    const auto revision = audioProcessor.getStateRevision();
    if (!audioProcessor.isRoutingInstance() && revision != observedStateRevision) {
        observedStateRevision = revision;
        pendingHistorySnapshot.store(true);
        lastHistoryChangeTimeMs.store(juce::Time::getMillisecondCounter());
    }
    commitPendingHistorySnapshot();
    updateUndoRedoButtons();

    const auto activeModule = audioProcessor.getActiveModule();
    const auto moduleStateChanged = displayedModule != activeModule;

    if (moduleStateChanged)
        resyncEditorFromProcessorState();

    updateInstanceScrollLabel();
    if (moduleList != nullptr && filterViewport.isVisible())
        moduleList->refreshItemsIfChanged();
    const auto clipEventCount = audioProcessor.getRoutingOwner().getGlobalClipEventCount();
    const auto now = juce::Time::getMillisecondCounter();
    if (controlSearchPanel != nullptr && controlSearchPanel->isShowing()
        && now - lastHostTrackNameRefreshMs >= 250)
    {
        lastHostTrackNameRefreshMs = now;
        controlSearchPanel->setEmptyFieldLabel(getDisplayedUnitView()->audioProcessor.getHostTrackName());
    }

    {
        if (clipEventCount != lastClipEventCount)
        {
            lastClipEventCount = clipEventCount;
            lastClipIndicatorTimeMs = now;
        }

        // Lit while the output is clipping, then released 50 ms after the last
        // clipped block instead of sitting on a fixed hold.
        constexpr uint32_t clipIndicatorReleaseMs = 50;
        const auto showClipIndicator = lastClipIndicatorTimeMs != 0
            && now - lastClipIndicatorTimeMs < clipIndicatorReleaseMs;

        clipIndicatorShown = showClipIndicator;
        if (clipCountControl != nullptr)
        {
            const auto count = juce::String(static_cast<juce::int64>(audioProcessor.getRoutingOwner().getGlobalClipCount()));
            if (clipCountControl->getText() != count)
                clipCountControl->setText(count, juce::dontSendNotification);
            clipCountControl->setStatusActivity(showClipIndicator);
        }
    }
    syncQuickAccessControls();

    if (auto* blockChainEditor = dynamic_cast<CrossoverModuleComponent*>(blockChainModuleEditor.get()); blockChainEditor != nullptr && filterViewport.isVisible())
        blockChainEditor->refreshExternalState();

    if (auto* dynEditor = dynamic_cast<CrossoverModuleComponent*>(dynModuleEditor.get()); dynEditor != nullptr && filterViewport.isVisible())
        dynEditor->refreshExternalState();

    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get()); editor != nullptr && editor->isVisible())
        editor->refreshExternalState();
    for (auto& [uid, component] : copiedModuleEditors)
    {
        juce::ignoreUnused(uid);
        if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(component.get()))
            editor->refreshExternalState();
    }

    if (filterViewport.isVisible() && presetsSection != nullptr)
    {
        const auto stamp = getFilterPresetCatalogStamp();
        if (stamp.isNotEmpty())
        {
            if (stamp != presetsSection->catalogStamp && !presetsSection->presetChoice.isMouseButtonDown(true))
            {
                presetsSection->catalogStamp = stamp;
                refreshFilterPresetList();
            }
            for (auto& [uid, copy] : eqlCopyEditors)
            {
                juce::ignoreUnused(uid);
                if (copy->isVisible()) copy->refreshPresetsIfCatalogChanged(stamp);
            }
        }
    }

    if (oscPanel != nullptr)
        oscPanel->refresh();

    updateControlHelp();
}

void AvaAudioProcessorEditor::updateNstHoverStatus()
{
    auto* visibleEditor = getVisibleEditor();
    auto* panel = getSharedSearchPanel();
    if (panel != nullptr && (!panel->isShowing() || isDockOnly())) panel = nullptr;
    if (nstStatusPanel != panel)
    {
        if (nstStatusPanel != nullptr) nstStatusPanel->setHoverStatus({});
        nstStatusPanel = panel;
    }
    if (panel == nullptr) return;

    const auto screen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
    auto* hit = juce::Desktop::getInstance().findComponentAt(screen);
    if (hit != nullptr && visibleEditor->isParentOf(hit))
        for (auto* control = hit; control != visibleEditor; control = control->getParentComponent())
        {
            if (control->getComponentID() != "nst-scroll") continue;
            auto& processor = visibleEditor->audioProcessor;
            auto* chain = processor.getBlockChainProcessor();
            auto band = processor.getSelectedCrossoverRange();
            for (auto* parent = control->getParentComponent(); parent != visibleEditor; parent = parent->getParentComponent())
            {
                const int uid = int(parent->getProperties().getWithDefault("moduleCopyUid", -1));
                if (uid < ava::module_stack::originalCount) continue;
                chain = processor.getCopiedBlockChainProcessor(uid);
                band = size_t(int(parent->getProperties().getWithDefault("moduleCopyBand", int(band))));
                break;
            }
            if (chain != nullptr)
            {
                if (auto session = chain->getNstSession(band))
                {
                    panel->setHoverStatus(ava::modules::nst_drop::getStatusText(*session));
                    return;
                }
            }
            break;
        }
    panel->setHoverStatus({});
}

void AvaAudioProcessorEditor::updateControlHelp()
{
    // The root owns the gesture even when the hovered control is in a nested
    // instance editor or a pinned row belonging to the unit.
    if (getNavigationHost() != this) return;
    updateNstHoverStatus();

    const auto clearPanel = [this]
    {
        if (controlHelpPanel != nullptr)
            controlHelpPanel->setHelpText({});
        controlHelpPanel = nullptr;
    };
    const auto showOverlay = [this](bool show)
    {
        if (controlHelpOverlayVisible == show) return;
        controlHelpOverlayVisible = show;
        repaint();
    };
    // The ? action on VSCR controls help mode. Keep the original
    // hover hit-testing and presentation, without requiring Ctrl+Shift.
    if (isDockOnly() || !isShowing() || !bool(getRootWindowState().getProperty(
            shell_editor_ui::key("control_help_enabled"), false)))
    {
        clearPanel();
        showOverlay(false);
        controlHelpText.clear();
        controlHelpReflowPointer.reset();
        return;
    }
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;

    const auto screen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
    auto* panel = getSharedSearchPanel();
    if (panel != nullptr && !panel->isShowing()) panel = nullptr;
    const bool destinationChanged = controlHelpPanel != panel
        || (panel == nullptr && !controlHelpOverlayVisible);

    juce::String text;
    const bool reevaluate = controlHelpReflowPointer != screen || destinationChanged;
    if (reevaluate)
    {
        controlHelpReflowPointer.reset();
        auto* hit = juce::Desktop::getInstance().findComponentAt(screen);
        if (hit != nullptr && isParentOf(hit))
            for (auto* target = hit; target != nullptr && target != this; target = target->getParentComponent())
            {
                text = control_help::describe(*target, screen);
                if (text.isNotEmpty()) break;
            }
        // Do not leave the previous control's explanation on screen when the
        // pointer reaches a cell that has no applicable hint.
        if (text.isEmpty())
        {
            if (controlHelpText.isNotEmpty())
            {
                controlHelpText.clear();
                clearPanel();
                showOverlay(false);
            }
            return;
        }
    }

    const auto newHint = text.isNotEmpty() && text != controlHelpText;
    if (!newHint && !destinationChanged) return;
    if (newHint) controlHelpText = std::move(text);
    if (controlHelpText.isEmpty()) return;

    if (destinationChanged)
    {
        clearPanel();
        controlHelpPanel = panel;
    }
    showOverlay(panel == nullptr);
    if (panel == nullptr)
    {
        controlHelpStartedAtMs = juce::Time::getMillisecondCounterHiRes();
        repaint();
        return;
    }
    // Results disappearing can move a different control under a stationary
    // pointer. Preserve the hint that opened help until the pointer moves.
    if (panel->getDisplayedHeight() > controlBlockHeaderHeight)
        controlHelpReflowPointer = screen;
    panel->setHelpText(controlHelpText);
}

void AvaAudioProcessorEditor::paintControlHelpOverlay(juce::Graphics& graphics)
{
    if (isDockOnly() || !controlHelpOverlayVisible || controlHelpText.isEmpty()) return;
    const auto gap = getUiGap(*this);
    const auto bounds = getLocalBounds().reduced(gap, 0).withTrimmedTop(gap)
        .withHeight(controlBlockHeaderHeight);
    if (control_help::paint(graphics, controlHelpText, bounds, controlHelpStartedAtMs))
        scheduleMarqueeRepaint(*this, controlHelpMarqueePending);
}

bool AvaAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (!key.isKeyCode(juce::KeyPress::returnKey)) return false;

    // A prompt, text/numeric edit or search input owns its Enter key. Do not
    // commit an edit and open global search with the same keystroke.
    if (textPromptOverlay != nullptr && textPromptOverlay->isVisible()) return false;
    if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
        if (dynamic_cast<juce::TextEditor*>(focused) != nullptr) return false;

    if (hostSlotMoveSourceIndex >= 0)
    {
        cancelHostSlotMove();
        return true;
    }

    if (auto* visible = getVisibleEditor(); visible != this && visible->isShowing())
        return visible->keyPressed(key);

    if (hasUnitPage()) return false;
    auto* search = getSharedSearchPanel();
    if (search != nullptr && search->isShowing() && !search->hasKeyboardFocus(true))
    {
        search->focusSearch();
        return true;
    }
    return false;
}

void AvaAudioProcessorEditor::mouseDown(const juce::MouseEvent&)
{
    if (hostSlotMoveSourceIndex >= 0) cancelHostSlotMove();
    grabKeyboardFocus();
}
