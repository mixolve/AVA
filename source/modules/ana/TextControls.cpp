#include "Controls.h"
#include "Theme.h"
#include "ValueRange.h"
#include "PointerInput.h"

#include <algorithm>
#include <cmath>

AnaCopyPasteTextEditor::AnaCopyPasteTextEditor()
{
    setInputFilter(new UppercaseEditorInputFilter(), true);
    setLookAndFeel(&editorLookAndFeel);
    setMouseCursor(juce::MouseCursor::NormalCursor);
    setIndents(2, 0);
    setBorder(juce::BorderSize<int>(1));
    setColour(juce::CaretComponent::caretColourId, ana::ui::background);
    setColour(juce::TextEditor::highlightColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::highlightedTextColourId, ana::ui::white);
}

void AnaCopyPasteTextEditor::paint(juce::Graphics& g)
{
    juce::TextEditor::paint(g);
    if (!findColour(juce::TextEditor::highlightColourId).isTransparent())
        return; // JUCE already paints the configured selection.

    const auto selection=getHighlightedRegion();
    if(selection.isEmpty()) return;
    g.setColour(ana::ui::background.withMultipliedAlpha(hasKeyboardFocus(true)?1.0f:0.5f));
    g.reduceClipRegion(getLocalBounds().reduced(1));
    for(const auto& bounds:getTextBounds(selection))
        g.fillRect(bounds.reduced(0,juce::jmin(2,bounds.getHeight()/2)).withTrimmedTop(1));
}

AnaCopyPasteTextEditor::~AnaCopyPasteTextEditor()
{
    contextMenu.reset();
    setLookAndFeel(nullptr);
}

juce::CaretComponent* AnaCopyPasteTextEditor::EditorLookAndFeel::createCaretComponent(juce::Component* owner)
{
    auto* caret = new juce::CaretComponent(owner);
    caret->setColour(juce::CaretComponent::caretColourId, owner->findColour(juce::CaretComponent::caretColourId));
    return caret;
}

void AnaCopyPasteTextEditor::mouseDown(const juce::MouseEvent& event)
{
    if(event.mods.isCtrlDown() && !event.mods.isPopupMenu()) return;
    if (!isPopupMenuEnabled() || !event.mods.isPopupMenu() || getParentComponent() == nullptr)
    {
        juce::TextEditor::mouseDown(event);
        return;
    }
    auto* scope = getTopLevelComponent();
    contextMenu.reset();
    const auto selection = getHighlightedRegion();
    auto anchor = juce::Rectangle<int>(std::max(96, getWidth()), ana::ui::controlHeight);
    anchor.setCentre(scope->getLocalPoint(this, event.getPosition()));
    auto popup = std::make_unique<AnaChoicePopup>(anchor, juce::StringArray { "COPY", "PASTE" },
        std::vector<bool> { !selection.isEmpty(), !isReadOnly() }, -1,
        [safeThis = juce::Component::SafePointer<AnaCopyPasteTextEditor>(this), selection](int choice)
        {
            if (safeThis == nullptr) return;
            safeThis->setHighlightedRegion(selection);
            safeThis->performPopupMenuAction(choice == 0 ? juce::StandardApplicationCommandIDs::copy
                                                        : juce::StandardApplicationCommandIDs::paste);
            if (safeThis->isShowing()) safeThis->grabKeyboardFocus();
        },
        [safeThis = juce::Component::SafePointer<AnaCopyPasteTextEditor>(this)]
        {
            if (safeThis == nullptr) return;
            safeThis->contextMenu.reset();
            if (safeThis->isShowing()) safeThis->grabKeyboardFocus();
        });
    popup->setName("text-edit-context-menu");
    scope->addAndMakeVisible(*popup);
    popup->setBounds(scope->getLocalBounds());
    popup->toFront(false);
    auto* menu = popup.get();
    contextMenu = std::move(popup);
    // ANA's numeric editors and editable labels are modal. The menu must be
    // above them in the modal stack so its actions remain clickable.
    menu->enterModalState(false, nullptr, false);
}

