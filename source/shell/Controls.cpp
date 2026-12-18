#include "Controls.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "Prompt.h"

#include <utility>

InternalControlButton::InternalControlButton(const juce::String& name, Mode mode)
    : juce::Button(name), passive(mode == Mode::indicator)
{
    setInterceptsMouseClicks(!passive, !passive);
    if (passive) setButtonText({});
    setClickingTogglesState(mode == Mode::toggle);
    setWantsKeyboardFocus(false);
    if (mode == Mode::action)
    {
        getProperties().set("embeddedControlButton", true);
        setMouseClickGrabsKeyboardFocus(false);
        onStateChange = [this] { repaintValueOverlay(*this); };
    }
}

void InternalControlButton::mouseMove(const juce::MouseEvent& event)
{
    juce::Button::mouseMove(event);
    if (auto* field = findParentComponentOfClass<ParameterField>())
        field->repaintBottomHover(*this);
}

void InternalControlButton::mouseDown(const juce::MouseEvent& event)
{
    dropDragging = false;
    if (HostSlotGesture::matches(event.mods))
    {
        slotGesture.begin(*this, event, getLocalBounds(), slotAssignment ? slotAssignment() : HostSlotGesture::Assignment{});
        return;
    }
    juce::Button::mouseDown(event);
}

void InternalControlButton::mouseDrag(const juce::MouseEvent& event)
{
    if (slotGesture.isActive()) return;
    if (onDrop && isEnabled() && event.mods.isLeftButtonDown()
        && !event.mods.isAnyModifierKeyDown() && event.mouseWasDraggedSinceMouseDown())
        dropDragging = true;
    if (!dropDragging) juce::Button::mouseDrag(event);
    else repaintValueOverlay(*this);
}

void InternalControlButton::mouseUp(const juce::MouseEvent& event)
{
    if (slotGesture.finish(*this, event)) return;
    repaintValueOverlay(*this);
    if (std::exchange(dropDragging, false))
    {
        // Release outside the button to end JUCE's pressed state without a click.
        auto action = onDrop;
        setState(juce::Button::buttonNormal);
        juce::Button::mouseUp(event.withNewPosition(juce::Point<float>{-1.0f, -1.0f}));
        if (action && isEnabled()) action(event.getScreenPosition());
        return;
    }
    juce::Button::mouseUp(event);
}

void InternalControlButton::paintButton(juce::Graphics& graphics, bool hovered, bool pressed)
{
    const bool fitLabel = bool(getProperties().getWithDefault("fitInternalLabel", false));
    ava::manual_text::Scope manualText(*this, {}, false, fitLabel);
    pressed = pressed || (!passive && isMouseButtonDown()
        && juce::ModifierKeys::getCurrentModifiers().isLeftButtonDown());
    const auto active = readActive ? readActive() : getToggleState();
    const auto hover = isHoverInversionReady(*this, !passive && hovered && isEnabled() && !pressed, "indicator");
    const auto textColour = paintInternalControl(graphics, getLocalBounds(), isEnabled() && !passive, !passive && active,
                                                 !passive && pressed, hover, passive, !passive);
    const auto& label = getButtonText();
    if (label.isNotEmpty() && drawEmbeddedButtonText(graphics, label, getLocalBounds(), textColour,
                                                     marqueeClock.elapsedSeconds(label)))
        scheduleMarqueeRepaint(*this, marqueePending);
}

bool ControlBlockComponent::isBlockCollapsed(const juce::String& title) const
{
    return collapsible && collapsedBlockTitles.contains(title);
}

void ControlBlockComponent::setBlockCollapsed(const juce::String& title, const bool collapsed)
{
    if (!collapsible || title.isEmpty() || isBlockCollapsed(title) == collapsed)
        return;
    if (collapsed)
        collapsedBlockTitles.addIfNotAlreadyThere(title);
    else
        collapsedBlockTitles.removeString(title);
    repaint();
}

bool ControlBlockComponent::expandAllBlocks()
{
    if (!collapsible || collapsedBlockTitles.isEmpty()) return false;
    collapsedBlockTitles.clear();
    repaint();
    return true;
}

