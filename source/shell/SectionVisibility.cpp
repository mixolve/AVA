#include "ModuleCatalog.h"
#include "ChoiceControl.h"
#include "Editor.h"
#include "OscPanel.h"
#include "FilterSection.h"
#include "PresetSection.h"
#include "../crossover/Editor.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/FilterSupport.h"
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

void AvaAudioProcessorEditor::setPresetsVisible(const bool shouldShow)
{
    if (presetsSection == nullptr)
        return;

    setComponentVisible(&presetsSection->presetChoice, shouldShow);
}

void AvaAudioProcessorEditor::updateEqlSectionStates(const int activeFilterCount)
{
    enforceSingleExpandedFilterSection();
    updateUndoRedoButtons();
    filterViewport.setVisible((getActiveEqlProcessor() != nullptr));
    setPresetsVisible((getActiveEqlProcessor() != nullptr));

    for (int filterIndex = 0; filterIndex < EqlModuleProcessor::maxFilterCount; ++filterIndex)
    {
        auto* section = filterSections[static_cast<size_t>(filterIndex)].get();

        if (section == nullptr)
            continue;

        const auto orderPosition = getFilterOrderPositionForIndex(filterIndex);
        const auto isActive = (getActiveEqlProcessor() != nullptr) && orderPosition >= 0;
        const auto sectionExpanded = isActive && section->expanded;
        section->body.setVisible(sectionExpanded);
        section->body.setInterceptsMouseClicks(false, true);
        const auto filterType = section->getFilterType();
        const auto availability = getFilterControlAvailability(filterType, section->orderControl->getSelectedChoiceIndex());
        const auto isVolume = ! availability.frequency;
        const auto phaseEnabled = section->isPhaseEnabled();
        const auto orderInactive = ! availability.order;
        const auto gainInactive = ! availability.gain;
        const auto filterOrderOff = filterType == EqlModuleProcessor::FilterType::bell
            && section->orderControl->getSelectedChoiceIndex() == 0;

        section->updatePhaseForType(false);
        if (auto* eqlProcessor = getActiveEqlProcessor())
            section->header->setTitleText(eqlProcessor->getFilterHeaderText(filterIndex, orderPosition));
        else
            section->header->setTitleText({});

        section->header->setVisible(isActive);
        section->setSelected(sectionExpanded);
        section->header->setBottomActionEnabled("TOL", isActive && orderPosition > 0);
        section->header->setBottomActionEnabled("TOR", isActive && orderPosition + 1 < activeFilterCount);
        section->typeControl->setVisible(sectionExpanded);
        section->orderControl->setVisible(sectionExpanded);
        section->orderControl->setInteractionEnabled(! orderInactive);
        if (orderInactive || filterOrderOff)
            section->orderControl->setOverrideText("OFF");
        else
            section->orderControl->clearOverrideText();

        section->frequencyControl->setVisible(sectionExpanded);
        section->updateFrequencyRangeForType();
        section->frequencyControl->setInteractionEnabled(! isVolume);
        if (isVolume)
            section->frequencyControl->setOverrideText("OFF");
        else
            section->frequencyControl->clearOverrideText();

        section->bandwidthControl->setVisible(sectionExpanded);
        section->bandwidthControl->setInteractionEnabled(availability.bandwidth);
        if (availability.bandwidth)
            section->bandwidthControl->clearOverrideText();
        else
            section->bandwidthControl->setOverrideText("OFF");

        section->gainControl->setVisible(sectionExpanded);
        section->setGainDisplaysDegrees(phaseEnabled && ! gainInactive);
        section->gainControl->setInteractionEnabled(! gainInactive);
        if (gainInactive)
            section->gainControl->setOverrideText("OFF");
        else
            section->gainControl->clearOverrideText();

    }

    const bool hasEql = getActiveEqlProcessor() != nullptr;
    if (eqlScrollRows[1] != nullptr)
    {
        eqlScrollRows[1]->setScrollActionEnabled("AD", hasEql && activeFilterCount < EqlModuleProcessor::maxFilterCount);
        eqlScrollRows[1]->setScrollActionEnabled("DL", hasEql && activeFilterCount > 1);
        eqlScrollRows[1]->setScrollActionEnabled("SR", hasEql && activeFilterCount > 1);
    }
    if (filterDragSourceIndex >= activeFilterCount) cancelFilterDrag();
}

