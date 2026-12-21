#pragma once

#include "ModuleActions.h"
#include "Editor.h"
#include "FilterSection.h"

// Complete, parameter-bound EQL editor belonging to ONE copied module.
// No filter controls or fold state are shared with the original or other copies.
class AvaAudioProcessorEditor::EqlCopyEditor final : public ControlBlockComponent
{
public:
    EqlCopyEditor(AvaAudioProcessorEditor& owner, EqlModuleProcessor& processor,
                  int uid, int band);
    ~EqlCopyEditor() override;

    void updateLayout(int width);
    void revealTarget(const juce::Component* target);
    void configureScrollTile(const juce::String& caption, ModuleActions actions);
    EqlModuleProcessor* getProcessorIdentity() const noexcept { return &processor; }
    int getBand() const noexcept { return band; }

private:
    void initializeControls();
    void refreshFilterControls();
    void selectFilter(int filterIndex);
    void addFilter();
    void deleteFilter();
    void sortFilters();
    void copyFilter();
    void pasteFilter();
    void copyAllFilters();
    void pasteAllFilters();
    void rememberOrder();
    void restoreOrder();
    void notifyChange();

    AvaAudioProcessorEditor& owner;
    EqlModuleProcessor& processor;
    const int uid;
    const int band;
    int currentFilter = 0;
    int lastActiveCount = -1;
    bool updating = false;
    std::vector<int> displayOrder;
    std::array<std::unique_ptr<FilterSection>, EqlModuleProcessor::maxFilterCount> filters;
    EqlScrollRows scrollRows;
};
