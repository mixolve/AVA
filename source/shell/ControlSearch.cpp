#include "ControlSearch.h"
#include "Editor.h"
#include "ViewportScrollControl.h"
#include "Style.h"

#include <utility>

namespace
{
constexpr int rowGap = controlInnerGap;

// macOS also treats Control-click as a secondary click. Recognise both the
// explicit right button and JUCE's popup modifier consistently in SEARCH.
bool isSearchContextClick(const juce::ModifierKeys modifiers)
{
    return modifiers.isPopupMenu() || modifiers.isRightButtonDown()
        || (modifiers.isCtrlDown() && modifiers.isLeftButtonDown());
}
}

ControlSearchPanel::ControlSearchPanel() : input(*this), resultsCanvas(*this)
{
    setName("all-control-search");
    input.setName("SEARCH");
    resultsCanvas.setName("control-search-results");
    input.setReturnKeyStartsNewLine(false);
    input.setPopupMenuEnabled(false);
    input.setFrameVisible(false);
    input.setInputFilter(new UppercaseEditorInputFilter(), true);
    input.onTextChange = [this] { updateQuery(); };
    addAndMakeVisible(input);
    // Handle popup clicks on the TextEditor itself and its nested text holder.
    // The deferred toggle coalesces duplicate notifications from both routes.
    input.addMouseListener(&searchPopupMouseListener, true);

    listViewport.setViewedComponent(&resultsCanvas, false);
    resultCells = std::make_unique<DockSlotContent>();
    resultCells->setInterceptsMouseClicks(false, false);
    resultsZone.addAndMakeVisible(*resultCells);
    resultsZone.addAndMakeVisible(listViewport);
    resultsZone.getProperties().set("foregroundOccluder", true);
    resultsScroll.setName("results");
    resultsScroll.setComponentID("control-search-scroll");
    resultsScroll.getProperties().set("disableDockSelection", true);
    resultsScroll.getProperties().set("tileRows", 2);
    resultsScroll.getProperties().set("menuOnlyFooter", true);
    resultsZone.addAndMakeVisible(resultsScroll);
    resultsScroll.onValueChanged = [this]
    {
        viewport_scroll::scroll(listViewport, resultsScroll, viewport_scroll::Axis::vertical);
    };
    // One click turns one page of result rows.
    resultsScroll.onStepRequested = [this](int direction)
    {
        viewport_scroll::step(listViewport, viewport_scroll::Axis::vertical, direction, resultsScroll,
                              {rowHeight + rowGap, rowGap});
    };
    listViewport.onViewChanged = [this] { syncResultsScroll(); };
}

void ControlSearchPanel::exitSearch()
{
    closeClipboardActions();
    resultsDismissed = true;
    refreshMatches();
    input.giveAwayKeyboardFocus();
    if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
        editor->grabKeyboardFocus();
}

void ControlSearchPanel::SearchTextEditor::mouseWheelMove(const juce::MouseEvent& event,
                                                         const juce::MouseWheelDetails& wheel)
{
    if (owner.listViewport.isShowing())
        owner.listViewport.mouseWheelMove(event.getEventRelativeTo(&owner.listViewport), wheel);
}

bool ControlSearchPanel::SearchTextEditor::keyPressed(const juce::KeyPress& key)
{
    if (owner.clipboardActionsOpen) owner.closeClipboardActions();
    if (owner.handleSearchKey(key)) return true;
    return juce::TextEditor::keyPressed(key);
}

void ControlSearchPanel::SearchTextEditor::focusGained(FocusChangeType cause)
{
    juce::TextEditor::focusGained(cause);
    owner.beginSearchEdit();
    if (cause == focusChangedByMouseClick) selectOnMouseUp = true;
    // Select the previous query once on entering search mode. Subsequent
    // clicks while editing must be allowed to position the text caret.
    selectAll();
    repaint();
}

void ControlSearchPanel::SearchTextEditor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);
    selectOnMouseUp = false;
    // CP/PT restore their own snapshot; otherwise nothing stays selected.
    if (!owner.clipboardActionsOpen) moveCaretToEnd(false);
    // Do not dismiss CP/PT here. JUCE can move keyboard focus while handling
    // a secondary click, and clicking an embedded button also moves focus.
    // OutsideEditClickListener owns dismissal on an actual outside click.
    repaint();
}

