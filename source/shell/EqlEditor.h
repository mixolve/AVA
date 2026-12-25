#pragma once

#include "AddCell.h"
#include "ModuleActions.h"
#include "Editor.h"
#include "FilterSection.h"

// The page of one EQL: the band's own one or an added one. It edits the
// processor it is bound to and is rebound when the band or the state changes.
class AvaAudioProcessorEditor::EqlEditor final : public BackgroundClickComponent
{
public:
    EqlEditor(AvaAudioProcessorEditor& owner, int uid);
    ~EqlEditor() override;

    void bind(EqlModuleProcessor& processor, size_t band);
    // The processor is about to be replaced or deleted.
    void detach();

    void refresh();
    void updateLayout(int width);
    LocalContinuousControl* configureScrollTile(const juce::String& caption, ModuleActions actions);
    void cancelDrag();

    // The places of the filters and the selected filter are saved with the project.
    bool isOrderProperty(const juce::Identifier& property) const;
    void restoreOrder();
    void restoreSelection();
    void storeSelection();

private:
    std::unique_ptr<FilterSection> makeSection(int index);
    int getFilterCount() const noexcept;
    int getPosition(int index) const noexcept;
    juce::String getOrderKey() const;
    juce::String getSelectionKey() const;
    void storeOrder();
    void constrainSelection();

    void selectFilter(int index);
    void addFilter(int cell);
    void deleteFilter(int index);
    void moveFilterToCell(int index, int cell);
    void moveFilterByStep(int index, int delta);
    void sortFilters();
    void copyAllFilters();
    void pasteAllFilters();
    void normalizeOrderForType(int index);
    void dragFilter(int index, juce::Point<float> screen, bool released);
    int cellAt(juce::Point<float> screen) const;
    void showSelectedFilter();
    void applyChange();

    AvaAudioProcessorEditor& owner;
    const int uid;
    EqlModuleProcessor* processor = nullptr;
    size_t band = 0;
    int selected = -1;
    int dragSource = -1;
    bool updating = false;
    std::vector<int> order;
    std::vector<int> cells; // the cell of every filter, in that order
    std::array<std::unique_ptr<FilterSection>, EqlModuleProcessor::maxFilterCount> sections;
    BoxTextButton sortButton;
    std::vector<std::unique_ptr<AddCell>> emptyCells;
    std::vector<juce::Component*> field; // what stands in every cell of FILTERS
    HeaderControlRow row {*this};
};
