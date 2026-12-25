#include "ModuleCatalog.h"
#include "ChoiceControl.h"
#include "Editor.h"
#include "PresetSection.h"
#include "OscPanel.h"
#include "EqlEditor.h"
#include "../crossover/Editor.h"
#include "../routing/Panel.h"
#include "../routing/State.h"

namespace
{
template <typename ComponentType>
void setComponentVisible(ComponentType* component, const bool shouldShow)
{
    if (component != nullptr)
        component->setVisible(shouldShow);
}
}

void AvaAudioProcessorEditor::showMainHeaderPage(MainHeaderPage page)
{
    mainHeaderPage = page;
    if (page != MainHeaderPage::modules && pendingModuleCell >= 0) closeModulePicker();
    if (page != MainHeaderPage::unit && presetsOpen)
    {
        presetsOpen = false;
        filterViewport.setViewPosition(0, 0);
        resized();
    }
    if (page != MainHeaderPage::instance && splitsOpen)
    {
        splitsOpen = false;
        filterViewport.setViewPosition(0, 0);
        resized();
    }
    updateMainHeaderVisibility();
    repaint();
}

void AvaAudioProcessorEditor::addMainHeaderTabs(HeaderControlRow& row,
    const std::vector<ParameterField::Action>& clipboard,
    const juce::String& copyId, const juce::String& pasteId)
{
    const auto tab = [this](const char* label, MainHeaderPage page, const char* help)
    {
        return ParameterField::Action {label, [this, page]
            {
                showMainHeaderPage(page);
                auto* header = page == MainHeaderPage::unit ? unitMainRow.getScrollControl()
                    : page == MainHeaderPage::instance ? instanceMainRow.getScrollControl()
                    : moduleCatalog != nullptr ? moduleCatalog->getHeader() : nullptr;
                if (header != nullptr) showControlMenu(*header);
            },
            [this, page] { return mainHeaderPage == page; }, help};
    };
    row.setNameTabs({tab("M", MainHeaderPage::modules, "Shows the MODULES column"),
                     tab("U", MainHeaderPage::unit, "Shows the UNIT column"),
                     tab("I", MainHeaderPage::instance, "Shows the INST column")});

    ParameterField::Action about {"A", [this]
        {
            auto* editor = getNavigationHost()->getVisibleEditor();
            editor->showUnitPage(editor->unitPage == UnitPage::about ? UnitPage::main : UnitPage::about);
        },
        [this] { return getNavigationHost()->getVisibleEditor()->unitPage == UnitPage::about; },
        "About: version and licences"};
    ParameterField::Action help {"?", [this]
        {
            const auto id = shell_editor_ui::key("control_help_enabled");
            auto& state = getNavigationHost()->getWindowGeometryState();
            state.setProperty(id, !bool(state.getProperty(id, false)), nullptr);
        },
        [this] { return bool(getNavigationHost()->getWindowGeometryState().getProperty(
                     shell_editor_ui::key("control_help_enabled"), false)); },
        "Turns these hover hints on or off"};
    row.setHeaderActions(clipboard, copyId, pasteId, about, help);
}

void AvaAudioProcessorEditor::updateMainHeaderVisibility()
{
    const bool shown = filterViewport.isVisible() && !isDockOnly();
    if (moduleCatalog != nullptr) moduleCatalog->setVisible(shown && mainHeaderPage == MainHeaderPage::modules);
    unitMainContent.setVisible(shown && mainHeaderPage == MainHeaderPage::unit);
    mainContent.setVisible(shown && mainHeaderPage == MainHeaderPage::instance);
}

void AvaAudioProcessorEditor::updateInstanceScrollLabel()
{
    instanceMainRow.setScrollLabel("INST");
}