void ControlSearchPanel::SearchTextEditor::mouseDown(const juce::MouseEvent& event)
{
    // Only the click that gives the editor focus begins a new search session.
    // Subsequent clicks move the caret or start a text selection normally.
    if (isSearchContextClick(event.mods))
    {
        selectOnMouseUp = false;
        owner.requestClipboardActionsToggle();
        return;
    }
    owner.closeClipboardActions();
    owner.reopenResults();
    juce::TextEditor::mouseDown(event);
}

void ControlSearchPanel::SearchTextEditor::mouseUp(const juce::MouseEvent& event)
{
    if (isSearchContextClick(event.mods)) return;
    juce::TextEditor::mouseUp(event);
    // JUCE may collapse focusGained()'s selection during the initial click.
    // Restore it once, but never replace a user-made drag selection.
    if (std::exchange(selectOnMouseUp, false)
        && !event.mods.isPopupMenu() && !event.mouseWasDraggedSinceMouseDown())
        selectAll();
}

void ControlSearchPanel::SearchTextEditor::paintOverChildren(juce::Graphics& g)
{
    ava::manual_text::Scope manualText(*this);
    const auto font = getFont();
    const auto drawCentredLabel = [&](const juce::String& label)
    {
        drawSearchDisplayText(g, label, getLocalBounds(), font);
    };
    if (!hasKeyboardFocus(true))
    {
        const auto label = isEmpty() ? juce::String("SEARCH") : getText();
        drawCentredLabel(label);
        return;
    }
    ReliefTextEditor::paintOverChildren(g);
}

bool ControlSearchPanel::handleSearchKey(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::downKey)
    {
        if (results.empty()) return true;
        selectRow(selectedRow < 0 ? 0 : juce::jmin(selectedRow + 1, int(results.size()) - 1));
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::upKey)
    {
        if (results.empty()) return true;
        selectRow(selectedRow < 0 ? int(results.size()) - 1 : juce::jmax(0, selectedRow - 1));
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::returnKey)
    {
        if (input.getText().trim().isEmpty())
            input.giveAwayKeyboardFocus();
        else
            chooseRow(selectedRow < 0 ? 0 : selectedRow);
        return true;
    }
    return false;
}

void ControlSearchPanel::chooseRow(int index)
{
    if (!juce::isPositiveAndBelow(index, int(results.size()))) return;
    closeClipboardActions();
    const auto chosen = results[static_cast<size_t>(index)];
    // Mouse and Enter share one completion path. Dismiss BEFORE navigation,
    // since navigation can relayout and refocus components under the pointer.
    resultsDismissed = true;
    selectedRow = -1;
    resultsCanvas.resetHover();
    input.giveAwayKeyboardFocus();
    if (onDisplayChanged) onDisplayChanged();
    if (onChoose) onChoose(chosen);
    // Give focus back to the editor, not to an arbitrary child of the scroller.
    // Its Enter shortcut can now open search immediately after navigation.
    if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
        editor->grabKeyboardFocus();
}

void ControlSearchPanel::focusSearch()
{
    if (!isShowing()) return;
    reopenResults();
    input.grabKeyboardFocus();
    input.selectAll();
}

void ControlSearchPanel::reopenResults()
{
    if (!resultsDismissed) return;
    resultsDismissed = false;
    refreshMatches();
}

void ControlSearchPanel::selectRow(int index)
{
    if (!juce::isPositiveAndBelow(index, int(results.size()))) return;
    selectedRow = index;
    const auto rowTop = index * (rowHeight + rowGap);
    const auto rowBottom = rowTop + rowHeight;
    const auto viewTop = listViewport.getViewPositionY();
    if (rowTop < viewTop) listViewport.setViewPosition(0, rowTop);
    else if (rowBottom > viewTop + listViewport.getHeight())
        listViewport.setViewPosition(0, rowBottom - listViewport.getHeight());
    resultsCanvas.repaint();
}

ControlSearchPanel::~ControlSearchPanel()
{
    // The parent destroys our clipboard host independently. It disconnects
    // the callback before component destruction; no callback is fired here.
    clipboardActionsOpen = false;
    endSearchEdit();
    listViewport.setViewedComponent(nullptr, false);
}

