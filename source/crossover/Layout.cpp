#include "../shell/EditorSetup.h"
#include "Editor.h"
#include "Page.h"
#include "../shell/Editor.h"
#include "UiSupport.h"

#include "../shell/ChoiceControl.h"
#include "../shell/ParameterControl.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace crossover_ui;

void CrossoverModuleComponent::resized()
{
    layoutPage();
}

void CrossoverModuleComponent::mouseDown(const juce::MouseEvent&)
{
    clearFocus();
}

void CrossoverModuleComponent::refreshRangeControls()
{
    for (auto& page : rangePages)
        if (page != nullptr && page->isVisible()) page->refreshExternalState();
}

void CrossoverModuleComponent::refreshExternalState()
{
    const auto now = juce::Time::getMillisecondCounter();
    const bool dirty = externalStateDirty.exchange(false);
    const bool periodic = now - lastAvailabilityRefresh >= 1000;
    if (!dirty && !periodic) return;
    if (periodic) lastAvailabilityRefresh = now;
    restoreUiStateIfChanged();

    // MODULES reuses this editor for CHAIN and DYN. Their UI state is
    // already bound to parameters; refreshing navigation and the layout for
    // every knob tick reflows the page while JUCE is processing its drag.
    // Refresh only dependent control policies here. A genuine visibility
    // change still triggers the page's own resized() path.
    // A change reaches the pages on screen at once, the others within a second.
    if (config.moduleKey == "chain" || config.moduleKey == "dyn")
    {
        for (auto& page : rangePages)
            if (page != nullptr && (periodic || page->isShowing())) page->refreshExternalState();
        return;
    }

    synchroniseManualSoloMaskFromParameters();

    if (crossoverSettingsControls != nullptr)
        crossoverSettingsControls->refreshExternalState();

    updateRangeNavigation();
    updateSoloState();
}

int CrossoverModuleComponent::getPreferredHeight() const noexcept
{
    const auto* page = getCurrentPageComponent();
    return page != nullptr ? page->getPreferredHeight() : 0;
}

void CrossoverModuleComponent::updatePageVisibility()
{
    const auto activeRangeCount = getActiveRangeCount();

    for (size_t rangeIndex = 0; rangeIndex < numRanges; ++rangeIndex)
    {
        if (auto* page = rangePages[rangeIndex].get()) {
            const auto show = rangeIndex < activeRangeCount && rangeIndex == visibleRangeIndex;
            if (show && !page->isVisible()) page->refreshExternalState();
            page->setVisible(show);
        }
    }

    updateSoloState();
    layoutPage();
}

CrossoverModulePage* CrossoverModuleComponent::getCurrentPageComponent() const noexcept
{
    return visibleRangeIndex < rangePages.size() ? rangePages[visibleRangeIndex].get()
                                               : nullptr;
}

void CrossoverModuleComponent::layoutPage()
{
    // Only DYN stands here as a page; the shell places the CHAIN modules
    // and the crossover controls itself.
    auto* current = getCurrentPageComponent();
    if (config.moduleKey != "dyn" || current == nullptr) return;
    for (auto& page : rangePages)
        if (page.get() != current) removeChildComponent(page.get());
    if (current->getParentComponent() != this) addChildComponent(*current);
    current->setBounds(getLocalBounds());
}