bool ControlBlockComponent::collapseAllBlocks()
{
    if (!collapsible) return false;

    const auto previousCount = collapsedBlockTitles.size();
    for (const auto& frame : controlBlockFrames)
        if (frame.title.isNotEmpty())
            collapsedBlockTitles.addIfNotAlreadyThere(frame.title);

    if (collapsedBlockTitles.size() == previousCount) return false;
    repaint();
    return true;
}

juce::String ControlBlockComponent::blockHeaderAt(juce::Point<int> position) const
{
    if (!collapsible) return {};
    for (auto it = controlBlockFrames.rbegin(); it != controlBlockFrames.rend(); ++it)
        if (it->bounds.withHeight(controlBlockHeaderHeight).contains(position))
            return it->title;
    return {};
}

void ControlBlockComponent::updateHoveredBlock(juce::Point<int> position)
{
    const auto title = blockHeaderAt(position);
    if (hoveredBlockTitle == title) return;
    hoveredBlockTitle = title;
    hoveredBlockVisualReady = false;
    const auto generation = ++hoverGeneration;
    if (title.isNotEmpty())
        juce::Timer::callAfterDelay(50,
            [safe = juce::Component::SafePointer<ControlBlockComponent>(this), title, generation]
            {
                if (safe == nullptr || safe->hoverGeneration != generation
                    || safe->hoveredBlockTitle != title) return;
                safe->hoveredBlockVisualReady = true;
                safe->repaint();
            });
    repaint();
}

void ControlBlockComponent::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu()) return;
    // A click on a block's background/header is a neutral focus target.
    // Keep Enter routed to the editor instead of leaving the host focused.
    if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
        editor->grabKeyboardFocus();
}

void ControlBlockComponent::mouseMove(const juce::MouseEvent& event)
{
    updateHoveredBlock(event.getPosition());
}

void ControlBlockComponent::mouseEnter(const juce::MouseEvent& event)
{
    updateHoveredBlock(event.getPosition());
}

void ControlBlockComponent::mouseExit(const juce::MouseEvent&)
{
    if (hoveredBlockTitle.isEmpty()) return;
    hoveredBlockTitle.clear();
    hoveredBlockVisualReady = false;
    ++hoverGeneration;
    repaint();
}

juce::MouseCursor ControlBlockComponent::getMouseCursor()
{
    return juce::MouseCursor::NormalCursor;
}

void ControlBlockComponent::mouseUp(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu()) return;
    const auto title = blockHeaderAt(event.getPosition());
    if (title.isEmpty() || title != blockHeaderAt(event.getMouseDownPosition())) return;
    setBlockCollapsed(title, !isBlockCollapsed(title));
    // Reflow the entire shared block page; it recalculates every frame height
    // and preserves scroll position when the section is collapsed or expanded.
    if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>()) editor->resized();
    else resized();
    repaint();
}

bool isManualControlSelected(const juce::Component& component)
{
    // The docking selection highlight belongs to the source in the main
    // viewport, not to its mirrored quick-access control. Ctrl+click on a
    // mirror still uses the same saved selection key to unpin it.
    static const juce::Identifier suppressKey("suppressManualSelectionHighlight");
    for (auto* node = &component; node != nullptr; node = node->getParentComponent())
        if (bool(node->getProperties().getWithDefault(suppressKey, false)))
            return false;
    if (const auto* editor = component.findParentComponentOfClass<AvaAudioProcessorEditor>())
        return editor->isControlManuallySelected(component);
    return false;
}

bool ControlSelectionGesture::begin(juce::Component& source, const juce::MouseEvent& event)
{
    target = nullptr;
    // macOS may report Ctrl+click as a right-button event. Dock selection
    // is independent of whether the parameter can currently be edited.
    if (!(event.mods.isLeftButtonDown() || event.mods.isRightButtonDown())
        || !event.mods.isCtrlDown() || event.mods.isShiftDown()
        || event.mods.isAltDown() || event.mods.isCommandDown()) return false;
    auto* control = &source;
    if (!bool(source.getProperties().getWithDefault("independentDockSelection", false)))
        if (auto* field = source.findParentComponentOfClass<ParameterField>()) control = field;
    if (bool(control->getProperties().getWithDefault("embeddedValueRow", false)))
        if (auto* field = control->findParentComponentOfClass<ParameterField>()) control = field;
    auto region = source.getLocalBounds();
    if (auto* box = dynamic_cast<ValueBoxComponent*>(&source); box != nullptr && box->hasSeparateValueZone())
    {
        region = getControlTextBounds(source, region);
        region.setBottom(box->getValueEditBounds().getY() - controlInnerGap);
    }
    else if (dynamic_cast<SquareTextLabel*>(&source) != nullptr
        && bool(source.getProperties().getWithDefault("multilineStatusText", false)))
    {
        region = getControlTextBounds(source, region);
        region.setHeight(controlContentRowHeight(source.getHeight()));
    }
    else if (auto* button = dynamic_cast<BoxTextButton*>(&source))
        region = button->getDockNameBounds();
    if (!region.contains(event.getEventRelativeTo(&source).getPosition())) return false;
    clickBounds = control->getLocalArea(&source, region);
    target = control;
    return true;
}

