#include "EqlCopyEditor.h"
#include "ModuleCatalog.h"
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
#include <utility>

AvaAudioProcessorEditor::~AvaAudioProcessorEditor()
{
    controlHelpClickShield.reset();
    if (pinnedRoutingDragSourceId != 0) juce::Component::beginDragAutoRepeat(0);
    detachAnaSnapshotsPage(anaSnapshotsPanel.getComponent());
    foreignUnitEditor.reset();
    activeInstanceEditor.reset();
    activeInstanceProcessor.reset();
    if (controlSearchPanel != nullptr)
        controlSearchPanel->onClipboardActionsChanged = {};
    // A deferred mouse-up may still be pending when the editor closes.
    detachParameterLinks();
    if (hostStateActionTracker != nullptr)
    {
        removeMouseListener(hostStateActionTracker.get());
        hostStateActionTracker.reset();
    }
    cancelFilterDrag();
    audioProcessor.removeContentEditor(this);
    commitPendingHistorySnapshot(true);
    unregisterParameterListeners();
    storeEditorUiState();
    stopTimer();
    pinnedRoutingViewport.onViewChanged = {};
    quickAccessViewport.onViewChanged = {};
    pinnedRoutingViewport.setViewedComponent(nullptr, false);
    if (hostSlotMoveSourceIndex >= 0) cancelHostSlotMove();
    linkingViewport.onViewChanged = {};
    linkingViewport.setViewedComponent(nullptr, false);
    setLookAndFeel(nullptr);
}

void AvaAudioProcessorEditor::timerCallback()
{
    updateParameterLinks();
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
    if (unitHeightControl != nullptr)
        unitHeightControl->setSelectedChoiceIndex(
            shell_editor_ui::editorRows(getWindowGeometryState()) - minEditorRows, false);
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
    const bool bandChanged = observedSelectedBand != audioProcessor.getSelectedCrossoverRange();
    const bool modelChanged = observedEditorModelRevision != audioProcessor.getEditorModelRevision();

    if (!processorStateResyncPending.load() && !audioProcessor.isRestoringState()
        && !isMouseButtonDown(true))
    {
        if (moduleStateChanged || bandChanged)
            resyncEditorFromProcessorState();
        else if (modelChanged)
            scheduleModuleControlsRefresh(true);
    }

    updateInstanceScrollLabel();
    if (moduleCatalog != nullptr && filterViewport.isVisible())
        moduleCatalog->refreshIfChanged();
    const auto clipEventCount = audioProcessor.getRoutingOwner().getGlobalClipEventCount();
    const auto now = juce::Time::getMillisecondCounter();
    if (linkingViewport.isShowing() && now - lastHostSlotClipboardCheckMs >= 500)
        refreshHostSlotClipboardState();
    if (controlSearchPanel != nullptr && controlSearchPanel->isShowing()
        && now - lastHostTrackNameRefreshMs >= 250)
    {
        lastHostTrackNameRefreshMs = now;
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
    if (instanceClipCountControl != nullptr)
    {
        const auto count = juce::String(static_cast<juce::int64>(audioProcessor.getInstanceClipCount()));
        if (instanceClipCountControl->getText() != count)
            instanceClipCountControl->setText(count, juce::dontSendNotification);
        instanceClipCountControl->setStatusActivity(audioProcessor.isInstanceClipActive(now));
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
    const auto show = [this](const juce::String& text)
    {
        if (nstStatusText == text) return;
        nstStatusText = text;
        repaint();
    };
    if (isDockOnly()) { show({}); return; }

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
                    show(ava::modules::nst_drop::getStatusText(*session));
                    return;
                }
            }
            break;
        }
    show({});
}

