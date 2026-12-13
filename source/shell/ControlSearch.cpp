#include "ControlSearch.h"
#include "ControlHelp.h"
#include "Editor.h"
#include "Style.h"

#include <utility>

namespace
{
constexpr int visibleRows = 4;
constexpr int resultPadding = controlBlockPadding;
constexpr int rowGap = uiGap;
constexpr auto dark = 0xff222222;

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
    input.setMultiLine(false);
    input.setReturnKeyStartsNewLine(false);
    input.setScrollbarsShown(false);
    // The standard macOS/JUCE popup contains Cut/Delete/Undo/etc. SEARCH
    // uses CP/PST in VERTICAL SCROLL's internal buttons instead.
    input.setPopupMenuEnabled(false);
    // Search query, track label and control help all use the same UI font.
    // Keep the native single-line caret and selection positions unchanged;
    // the glyph overlay below only adjusts optical vertical alignment.
    input.setFont(makeUiFont());
    input.setBorder(juce::BorderSize<int>(0));
    input.setIndents(0, 0);
    input.setJustification(juce::Justification::centred);
    input.setInputFilter(new UppercaseEditorInputFilter(), true);
    input.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    input.setOpaque(false);
    // Native text is transparent, but the native highlight and caret remain
    // untouched. Only our overlay draws the visible ink, at the correct Y.
    input.setColour(juce::TextEditor::textColourId, juce::Colours::transparentBlack);
    input.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    input.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    // Draw the selected range at the height of the visible glyphs below,
    // instead of JUCE's taller native line-height selection.
    input.setColour(juce::TextEditor::highlightColourId, juce::Colours::transparentBlack);
    input.setColour(juce::TextEditor::highlightedTextColourId, juce::Colours::transparentBlack);
    input.setColour(juce::CaretComponent::caretColourId, ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    input.onTextChange = [this] { updateQuery(); };
    addAndMakeVisible(input);
    // Handle popup clicks on the TextEditor itself and its nested text holder.
    // The deferred toggle coalesces duplicate notifications from both routes.
    input.addMouseListener(&searchPopupMouseListener, true);

    listViewport.setViewedComponent(&resultsCanvas, false);
    addAndMakeVisible(listViewport);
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
    if (owner.helpText.isNotEmpty() || owner.handleSearchKey(key)) return true;
    return juce::TextEditor::keyPressed(key);
}

void ControlSearchPanel::SearchTextEditor::focusGained(FocusChangeType cause)
{
    juce::TextEditor::focusGained(cause);
    owner.beginSearchEdit();
    // Select the previous query once on entering search mode. Subsequent
    // clicks while editing must be allowed to position the text caret.
    selectAll();
    repaint();
}

void ControlSearchPanel::SearchTextEditor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);
    // Do not dismiss CP/PST here. JUCE can move keyboard focus while handling
    // a secondary click, and clicking an embedded button also moves focus.
    // OutsideEditClickListener owns dismissal on an actual outside click.
    if (!owner.clipboardActionsOpen) owner.endSearchEdit();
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
    selectOnMouseUp = !hasKeyboardFocus(true);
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
    const auto font = getFont();
    const auto drawCentredLabel = [&](const juce::String& label, double elapsedSeconds, bool& pending)
    {
        g.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
        g.setFont(font);
        if (drawLoopingText(g, label, getLocalBounds().reduced(uiGap, 0), font,
                            juce::Justification::centred, elapsedSeconds))
            scheduleMarqueeRepaint(*this, pending);
    };
    if (owner.hoverStatus.isNotEmpty())
    {
        ava::ui_svg::fill(g, ava::ui_svg::Element::searchField, getLocalBounds().toFloat(), uiWhite);
        const auto& text = owner.hoverStatus;
        const auto key = text.retainCharacters("ABCDEFGHIJKLMNOPQRSTUVWXYZ |");
        drawCentredLabel(text, statusMarquee.elapsedSeconds(key), statusMarqueePending);
        return;
    }
    if (owner.helpText.isNotEmpty())
    {
        if (control_help::paint(g, owner.helpText, getLocalBounds(), owner.helpStartedAtMs))
            scheduleMarqueeRepaint(*this, helpMarqueePending);
        return;
    }
    juce::TextEditor::paintOverChildren(g);

    const auto value = getText();
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(font, value.isNotEmpty() ? value : juce::String("H"), 0.0f, 0.0f);
    juce::Path ink;
    glyphs.createPath(ink);
    const auto inkBounds = ink.getBounds();
    if (inkBounds.isEmpty()) return;

    // Preserve the previous top edge and add exactly one pixel at the bottom
    // of the caret/selection band. The visible glyphs remain centred.
    const auto inkHeight = juce::jmax(1, juce::roundToInt(inkBounds.getHeight()));
    const auto originalBandHeight = juce::jmin(getHeight(), inkHeight + 2);
    const auto bandTop = (getHeight() - originalBandHeight) / 2;
    const auto textBand = juce::Rectangle<int>(0, bandTop, getWidth(),
        juce::jmin(getHeight() - bandTop, originalBandHeight + 1));
    {
        const juce::Graphics::ScopedSaveState clip(g);
        g.excludeClipRegion(textBand);
        ava::ui_svg::fill(g, ava::ui_svg::Element::searchField, getLocalBounds().toFloat(), uiWhite);
    }

    const auto selection = getHighlightedRegion();
    if (hasKeyboardFocus(true) && !selection.isEmpty())
        for (const auto& area : getTextBounds(selection))
        {
            const auto band = juce::Rectangle<int>(area.getX(), textBand.getY(),
                                                    area.getWidth(), textBand.getHeight());
            g.setColour(uiPanelBackground());
            g.fillRect(band.getIntersection(getLocalBounds()));
        }

    if (value.isEmpty())
    {
        if (!hasKeyboardFocus(true))
        {
            const auto& label = owner.emptyFieldLabel;
            drawCentredLabel(label, emptyLabelMarquee.elapsedSeconds(label), emptyLabelMarqueePending);
        }
        return;
    }

    const auto bounds = getTextBounds({0, value.length()});
    if (bounds.isEmpty()) return;
    juce::Rectangle<float> nativeTextArea;
    for (const auto& area : bounds)
        nativeTextArea = nativeTextArea.getUnion(area.toFloat());

    // Preserve the native horizontal coordinates for editing and scrolling;
    // centre the visible outline vertically with the same band as the caret.
    const auto x = nativeTextArea.getCentreX() - inkBounds.getCentreX();
    const auto y = getLocalBounds().toFloat().getCentreY() - inkBounds.getCentreY();
    const auto shift = juce::AffineTransform::translation(x, y);
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(getLocalBounds());
    g.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    g.fillPath(ink, shift);

    if (hasKeyboardFocus(true) && !selection.isEmpty())
        for (const auto& area : getTextBounds(selection))
        {
            const juce::Graphics::ScopedSaveState selectionClip(g);
            g.reduceClipRegion(juce::Rectangle<int>(area.getX(), textBand.getY(),
                                                    area.getWidth(), textBand.getHeight()));
            g.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::hover));
            g.fillPath(ink, shift);
        }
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