bool ControlSelectionGesture::finish(const juce::MouseEvent& event)
{
    auto* control = target.getComponent();
    if (control == nullptr) return false;
    target = nullptr;
    if (!event.mouseWasDraggedSinceMouseDown()
        && clickBounds.contains(event.getEventRelativeTo(control).getPosition()))
    {
        if (auto* editor = control->findParentComponentOfClass<AvaAudioProcessorEditor>())
        {
            if (!(editor->isDockOnly() && control->getProperties().contains("quickAccessSelectionKey")))
                editor->toggleControlManualSelection(*control);
        }
        repaintValueOverlay(*control);
    }
    return true;
}

ReliefTextEditor::ReliefTextEditor()
{
    setFont(makeUiFont());
    setJustification(juce::Justification::centred);
    setScrollbarsShown(false);
    setBorder(juce::BorderSize<int>(0));
    setIndents(ava::ui_svg::controlBevelDepth, 0);
    setMouseCursor(juce::MouseCursor::NormalCursor);
    setOpaque(false);
    // Both SEARCH and inline value/name editors use the same relief renderer.
    // Keep JUCE's text holder transparent: it provides selection geometry and
    // caret navigation, while paintOverChildren draws the actual glyphs.
    setColour(backgroundColourId, juce::Colours::white);
    setColour(textColourId, juce::Colours::transparentBlack);
    setColour(highlightColourId, juce::Colours::transparentBlack);
    setColour(highlightedTextColourId, juce::Colours::transparentBlack);
    setColour(juce::CaretComponent::caretColourId, juce::Colour(0xff222222));
    setColour(outlineColourId, uiGreyLight);
}

juce::Rectangle<int> ReliefTextEditor::getEditingFace() const
{
    const auto bounds = getLocalBounds();
    return bool(getProperties().getWithDefault("controlTextButtonEditor", false))
        ? getControlTextBounds(*this, bounds) : bounds;
}

juce::Rectangle<int> ReliefTextEditor::getEditingBand(juce::Rectangle<int> nativeLine) const
{
    return getUiEditingTextBand(getFont(), getEditingFace(), nativeLine, isMultiLine(),
        bool(getProperties().getWithDefault("inlineControlEdit", false)));
}

juce::RectangleList<int> ReliefTextEditor::getEditingBands(juce::Range<int> range) const
{
    juce::RectangleList<int> bands;
    if (range.isEmpty()) return bands;
    const auto face = getEditingFace().reduced(ava::ui_svg::controlBevelDepth);
    const auto lineHeight = juce::jmax(1, juce::roundToInt(getFont().getHeight()));
    // JUCE can merge vertically adjacent selection rectangles with the same width.
    const auto nativeBounds = getTextBounds(range);
    for (auto native : nativeBounds)
    {
        while (isMultiLine() && native.getHeight() > lineHeight + 1)
            bands.add(getEditingBand(native.removeFromTop(lineHeight)).getIntersection(face));
        bands.add(getEditingBand(native).getIntersection(face));
    }
    return bands;
}