void ControlSearchPanel::setClipboardActionHost(juce::Component* host)
{
    clipboardActionHost = host;
}

void ControlSearchPanel::requestClipboardActionsToggle()
{
    // One native right-click may reach both TextEditor::mouseDown and the
    // nested-component listener. Defer until the current mouse dispatch has
    // finished, and toggle at most once for that click.
    if (clipboardTogglePending) return;
    clipboardTogglePending = true;
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<ControlSearchPanel>(this)]
        {
            if (safe == nullptr) return;
            safe->clipboardTogglePending = false;
            if (!safe->input.isShowing()) return;
            if (!safe->input.hasKeyboardFocus(true)) safe->input.grabKeyboardFocus();
            safe->toggleClipboardActions();
        });
}

void ControlSearchPanel::toggleClipboardActions()
{
    if (clipboardActionsOpen)
    {
        closeClipboardActions();
        return;
    }
    if (onClipboardActionsChanged == nullptr
        || clipboardActionHost == nullptr || !clipboardActionHost->isShowing()) return;

    clipboardSelection = input.getHighlightedRegion();
    clipboardActionsOpen = true;
    onClipboardActionsChanged(true, !clipboardSelection.isEmpty(), !input.isReadOnly());
}

void ControlSearchPanel::closeClipboardActions()
{
    if (!clipboardActionsOpen) return;
    clipboardActionsOpen = false;
    if (onClipboardActionsChanged != nullptr)
        onClipboardActionsChanged(false, false, false);
}

void ControlSearchPanel::performClipboardAction(bool paste)
{
    if (!clipboardActionsOpen) return;
    // Focus may have moved to CP/PT since opening. Restore the snapshot
    // AFTER regaining focus, as focusGained() selects the whole query.
    if (input.isShowing()) input.grabKeyboardFocus();
    input.setHighlightedRegion(clipboardSelection);
    if (paste)
    {
        if (!input.isReadOnly()) input.pasteFromClipboard();
    }
    else if (!clipboardSelection.isEmpty())
        input.copyToClipboard();
    closeClipboardActions();
    if (input.isShowing()) input.grabKeyboardFocus();
}

void ControlSearchPanel::visibilityChanged()
{
    if (!isShowing()) closeClipboardActions();
}

void ControlSearchPanel::beginSearchEdit()
{
    ++searchEditGeneration;
    if (mouseListenerRoot == nullptr)
        if (auto* root = getTopLevelComponent(); root != nullptr && root != this)
        {
            mouseListenerRoot = root;
            root->addMouseListener(&outsideEditClickListener, true);
        }
}

void ControlSearchPanel::endSearchEdit()
{
    if (mouseListenerRoot != nullptr)
    {
        mouseListenerRoot->removeMouseListener(&outsideEditClickListener);
        mouseListenerRoot = nullptr;
    }
}

void ControlSearchPanel::SearchPopupMouseListener::mouseDown(const juce::MouseEvent& event)
{
    if (ava::manual_text::isPresentationTarget(event.originalComponent)
        || !isSearchContextClick(event.mods) || !owner.input.isShowing()) return;
    // TextEditor has a nested text holder that receives some right-clicks
    // instead of the outer editor. Route both paths to one deferred toggle.
    if (!owner.input.getScreenBounds().contains(event.getScreenPosition())) return;
    owner.requestClipboardActionsToggle();
}

void ControlSearchPanel::OutsideEditClickListener::mouseDown(const juce::MouseEvent& event)
{
    owner.handleOutsideEditClick(event);
}