void AvaAudioProcessorEditor::updateSectionStates()
{
    const juce::ScopeGuard dockVisibility {[this] { applyDockVisibility(); }};
    if (unitPage == UnitPage::anaSnapshots && anaSnapshotsPanel == nullptr) unitPage = UnitPage::main;

    const auto showPage = !isDockOnly();
    setComponentVisible(aboutPanel.get(), showPage && unitPage == UnitPage::about);
    setComponentVisible(anaSnapshotsPanel.getComponent(), showPage && unitPage == UnitPage::anaSnapshots);
    setComponentVisible(routingPanel.get(), showPage && unitPage == UnitPage::routing);
    const auto showLinking = showPage && unitPage == UnitPage::linking;
    const bool linkingVisibilityChanged = linkingViewport.isVisible() != showLinking;
    linkingViewport.setVisible(showLinking);
    if (linkingVisibilityChanged) refreshHostSlotClipboardState();
    if (connectControl != nullptr) connectControl->setSelectionHighlighted(showLinking);
    if (routingControl != nullptr) routingControl->setSelectionHighlighted(showPage && unitPage == UnitPage::routing);
    updateInstanceScrollLabel();

    if (!showLinking && hostSlotMoveSourceIndex >= 0) cancelHostSlotMove();
    setComponentVisible(crossoverEditor.get(), true);

    // The left column and module stack share the main page visibility.
    if (crossoverEditor == nullptr)
    {
        filterViewport.setVisible(false);
        moduleContent.setVisible(false);
        updateMainHeaderVisibility();
        return;
    }
    moduleContent.setVisible(!hasViewportPage());
    filterViewport.setVisible(true);
    updateMainHeaderVisibility();
    updateUndoRedoButtons();
    for (auto& [uid, editor] : eqlEditors) editor->refresh();
}

void AvaAudioProcessorEditor::showUnitPage(UnitPage page)
{
    if (unitPage == page) return;
    dismissTextPrompt();
    if (unitPage == UnitPage::routing && routingPanel != nullptr)
        routingPanel->cancelMoveMode();
    unitPage = page;
    if (page != UnitPage::main) presetsOpen = false; // another page takes their place
    storeEditorUiState();
    updateSectionStates();
    resized();
    if (auto* host = getNavigationHost(); host != this)
    {
        host->applyDockVisibility();
        host->updatePinnedSearchPosition();
    }
    grabKeyboardFocus();
}

void AvaAudioProcessorEditor::openAnaSnapshotsPage(juce::Component& panel)
{
    // A docked SNAPS tile belongs to the root editor; the page opens in the visible one.
    if (auto* visible = getNavigationHost()->getVisibleEditor(); visible != this)
    {
        visible->openAnaSnapshotsPage(panel);
        return;
    }
    if (isDockOnly()) setDockOnly(false);
    // The tile of an open page closes it again.
    if (unitPage == UnitPage::anaSnapshots && anaSnapshotsPanel.getComponent() == &panel)
    {
        closeAnaSnapshotsPage();
        return;
    }
    if (anaSnapshotsPanel.getComponent() != &panel)
    {
        if (auto* old = anaSnapshotsPanel.getComponent()) { old->setVisible(false); removeChildComponent(old); }
        anaSnapshotsPanel = &panel;
        addChildComponent(panel);
    }
    if (unitPage == UnitPage::anaSnapshots) { updateSectionStates(); resized(); }
    else showUnitPage(UnitPage::anaSnapshots);
}

void AvaAudioProcessorEditor::closeAnaSnapshotsPage()
{
    if (unitPage == UnitPage::anaSnapshots) showUnitPage(UnitPage::main);
}

void AvaAudioProcessorEditor::detachAnaSnapshotsPage(juce::Component* panel)
{
    if (panel == nullptr || anaSnapshotsPanel.getComponent() != panel) return;
    panel->setVisible(false);
    removeChildComponent(panel);
    anaSnapshotsPanel = nullptr;
    if (unitPage != UnitPage::anaSnapshots) return;
    // May be called while module editors are being destroyed/rebound. Do not
    // re-enter their layout: the modules come back right after it.
    unitPage = UnitPage::main;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this)]
    {
        if (safe == nullptr) return;
        safe->updateSectionStates();
        safe->resized();
    });
}