void ReliefTextEditor::paint(juce::Graphics& graphics)
{
    const auto face = getEditingFace();
    const bool inlineEdit = bool(getProperties().getWithDefault("inlineControlEdit", false));
    // The floating editor used to paint a grey SEARCH field and then cover its
    // centre with white. That gave an open value editor a different bevel and
    // edge colours than the white PRESS face of the very same ValueBox.
    // Use precisely the same fill + depressedProfile + shadow path for both.
    // The floating prompt clips this to the caption; the textured tile, outer
    // frame and internal controls stay in the original component.
    if (inlineEdit)
        paintControlTextButton(graphics, face, false, true, false, uiGreyLight);
    else
    {
        if (face != getLocalBounds())
            paintControlFill(graphics, getLocalBounds(), uiGreyDark);
        paintSearchField(graphics, face);
    }
    const auto selection = getEditingBands(getHighlightedRegion());
    for (const auto band : selection)
    {
        // The selection is a flat text highlight, not a second recessed
        // *control*. In inline editors a second depressedProfile around the
        // selection was the extra/different bevel visible after mouse release.
        graphics.setColour(juce::Colour(0xff222222));
        graphics.fillRect(band);
        if (!inlineEdit)
            ava::ui_svg::paintControlRelief(graphics, band, true);
    }
}

void ReliefTextEditor::paintEditingLine(juce::Graphics& graphics, const juce::String& text,
                                        juce::Rectangle<int> nativeLine,
                                        const juce::RectangleList<int>& selection) const
{
    if (text.isEmpty() || nativeLine.isEmpty()) return;

    const auto line = makeUiTextLine(getFont(), text, nativeLine.toFloat(),
        juce::Justification::centred, float(getEditingBand(nativeLine).getCentreY()) - 0.5f);
    const auto& ink = line.ink;
    const auto& transform = line.transform;
    const auto bounds = ink.getBounds();
    if (bounds.isEmpty()) return;
    {
        const juce::Graphics::ScopedSaveState clip(graphics);
        for (const auto band : selection) graphics.excludeClipRegion(band);
        graphics.setColour(juce::Colour(0xff222222));
        paintControlTextInk(graphics, ink, transform);
    }

    const auto inkArea = bounds.transformedBy(transform).getSmallestIntegerContainer().expanded(1);
    for (const auto band : selection)
    {
        if (!band.intersects(inkArea)) continue;
        const juce::Graphics::ScopedSaveState clip(graphics);
        graphics.reduceClipRegion(band);
        // Match the dark selection background: glyphs become white in both
        // SEARCH and inline value/name editors (same ReliefTextEditor path).
        graphics.setColour(juce::Colours::white);
        paintControlTextInk(graphics, ink, transform);
    }
}

void ReliefTextEditor::paintOverChildren(juce::Graphics& graphics)
{
    // SEARCH and every inline value/name editor share exactly this text,
    // selection and composition paint path. JUCE still owns selection/caret
    // positions, so keyboard editing and native clipboard behavior work.
    if (frameVisible) juce::TextEditor::paintOverChildren(graphics);
    const auto face = getEditingFace().reduced(ava::ui_svg::controlBevelDepth);
    const juce::Graphics::ScopedSaveState clip(graphics);
    if (!graphics.reduceClipRegion(face)) return;

    const auto value = getText();
    const auto length = value.length();
    if (length == 0) return;
    const auto selection = getEditingBands(getHighlightedRegion());
    if (!isMultiLine())
        paintEditingLine(graphics, value, getTextBounds({0, length}).getBounds(), selection);
    else
    {
        const auto halfLine = juce::jmax(1, juce::roundToInt(getFont().getHeight() * 0.5f));
        for (int start = 0; start < length;)
        {
            if (value[start] == '\r' || value[start] == '\n')
            {
                ++start;
                continue;
            }
            auto first = getTextBounds({start, start + 1}).getBounds();
            if (first.isEmpty()) first = getCaretRectangleForCharIndex(start);
            if (first.getY() >= face.getBottom()) break;
            auto end = start + 1;
            while (end < length && value[end] != '\r' && value[end] != '\n')
            {
                const auto next = getTextBounds({end, end + 1}).getBounds();
                if (!next.isEmpty() && next.getCentreY() - first.getCentreY() >= halfLine) break;
                ++end;
            }
            const auto line = getTextBounds({start, end}).getBounds();
            if (line.getBottom() > face.getY())
                paintEditingLine(graphics, value.substring(start, end), line, selection);
            start = end;
        }
    }

    graphics.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    for (const auto range : composition)
    {
        const auto bands = getEditingBands(range);
        for (auto band : bands) graphics.fillRect(band.removeFromBottom(1));
    }
}

void ReliefTextEditor::setTemporaryUnderlining(const juce::Array<juce::Range<int>>& ranges)
{
    composition = ranges;
    juce::TextEditor::setTemporaryUnderlining(ranges);
}