void AvaAudioProcessorEditor::showMainHeaderPage(MainHeaderPage page)
{
    mainHeaderPage = page;
    updateMainHeaderVisibility();
    repaint();
}

void AvaAudioProcessorEditor::addMainHeaderTabs(HeaderControlRow& row)
{
    const auto tab = [this](const char* label, MainHeaderPage page, const char* help)
    {
        ParameterField::BottomAction action {label, [this, page] { showMainHeaderPage(page); },
                                             [this, page] { return mainHeaderPage == page; }};
        action.help = help;
        return action;
    };
    row.setNameTabs({tab("M", MainHeaderPage::modules, "Shows the MODULES row"),
                     tab("U", MainHeaderPage::unit, "Shows the UNIT row"),
                     tab("I", MainHeaderPage::instance, "Shows the INST row"),
                     tab("X", MainHeaderPage::xover, "Shows the XOVER row")});
}

void AvaAudioProcessorEditor::updateMainHeaderVisibility()
{
    const bool shown = filterViewport.isVisible() && !isDockOnly() && !hasUnitPage();
    if (moduleCatalog != nullptr) moduleCatalog->setVisible(shown && mainHeaderPage == MainHeaderPage::modules);
    unitMainContent.setVisible(shown && mainHeaderPage == MainHeaderPage::unit);
    mainContent.setVisible(shown && mainHeaderPage == MainHeaderPage::instance);
    xoverMainContent.setVisible(shown && mainHeaderPage == MainHeaderPage::xover);
}

void AvaAudioProcessorEditor::updateInstanceScrollLabel()
{
    instanceMainRow.setScrollLabel("INST");
}

void AvaAudioProcessorEditor::updateSectionStates()
{
    const juce::ScopeGuard promptVisibility {[this] { applyPromptVisibility(); applyDockVisibility(); }};
    if (unitPage == UnitPage::anaSnapshots && anaSnapshotsPanel == nullptr) unitPage = UnitPage::main;
    const auto activeFilterCount = getActiveFilterCount();
    if (hasUnitPage()) cancelFilterDrag();

    const auto showPage = !isDockOnly();
    setComponentVisible(aboutPanel.get(), showPage && unitPage == UnitPage::about);
    setComponentVisible(coloursPanel.get(), showPage && unitPage == UnitPage::colours);
    setComponentVisible(anaSnapshotsPanel.getComponent(), showPage && unitPage == UnitPage::anaSnapshots);
    setComponentVisible(routingPanel.get(), showPage && unitPage == UnitPage::routing);
    const auto showLinking = showPage && unitPage == UnitPage::linking;
    const bool linkingVisibilityChanged = linkingViewport.isVisible() != showLinking;
    linkingViewport.setVisible(showLinking);
    if (linkingVisibilityChanged) refreshHostSlotClipboardState();
    setComponentVisible(linkingBackControl.get(), showLinking);
    setComponentVisible(linkingVerticalScrollControl.get(), showLinking);
    updateInstanceScrollLabel();

    const auto modulePageVisible = !hasUnitPage();
    if (!showLinking && hostSlotMoveSourceIndex >= 0) cancelHostSlotMove();
    setComponentVisible(crossoverEditor.get(), modulePageVisible);
    const auto moduleContentVisible = modulePageVisible && crossoverEditor != nullptr;

    // The UNIT row and module stack share the main viewport.
    if (!moduleContentVisible)
    {
        filterViewport.setVisible(false);
        moduleContent.setVisible(false);
        updateMainHeaderVisibility();
        return;
    }
    moduleContent.setVisible(true);
    filterViewport.setVisible(true);
    updateMainHeaderVisibility();
    updateEqlSectionStates(activeFilterCount);
}

void AvaAudioProcessorEditor::showUnitPage(UnitPage page)
{
    if (unitPage == page) return;
    dismissTextPrompt();
    if (unitPage == UnitPage::routing && routingPanel != nullptr)
        routingPanel->cancelMoveMode();
    unitPage = page;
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
    if (isDockOnly()) setDockOnly(false);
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
    // May be called while module editors are being destroyed/rebound. Do not
    // re-enter their layout; the caller's normal state/layout pass will run.
    if (unitPage == UnitPage::anaSnapshots) unitPage = UnitPage::main;
}
