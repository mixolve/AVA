#include "Prompt.h"
#include "ChoiceControl.h"
#include "ValueEditor.h"
#include "UppercaseText.h"
#include "ParameterEditing.h"

#include <utility>

namespace
{
constexpr int promptEditorHeight = 30;

// Occupies the control's normal lower indicator row while the context menu
// is open. This component covers the original SL/BP (or other) indicators;
// their native state and event handlers remain unchanged underneath.
class InlineClipboardControls final : public juce::Component
{
public:
    InlineClipboardControls()
    {
        setOpaque(true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void open(bool copyAllowed, bool pasteAllowed, std::function<void(bool)> select)
    {
        canCopy = copyAllowed;
        canPaste = pasteAllowed;
        onSelect = std::move(select);
        pressed = -1;
        hovered = -1;
        setVisible(true);
        repaint();
    }

    void close()
    {
        setVisible(false);
        pressed = hovered = -1;
        onSelect = {};
    }

    void paint(juce::Graphics& g) override
    {
    ava::manual_text::Scope manualText(*this);
        // Explicitly erase every original internal control in the strip,
        // including any intermediate actions between its two edge markers.
        paintControlFill(g, getLocalBounds(), uiGreyDark);
        for (int index = 0; index < 2; ++index)
        {
            const auto zone = cell(index);
            const auto enabled = index == 0 ? canCopy : canPaste;
            juce::Rectangle<int> face;
            const auto colour = paintInternalControl(g, zone, enabled, false, pressed == index, hovered == index,
                                                     false, false, &face);

            const juce::String caption = index == 0 ? "CP" : "PT";
            drawEmbeddedButtonText(g, caption, face, colour);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        pressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()
            ? enabledIndexAt(event.getPosition()) : -1;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        hovered = enabledIndexAt(event.getPosition());
        repaint();
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        const auto index = std::exchange(pressed, -1);
        repaint();
        if (index < 0 || index != enabledIndexAt(event.getPosition())
            || event.mods.isPopupMenu()) return;
        const auto callback = onSelect;
        if (callback != nullptr) callback(index == 1);
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        const auto next = enabledIndexAt(event.getPosition());
        if (next != hovered) { hovered = next; repaint(); }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovered = -1;
        repaint();
    }

private:
    juce::Rectangle<int> cell(int index) const
    {
        return controlStripCell(getLocalBounds(), index, 2);
    }

    int enabledIndexAt(juce::Point<int> point) const
    {
        if (canCopy && cell(0).contains(point)) return 0;
        if (canPaste && cell(1).contains(point)) return 1;
        return -1;
    }

    std::function<void(bool)> onSelect;
    bool canCopy = false, canPaste = false;
    int hovered = -1, pressed = -1;
};

class FloatingTextPrompt final : public PromptComponent, private juce::KeyListener, private juce::ComponentListener
{
public:
    using CommitCallback = std::function<bool(const juce::String&)>;
    using DismissCallback = std::function<void()>;
    using CloseCallback = std::function<void()>;

    FloatingTextPrompt(juce::String currentText,
                       CommitCallback commitCallback,
                     juce::Rectangle<int> anchorBoundsIn,
                       DismissCallback dismissCallback,
                       CloseCallback closeCallback,
                       const bool uppercaseInput, const bool allowEmptyIn,
                       juce::Slider* numericControl,
                       std::function<double(const juce::String&)> textToValue,
                       std::function<juce::String()> valueToText, bool multiline)
        : onCommit(std::move(commitCallback)),
            anchorBounds(anchorBoundsIn),
          onDismiss(std::move(dismissCallback)),
          onClose(std::move(closeCallback)), allowEmpty(allowEmptyIn)
    {
        setOpaque(false);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setInterceptsMouseClicks(true, true);

        textEditor.setNumericControl(numericControl, std::move(textToValue), std::move(valueToText));
        const bool inlineEdit = !anchorBounds.isEmpty();
        textEditor.getProperties().set("controlTextButtonEditor", inlineEdit);
        textEditor.getProperties().set("inlineControlEdit", inlineEdit);
        // Reuse SEARCH's 2.5D editing presentation for every editable field.
        // The overlay clips to the caption, leaving the original textured
        // tile, outside frame and other internal controls unchanged.
        textEditor.setFrameVisible(!inlineEdit);
        if (inlineEdit)
        {
            textEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            textEditor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            textEditor.setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
        }
        textEditor.setWantsKeyboardFocus(true);
        textEditor.setMouseClickGrabsKeyboardFocus(true);
        textEditor.setPopupMenuEnabled(true);
        if (uppercaseInput)
        {
            textEditor.setInputFilter(new KeyboardLayoutEditorInputFilter(), true);
            currentText = uppercaseText(currentText);
        }
        wrapsText = multiline;
        if (multiline)
        {
            textEditor.setMultiLine(true, true);
            textEditor.setIndents(ava::ui_svg::controlBevelDepth, 0);
        }
        textEditor.setText(std::move(currentText), false);
        textEditor.setReturnKeyStartsNewLine(false);
        textEditor.setEscapeAndReturnKeysConsumed(true);
        textEditor.addKeyListener(this);
        textEditor.onReturnKey = [this] { commit(); };
        addAndMakeVisible(editorClip);
        editorClip.addAndMakeVisible(textEditor);
        addChildComponent(inlineClipboard);
    }

    void setResetAction(std::function<void()> action) override { textEditor.onResetRequested = std::move(action); }

    bool showInlineClipboardControls(juce::Component& editor, bool canCopy, bool canPaste,
                                     std::function<void(bool)> onSelect) override
    {
        if (&editor != &textEditor || anchorComponent == nullptr || closePending)
            return false;
        if (inlineClipboard.isVisible())
        {
            inlineClipboard.close();
            textEditor.grabKeyboardFocus();
            return true;
        }
        const auto strip = embeddedClipboardBounds();
        if (strip.isEmpty()) return false;
        inlineClipboard.open(canCopy, canPaste,
            [this, action = std::move(onSelect)](bool paste)
            {
                inlineClipboard.close();
                if (action) action(paste);
            });
        inlineClipboard.setBounds(strip);
        inlineClipboard.toFront(false);
        return true;
    }

    ~FloatingTextPrompt() override
    {
        // Clicks on some exposed indicators bypass the fullscreen overlay.
        // Detach the recursive listener before any of our children are deleted.
        if (mouseListenerRoot != nullptr)
            mouseListenerRoot->removeMouseListener(this);
        textEditor.removeKeyListener(this);
        for (auto& component : anchorAncestors)
            if (component) component->removeComponentListener(this);
        if (onDismiss != nullptr) onDismiss();
    }

    void followAnchor(juce::Component& component) override
    {
        for (auto& previous : anchorAncestors)
            if (previous) previous->removeComponentListener(this);
        anchorAncestors.clear();
        anchorComponent = &component;
        for (auto* current = &component; current != nullptr; current = current->getParentComponent())
        {
            current->addComponentListener(this);
            anchorAncestors.emplace_back(current);
            if (current == getParentComponent()) break;
        }
        updateAnchor();
    }

    void focusEditor() override
    {
        if (closePending) return;
        // Watch clicks delivered to controls beneath the overlay as well as to
        // the overlay itself. Register after opening, not during the click that
        // may have opened this editor.
        if (mouseListenerRoot == nullptr)
            if (auto* root = getTopLevelComponent(); root != nullptr && root != this)
            {
                mouseListenerRoot = root;
                root->addMouseListener(this, true);
            }
        textEditor.grabKeyboardFocus();
        if (!initialSelectionDone)
        {
            initialSelectionDone = true;
            textEditor.selectAll();
        }
    }

    void resized() override
    {
        if (inlineClipboard.isVisible()) inlineClipboard.setBounds(embeddedClipboardBounds());
        if (!anchorBounds.isEmpty())
        {
            auto visible = anchorComponent != nullptr
                ? getVisibleControlBounds(*anchorComponent, *this)
                : anchorBounds.getIntersection(getLocalBounds());
            if (anchorComponent != nullptr)
                if (auto* scene = getParentComponent())
                {
                    juce::RectangleList<int> regions(visible);
                    for (auto* cover : getForegroundOccluders(*scene))
                        if (cover != anchorComponent && !cover->isParentOf(anchorComponent))
                            regions.subtract(getLocalArea(scene, getVisibleControlBounds(*cover, *scene)));
                    visible = {};
                    for (const auto region : regions)
                        if (region.getWidth() * region.getHeight() > visible.getWidth() * visible.getHeight()) visible = region;
                }
            // The floating editor covers only the editable face.
            // Keep the bottom indicator strip of the original ParameterField
            // visible, so HOST/BYPASS and embedded actions can still paint and
            // receive hover/click events during text editing.
            if (auto* field = anchorComponent != nullptr
                    ? anchorComponent->findParentComponentOfClass<ParameterField>() : nullptr;
                field != nullptr && field->hasBottomInternalControls())
            {
                const auto valueArea = getLocalArea(anchorComponent.getComponent(), anchorComponent->getLocalBounds());
                // Indicator hover outlines extend 1px ABOVE the bottom strip.
                // Leave that extra pixel uncovered by the floating value editor,
                // or its last painted row hides the upper edge of accessory hover.
                const auto upperArea = valueArea.withTrimmedBottom(
                    RangeIndicator::edgeInset + field->getBottomIndicatorSize() + 1);
                visible = visible.getIntersection(upperArea);
            }
            auto* anchor = anchorComponent.getComponent();
            // A full-size transparent TextEditor can still paint its inner
            // TextHolder child beyond the caption. Clip the entire overlay to
            // the editable face itself, not the name or frame.
            if (anchor != nullptr)
                visible = visible.getIntersection(getLocalArea(anchor, editingBounds(*anchor)));
            // Empty clipping is enough to hide an offscreen field. setVisible(false)
            // would give away keyboard focus and dim its selection on return.
            editorClip.setVisible(anchorComponent == nullptr || anchorComponent->isShowing());
            editorClip.setBounds(visible);
            textEditor.setBounds(anchorBounds.translated(-visible.getX(), -visible.getY()));
            return;
        }
        editorClip.setVisible(true);
        editorClip.setBounds(getLocalBounds());
        const auto visibleBounds = getLocalBounds();
        const auto editorInsetX = getUiGap(*this);
        const auto editorInsetTop = getUiGap(*this);
        const auto editorInsetBottom = getUiGap(*this);
        const auto promptWidth = juce::jmax(0, getWidth() - editorInsetX * 2);
        const auto promptHeight = juce::jmin(promptEditorHeight, juce::jmax(0, visibleBounds.getHeight() - editorInsetTop - editorInsetBottom));

        textEditor.setBounds(editorInsetX,
                             visibleBounds.getY() + editorInsetTop,
                             promptWidth,
                             promptHeight);
    }

    bool hitTest(int x,int y) override
    {
        if (checkingBackground) return false;
        if (inlineClipboard.isVisible() && inlineClipboard.getBounds().contains(x, y)) return true;
        auto* target = underlyingComponentAt({x, y});
        if (isQuickActionAt(target, {x, y})) return true;
        if (auto* field = target != nullptr ? target->findParentComponentOfClass<ParameterField>() : nullptr;
            field != nullptr && bool(field->getProperties().getWithDefault("unitPageBack", false)))
            return false;
        if (auto* box = dynamic_cast<BoxTextButton*>(target); box != nullptr && box->isEnabled()
            && box->bottomIndicatorAt(box->getLocalPoint(this, juce::Point<int>(x, y))) >= 0) return false;
        auto* value = dynamic_cast<ValueBoxComponent*>(target);
        if (value == nullptr && target != nullptr) value = target->findParentComponentOfClass<ValueBoxComponent>();
        if (value != nullptr && value->isEnabled()
            && value->bottomIndicatorAt(value->getLocalPoint(this, juce::Point<int>(x, y))) >= 0) return false;
        // Embedded actions are siblings of the value box. When editing, do not
        // let the fullscreen prompt intercept their native button hover/clicks.
        auto* button = dynamic_cast<juce::Button*>(target);
        if (button != nullptr && button->isEnabled()
            && bool(button->getProperties().getWithDefault("embeddedControlButton", false)))
        {
            if (button->findParentComponentOfClass<ParameterField>() != nullptr)
            {
                const auto local = button->getLocalPoint(this, juce::Point<int>(x, y));
                if (button->getLocalBounds().contains(local)) return false;
            }
        }
        return juce::Component::hitTest(x,y);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (closePending || ava::manual_text::isPresentationTarget(event.originalComponent)) return;

        // Copy/Paste opens its own nested popup. Choosing an item in that popup
        // is still part of the current edit and must not dismiss this editor.
        auto* source = event.eventComponent;
        for (auto* current = source; current != nullptr && current != this;
             current = current->getParentComponent())
            if (dynamic_cast<const PromptComponent*>(current) != nullptr)
                return;

        // The global mouse listener receives the same event as the text editor.
        // On macOS it can run AFTER the editor opens CP/PT. Never treat that
        // popup gesture as an outside click and close the menu immediately.
        const auto position = getLocalPoint(nullptr, event.getScreenPosition());
        if (isQuickActionAt(underlyingComponentAt(position), position)) return;
        const auto editArea = anchorBounds.isEmpty()
            ? getLocalArea(&textEditor, textEditor.getLocalBounds()).getIntersection(editorClip.getBounds())
            : editorClip.getBounds();
        if (event.mods.isPopupMenu() && editorClip.isVisible() && editArea.contains(position))
        {
            // A clipped editor may leave a few pixels inside the edit area
            // targeting its overlay rather than the TextEditor itself.
            if (source != &textEditor && !textEditor.isParentOf(source))
                textEditor.showClipboardActions(event.getEventRelativeTo(&textEditor));
            return;
        }
        // The temporary CP/PT row is part of the current edit. Clicking it
        // must not dismiss the text prompt before the button receives mouseUp.
        if (inlineClipboard.isVisible())
        {
            if (inlineClipboard.getBounds().contains(position)) return;
            inlineClipboard.close();
        }
        // Background clicks outside the editable rectangle cancel the edit.
        if (!editorClip.isVisible() || !editArea.contains(position))
        {
            cancel();
            return;
        }

        if (source != &textEditor && !textEditor.isParentOf(source))
            textEditor.grabKeyboardFocus();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (handleConfirmationKey(key))
            return true;
        textEditor.grabKeyboardFocus();
        return textEditor.keyPressed(key);
    }

private:
    juce::Rectangle<int> embeddedClipboardBounds() const
    {
        auto* anchor = anchorComponent.getComponent();
        if (anchor == nullptr) return {};
        if (auto* field = anchor->findParentComponentOfClass<ParameterField>();
            field != nullptr && field->hasBottomInternalControls())
        {
            const auto local = field->getLocalBounds();
            auto strip = field->hasQuickButton() ? getInternalControlStrip(*field, local)
                : field->getBottomSideZone(local, 0).getUnion(field->getBottomSideZone(local, 1));
            if (field->hasQuickActions()) strip.setLeft(controlStripCell(strip, 1, 3).getX());
            return getLocalArea(field, strip).getIntersection(getVisibleControlBounds(*field, *this));
        }
        if (auto* box = dynamic_cast<BoxTextButton*>(anchor);
            box != nullptr && box->hasBottomInternalControls())
        {
            const auto strip = box->getBottomIndicatorBounds(0)
                                   .getUnion(box->getBottomIndicatorBounds(1));
            return getLocalArea(box, strip).getIntersection(getVisibleControlBounds(*box, *this));
        }
        if (auto* value = dynamic_cast<ValueBoxComponent*>(anchor);
            value != nullptr && value->hasBottomInternalControls())
        {
            const auto area = RangeIndicator::boundsInside(*value, value->getLocalBounds());
            const auto strip = value->getBottomIndicatorBounds(area, 0)
                                     .getUnion(value->getBottomIndicatorBounds(area, 1));
            return getLocalArea(value, strip).getIntersection(getVisibleControlBounds(*value, *this));
        }
        return {};
    }

    bool isQuickActionAt(juce::Component* target, juce::Point<int> position) const
    {
        for (auto* c = target; c != nullptr; c = c->getParentComponent())
            if (auto* field = dynamic_cast<ParameterField*>(c))
                if (field->isQuickActionAt(field->getLocalPoint(this, position))) return true;
        return false;
    }

    juce::Component* underlyingComponentAt(juce::Point<int> position)
    {
        const juce::ScopedValueSetter<bool> checking(checkingBackground, true);
        auto* root = getTopLevelComponent();
        return root->getComponentAt(root->getLocalPoint(this, position));
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        return handleConfirmationKey(key);
    }

    bool handleConfirmationKey(const juce::KeyPress& key)
    {
        if (inlineClipboard.isVisible() && key.isKeyCode(juce::KeyPress::escapeKey))
        {
            inlineClipboard.close();
            textEditor.grabKeyboardFocus();
            return true;
        }
        if (key.isKeyCode(juce::KeyPress::returnKey))
        {
            commit();
            return true;
        }
        return false;
    }

    void requestClose()
    {
        // Keep the underlying control in its editing state until this overlay
        // is removed, then restore it once in the destructor.
        textEditor.setCaretVisible(false);
        requestPromptClose(*this, closePending, onClose);
    }

    bool commit()
    {
        if (closePending)
            return false;

        const auto enteredText = textEditor.getText().trim();

        if (enteredText.isEmpty() && !allowEmpty)
        {
            textEditor.grabKeyboardFocus();
            return false;
        }

        if (onCommit != nullptr && ! onCommit(enteredText))
        {
            textEditor.grabKeyboardFocus();
            return false;
        }

        requestClose();
        return true;
    }

    void cancel()
    {
        requestClose();
    }

    juce::Component editorClip;
    InlineClipboardControls inlineClipboard;
    juce::Component::SafePointer<juce::Component> mouseListenerRoot;
    ValueEditor textEditor;
    CommitCallback onCommit;
    static juce::Rectangle<int> editingBounds(const juce::Component& anchor)
    {
        if (const auto* value = dynamic_cast<const ValueBoxComponent*>(&anchor))
        {
            // Some native tiles (e.g. snapshots) rename their caption, not
            // their middle action/value row. Reuse the same inline editor,
            // including clipping, scroll tracking and clipboard controls.
            if (bool(anchor.getProperties().getWithDefault("editControlCaption", false)))
            {
                auto caption = getControlTextBounds(anchor, anchor.getLocalBounds());
                caption.setBottom(value->getValueEditBounds().getY() - controlInnerGap);
                if (const auto readout = value->getLeadingReadoutBounds(); !readout.isEmpty())
                    caption.setRight(readout.getX() - controlInnerGap);
                return caption;
            }
            return value->getValueEditBounds();
        }
        if (const auto* button = dynamic_cast<const BoxTextButton*>(&anchor);
            button != nullptr && bool(anchor.getProperties().getWithDefault("editControlCaption", false)))
            return button->getDockNameBounds();
        return getControlTextBounds(anchor, anchor.getLocalBounds());
    }

    void updateAnchor()
    {
        if (anchorComponent && getParentComponent())
        {
            const auto previous = editorClip.getBounds();
            const auto area = anchorComponent->getLocalBounds();
            const auto text = editingBounds(*anchorComponent);
            // Recalculate the face and native TextEditor border together when
            // the original tile moves, resizes or is scrolled in a viewport.
            const auto top = text.getY() - area.getY();
            const auto bottom = area.getBottom() - text.getBottom();
            const auto left = text.getX() - area.getX();
            const auto right = area.getRight() - text.getRight();
            auto& properties = textEditor.getProperties();
            properties.set("embeddedValueRow", bool(anchorComponent->getProperties().getWithDefault("embeddedValueRow", false)));
            if (int(properties.getWithDefault("textTopInset", -1)) != top
                || int(properties.getWithDefault("textBottomInset", -1)) != bottom
                || int(properties.getWithDefault("textSideInset", -1)) != left
                || int(properties.getWithDefault("textRightInset", -1)) != right)
            {
                properties.set("textTopInset", top);
                properties.set("textBottomInset", bottom);
                properties.set("textSideInset", left);
                properties.set("textRightInset", right);
                // Wrapped text keeps the same side margin as the painted value.
                const auto margin = wrapsText ? ava::manual_text::textInset - ava::ui_svg::controlBevelDepth : 0;
                textEditor.setBorder(juce::BorderSize<int>(top, left + margin, bottom, right + margin));
            }
            anchorBounds = getLocalArea(anchorComponent, area);
            ControlAppearance::setGroupNameAccent(textEditor, ControlAppearance::inheritedNameAccent(*anchorComponent));
            resized();
            repaint(previous.getUnion(editorClip.getBounds()).expanded(2));
        }
    }
    void componentVisibilityChanged(juce::Component&) override { updateAnchor(); }
    void componentMovedOrResized(juce::Component&, bool, bool) override { updateAnchor(); }
    void componentBeingDeleted(juce::Component& component) override
    {
        if (anchorComponent == &component) cancel();
    }
    juce::Component::SafePointer<juce::Component> anchorComponent;
    std::vector<juce::Component::SafePointer<juce::Component>> anchorAncestors;
    juce::Rectangle<int> anchorBounds;
    DismissCallback onDismiss;
    CloseCallback onClose;
    bool closePending = false;
    bool wrapsText = false;
    bool initialSelectionDone = false;
    bool checkingBackground = false;
    const bool allowEmpty;
};
}

std::unique_ptr<PromptComponent> makeTextPrompt(juce::String currentText,
                                                std::function<bool(const juce::String&)> onCommit,
                                                const juce::Rectangle<int> anchorBounds,
                                                std::function<void()> onDismiss,
                                                std::function<void()> onClose,
                                                const bool uppercaseInput, const bool allowEmpty,
                                                juce::Slider* numericControl,
                                                std::function<double(const juce::String&)> textToValue,
                       std::function<juce::String()> valueToText, bool multiline)
{
    return std::make_unique<FloatingTextPrompt>(std::move(currentText),
                                                std::move(onCommit),
                                                anchorBounds,
                                                std::move(onDismiss),
                                                std::move(onClose),
                                                uppercaseInput, allowEmpty, numericControl, std::move(textToValue),
                                                std::move(valueToText), multiline);
}