void ControlSearchPanel::handleOutsideEditClick(const juce::MouseEvent& event)
{
    if (ava::manual_text::isPresentationTarget(event.originalComponent)) return;
    const auto screen = event.getScreenPosition();
    if (input.getScreenBounds().contains(screen)
        || (resultsZone.isShowing() && resultsZone.getScreenBounds().contains(screen)))
        return; // The field and the results are part of search.
    // A click on empty space leaves search altogether.
    if (isEmptyEditorBackground(event.originalComponent)
        && (input.hasKeyboardFocus(false) || hasShownResults() || !input.isEmpty()))
    {
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ControlSearchPanel>(this)]
        {
            if (safe != nullptr) safe->exitSearch();
        });
        return;
    }
    if (!input.hasKeyboardFocus(false) && !clipboardActionsOpen) return;
    // Switching instances is not a cancellation of the global SEARCH edit.
    for (auto* item = event.originalComponent; item != nullptr; item = item->getParentComponent())
        if (bool(item->getProperties().getWithDefault("routingPinnedTile", false))) return;
    if (clipboardActionsOpen && clipboardActionHost != nullptr
        && clipboardActionHost->getScreenBounds().contains(screen))
        return; // CP/PT click: leave their buttons in place until mouseUp.
    if (clipboardActionsOpen) closeClipboardActions();
    // Defer to avoid reflowing the search results midway through another
    // control's mouse-down handler. Recheck the session to avoid dismissing a
    // new edit that might have started in the meantime.
    const auto session = searchEditGeneration;
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<ControlSearchPanel>(this), session]
        {
            if (safe == nullptr || safe->searchEditGeneration != session) return;
            safe->resultsDismissed = true;
            safe->refreshMatches();
            if (safe->input.hasKeyboardFocus(false))
                safe->input.giveAwayKeyboardFocus();
        });
}

void ControlSearchPanel::updateQuery()
{
    // InputFilter handles typing, paste and IME inserts. Normalise again here
    // to cover other TextEditor value/programmatic change paths as well.
    const auto original = input.getText();
    const auto normalised = uppercaseText(original);
    if (normalised != original)
    {
        const auto caret = input.getCaretPosition();
        const auto selection = input.getHighlightedRegion();
        input.setText(normalised, false);
        const auto length = normalised.length();
        if (!selection.isEmpty())
            input.setHighlightedRegion({juce::jlimit(0, length, selection.getStart()),
                                        juce::jlimit(0, length, selection.getEnd())});
        else
            input.setCaretPosition(juce::jlimit(0, length, caret));
    }
    resultsDismissed = false;
    refreshMatches();
}

void ControlSearchPanel::refreshMatches(bool preservePosition)
{
    const auto oldPosition = listViewport.getViewPosition();
    const auto oldRow = selectedRow;
    const auto oldName = juce::isPositiveAndBelow(oldRow, int(results.size()))
        ? results[size_t(oldRow)].name : juce::String();
    const auto oldLocation = juce::isPositiveAndBelow(oldRow, int(results.size()))
        ? results[size_t(oldRow)].location : juce::String();
    results.clear();
    selectedRow = -1;
    resultsCanvas.resetHover();
    const auto query = uppercaseText(input.getText().trim());
    if (query.isNotEmpty() && findMatches)
        results = findMatches(query);
    if (preservePosition && oldRow >= 0 && !oldName.isEmpty())
        for (size_t i = 0; i < results.size(); ++i)
            if (results[i].name == oldName && results[i].location == oldLocation)
            {
                selectedRow = int(i);
                break;
            }
    resultsZone.resized();
    listViewport.setViewPosition(preservePosition ? oldPosition : juce::Point<int>{});
    resultsCanvas.repaint();
    if (onDisplayChanged) onDisplayChanged();
    repaint();
}

void ControlSearchPanel::resized()
{
    // Keep the full-size native editing field: caret and selection geometry
    // must not be moved together with the custom centred glyphs.
    input.setBounds(getLocalBounds());
}

juce::Rectangle<int> ControlSearchPanel::ResultsZone::listFrame() const
{
    return getLocalBounds().withTrimmedLeft(getSquareControlSize(*this) + getUiGap(*this));
}

void ControlSearchPanel::ResultsZone::resized()
{
    owner.resultsScroll.setBounds(0, 0, getSquareControlSize(*this), getHeight());
    // Two rows, placed like the two rows of a strip tile.
    owner.rowHeight = juce::jmax(1, controlContentRowHeight(getHeight()));
    const auto area = listFrame().reduced(controlEdgeInset)
        .withHeight(2 * owner.rowHeight + rowGap);
    owner.listViewport.setBounds(area);
    owner.resultCells->setBounds(getLocalBounds());
    std::vector<juce::Rectangle<int>> cells;
    for (int i = 0; i < 2; ++i)
        cells.push_back({area.getX(), area.getY() + i * (owner.rowHeight + rowGap), area.getWidth(), owner.rowHeight});
    owner.resultCells->setEmptySlots(std::move(cells));
    owner.resultsCanvas.setSize(area.getWidth(), owner.resultsCanvas.getContentHeight());
    owner.syncResultsScroll();
}