namespace
{
// A real input target, rather than a MouseListener (which cannot cancel the
// original JUCE mouse event). The whole gesture goes to the shield, including
// drag, double click and wheel; underlying controls never see mouseDown/up.
class HelpClickShield final : public juce::Component
{
public:
    using PassThrough = std::function<bool(juce::Component*, juce::Point<int>)>;
    using Select = std::function<void(juce::Component*, juce::Point<int>)>;
    HelpClickShield(juce::Component& ownerIn, PassThrough passIn, Select selectIn)
        : owner(ownerIn), pass(std::move(passIn)), select(std::move(selectIn))
    {
        setComponentID(ava::manual_text::helpShieldId);
        setAlwaysOnTop(true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    bool hitTest(int x, int y) override
    {
        if (lookingThrough) return false;
        return !pass(underlying({ x, y }), { x, y });
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        // Select on release, not on press: a drag is never a help click.
        pressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        const bool click = std::exchange(pressed, false)
            && !event.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains(event.getPosition());
        if (!click) return;
        select(underlying(event.getPosition()), event.getScreenPosition());
    }
    void mouseDoubleClick(const juce::MouseEvent&) override {}
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
private:
    juce::Component* underlying(juce::Point<int> p)
    {
        juce::ScopedValueSetter<bool> guard(lookingThrough, true);
        return owner.getComponentAt(owner.getLocalPoint(this, p));
    }
    juce::Component& owner;
    PassThrough pass;
    Select select;
    bool lookingThrough = false, pressed = false;
};
}

void AvaAudioProcessorEditor::updateControlHelp()
{
    if (getNavigationHost() != this) return;
    const bool enabled = !isDockOnly() && isShowing()
        && bool(getWindowGeometryState().getProperty(shell_editor_ui::key("control_help_enabled"), false));
    if (controlHelpClickShield != nullptr) controlHelpClickShield->setVisible(false);
    const auto screen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
    // Under the pointer the field moves to the dock, so the top row can be read about.
    const bool inDock = enabled && getControlHelpTopBounds().contains(getLocalPoint(nullptr, screen));
    if (inDock != controlHelpInDock)
    {
        controlHelpInDock = inDock;
        repaint();
    }
    const auto show = [this](bool visible)
    {
        if (visible)
        {
            if (controlHelpBlocker.getParentComponent() != this) addChildComponent(controlHelpBlocker);
            controlHelpBlocker.setBounds(getControlHelpBounds());
            controlHelpBlocker.toFront(false);
        }
        controlHelpBlocker.setVisible(visible);
        if (controlHelpOverlayVisible != visible)
        {
            controlHelpOverlayVisible = visible;
            repaint();
        }
    };
    if (!enabled)
    {
        controlHelpText.clear();
        show(false);
        updateNstHoverStatus();
        return;
    }
    nstStatusText.clear();
    auto* hit = juce::Desktop::getInstance().findComponentAt(screen);
    auto* visible = getVisibleEditor();
    juce::String hint;
    if (hit != nullptr && isParentOf(hit) && !getControlHelpBounds().contains(getLocalPoint(nullptr, screen)))
    {
        for (auto* item = hit; item != nullptr && item != visible && item != this; item = item->getParentComponent())
        {
            if (ava::manual_text::isPresentationTarget(item)) continue;
            hint = control_help::describe(*item, screen);
            if (hint.isNotEmpty()) break;
        }
    }
    // With no hinted element under the pointer, show the modifier gestures.
    if (hint.isEmpty())
        hint = "ctrl+click: name = dock/undock, value = reset\n"
               "ctrl+shift+click = slot/unslot, shift+click = step back\n"
               "shift+drag/scroll = fine, click some names = switch view";
    if (hint != controlHelpText)
    {
        controlHelpText = std::move(hint);
        repaint();
    }
    // The row is needed for typing and results; other pages have no such row.
    const auto* search = getSharedSearchPanel();
    show(!visible->hasUnitPage()
         && (search == nullptr || (!search->hasKeyboardFocus(true) && !search->hasShownResults())));
}

juce::Rectangle<int> AvaAudioProcessorEditor::getControlHelpBounds() const
{
    const auto top = getControlHelpTopBounds();
    if (!controlHelpInDock) return top;
    // Over the dock row, or at the bottom edge when the dock is hidden.
    const auto y = shouldShowDock() ? quickAccessStrip.getY() + getUiGap(*this)
                                    : getHeight() - getUiGap(*this) - top.getHeight();
    return top.withY(y);
}

juce::Rectangle<int> AvaAudioProcessorEditor::getControlHelpTopBounds() const
{
    // One field over the whole INSTS/UNITS row, as tall as its controls.
    const auto gap = getUiGap(*this);
    return getLocalBounds().reduced(gap, 0).withTrimmedTop(gap).withHeight(getSquareControlSize(*this));
}

void AvaAudioProcessorEditor::paintControlHelpOverlay(juce::Graphics& graphics)
{
    const bool help = controlHelpOverlayVisible && controlHelpText.isNotEmpty();
    if (isDockOnly() || (!help && nstStatusText.isEmpty())) return;
    const auto bounds = getControlHelpBounds();
    if (help)
    {
        ava::manual_text::Scope helpOnly(*this, {}, true);
        control_help::paint(graphics, controlHelpText, bounds);
        return;
    }
    paintSearchField(graphics, bounds);
    graphics.setColour(juce::Colour(0xff222222));
    graphics.setFont(makeUiFont());
    graphics.drawText(nstStatusText, bounds, juce::Justification::centred);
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
