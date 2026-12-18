#pragma once

#include "Style.h"
#include "UiFrameClock.h"
#include "UiPixelContext.h"
#include "UppercaseText.h"
#include "DragCursor.h"
#include "HostSlotGesture.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

void repaintValueOverlay(juce::Component& component);
void repaintViewportShadowOverlay(juce::Component& viewport);

class ControlSelectionGesture
{
public:
    bool begin(juce::Component& source, const juce::MouseEvent& event);
    bool finish(const juce::MouseEvent& event);
    bool isActive() const noexcept { return target != nullptr; }
private:
    juce::Component::SafePointer<juce::Component> target;
    juce::Rectangle<int> clickBounds;
};

class UiScrollViewport : public juce::Viewport
{
public:
    UiScrollViewport()
    {
        setScrollBarsShown(false, false, false, false);
        setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    }

    ~UiScrollViewport() override { detachScrollPaintHook(); }

    void viewedComponentChanged(juce::Component* content) override
    {
       #if JUCE_MAC
        if (snappedContent.getComponent() == content) return;
        detachScrollPaintHook();
        if (content != nullptr && content->getCachedComponentImage() == nullptr)
        {
            content->setCachedComponentImage(new ava::ui_pixel_context::ScrollContentPaint(*content));
            snappedContent = content;
        }
       #else
        juce::ignoreUnused(content);
       #endif
    }

    std::function<void()> onViewChanged;
    std::function<void()> onBackgroundClick;
    void mouseDown(const juce::MouseEvent&) override
    {
        if (onBackgroundClick) onBackgroundClick();
    }
    void visibleAreaChanged(const juce::Rectangle<int>&) override
    {
        if (onViewChanged) onViewChanged();
        // The control bodies are children of the scrolling viewport, but their
        // contact shadows are painted by the buffered root editor overlay.
        // Repaint that overlay whenever the view moves, not just its children.
        repaintViewportShadowOverlay(*this);
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    bool keyPressed(const juce::KeyPress&) override { return false; }

private:
    void detachScrollPaintHook()
    {
       #if JUCE_MAC
        if (auto* content = snappedContent.getComponent())
            if (ava::ui_pixel_context::isScrollPaintHook(*content))
                content->setCachedComponentImage(nullptr);
        snappedContent = nullptr;
       #endif
    }
   #if JUCE_MAC
    juce::Component::SafePointer<juce::Component> snappedContent;
   #endif
};

class InternalControlButton final : public juce::Button
{
public:
    enum class Mode { action, toggle, indicator };
    explicit InternalControlButton(const juce::String& name, Mode mode = Mode::action);

    void setActive(bool active) { setToggleState(active, juce::dontSendNotification); }
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void paintButton(juce::Graphics&, bool hovered, bool pressed) override;