void AnaCopyPasteTextEditor::addPopupMenuItems(juce::PopupMenu& menu, const juce::MouseEvent*)
{
    menu.addItem(juce::StandardApplicationCommandIDs::copy, "COPY", !getHighlightedRegion().isEmpty());
    menu.addItem(juce::StandardApplicationCommandIDs::paste, "PASTE", !isReadOnly());
}

void AnaCopyPasteTextEditor::performPopupMenuAction(int id)
{
    if (id == juce::StandardApplicationCommandIDs::copy) copyToClipboard();
    else if (id == juce::StandardApplicationCommandIDs::paste) pasteFromClipboard();
}

AnaExplicitCommitTextEditor::AnaExplicitCommitTextEditor()
{
}

void AnaExplicitCommitTextEditor::inputAttemptWhenModal()
{
    auto* clicked=ana::ui::componentAtPointer(*this);
    if (!ana::ui::isEmptyEditorBackground(clicked)) { grabKeyboardFocus(); return; }
    juce::Component::SafePointer<AnaExplicitCommitTextEditor> safeThis(this);
    const auto commit=onReturnKey;
    if (!getText().trim().isEmpty() && commit) commit();
    if (safeThis!=nullptr && isCurrentlyModal(false))
    {
        const auto cancel=onEscapeKey;
        if (cancel) cancel();
    }
}

void AnaEllipsisLabel::paint(juce::Graphics& graphics)
{
    ava::manual_text::Scope manualText(*this, {}, false, ava::manual_text::isInsideSingleCell(*this));
    if (isBeingEdited())
    {
        ana::ui::paintReadoutEditing(graphics, getLocalBounds());
        return;
    }

    if (isBlank())
        return;

    if (!isEditable())
    {
        ana::ui::paintInfoField(graphics, getLocalBounds(), uppercaseText(getText()), getFont(),
                                getJustificationType(), getBorderSize().getLeft());
        return;
    }
    ana::ui::paintReadout(graphics, getLocalBounds(), uppercaseText(getText()), getFont(),
        getJustificationType(), getBorderSize().getLeft(), isEnabled(),
        hover.amount(isEnabled() && ana::ui::isMouseHovering(*this)));
}

void AnaEllipsisLabel::resized()
{
    juce::Label::resized();
    alignEditorToPaintedText();
}

void AnaEllipsisLabel::alignEditorToPaintedText()
{
    auto* editor = getCurrentTextEditor();

    if (editor == nullptr)
        return;

    ana::ui::alignInlineEditorText(*editor, getLocalBounds(),
        controlFaceTextBounds(getLocalBounds(), true).getCentreY() + ana::ui::readoutVerticalOffset());
}

juce::TextEditor* AnaEllipsisLabel::createEditorComponent()
{
    auto* editor = new AnaCopyPasteTextEditor();
    editor->setName(getName());
    editor->applyFontToAllText(getLookAndFeel().getLabelFont(*this));
    editor->setColour(juce::TextEditor::textColourId, ana::ui::background);
    return editor;
}

void AnaEllipsisLabel::editorShown(juce::TextEditor* editor)
{
    if (editor == nullptr)
        return;

    editor->setText(uppercaseText(editor->getText()), false);
    const auto border = getBorderSize();
    editor->setBorder(juce::BorderSize<int>(border.getTop(), border.getLeft(),
                                            border.getBottom(), std::max(0, border.getRight() - 2)));
    editor->setIndents(border.getRight() >= 2 ? 0 : 2, 0);
    editor->setJustification(getJustificationType());
    editor->setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    editor->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    editor->setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    editor->setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);

    alignEditorToPaintedText();
}

void AnaEllipsisLabel::inputAttemptWhenModal()
{
    auto* clicked=ana::ui::componentAtPointer(*this);
    if (ana::ui::isEmptyEditorBackground(clicked)) { hideEditor(false); return; }
    if (auto* editor=getCurrentTextEditor()) editor->grabKeyboardFocus();
}

void AnaEllipsisLabel::editorAboutToBeHidden(juce::TextEditor*)
{
    hover.inherit(false);

}