void ControlSearchPanel::setHelpText(const juce::String& text)
{
    // Embedded clipboard actions take precedence over explanatory hover text.
    if (clipboardActionsOpen && text.isNotEmpty()) return;
    if (helpText == text) return;
    const auto previousHeight = getDisplayedHeight();
    const bool wasShowingHelp = helpText.isNotEmpty();
    const bool showingHelp = text.isNotEmpty();
    if (showingHelp && !wasShowingHelp)
        resultsScrollBeforeHelp = listViewport.getViewPosition();

    helpText = text;
    helpStartedAtMs = juce::Time::getMillisecondCounterHiRes();
    if (wasShowingHelp != showingHelp)
    {
        input.setReadOnly(showingHelp);
        input.setCaretVisible(!showingHelp);
        if (previousHeight != getDisplayedHeight() && onDisplayChanged)
            onDisplayChanged();
        if (!showingHelp)
            listViewport.setViewPosition(resultsScrollBeforeHelp);
    }
    input.repaint();
}

void ControlSearchPanel::setHoverStatus(const juce::String& text)
{
    if (hoverStatus == text) return;
    hoverStatus = text;
    input.repaint();
}

void ControlSearchPanel::setEmptyFieldLabel(const juce::String& text)
{
    const auto label = text.replaceCharacters("\r\n\t", "   ").trim().toUpperCase();
    if (label == emptyFieldLabel) return;
    emptyFieldLabel = label;
    if (input.isEmpty()) input.repaint();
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
    const auto rowTop = index * (controlBlockHeaderHeight + rowGap);
    const auto rowBottom = rowTop + controlBlockHeaderHeight;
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
    if (helpText.isNotEmpty()) setHelpText({});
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
    if (!input.hasKeyboardFocus(false)) endSearchEdit();
}

