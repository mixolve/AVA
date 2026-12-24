#include "Editor.h"
#include "ChoiceControl.h"
#include "FilterSection.h"
#include "OscPanel.h"
#include "EqlCopyEditor.h"
#include "ModuleCatalog.h"
#include "../crossover/Editor.h"

#include <algorithm>
#include <functional>

#include "UppercaseText.h"
#include <utility>

std::vector<ControlSearchEntry> AvaAudioProcessorEditor::findControls(const juce::String& query)
{
    const auto needle = normaliseControlSearchKey(query);
    const auto swapped = normaliseControlSearchKey(swapKeyboardLayout(query));
    std::vector<ControlSearchEntry> matches;
    if (needle.isEmpty()) return matches;

    const auto append = [&matches, &needle, &swapped](const juce::String& caption, const juce::String& location,
                                            juce::Component& component)
    {
        if (caption.isEmpty()) return;
        const auto displayedCaption = visibleControlCaption(caption).replaceCharacter('\n', ' ');
        const auto captionKey = normaliseControlSearchKey(displayedCaption);
        // Match the visible spelling and the same physical keys typed with
        // the other keyboard layout (both Cyrillic -> Latin and vice versa).
        if (!captionKey.contains(needle) && !captionKey.contains(swapped)) return;
        matches.push_back({ displayedCaption, visibleControlCaption(location).replaceCharacter('\n', ' '),
                            juce::Component::SafePointer<juce::Component>(&component) });
    };
    std::function<void(juce::Component&, juce::StringArray)> visit;
    visit = [&](juce::Component& component, juce::StringArray ancestors)
    {
        if (&component == controlSearchPanel.get()) return;
        if (bool(component.getProperties().getWithDefault("inactiveCrossoverBand", false))) return;
        // Search every active module in this band, including those currently
        // hidden by the single-module viewport. Exclude inactive processors.
        if (component.getParentComponent() == &instanceContent
            && !bool(component.getProperties().getWithDefault("moduleSlotShown", component.isVisible()))) return;
        if (bool(component.getProperties().getWithDefault("modulePicker", false)) && !component.isVisible()) return;
        // Filter objects are allocated at maximum capacity but only the active
        // ones have a position in the EQL page.
        for (size_t index = static_cast<size_t>(getActiveFilterCount());
             index < filterSections.size(); ++index)
            if (auto* section = filterSections[index].get(); section != nullptr
                && (&component == &section->body || &component == section->header.get()))
                return;

        if (const auto caption = component.getProperties()["moduleSearchCaption"].toString(); caption.isNotEmpty())
            ancestors.add(visibleControlCaption(caption));

        if (auto* control = dynamic_cast<ParameterField*>(&component))
        {
            const auto title = visibleControlCaption(control->getTitleText()).replaceCharacter('\n', ' ');
            auto path = ancestors;
            path.add(title);
            append(title, path.joinIntoString(" / "), component);
            if (title == "BSPLITS") append("XOVERS", path.joinIntoString(" / "), component);
            if (title == "OSC")
                append("FREE/BUSY", path.joinIntoString(" / ") + " / FREE/BUSY", component);
            if (title == "UNIT-N")
            {
                append("RCV", path.joinIntoString(" / ") + " / RCV", component);
                append("SND", path.joinIntoString(" / ") + " / SND", component);
            }
            if (auto* parameter = dynamic_cast<ParameterControl*>(control);
                parameter != nullptr && parameter->getParameterId().endsWith("_impact"))
                append("DIRECT", path.joinIntoString(" / ") + " / DIRECT", component);
            if (title == "HISTORY")
                for (auto alias : {"UNDO", "REDO"}) append(alias, path.joinIntoString(" / ") + " / " + alias, component);
            if (title == "CH-IN")
                for (auto alias : {"MUT", "SOL"}) append(alias, path.joinIntoString(" / ") + " / " + alias, component);
            if (title == "TMSYNC") append("BPM", path.joinIntoString(" / ") + " / BPM", component);
            if (title == "BSMODE") append("AUTO-S", path.joinIntoString(" / ") + " / AUTO S", component);
            return;
        }
        if (auto* button = dynamic_cast<BoxTextButton*>(&component))
        {
            const auto text = button->getButtonText();
            if (button->getProperties().contains("hostSlotTileTitle"))
            {
                auto path = ancestors;
                path.add("SLOTS");
                const auto slot = button->getProperties()["hostSlotTileTitle"].toString();
                path.add(slot);
                append(slot, path.joinIntoString(" / "), component);
                const auto instance = button->getProperties()["hostSlotInstanceName"].toString();
                if (instance.isNotEmpty()) append(instance, path.joinIntoString(" / ") + " / " + instance, component);
                if (text.isNotEmpty()) append(text, path.joinIntoString(" / ") + " / " + text, component);
                return;
            }
            const auto title = visibleControlCaption(bool(button->getProperties().getWithDefault("rowReadout", false))
                ? text.upToFirstOccurrenceOf("\n", false, false) : text).replaceCharacter('\n', ' ');
            auto path = ancestors;
            path.add(title);
            append(title, path.joinIntoString(" / "), component);
            return;
        }
        if (auto* label = dynamic_cast<SquareTextLabel*>(&component))
        {
            const auto title = label->getStatusTitle().isNotEmpty() ? label->getStatusTitle()
                : component.getName() == "sample-rate" ? juce::String("INFO")
                : visibleControlCaption(label->getText()).replaceCharacter('\n', ' ');
            auto path = ancestors;
            path.add(title);
            append(title, path.joinIntoString(" / "), component);
            if (component.getName() == "sample-rate")
                append("SAMPLE RATE / LATENCY", path.joinIntoString(" / ") + " / SAMPLE RATE / LATENCY", component);
            else if (component.getProperties()["controlHelpIdentity"].toString() == "position-readout")
                append("POS", path.joinIntoString(" / ") + " / POS", component);
            else if (component.getName() == "unit-clippn" || component.getName() == "instance-clippn")
                append("CLIPPING / CLEAR", path.joinIntoString(" / ") + " / CLIPPING / CLEAR", component);
            else if (component.getName() == "unit-link-status")
                append("LINK ACTIVITY / RCV / SNT", path.joinIntoString(" / ") + " / LINK ACTIVITY / RCV / SNT", component);
            return;
        }
        const auto searchVisibleOnly = bool(component.getProperties().getWithDefault("searchVisibleChildrenOnly", false));
        for (auto* child : component.getChildren())
            if (!searchVisibleOnly || child->isVisible()) visit(*child, ancestors);
    };

    visit(moduleContent, {});
    for (auto* row : getHeaderRows())
        if (row != nullptr) visit(*row, {});
    visit(linkingContent, {"UNIT", "CONNECT"});
    std::stable_sort(matches.begin(), matches.end(), [](const auto& left, const auto& right)
    {
        return left.location.compareIgnoreCase(right.location) < 0;
    });

    const auto commandMatches = [&needle, &swapped](const juce::StringArray& aliases)
    {
        for (const auto& alias : aliases)
        {
            const auto key = normaliseControlSearchKey(alias);
            if (key.startsWith(needle) || key.startsWith(swapped)) return true;
        }
        return false;
    };
    if (commandMatches({"A", "ABOUT"}))
        matches.insert(matches.begin(), {"A", "M/U/I / A", {}, ControlSearchEntry::Action::about});
    if (commandMatches({"UP", "TOP"}))
        matches.insert(matches.begin(), {"UP", "ACTION / TOP", {},
            ControlSearchEntry::Action::scrollTop});
    return matches;
}

