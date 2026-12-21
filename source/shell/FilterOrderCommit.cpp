#include "Editor.h"
#include "FilterSection.h"
#include "../modules/eql/Processor.h"

void AvaAudioProcessorEditor::commitFilterDisplayOrderToProcessor()
{
    auto* eqlProcessor = getActiveEqlProcessor();
    const auto activeCount = getActiveFilterCount();

    if (eqlProcessor == nullptr || activeCount <= 1)
        return;

    if (static_cast<int>(filterDisplayOrder.size()) < activeCount)
        return;

    auto alreadyInOrder = true;
    std::vector<int> orderedFilterIndices;
    orderedFilterIndices.reserve(static_cast<size_t>(activeCount));

    for (int orderIndex = 0; orderIndex < activeCount; ++orderIndex)
    {
        const auto filterIndex = filterDisplayOrder[static_cast<size_t>(orderIndex)];
        orderedFilterIndices.push_back(filterIndex);

        if (filterIndex != orderIndex)
            alreadyInOrder = false;
    }

    if (alreadyInOrder || ! eqlProcessor->applyFilterOrder(orderedFilterIndices))
        return;

    filterDisplayOrder.clear();
    filterDisplayOrder.reserve(EqlModuleProcessor::maxFilterCount);

    for (int filterIndex = 0; filterIndex < EqlModuleProcessor::maxFilterCount; ++filterIndex)
        filterDisplayOrder.push_back(filterIndex);

    for (auto& sectionPtr : filterSections)
    {
        auto* section = sectionPtr.get();

        if (section == nullptr)
            continue;

        section->refreshTypeDependentControls();
    }

    storeEditorUiState();
    storeFilterDisplayOrderToValueTree();
    updateSectionStates();
    resized();
}
