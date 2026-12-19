#pragma once

#include "ChoiceControl.h"
#include "Controls.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class DockSlotContent;

struct ControlSearchEntry
{
    enum class Action { none, scrollTop, about };
    juce::String name;
    juce::String location;
    juce::Component::SafePointer<juce::Component> target;
    Action action = Action::none;
};

class ControlSearchPanel final : public juce::Component
{
public:
    ControlSearchPanel();
    ~ControlSearchPanel() override;

    std::function<std::vector<ControlSearchEntry>(const juce::String&)> findMatches;
    std::function<void(ControlSearchEntry)> onChoose;

    // Scroll tile plus three result rows; the editor lays it over the header row.
    juce::Component& getResultsZone() noexcept { return resultsZone; }
    bool hasShownResults() const noexcept { return !resultsDismissed && !results.empty(); }
    std::function<void()> onDisplayChanged;
    void refreshMatches(bool preservePosition = false);
    void focusSearch();
    // The parent editor supplies VSCR's embedded action row.
    // A right-click in SEARCH temporarily substitutes CP/PT for the footer actions until closed.
    std::function<void(bool, bool, bool)> onClipboardActionsChanged;
    void setClipboardActionHost(juce::Component* host);
    void performClipboardAction(bool paste);
    void resized() override;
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
            repaint();
        }
    private:
        int rowAt(juce::Point<int>) const noexcept;
        ControlSearchPanel& owner;
        int hoveredRow = -1;
        int shownHoveredRow = -1;
        int pressedRow = -1;
        int hoverGeneration = 0;
    };

    SearchTextEditor input;
    SearchPopupMouseListener searchPopupMouseListener { *this };
    OutsideEditClickListener outsideEditClickListener { *this };
    juce::Component::SafePointer<juce::Component> mouseListenerRoot;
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
    int selectedRow = -1;
    bool resultsDismissed = false;
    class ResultsZone final : public juce::Component
    {
    public:
        explicit ResultsZone(ControlSearchPanel& ownerIn) : owner(ownerIn) {}
        void resized() override;
    private:
        juce::Rectangle<int> listFrame() const;
        ControlSearchPanel& owner;
    };
    LocalContinuousControl resultsScroll {"RESULTS"};
    ResultsZone resultsZone {*this};
    // The three result cells; the editor paints their frames' shadows.
    std::unique_ptr<DockSlotContent> resultCells;
    int rowHeight = 1;
    void syncResultsScroll();
    void updateQuery();
    void reopenResults();
    void exitSearch();
};