void AvaAudioProcessorEditor::navigateToSearchResult(ControlSearchEntry result)
{
    if (result.action == ControlSearchEntry::Action::about)
    {
        showUnitPage(UnitPage::about);
        return;
    }
    if (result.action == ControlSearchEntry::Action::scrollTop)
    {
        filterViewport.setViewPosition(0, 0);
        storeEditorUiState();
        updatePinnedSearchPosition();
        return;
    }
    auto* target = result.target.getComponent();
    if (target == nullptr) return;

    searchFlashTarget = nullptr;

    if (linkingContent.isParentOf(target))
    {
        showUnitPage(UnitPage::linking);
        if (linkingContent.isParentOf(target))
        {
            if (slotsRow.content.isParentOf(target))
            {
                const auto slotRect = slotsRow.content.getLocalArea(target, target->getLocalBounds());
                slotsRow.viewport.setViewPosition(slotRect.getX(), 0);
            }
            if (linkingRow.content.isParentOf(target))
            {
                const auto rect = linkingRow.content.getLocalArea(target, target->getLocalBounds());
                linkingRow.viewport.setViewPosition(rect.getX(), 0);
            }
            const auto rect = linkingContent.getLocalArea(target, target->getLocalBounds());
            linkingViewport.setViewPosition(0, rect.getCentreY() - linkingViewport.getHeight() / 2);
        }
        searchFlashTarget = target;
        searchFlashStarted = juce::Time::getMillisecondCounter();
        searchFlashFrame.start();
        searchFlashOn = true;
        repaint();
        return;
    }
    if (unitPage != UnitPage::main) showUnitPage(UnitPage::main);

    // Reveal the module owning the result before exposing its own internal controls.
    int moduleUid = -1;
    for (auto* item = target; item != nullptr && item != this; item = item->getParentComponent())
    {
        if (item->getProperties().contains("moduleSelectionUid"))
        {
            moduleUid = int(item->getProperties()["moduleSelectionUid"]);
            break;
        }
        if (bool(item->getProperties().getWithDefault("moduleSlotShown", false)))
        {
            moduleUid = int(item->getProperties()["moduleSlotUid"]);
            break;
        }
    }
    if (moduleUid != -1)
    {
        mainHeaderPage = MainHeaderPage::modules;
        pendingModuleCell = -1;
        splitsOpen = false;
        valueTreeState.state.setProperty(shell_editor_ui::moduleSelectionKey(audioProcessor.getSelectedCrossoverRange()), moduleUid, nullptr);
    }
    bool changed = false;
    // EQL filter parameters can additionally be hidden behind selection of a different filter.
    for (int i = 0; i < getActiveFilterCount(); ++i)
            if (auto* section = filterSections[static_cast<size_t>(i)].get(); section != nullptr
                && (&section->body == target || section->body.isParentOf(target))
                && !section->expanded)
            {
                enforceSingleExpandedFilterSection(i);
                changed = true;
                break;
            }
    for (auto& [uid, editor] : eqlCopyEditors)
        if (editor != nullptr) editor->revealTarget(target);
    if (moduleCatalog != nullptr && moduleCatalog->containsTarget(target)) mainHeaderPage = MainHeaderPage::modules;
    else if (unitMainRow.containsTarget(target)) mainHeaderPage = MainHeaderPage::unit;
    else if (instanceMainRow.containsTarget(target)) mainHeaderPage = MainHeaderPage::instance;
    if (mainHeaderPage != MainHeaderPage::modules) pendingModuleCell = -1;
    updateMainHeaderVisibility();
    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get());
        editor != nullptr && editor->revealCrossoverTarget(target))
    {
        splitsOpen = true;
        pendingModuleCell = -1;
        mainHeaderPage = MainHeaderPage::instance;
    }
    else if (mainHeaderPage != MainHeaderPage::instance) splitsOpen = false;
    presetsOpen = false;
    if (changed) updateSectionStates();
    resized();
    target = result.target.getComponent();
    if (target == nullptr) return;
    if (moduleUid != -1 && moduleCatalog != nullptr) moduleCatalog->revealModule(moduleUid);

    auto& content = static_cast<juce::Component&>(moduleContent);
    auto& viewport = static_cast<juce::Viewport&>(filterViewport);
    juce::Rectangle<int> targetRect = target->getLocalBounds();
    if (targetRect.isEmpty()) return;
    if (auto* row = target->findParentComponentOfClass<ControlStripViewport>())
        if (auto* rowContent = row->getViewedComponent())
        {
            const auto item = rowContent->getLocalArea(target, targetRect);
            const auto visible = row->getViewArea();
            if (row->isVertical())
            {
                if (item.getY() < visible.getY()) row->setViewPosition(0, item.getY());
                else if (item.getBottom() > visible.getBottom())
                    row->setViewPosition(0, item.getBottom() - visible.getHeight());
            }
            // Horizontal rows turn to the page containing the requested control.
            else if (item.getX() < visible.getX() || item.getRight() > visible.getRight())
                row->setViewPosition(item.getX(), 0);
        }

    // Header-row targets are always on screen; only module content scrolls.
    if (content.isParentOf(target))
    {
        const auto rect = content.getLocalArea(target, targetRect);
        const auto viewportHeight = viewport.getHeight();
        const auto centered = rect.getCentreY() - viewportHeight / 2;
        const auto maximum = juce::jmax(0, content.getHeight() - viewportHeight);
        viewport.setViewPosition(0, juce::jlimit(0, maximum, centered));
    }
    storeEditorUiState();

    searchFlashTarget = target;
    searchFlashStarted = juce::Time::getMillisecondCounter();
    searchFlashFrame.start();
    searchFlashOn = true;
    repaint();
}

void AvaAudioProcessorEditor::updateSearchFlash()
{
    if (searchFlashTarget == nullptr || searchFlashStarted == 0)
    {
        searchFlashFrame.stop();
        return;
    }
    const auto elapsed = juce::Time::getMillisecondCounter() - searchFlashStarted;
    const auto active = elapsed < 1100u;
    const auto illuminated = active && (elapsed / 140u) % 2u == 0u;
    if (illuminated != searchFlashOn || !active)
    {
        searchFlashOn = illuminated;
        repaint();
    }
    if (!active)
    {
        searchFlashTarget = nullptr;
            searchFlashStarted = 0;
        searchFlashFrame.stop();
    }
}