    std::function<bool()> readActive;
    std::function<void(juce::Point<int>)> onDrop;
    std::function<HostSlotGesture::Assignment()> slotAssignment;

private:
    HostSlotGesture slotGesture;
    bool dropDragging = false;
    MarqueeClock marqueeClock;
    bool marqueePending = false;
    const bool passive;
};

struct ControlBlockFrame
{
    juce::Rectangle<int> bounds;
    juce::String title;
    juce::Colour colour = uiWhite;
    juce::String displayTitle {};
    bool centreInkVertically = false;
};

class ControlBlockComponent : public juce::Component
{
public:
    void paintOverChildren(juce::Graphics& graphics) override
    {
        ava::manual_text::Scope manualText(*this);
        // Parent layouts provide the standard 8px inset for nested blocks.
        // Do not shrink only their painted frames: the header, controls and
        // mouse interaction must share the same bounds.
        for (const auto& frame : controlBlockFrames)
        {
            const bool headerHighlighted = (hoveredBlockVisualReady && hoveredBlockTitle == frame.title)
                || searchHighlightedTitle == frame.title;
            paintControlBlockFrame(graphics, frame.bounds,
                frame.displayTitle.isNotEmpty() ? frame.displayTitle : frame.title, frame.colour,
                headerHighlighted,
                bool(getProperties().getWithDefault("headerOnlyBlock", false)) || isBlockCollapsed(frame.title),
                frame.centreInkVertically);
        }
    }
    bool isBlockCollapsed(const juce::String& title) const;
    void setCollapsible(bool value) { collapsible = value; if (!value) collapsedBlockTitles.clear(); repaint(); }
    bool expandAllBlocks();
    bool collapseAllBlocks();
    void setSearchHighlightedTitle(const juce::String& title)
    {
        if (searchHighlightedTitle == title) return;
        searchHighlightedTitle = title;
        repaint();
    }
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseEnter(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    juce::MouseCursor getMouseCursor() override;
    std::vector<ControlBlockFrame> controlBlockFrames;
private:
    juce::String blockHeaderAt(juce::Point<int>) const;
    void updateHoveredBlock(juce::Point<int>);
    void setBlockCollapsed(const juce::String& title, bool collapsed);
    juce::StringArray collapsedBlockTitles;
    juce::String hoveredBlockTitle;
    juce::String searchHighlightedTitle;
    bool hoveredBlockVisualReady = false;
    int hoverGeneration = 0;
    bool collapsible = true;
};

class ReliefTextEditor : public juce::TextEditor
{
public:
    ReliefTextEditor();
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void setTemporaryUnderlining(const juce::Array<juce::Range<int>>&) override;
    void setFrameVisible(bool visible) { frameVisible = visible; repaint(); }
    juce::Rectangle<int> getEditingBand(juce::Rectangle<int> nativeLine) const;

private:
    juce::Rectangle<int> getEditingFace() const;
    juce::RectangleList<int> getEditingBands(juce::Range<int>) const;
    void paintEditingLine(juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                          const juce::RectangleList<int>& selection) const;

    juce::Array<juce::Range<int>> composition;
    bool frameVisible = true;
};

class CopyPasteTextEditor : public ReliefTextEditor
{
public:
    CopyPasteTextEditor();
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    void setText(const juce::String& text, bool sendChangeMessage = true)
    { juce::TextEditor::setText(uppercaseText(text), sendChangeMessage); }
    ~CopyPasteTextEditor() override;
    void mouseDown(const juce::MouseEvent& event) override;
    // Also callable when a clipped text field sends the popup gesture to its overlay.
    void showClipboardActions(const juce::MouseEvent& event);