void ControlSearchPanel::performClipboardAction(bool paste)
{
    if (!clipboardActionsOpen) return;
    // Focus may have moved to CP/PST since opening. Restore the snapshot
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
    if (input.isShowing() && helpText.isEmpty()) input.grabKeyboardFocus();
}

void ControlSearchPanel::visibilityChanged()
{
    if (!isShowing()) closeClipboardActions();
}

void ControlSearchPanel::beginSearchEdit()
{
    searchTextBeforeEdit = input.getText();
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
    if (!isSearchContextClick(event.mods) || !owner.input.isShowing()) return;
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
    if (!input.hasKeyboardFocus(false) && !clipboardActionsOpen) return;
    const auto screen = event.getScreenPosition();
    if (clipboardActionsOpen && clipboardActionHost != nullptr
        && clipboardActionHost->getScreenBounds().contains(screen))
        return; // CP/PST click: leave their buttons in place until mouseUp.
    if (clipboardActionsOpen) closeClipboardActions();
    if (input.getScreenBounds().contains(screen)
        || (listViewport.isShowing() && listViewport.getScreenBounds().contains(screen)))
        return; // Clicking an actual search result is an explicit selection.

    // Defer to avoid reflowing the search results midway through another
    // control's mouse-down handler. Recheck the session to avoid cancelling a
    // new edit that might have started in the meantime.
    const auto session = searchEditGeneration;
    const auto previous = searchTextBeforeEdit;
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<ControlSearchPanel>(this), session, previous]
        {
            if (safe == nullptr || safe->searchEditGeneration != session) return;
            safe->input.setText(previous, false);
            safe->resultsDismissed = true;
            safe->refreshMatches();
            if (safe->input.hasKeyboardFocus(false))
                safe->input.giveAwayKeyboardFocus();
        });
}

int ControlSearchPanel::getPreferredHeight() const noexcept
{
    // No results means just the search input: no empty results frame or
    // "NO MATCHES" placeholder, whether the search is pinned or not.
    const auto rows = juce::jmin(visibleRows, static_cast<int>(results.size()));
    if (rows == 0) return controlBlockHeaderHeight;
    return controlBlockHeaderHeight + 2 * resultPadding
        + rows * controlBlockHeaderHeight + (rows - 1) * rowGap;
}