void ControlSearchPanel::syncResultsScroll()
{
    viewport_scroll::sync(resultsScroll, listViewport, viewport_scroll::Axis::vertical,
                          {rowHeight + rowGap, rowGap});
}

int ControlSearchPanel::ResultCanvas::getContentHeight() const noexcept
{
    const auto count = static_cast<int>(owner.results.size());
    return count > 0 ? count * owner.rowHeight + (count - 1) * rowGap : 0;
}

int ControlSearchPanel::ResultCanvas::rowAt(juce::Point<int> p) const noexcept
{
    if (p.x < 0 || p.x >= getWidth() || p.y < 0) return -1;
    const auto stride = owner.rowHeight + rowGap;
    const auto index = p.y / stride;
    if (p.y % stride >= owner.rowHeight) return -1;
    return juce::isPositiveAndBelow(index, static_cast<int>(owner.results.size())) ? index : -1;
}

void ControlSearchPanel::ResultCanvas::mouseMove(const juce::MouseEvent& e)
{
    const auto selected = rowAt(e.getPosition());
    if (hoveredRow == selected) return;
    hoveredRow = selected;
    shownHoveredRow = -1;
    const auto generation = ++hoverGeneration;
    repaint();
    if (selected >= 0)
        juce::Timer::callAfterDelay(50,
            [safe = juce::Component::SafePointer<ResultCanvas>(this), selected, generation]
            {
                if (safe == nullptr || safe->hoverGeneration != generation
                    || safe->hoveredRow != selected) return;
                safe->shownHoveredRow = selected;
                safe->repaint();
            });
}

void ControlSearchPanel::ResultCanvas::mouseExit(const juce::MouseEvent&)
{
    if (hoveredRow != -1 || shownHoveredRow != -1)
    {
        hoveredRow = shownHoveredRow = -1;
        ++hoverGeneration;
        repaint();
    }
}

juce::MouseCursor ControlSearchPanel::ResultCanvas::getMouseCursor()
{
    return hoveredRow >= 0 ? juce::MouseCursor::PointingHandCursor
                           : juce::MouseCursor::NormalCursor;
}

void ControlSearchPanel::ResultCanvas::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || !e.mods.isLeftButtonDown()) return;
    pressedRow = rowAt(e.getPosition());
    repaint();
}

void ControlSearchPanel::ResultCanvas::mouseUp(const juce::MouseEvent& e)
{
    const auto initiallyPressedRow = std::exchange(pressedRow, -1);
    if (initiallyPressedRow >= 0) repaint();
    if (e.mods.isPopupMenu()) return;
    const auto selected = rowAt(e.getPosition());
    // The pointer may move during the hold, but must finish on the same row.
    if (selected == initiallyPressedRow
        && juce::isPositiveAndBelow(selected, static_cast<int>(owner.results.size())))
    {
        owner.selectRow(selected);
        owner.chooseRow(selected);
    }
}

void ControlSearchPanel::ResultCanvas::paint(juce::Graphics& g)
{
    ava::manual_text::Scope manualText(*this, g.getClipBounds());
    const auto count = static_cast<int>(owner.results.size());
    for (int i = 0; i < count; ++i)
    {
        const auto bounds = juce::Rectangle<int>(0, i * (owner.rowHeight + rowGap),
                                                  getWidth(), owner.rowHeight);
        if (!g.getClipBounds().intersects(bounds)) continue;
        const bool selected = owner.selectedRow == i;
        const bool hovered = shownHoveredRow == i;
        const bool pressed = pressedRow == i;
        juce::Colour colour;
        const auto face = paintControlTextButton(g, bounds, hovered, selected, pressed,
                                                 uiGreyLight, false, false, &colour);
        const auto label = face.reduced(uiGap, 0);
        if (label.isEmpty()) continue;
        const auto& caption = owner.results[static_cast<size_t>(i)].location;
        const juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(bounds);
        g.setColour(colour);
        drawScrollableText(g, caption, label, makeUiFont(), juce::Justification::centred,
                            0.0f, colour);
    }
}