    void addPopupMenuItems(juce::PopupMenu& menuToAddTo, const juce::MouseEvent* mouseClickEvent) override;
    void performPopupMenuAction(int menuItemID) override;

private:
    std::unique_ptr<juce::Component> contextMenu;

};

class SquareTextLabel final : public juce::Label
{
public:
    SquareTextLabel() { getProperties().set("passiveTextControl", true); }
    void setStatusTitle(const juce::String& title)
    {
        statusTitle = title;
        getProperties().set("multilineStatusText", true);
        repaint();
    }
    juce::String getStatusTitle() const { return statusTitle; }
    void setStatusActivity(bool middle, bool bottom = false)
    {
        if (statusActivity[0] == middle && statusActivity[1] == bottom) return;
        statusActivity = {middle, bottom};
        repaint();
    }
    void setStatusClearAction(std::function<void()> action, std::function<HostSlotGesture::Assignment()> assignment = {})
    {
        clearButton = std::make_unique<InternalControlButton>("clip-clear");
        clearButton->setButtonText("CLEAR");
        clearButton->getProperties().set("controlHelp", "CLEAR. Resets this clipping counter to zero.");
        clearButton->onClick = std::move(action);
        clearButton->slotAssignment = std::move(assignment);
        addAndMakeVisible(*clearButton);
        resized();
    }
    void resized() override
    {
        juce::Label::resized();
        if (clearButton != nullptr)
            clearButton->setBounds(getInternalControlStrip(*this, getLocalBounds()));
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (bool(getProperties().getWithDefault("multilineStatusText", false)))
        {
            auto name = getControlTextBounds(*this, getLocalBounds());
            name.setHeight(controlContentRowHeight(getHeight()));
            if (!name.contains(event.getPosition())) return;
        }
        else if (reservesInternalControlRow(*this, getLocalBounds())
            && getInternalControlStrip(*this, getLocalBounds()).contains(event.getPosition())) return;
        selectionGesture.begin(*this, event);
    }
    void mouseUp(const juce::MouseEvent& event) override { selectionGesture.finish(event); }
    void paint(juce::Graphics& g) override
    {
        ava::manual_text::Scope manualText(*this, {}, false, ava::manual_text::isSingleCell(*this));
        const auto background = findColour(backgroundColourId);
        ControlAppearance style;
        style.fillColour = background.isTransparent() ? uiGreyDark : background;
        style.frameColour = findColour(outlineColourId);
        style.paint(g, getLocalBounds(), this);
        const auto bounds = getControlTextBounds(*this, getLocalBounds());
        const auto text = getText();
        const auto elapsed = marqueeClock.elapsedSeconds(text);
        const auto compact = getWidth() <= getCompactControlSize(*this) + 2
            && getHeight() <= getCompactControlSize(*this) + 2;
        if (bool(getProperties().getWithDefault("multilineStatusText", false)))
        {
            auto remaining = bounds;
            const auto statusRowHeight = juce::jmax(0, remaining.getHeight() - controlInnerGap
                - controlContentRowHeight(getHeight()));
            const auto first = remaining.removeFromTop(statusRowHeight);
            remaining.removeFromTop(controlInnerGap);
            const auto lines = juce::StringArray::fromLines(text);
            const bool twoValues = lines.size() > 1;
            const std::array<juce::Rectangle<int>, 3> rows { first,
                remaining, getInternalControlStrip(*this, getLocalBounds()) };
            bool scrolling = false;
            for (int i = 0; i < (twoValues ? 3 : 2); ++i)
            {
                juce::Colour ink;
                const bool active = i != 0 && statusActivity[static_cast<size_t>(i - 1)];
                const auto face = paintControlTextButton(g, rows[static_cast<size_t>(i)],
                    false, active, false, i == 0 ? uiGreyLight : uiIndicatorDisabled,
                    false, i != 0, &ink,
                    i == 0 ? controlNameAccent(*this) : juce::Colours::transparentBlack,
                    i == 0 && isManualControlSelected(*this));
                const auto line = i == 0 ? (statusTitle.isEmpty() ? juce::String("INFO") : statusTitle)
                    : i - 1 < lines.size() ? lines[i - 1]
                    : statusTitle.isEmpty() ? juce::String::charToString(0x2014) : juce::String();
                scrolling = drawLoopingText(g, line, face, makeUiFont(), getJustificationType(),
                    elapsed, 0.0f, false, true, ink) || scrolling;
            }
            if (scrolling) scheduleMarqueeRepaint(*this, marqueeRepaintPending);
        }
        else
        {
            juce::Colour ink;
            const auto textBounds = paintControlTextButton(g, bounds, false, false, false,
                uiIndicatorDisabled, false, true, &ink,
                isManualControlSelected(*this) ? controlNameAccent(*this) : juce::Colours::transparentBlack,
                isManualControlSelected(*this));
            const auto scrolling = compact ? drawCompactControlText(g, text, textBounds, getJustificationType(), ink)
                : drawSquareControlText(g, text, textBounds, getJustificationType(), elapsed, true, ink);
            if (scrolling) scheduleMarqueeRepaint(*this, marqueeRepaintPending);
        }
    }
private:
    ControlSelectionGesture selectionGesture;
    MarqueeClock marqueeClock;
    bool marqueeRepaintPending = false;
    juce::String statusTitle;
    std::array<bool, 2> statusActivity {false, false};
    std::unique_ptr<InternalControlButton> clearButton;
};

class RangeIndicator;
class BoxTextButton;

class ValueBoxComponent final : public juce::Component, public juce::SettableTooltipClient,
                                private juce::Slider::Listener
{
public:
    explicit ValueBoxComponent(juce::Slider& sliderToControl);
    ~ValueBoxComponent() override;
    void setStepWheelEnabled(bool enabled) noexcept
    {
        stepWheelEnabled = enabled;
        wheelRemainder = 0.0;
    }

    static void paintRangeIndicators(juce::Graphics& g, juce::Component& root,
        const std::function<bool(const juce::Component&)>& include = {});
    static void paintRangeActivityOverlays(juce::Graphics& g, juce::Component& root,
        const std::function<bool(const juce::Component&)>& include = {});
    struct BottomIndicator
    {
        std::function<int()> read;
        std::function<void(bool)> write;
        std::function<HostSlotGesture::Assignment()> slotAssignment {};
        int state() const { return read ? read() : -1; }
        void paint(juce::Graphics& graphics, juce::Rectangle<int> bounds, bool enabled) const
        {
            const auto currentState = state();
            const auto colour = !enabled || currentState < 0 ? uiDisabledColour()
                              : currentState == 1 ? uiWhite : uiIndicatorInactive;
            const auto source = enabled && currentState >= 0
                ? ava::ui_svg::controlFaceSource(currentState == 1, false, false)
                : ava::ui_svg::ColourSource::state;
            paintInternalControlShape(graphics, bounds.toFloat(), colour, write == nullptr,
                                      source, write != nullptr && currentState == 1);
        }
        void toggle() const
        {
            const auto value = state();
            const auto action = write;
            if (value >= 0 && action) action(value == 0);
        }
    };
    std::array<BottomIndicator, 2> bottomIndicators;
    std::function<HostSlotGesture::Assignment()> slotAssignment;
    bool isBottomIndicatorVisible(int index) const;
    bool areRangeIndicatorsVisible() const;
    juce::Rectangle<int> getBottomIndicatorBounds(juce::Rectangle<int> bounds, int index) const;

    void setInteractionEnabled(bool shouldEnable);
    void setMomentaryAction(std::function<void()> action) { momentaryAction = std::move(action); }
    std::function<void(const juce::MouseEvent&, bool released)> onMomentaryDrag;
    std::function<void()> onMomentaryDragCancelled;
    void setDragTargetHighlighted(bool highlighted) { if (dragTargetHighlighted != highlighted) { dragTargetHighlighted = highlighted; repaintValueOverlay(*this); } }
    void setMomentaryRestingState(bool active);
    bool getMomentaryRestingState() const noexcept { return momentaryRestingState; }
    void setNumericControlEnabled(bool enabled);
    void showPassiveRangeIndicator() { passiveRangeIndicator = true; repaint(); }
    bool hasPassiveRangeIndicator() const noexcept { return passiveRangeIndicator; }
    void setSelectionHighlighted(bool selected) { if (selectionHighlighted != selected) { selectionHighlighted = selected; repaint(); } }
    bool isSelectionHighlighted() const noexcept { return selectionHighlighted; }
    void setTextInputEnabled(bool enabled) { textInputEnabled = enabled; }
    void enablementChanged() override;
    void setDiscreteChoiceIndicator(int count, int selected = -1);
    void setAlwaysUseChoiceList(bool enabled) noexcept { alwaysUseChoiceList = enabled; }
    void setLiveDiscreteDrag(bool enabled) noexcept { liveDiscreteDrag = enabled; }
    void setHideCursorOnDrag(bool enabled) noexcept { hideCursorOnDrag = enabled; }
    std::function<void()> onResetRequested;
    std::function<void()> onNameClick;
    void setIdleTextProvider(std::function<juce::String()> provider);
    juce::Rectangle<int> getValueBounds() const;
    bool hasSeparateValueZone() const;
    bool selectsByName() const;
    juce::Rectangle<int> getSelectionNameBounds() const;
    bool isTextEditing() const noexcept { return textInputActive; }
    bool quickActionsOpen() const;
    bool quickActionsHidden() const;
    // The full tile remains the anchor for the frame and SL/BP strip.
    // Only this rectangle is covered by the inline editor.
    juce::Rectangle<int> getValueEditBounds() const;
    bool hasTopInternalControls() const noexcept;
    bool hasBottomInternalControls() const noexcept;
    int bottomIndicatorAt(juce::Point<int>) const;
    double getDisplayedValue() const;
    // User input only: show the currently edited range above the tile frame.
    void showRangeActivity(bool committedInput = false);
    bool hitTest(int x,int y) override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void modifierKeysChanged(const juce::ModifierKeys& modifiers) override;

    std::function<juce::String()> displayTextProvider;
    std::function<bool(int)> isDiscreteChoiceEnabled;
    // Optional domain-specific commit for a true binary toggle. The normal
    // slider attachment remains responsible for displaying parameter changes.
    std::function<void()> onBinaryToggleRequested;
    std::function<juce::String()> editorTextProvider;
    std::function<bool(const juce::String&)> textCommit;
    std::function<double(const juce::String&)> textToValueParser;

private:
    static constexpr double valueTransitionDelayMs = 50.0;
    ControlSelectionGesture selectionGesture;
    HostSlotGesture slotGesture;
    bool resetClickPending = false;
    bool reverseStepClickPending = false;
    void stepDiscreteChoice(int direction);
    int pressedBottomIndicator = -1;
    bool canUseBottomIndicator(int index) const;
    bool canAdjustValue(bool allowTextInput = false) const noexcept;
    void cancelMomentaryPress();
    void setPressPreviewPosition(double position);
    double getVisualPosition() const;
    void paintValueFrame(juce::Graphics&, juce::Rectangle<int>, bool overlayOnly = false);
    void finishIndicatorDrag();
    void paintRangeActivity(juce::Graphics&, juce::Rectangle<int>);
    void updateRangeActivity();
    ValueBoxComponent* rangeActivityTarget();
    juce::Component::SafePointer<ValueBoxComponent> rangeActivitySource;
    double rangeActivityUntil = 0.0;
    ava::ui_frame::Task rangeActivityFrame{*this, [this] { updateRangeActivity(); }};
    std::function<juce::String()> idleTextProvider;
    bool valueVisible = false;
    void updateValueVisibility();
    void requestDragRepaint();
    bool dragRepaintPending = false;
    ava::ui_frame::Task valueFrame{*this, [this] { updateValueVisibility(); }};
    void revealValue();
    bool pointerOnValue() const;
    bool isValueInteractionAt(juce::Point<int>) const;
    int choiceCount() const noexcept { return discreteChoiceCount; }
    // Two-option lists and true toggles are click-only. Only a true toggle
    // alternates on repeated clicks; a list stops at either endpoint.
    bool isTwoPositionChoice() const noexcept { return choiceCount() == 2 && momentaryAction == nullptr; }
    bool isBinaryToggle() const noexcept { return choiceCount() == 2 && momentaryAction == nullptr
        && bool(getProperties().getWithDefault("persistentToggle", false)); }
    bool alwaysUseChoiceList = false;
    bool liveDiscreteDrag = false;
    bool hideCursorOnDrag = false;
    double valueTransitionAt = 0.0;
    void sliderValueChanged(juce::Slider*) override;
    void showEditor();
    void applyValue(double value);
    bool applyEnteredText(const juce::String& enteredText);

    std::unique_ptr<RangeIndicator> directIndicator;
    juce::Slider& slider;
    bool stepWheelEnabled = false;
    double wheelRemainder = 0.0;
    double lastWheelValue = 0.0;
    bool interactionEnabled = true;
    bool pointerDown = false;
    double pressPreviewPosition = -1.0;
    bool momentaryPressed = false;
    bool sortNamePointerDown = false;
    bool nameClickDown = false;
    bool momentaryDragging = false, dragTargetHighlighted = false;
    juce::MouseCursor momentaryDragCursor;
    bool momentaryRestingState = false;
    bool selectionHighlighted = false;
    std::function<void()> momentaryAction;
    bool textInputActive = false;
    void setTextInputActive(bool active);
    MarqueeClock marqueeClock, valueMarqueeClock;
    std::array<MarqueeClock, 2> bottomMarqueeClocks;
    bool marqueeRepaintPending = false;
    bool numericControlEnabled = true;
    bool passiveRangeIndicator = false;
    bool textInputEnabled = true;
    int discreteChoiceCount = 0, discreteChoiceIndex = -1;
};

class BoxTextButton final : public juce::TextButton
{
public:
    BoxTextButton();
    juce::Rectangle<int> getDockNameBounds() const;
    void setSelectionHighlighted(bool shouldBeActive);
    bool hasActiveHighlight() const noexcept;
    void paintOutline(juce::Graphics&, juce::Rectangle<int> bounds) const;
    void setInteractionOutlineEnabled(bool shouldEnable) noexcept;
    void setFillColour(juce::Colour colour) noexcept;
    void setTextJustification(juce::Justification justification) noexcept;
    void flashConfirmation();
    void setDragTargetHighlighted(bool shouldShow) noexcept;
    void setMoveTargetAvailable(bool available);
    void setDragRequiresControl(bool required) noexcept { dragRequiresControl = required; }
    void setDragFromNameOnly(bool enabled) noexcept { dragFromNameOnly = enabled; }
    void setDragHandleBottomIndicator(int index) noexcept { dragHandleBottomIndicator = index; }
    bool hasQuickButton() const;
    bool hasQuickActions() const;
    bool isQuickActionButtonAt(juce::Point<int> p) const
    { return hasQuickActions() && getQuickActionBounds().contains(p); }
    enum class ClickOnRelease { none, withoutFlash, withFlash };
    void setClickOnRelease(ClickOnRelease mode) noexcept { clickOnRelease = mode; }
    void setBottomIndicator(int index, ValueBoxComponent::BottomIndicator indicator, juce::String label = {});
    juce::Rectangle<int> getBottomIndicatorBounds(int index) const;
    int bottomIndicatorAt(juce::Point<int> point) const;
    void refreshBottomIndicatorStates();
    void mirrorReadoutIndicators(BoxTextButton& source);
    // Optional independent push buttons in the second row of a readout tile.
    void setReadoutActionRow(juce::Component& row);
    void resized() override;
    juce::MouseCursor getMouseCursor() override;

