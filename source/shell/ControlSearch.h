#pragma once

#include "Controls.h"

#include <cstdint>
#include <functional>
#include <vector>

struct ControlSearchEntry
{
    enum class Action { none, scrollTop, collapseAll, about };
    juce::String name;
    juce::String location;
    juce::Component::SafePointer<juce::Component> target;
    juce::String blockTitle; // Nonempty for a block-header result.
    Action action = Action::none;
};

class ControlSearchPanel final : public juce::Component
{
public:
    ControlSearchPanel();
    ~ControlSearchPanel() override;

    std::function<std::vector<ControlSearchEntry>(const juce::String&)> findMatches;
    std::function<void(ControlSearchEntry)> onChoose;

    int getDisplayedHeight() const noexcept;
    int getPreferredHeight() const noexcept;
    std::function<void()> onDisplayChanged;
    void refreshMatches(bool preservePosition = false);
    void focusSearch();
    // The parent editor supplies VSCR's embedded action row.
    // A right-click in SEARCH temporarily substitutes CP/PT for the help button until closed.
    std::function<void(bool, bool, bool)> onClipboardActionsChanged;
    void setClipboardActionHost(juce::Component* host);
    void performClipboardAction(bool paste);
    void setHelpText(const juce::String& text);
    void setHoverStatus(const juce::String& text);
    void setEmptyFieldLabel(const juce::String& text);
    void resized() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void visibilityChanged() override;

private:
    class SearchTextEditor final : public ReliefTextEditor
    {
    public:
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        explicit SearchTextEditor(ControlSearchPanel& ownerIn) : owner(ownerIn) {}
        bool keyPressed(const juce::KeyPress& key) override;
        void focusGained(FocusChangeType cause) override;
        void focusLost(FocusChangeType cause) override;
        void mouseDown(const juce::MouseEvent& event) override;
        void mouseUp(const juce::MouseEvent& event) override;
        void paintOverChildren(juce::Graphics& graphics) override;
    private:
        ControlSearchPanel& owner;
        bool selectOnMouseUp = false;
        bool helpMarqueePending = false;
        bool emptyLabelMarqueePending = false;
        MarqueeClock emptyLabelMarquee, statusMarquee;
        bool statusMarqueePending = false;
    };

    // TextEditor owns internal mouse targets; observe the whole SEARCH tree
    // so a secondary click is recognized even when its child received it.
    class SearchPopupMouseListener final : public juce::MouseListener
    {
    public:
        explicit SearchPopupMouseListener(ControlSearchPanel& ownerIn) : owner(ownerIn) {}
        void mouseDown(const juce::MouseEvent&) override;
    private:
        ControlSearchPanel& owner;
    };
    // Search is a live query, unlike numeric/name prompts. A click away
    // restores the text that was present when this editing session began.
    class OutsideEditClickListener final : public juce::MouseListener
    {
    public:
        explicit OutsideEditClickListener(ControlSearchPanel& ownerIn) : owner(ownerIn) {}
        void mouseDown(const juce::MouseEvent&) override;
    private:
        ControlSearchPanel& owner;
    };
    void beginSearchEdit();
    void requestClipboardActionsToggle();
    void toggleClipboardActions();
    void closeClipboardActions();
    void endSearchEdit();
    void handleOutsideEditClick(const juce::MouseEvent&);
    bool handleSearchKey(const juce::KeyPress& key);
    void chooseRow(int index);
    void selectRow(int index);
    class ResultCanvas final : public juce::Component
    {
    public:
        explicit ResultCanvas(ControlSearchPanel& ownerIn) : owner(ownerIn) {}
        void paint(juce::Graphics&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        juce::MouseCursor getMouseCursor() override;
        int getContentHeight() const noexcept;
        void resetHover()
        {
            hoveredRow = -1;
            shownHoveredRow = -1;
            pressedRow = -1;
            ++hoverGeneration;
            marqueeClocks.clear();
            repaint();
        }
    private:
        int rowAt(juce::Point<int>) const noexcept;
        ControlSearchPanel& owner;
        int hoveredRow = -1;
        int shownHoveredRow = -1;
        int pressedRow = -1;
        int hoverGeneration = 0;
        bool marqueePending = false;
        std::vector<MarqueeClock> marqueeClocks;
    };

    SearchTextEditor input;
    SearchPopupMouseListener searchPopupMouseListener { *this };
    OutsideEditClickListener outsideEditClickListener { *this };
    juce::Component::SafePointer<juce::Component> mouseListenerRoot;
    juce::String searchTextBeforeEdit;
    juce::Component::SafePointer<juce::Component> clipboardActionHost;
    juce::Range<int> clipboardSelection;
    bool clipboardActionsOpen = false;
    bool clipboardTogglePending = false;
    uint64_t searchEditGeneration = 0;
    class SearchResultsViewport final : public UiScrollViewport
    {
    public:
        SearchResultsViewport() { setScrollBarsShown(false, false, true, false); }

        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            useMouseWheelMoveIfNeeded(event, wheel);
        }
    };

    SearchResultsViewport listViewport;
    ResultCanvas resultsCanvas;
    std::vector<ControlSearchEntry> results;
    juce::String helpText, hoverStatus;
    juce::String emptyFieldLabel;
    double helpStartedAtMs = 0.0;
    juce::Point<int> resultsScrollBeforeHelp;
    int selectedRow = -1;
    bool resultsDismissed = false;
    juce::Rectangle<int> frame;
    void updateQuery();
    void reopenResults();
};
