#include "Editor.h"
#include "ChoiceControl.h"
#include "FilterSection.h"
#include "OscPanel.h"
#include "EqlCopyEditor.h"
#include "ModuleList.h"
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
                                            juce::Component& component, const juce::String& blockTitle = {})
    {
        if (caption.isEmpty()) return;
        const auto displayedCaption = visibleControlCaption(caption).replaceCharacter('\n', ' ');
        const auto captionKey = normaliseControlSearchKey(displayedCaption);
        // Match the visible spelling and the same physical keys typed with
        // the other keyboard layout (both Cyrillic -> Latin and vice versa).
        if (!captionKey.contains(needle) && !captionKey.contains(swapped)) return;
        matches.push_back({ displayedCaption, visibleControlCaption(location).replaceCharacter('\n', ' '),
                            juce::Component::SafePointer<juce::Component>(&component), blockTitle });
    };
    std::function<void(juce::Component&, juce::StringArray)> visit;
    visit = [&](juce::Component& component, juce::StringArray ancestors)
    {
        if (&component == controlSearchPanel.get() || &component == coloursPanel.get()) return;
        if (bool(component.getProperties().getWithDefault("inactiveCrossoverBand", false))) return;
        // An inactive BAND's stale block rows can still be children of ALL with
        // zero/invisible bounds. They must not pollute the current band's search.
        if (component.getParentComponent() == &instanceContent && !component.isVisible()) return;
        // A disabled module has no target in the ALL viewport. Collapsed blocks,
        // by contrast, are indexed with their children so a result can reopen them.
        if (&component == &eqlContent
            && audioProcessor.isOriginalModuleBypassed(audioProcessor.getSelectedCrossoverRange(),
                                                      module_order::eql)) return;
        if (&component == dynModuleEditor.get() && !component.isVisible()) return;
        // Filter objects are allocated at maximum capacity but only the active
        // ones have a position in the EQL page.
        for (size_t index = static_cast<size_t>(getActiveFilterCount());
             index < filterSections.size(); ++index)
            if (auto* section = filterSections[index].get(); section != nullptr
                && (&component == &section->body || &component == section->header.get()))
                return;

        if (const auto caption = component.getProperties()["moduleSearchCaption"].toString(); caption.isNotEmpty())
            ancestors.add(visibleControlCaption(caption));

        if (auto* block = dynamic_cast<ControlBlockComponent*>(&component))
        {
            for (const auto& frame : block->controlBlockFrames)
            {
                if (frame.title.isEmpty()) continue;
                auto path = ancestors;
                path.add(frame.displayTitle.isNotEmpty() ? frame.displayTitle : frame.title);
                append(frame.displayTitle.isNotEmpty() ? frame.displayTitle : frame.title, path.joinIntoString(" / "), component, frame.title);
            }
            if (block->controlBlockFrames.size() == 1)
            {
                const auto title = block->controlBlockFrames.front().title;
                if (title.isNotEmpty()) ancestors.add(visibleControlCaption(block->controlBlockFrames.front().displayTitle.isNotEmpty()
                    ? block->controlBlockFrames.front().displayTitle : title));
            }
        }
        if (auto* control = dynamic_cast<ParameterField*>(&component))
        {
            const auto title = visibleControlCaption(control->getTitleText()).replaceCharacter('\n', ' ');
            auto path = ancestors;
            path.add(title);
            append(title, path.joinIntoString(" / "), component);
            if (bool(control->getProperties().getWithDefault("plainActionRows", false)))
                for (auto alias : {"CONNECT", "COLORS"})
                    append(alias, path.joinIntoString(" / ") + " / " + alias, component);
            if (title == "OSC")
                append("FREE/BUSY", path.joinIntoString(" / ") + " / FREE/BUSY", component);
            if (title == "UNIT-N")
            {
                append("RCV", path.joinIntoString(" / ") + " / RCV", component);
                append("SND", path.joinIntoString(" / ") + " / SND", component);
            }
            if (title == "WIN-S")
                for (auto alias : {"WINDOW", "WIDTH", "HEIGHT"}) append(alias, path.joinIntoString(" / "), component);
            if (title == "NOTE-S" && control->getBottomValue() != nullptr)
                append("BPM", path.joinIntoString(" / ") + " / BPM", component);
            if (title == "BYPASS" && control->getBottomValue() != nullptr)
                append("COMPENS", path.joinIntoString(" / ") + " / COMPENS", component);
            if (title == "HISTORY")
                for (auto alias : {"UNDO", "REDO"}) append(alias, path.joinIntoString(" / ") + " / " + alias, component);
            if (title == "HOST&PORTS")
                for (auto alias : {"HOST", "PORTS", "INPORT", "OUTPORT"}) append(alias, path.joinIntoString(" / "), component);
            if (title == "CH-IN")
                for (auto alias : {"MUT", "SOL"}) append(alias, path.joinIntoString(" / ") + " / " + alias, component);
            if (title == "MODE-S") append("AUTO-S", path.joinIntoString(" / ") + " / AUTO S", component);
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
                append("LINK ACTIVITY / RCVED / SENT", path.joinIntoString(" / ") + " / LINK ACTIVITY / RCVED / SENT", component);
            return;
        }
        const auto searchVisibleOnly = bool(component.getProperties().getWithDefault("searchVisibleChildrenOnly", false));
        for (auto* child : component.getChildren())
            if (!searchVisibleOnly || child->isVisible()) visit(*child, ancestors);
    };

    visit(moduleContent, {});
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
    if (commandMatches({"COLLAPSE", "COLLAPSE ALL", "FOLD", "CLOSE ALL"}))
        matches.insert(matches.begin(), {"COLLAPSE", "ACTION / COLLAPSE ALL BLOCKS", {}, {},
            ControlSearchEntry::Action::collapseAll});
    if (commandMatches({"ABT", "ABOUT"}))
        matches.insert(matches.begin(), {"ABT", "VSCR / ABT", {}, {}, ControlSearchEntry::Action::about});
    if (commandMatches({"UP", "TOP"}))
        matches.insert(matches.begin(), {"UP", "ACTION / TOP", {}, {},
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
    if (result.action == ControlSearchEntry::Action::collapseAll)
    {
        // Visit children even when their parent is currently folded, so
        // reopening UNIT or INSTANCE does not expose uncollapsed descendants.
        const auto fold = [&](const auto& self, juce::Component& component) -> void
        {
            for (auto* child : component.getChildren()) self(self, *child);
            if (auto* block = dynamic_cast<ControlBlockComponent*>(&component))
                block->collapseAllBlocks();
        };
        fold(fold, moduleContent);
        resized();
        filterViewport.setViewPosition(0, 0);
        storeEditorUiState();
        updatePinnedSearchPosition();
        return;
    }
    auto* target = result.target.getComponent();
    if (target == nullptr) return;

    if (auto* previous = dynamic_cast<ControlBlockComponent*>(searchFlashTarget.getComponent()))
        previous->setSearchHighlightedTitle({});
    searchFlashTarget = nullptr;
    searchFlashBlockTitle.clear();

    if (linkingContent.isParentOf(target))
    {
        showUnitPage(UnitPage::linking);
        if (linkingContent.isParentOf(target))
        {
            if (slotsRow.content.isParentOf(target))
            {
                const auto slotRect = slotsRow.content.getLocalArea(target, target->getLocalBounds());
                slotsRow.viewport.setViewPosition(slotRect.getCentreX() - slotsRow.viewport.getWidth() / 2, 0);
            }
            if (linkingRow.content.isParentOf(target))
            {
                const auto rect = linkingRow.content.getLocalArea(target, target->getLocalBounds());
                linkingRow.viewport.setViewPosition(rect.getCentreX() - linkingRow.viewport.getWidth() / 2, 0);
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
    if (hasUnitPage()) showUnitPage(UnitPage::main);

    // Expand only the ancestors of a result, not a clicked block caption itself.
    bool changed = false;
    for (auto* parent = result.blockTitle.isNotEmpty() ? target->getParentComponent() : target;
         parent != nullptr; parent = parent->getParentComponent())
        if (auto* block = dynamic_cast<ControlBlockComponent*>(parent))
            changed = block->expandAllBlocks() || changed;

    // EQL filter parameters can additionally be hidden behind the selection
    // of a different filter, independently of the block collapse state.
    for (int i = 0; i < getActiveFilterCount(); ++i)
            if (auto* section = filterSections[static_cast<size_t>(i)].get(); section != nullptr
                && (&section->body == target || section->body.isParentOf(target))
                && !section->expanded)
            {
                enforceSingleExpandedFilterSection(i);
                changed = true;
                break;
            }
    if (eqlScrollRows[0] != nullptr && eqlScrollRows[0]->containsTarget(target)) eqlShowParams = false;
    else if (eqlScrollRows[1] != nullptr && eqlScrollRows[1]->containsTarget(target)) eqlShowParams = true;
    for (auto& [uid, editor] : eqlCopyEditors)
        if (editor != nullptr) editor->revealTarget(target);
    if (unitMainRow.containsTarget(target)) mainHeaderPage = MainHeaderPage::unit;
    else if (instanceMainRow.containsTarget(target)) mainHeaderPage = MainHeaderPage::instance;
    else if (xoverMainRow.containsTarget(target)) mainHeaderPage = MainHeaderPage::xover;
    updateMainHeaderVisibility();
    if (moduleList != nullptr) moduleList->revealTarget(target);
    if (auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get()))
        editor->revealCrossoverTarget(target);
    if (changed) updateSectionStates();
    resized();

    auto& content = static_cast<juce::Component&>(moduleContent);
    auto& viewport = static_cast<juce::Viewport&>(filterViewport);
    juce::Rectangle<int> targetRect = target->getLocalBounds();
    if (result.blockTitle.isNotEmpty())
        if (auto* block = dynamic_cast<ControlBlockComponent*>(target))
            for (const auto& frame : block->controlBlockFrames)
                if (frame.title == result.blockTitle)
                {
                    targetRect = frame.bounds.withHeight(controlBlockHeaderHeight);
                    break;
                }
    if (targetRect.isEmpty()) return;
    if (auto* row = target->findParentComponentOfClass<HorizontalControlViewport>())
        if (auto* rowContent = row->getViewedComponent())
        {
            const auto item = rowContent->getLocalArea(target, targetRect);
            const auto visible = row->getViewArea();
            if (item.getX() < visible.getX()) row->setViewPosition(item.getX(), 0);
            else if (item.getRight() > visible.getRight())
                row->setViewPosition(item.getRight() - visible.getWidth(), 0);
        }

    const auto rect = content.getLocalArea(target, targetRect);
    const auto viewportHeight = viewport.getHeight();
    const auto centered = rect.getCentreY() - viewportHeight / 2;
    const auto maximum = juce::jmax(0, content.getHeight() - viewportHeight);
    viewport.setViewPosition(0, juce::jlimit(0, maximum, centered));
    storeEditorUiState();

    searchFlashTarget = target;
    searchFlashBlockTitle = result.blockTitle;
    searchFlashStarted = juce::Time::getMillisecondCounter();
    searchFlashFrame.start();
    searchFlashOn = true;
    if (auto* block = dynamic_cast<ControlBlockComponent*>(target))
        if (searchFlashBlockTitle.isNotEmpty())
            block->setSearchHighlightedTitle(searchFlashBlockTitle);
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
        if (auto* block = dynamic_cast<ControlBlockComponent*>(searchFlashTarget.getComponent()))
            if (searchFlashBlockTitle.isNotEmpty())
                block->setSearchHighlightedTitle(illuminated ? searchFlashBlockTitle : juce::String{});
        repaint();
    }
    if (!active)
    {
        searchFlashTarget = nullptr;
        searchFlashBlockTitle.clear();
        searchFlashStarted = 0;
        searchFlashFrame.stop();
    }
}