CopyPasteTextEditor::CopyPasteTextEditor()
{
    setInputFilter(new KeyboardLayoutEditorInputFilter(), true);
}

CopyPasteTextEditor::~CopyPasteTextEditor() = default;

bool CopyPasteTextEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey)) return true;
    return juce::TextEditor::keyPressed(key);
}

void CopyPasteTextEditor::mouseDown(const juce::MouseEvent& event)
{
    // A macOS Control-click is also a popup gesture, even if the native event
    // reports the left button. Only non-popup Control-clicks are reserved.
    if (event.mods.isCtrlDown() && !event.mods.isPopupMenu()) return;
    if (!isPopupMenuEnabled() || !event.mods.isPopupMenu() || getParentComponent() == nullptr)
    {
        juce::TextEditor::mouseDown(event);
        return;
    }

    showClipboardActions(event);
}

void CopyPasteTextEditor::showClipboardActions(const juce::MouseEvent& event)
{
    auto* scope = static_cast<juce::Component*>(findParentComponentOfClass<PromptComponent>());
    if (scope == nullptr) scope = findParentComponentOfClass<juce::AudioProcessorEditor>();
    if (scope == nullptr) scope = getTopLevelComponent();
    contextMenu.reset();
    const auto selection = getHighlightedRegion();
    auto clipboardAction = [safeThis = juce::Component::SafePointer<CopyPasteTextEditor>(this), selection](bool paste)
    {
        if (safeThis == nullptr) return;
        safeThis->setHighlightedRegion(selection);
        safeThis->performPopupMenuAction(paste ? juce::StandardApplicationCommandIDs::paste
                                              : juce::StandardApplicationCommandIDs::copy);
        if (safeThis->isShowing()) safeThis->grabKeyboardFocus();
    };
    if (auto* prompt = findParentComponentOfClass<PromptComponent>();
        prompt != nullptr && prompt->showInlineClipboardControls(*this,
            !selection.isEmpty(), !isReadOnly(), clipboardAction))
        return;

    const auto compactSize = getCompactControlSize(*this);
    auto anchor = juce::Rectangle<int>(2 * compactSize + getUiGap(*this), compactSize);
    anchor.setCentre(scope->getLocalPoint(this, event.getPosition()));
    auto popup = makeClipboardPrompt(anchor, !selection.isEmpty(), !isReadOnly(),
        [safeThis = juce::Component::SafePointer<CopyPasteTextEditor>(this), selection](bool paste)
        {
            if (safeThis == nullptr) return;
            safeThis->setHighlightedRegion(selection);
            safeThis->performPopupMenuAction(paste ? juce::StandardApplicationCommandIDs::paste
                                                     : juce::StandardApplicationCommandIDs::copy);
            if (safeThis->isShowing()) safeThis->grabKeyboardFocus();
        },
        [safeThis = juce::Component::SafePointer<CopyPasteTextEditor>(this)]
        {
            if (safeThis == nullptr) return;
            safeThis->contextMenu.reset();
            if (safeThis->isShowing()) safeThis->grabKeyboardFocus();
        });
    popup->setName("text-edit-context-menu");
    scope->addAndMakeVisible(*popup);
    popup->setBounds(scope->getLocalBounds());
    popup->toFront(false);
    contextMenu = std::move(popup);
    if (isCurrentlyModal()) contextMenu->enterModalState(false, nullptr, false);
}

void CopyPasteTextEditor::addPopupMenuItems(juce::PopupMenu& menuToAddTo, const juce::MouseEvent*)
{
    const auto hasSelection = ! getHighlightedRegion().isEmpty();
    const auto canPaste = ! isReadOnly();

    menuToAddTo.addItem(juce::StandardApplicationCommandIDs::copy, "COPY", hasSelection, false);
    menuToAddTo.addItem(juce::StandardApplicationCommandIDs::paste, "PASTE", canPaste, false);
}

void CopyPasteTextEditor::performPopupMenuAction(const int menuItemID)
{
    if (menuItemID == juce::StandardApplicationCommandIDs::copy)
    {
        copyToClipboard();
        return;
    }

    if (menuItemID == juce::StandardApplicationCommandIDs::paste)
        pasteFromClipboard();
}