    std::function<void()> onShiftClick;
    std::function<void(juce::ModifierKeys)> onModifiedClick;
    std::function<void()> onControlDragStarted;
    std::function<void(const juce::MouseEvent&, bool released)> onControlDrag;

    void paintButton(juce::Graphics& graphics, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void enablementChanged() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent&) override { repaint(); }
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

    bool hasBottomInternalControls() const noexcept { return std::any_of(bottomIndicatorVisible.begin(), bottomIndicatorVisible.end(), [](bool visible) { return visible; }); }
private:
    bool selectionHighlighted = false;
    bool interactionOutlineEnabled = true;
    juce::Colour fillColour = uiGreyDark;
    bool pointerDown = false;
    bool dragActive = false;
    juce::Justification textJustification = juce::Justification::centred;
    bool confirmationFlashActive = false;
    bool dragTargetHighlighted = false;
    bool moveTargetAvailable = false;
    MarqueeClock marqueeClock, actionMarqueeClock;
    std::array<MarqueeClock, 3> bottomMarqueeClocks;
    bool marqueeRepaintPending = false;
    bool controlDragActive = false;
    bool dragRequiresControl = true;
    bool dragFromNameOnly = false;
    bool captionPointerDown = false;
    bool quickActionsOpen = false, quickPointerDown = false;
    juce::Component::SafePointer<juce::Component> readoutActionRow;
    bool isQuickIndicator(int index) const;
    juce::Rectangle<int> getQuickActionBounds() const;
    bool renameClickPending = false;
    ClickOnRelease clickOnRelease = ClickOnRelease::withFlash;
    std::array<ValueBoxComponent::BottomIndicator, 3> bottomIndicators;
    std::array<int, 3> lastBottomIndicatorStates { -2, -2, -2 };
    std::array<juce::String, 3> bottomIndicatorLabels { "", "BP", "" };
    std::array<bool, 3> bottomIndicatorVisible {};
    ControlSelectionGesture selectionGesture;
    HostSlotGesture slotGesture;
    bool hasActionRow() const;
    bool selectsByName() const;
    juce::Rectangle<int> getActionBounds() const;
    void paintBottomIndicators(juce::Graphics&);
    void updateDockBadgeTooltip(juce::Point<int> position);
    int pressedBottomIndicator = -1;
    int dragHandleBottomIndicator = -1;
    juce::ModifierKeys clickModifiers;

};