int ControlSearchPanel::getDisplayedHeight() const noexcept
{
    return resultsDismissed || helpText.isNotEmpty() ? controlBlockHeaderHeight : getPreferredHeight();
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

void ControlSearchPanel::refreshMatches()
{
    results.clear();
    selectedRow = -1;
    resultsCanvas.resetHover();
    const auto query = uppercaseText(input.getText().trim());
    if (query.isNotEmpty() && findMatches)
        results = findMatches(query);
    resized();
    listViewport.setViewPosition(0, 0);
    resultsCanvas.repaint();
    if (onDisplayChanged) onDisplayChanged();
    repaint();
}

void ControlSearchPanel::resized()
{
    const auto width = getWidth();
    frame = {0, 0, width, getHeight()};

    // Keep the full-size native editing field: caret and selection geometry
    // must not be moved together with the custom centred glyphs.
    input.setBounds(frame.withHeight(controlBlockHeaderHeight));
    // Search results use the same insets as nested MAIN/module headers.
    const auto inset = uiGap + controlBlockFrameThickness;
    const auto area = getHeight() > controlBlockHeaderHeight
        ? juce::Rectangle<int> {inset, controlBlockHeaderHeight + resultPadding,
            juce::jmax(0, width - 2 * inset),
            juce::jmax(0, getHeight() - controlBlockHeaderHeight - 2 * resultPadding)}
        : juce::Rectangle<int> {};
    listViewport.setBounds(area);
    listViewport.setVisible(!area.isEmpty());
    resultsCanvas.setSize(area.getWidth(), resultsCanvas.getContentHeight());
}

void ControlSearchPanel::paint(juce::Graphics& g)
{
    ava::ui_svg::fill(g, ava::ui_svg::Element::pluginBackground,
                      frame.withTrimmedTop(controlBlockHeaderHeight).toFloat(), uiPanelBackground());
    ava::ui_svg::fill(g, ava::ui_svg::Element::searchField, input.getBounds().toFloat(), uiWhite);
}

void ControlSearchPanel::paintOverChildren(juce::Graphics& g)
{
    if (frame.isEmpty()) return;
    if (getHeight() > controlBlockHeaderHeight)
    {
        const auto resultsFrame = frame.withTrimmedTop(controlBlockHeaderHeight);
        const auto thickness = juce::jmin(controlBlockFrameThickness,
            juce::jmin(resultsFrame.getWidth(), resultsFrame.getHeight()));
        const auto inset = float(thickness) * 0.5f;
        const auto outline = resultsFrame.toFloat().reduced(inset, 0.0f).withTrimmedBottom(inset);
        ava::ui_svg::stroke(g, ava::ui_svg::Element::searchResultsFrame, outline, uiWhite, float(thickness));
    }
}

int ControlSearchPanel::ResultCanvas::getContentHeight() const noexcept
{
    const auto count = static_cast<int>(owner.results.size());
    return count > 0 ? count * controlBlockHeaderHeight + (count - 1) * rowGap : 0;
}

int ControlSearchPanel::ResultCanvas::rowAt(juce::Point<int> p) const noexcept
{
    if (p.x < 0 || p.x >= getWidth() || p.y < 0) return -1;
    const auto stride = controlBlockHeaderHeight + rowGap;
    const auto index = p.y / stride;
    if (p.y % stride >= controlBlockHeaderHeight) return -1;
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
    if (std::exchange(pressedRow, -1) >= 0) repaint();
    if (e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown()) return;
    const auto selected = rowAt(e.getPosition());
    if (juce::isPositiveAndBelow(selected, static_cast<int>(owner.results.size())))
    {
        owner.selectRow(selected);
        owner.chooseRow(selected);
    }
}

void ControlSearchPanel::ResultCanvas::paint(juce::Graphics& g)
{
    const auto count = static_cast<int>(owner.results.size());
    for (int i = 0; i < count; ++i)
    {
        const auto bounds = juce::Rectangle<int>(0, i * (controlBlockHeaderHeight + rowGap),
                                                  getWidth(), controlBlockHeaderHeight);
        if (!g.getClipBounds().intersects(bounds)) continue;
        const bool selected = owner.selectedRow == i;
        const bool hovered = shownHoveredRow == i;
        const bool pressed = pressedRow == i;
        using ava::ui_svg::ColourSource;
        const auto source = pressed ? ColourSource::pressed : hovered ? ColourSource::hover
            : selected ? ColourSource::selected : ColourSource::artwork;
        constexpr auto element = ava::ui_svg::Element::searchResult;
        ava::ui_svg::fill(g, element, bounds.toFloat(),
                          pressed ? uiGreyLight : hovered || selected ? juce::Colour(dark) : uiWhite, source);
        g.setColour(ava::ui_svg::textColourFor(source));
        const auto caption = owner.results[static_cast<size_t>(i)].location;
        g.setFont(makeUiFont());
        g.drawFittedText(caption, bounds.reduced(uiGap, 0), juce::Justification::centred,
                         1, 0.55f);
    }
}
