#include "Editor.h"
#include "FilterSection.h"
#include "FilterOrderState.h"
#include "../modules/eql/FilterSupport.h"
#include "../modules/eql/Processor.h"
#include "../modules/eql/RangeBank.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <array>

namespace
{
// Clipboard payload contains values, not filter indices or pointers. The system
// clipboard allows transfers between different AVA instances and plugin windows.
using FilterParameterId = juce::String (*)(int);
constexpr std::array<FilterParameterId, 7> filterParameterIds {
    &EqlModuleProcessor::getFilterTypeParamId,
    &EqlModuleProcessor::getFilterPhaseParamId,
    &EqlModuleProcessor::getFilterFrequencyParamId,
    &EqlModuleProcessor::getFilterBandwidthParamId,
    &EqlModuleProcessor::getFilterOrderParamId,
    &EqlModuleProcessor::getFilterGainParamId,
    &EqlModuleProcessor::getFilterBypassParamId
};
constexpr auto eqlAllFiltersClipboardHeader = "AVA-EQL-FILTERS-V1\n";

bool isClipboardNumber(const juce::var& value)
{
    return value.isInt() || value.isInt64() || value.isDouble();
}
}

void AvaAudioProcessorEditor::copyAllEqlFilters()
{
    auto* processor = audioProcessor.getEqlModuleProcessor();
    if (processor == nullptr) return;
    const auto count = processor->getActiveFilterCount();
    if (count <= 0 || count > EqlModuleProcessor::maxFilterCount) return;
    const auto order = shell_filter_order_state::encode(filterDisplayOrder, count);
    if (order.isEmpty()) return;

    auto& state = processor->getValueTreeState();
    juce::Array<juce::var> filters;
    for (int filter = 0; filter < count; ++filter)
    {
        juce::Array<juce::var> values;
        for (auto id : filterParameterIds)
        {
            auto* parameter = state.getParameter(id(filter));
            if (parameter == nullptr) return;
            values.add(double(parameter->convertFrom0to1(parameter->getValue())));
        }
        filters.add(juce::var(values));
    }
    juce::Array<juce::var> payload;
    payload.add(count);
    payload.add(juce::var(filters));
    payload.add(order);
    juce::SystemClipboard::copyTextToClipboard(juce::String(eqlAllFiltersClipboardHeader)
        + juce::JSON::toString(juce::var(payload), true));
    clearKeyboardFocus(*this);
}

void AvaAudioProcessorEditor::pasteAllEqlFilters()
{
    auto* processor = audioProcessor.getEqlModuleProcessor();
    if (processor == nullptr) return;
    const auto contents = juce::SystemClipboard::getTextFromClipboard();
    if (!contents.startsWith(eqlAllFiltersClipboardHeader)) return;
    const auto parsed = juce::JSON::parse(contents.substring(juce::String(eqlAllFiltersClipboardHeader).length()));
    const auto* root = parsed.getArray();
    if (root == nullptr || root->size() != 3 || !root->getReference(0).isInt()) return;
    const auto count = int(root->getReference(0));
    if (count < 1 || count > EqlModuleProcessor::maxFilterCount) return;
    const auto* filters = root->getReference(1).getArray();
    if (filters == nullptr || filters->size() != count || !root->getReference(2).isString()) return;
    const auto order = shell_filter_order_state::decode(root->getReference(2).toString(),
        count, EqlModuleProcessor::maxFilterCount);
    if (!order) return;

    // Validate every destination parameter/value *before* replacing the filter
    // collection. A wrong clipboard format must never remove existing filters.
    auto& state = processor->getValueTreeState();
    std::vector<std::array<float, filterParameterIds.size()>> normalised(static_cast<size_t>(count));
    for (int filter = 0; filter < count; ++filter)
    {
        const auto* values = filters->getReference(filter).getArray();
        if (values == nullptr || values->size() != int(filterParameterIds.size())) return;
        for (size_t i = 0; i < filterParameterIds.size(); ++i)
        {
            const auto& value = values->getReference(int(i));
            if (!isClipboardNumber(value)) return;
            const auto real = double(value);
            if (!std::isfinite(real)) return;
            auto* parameter = state.getParameter(filterParameterIds[i](filter));
            if (parameter == nullptr) return;
            const auto scaled = parameter->convertTo0to1(float(real));
            if (!std::isfinite(scaled)) return;
            normalised[size_t(filter)][i] = juce::jlimit(0.0f, 1.0f, scaled);
        }
    }

    const juce::ScopedValueSetter<bool> guard(suppressFilterSectionValueChangeHandlers, true);
    while (processor->getActiveFilterCount() > count)
        if (!processor->removeFilter(processor->getActiveFilterCount() - 1)) return;
    while (processor->getActiveFilterCount() < count)
        if (!processor->addFilter()) return;
    for (int filter = 0; filter < count; ++filter)
        for (size_t i = 0; i < filterParameterIds.size(); ++i)
            if (auto* parameter = state.getParameter(filterParameterIds[i](filter)))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(normalised[size_t(filter)][i]);
                parameter->endChangeGesture();
            }

    filterDisplayOrder = *order; // Includes the unused slots after the active range.
    for (auto& section : filterSections)
        if (section != nullptr) section->refreshTypeDependentControls(false);
    enforceSingleExpandedFilterSection((*order)[0]);
    storeEditorUiState();
    storeFilterDisplayOrderToValueTree();
    updateSectionStates();
    resized();
    scheduleHistorySnapshot();
    audioProcessor.notifyHostOfStateChange();
    clearKeyboardFocus(*this);
}

void AvaAudioProcessorEditor::setupEqlControls(juce::AudioProcessorValueTreeState& initialEqlState)
{
    boundEqlState = &initialEqlState;

    for (int filterIndex = 0; filterIndex < EqlModuleProcessor::maxFilterCount; ++filterIndex)
    {
        auto section = std::make_unique<FilterSection>(initialEqlState, filterIndex);
        section->frequencyControl->onResetRequested = [this, filterIndex]
        {
            auto* filterSection = filterSections[static_cast<size_t>(filterIndex)].get();

            if (filterSection == nullptr)
                return;

            filterSection->frequencyControl->setValue(defaultFilterFrequencyHz, true);
        };
        section->bandwidthControl->onResetRequested = [this, filterIndex]
        {
            auto* filterSection = filterSections[static_cast<size_t>(filterIndex)].get();

            if (filterSection == nullptr)
                return;

            filterSection->bandwidthControl->setValue(defaultFilterBandwidthOctaves, true);
        };
        section->orderControl->onResetRequested = [this, filterIndex]
        {
            auto* filterSection = filterSections[static_cast<size_t>(filterIndex)].get();

            if (filterSection == nullptr)
                return;

            filterSection->orderControl->setSelectedChoiceIndex(
                EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(defaultFilterSlopeDbPerOct),
                true);
        };
        section->gainControl->onResetRequested = [this, filterIndex]
        {
            auto* filterSection = filterSections[static_cast<size_t>(filterIndex)].get();

            if (filterSection == nullptr)
                return;

            filterSection->gainControl->setValue(0.0, true);
        };
        section->typeControl->onValueChanged = [this, filterIndex]
        {
            if (suppressFilterSectionValueChangeHandlers)
                return;

            auto* filterSection = filterSections[static_cast<size_t>(filterIndex)].get();

            if (filterSection == nullptr)
                return;

            filterSection->refreshTypeDependentControls();
            updateSectionStates();
            resized();
        };
        const auto updateStateOnValueChange = [this]
        {
            if (! suppressFilterSectionValueChangeHandlers)
                updateSectionStates();
        };
        section->frequencyControl->onValueChanged = updateStateOnValueChange;
        section->phaseIndicator->onValueChanged = updateStateOnValueChange;
        section->bandwidthControl->onValueChanged = updateStateOnValueChange;
        section->orderControl->onValueChanged = [this, filterIndex]
        {
            if (suppressFilterSectionValueChangeHandlers)
                return;

            normalizeOrderForType(filterIndex);

            updateSectionStates();
        };
        section->gainControl->onValueChanged = updateStateOnValueChange;
        section->header->onTrigger = [this, filterIndex]
        {
            auto* filter = filterSections[size_t(filterIndex)].get();
            if (filter == nullptr) return;
            enforceSingleExpandedFilterSection(filterIndex);
            storeEditorUiState();
            selectFilterSection(filterIndex);
        };
        const auto moveFilter = [this, filterIndex](int delta)
        {
            const auto position = getFilterOrderPositionForIndex(filterIndex);
            if (position < 0) return;
            filterCells = shell_filter_order_state::fitCells(filterCells, getActiveFilterCount());
            moveFilterToCell(filterIndex, filterCells[size_t(position)] + delta);
        };
        section->header->setBottomActions({{"TOL", [moveFilter] { moveFilter(-1); }},
                                           {"TOR", [moveFilter] { moveFilter(1); }}});
        section->deleteButton->onClick = [this, filterIndex]
        {
            enforceSingleExpandedFilterSection(filterIndex);
            if (!deleteFilterButton || !deleteFilterButton->onTrigger) return;
            deleteFilterButton->onTrigger();
            for (auto& other : filterSections)
                if (other != nullptr && other->expanded)
                {
                    showControlMenu(static_cast<ParameterField&>(*other->header));
                    break;
                }
        };
        section->header->setDragAction([this, filterIndex](const juce::MouseEvent& event, bool released)
        {
            handleFilterDrag(filterIndex, event.getScreenPosition().toFloat(), released);
        }, [this] { cancelFilterDrag(); });
        for (auto* control : std::array<juce::Component*, 5> { section->typeControl.get(),
                section->orderControl.get(), section->frequencyControl.get(),
                section->bandwidthControl.get(), section->gainControl.get() })
            control->getProperties().set("foregroundOccluder", true);
        eqlContent.addChildComponent(section->body);
        filterContent.addAndMakeVisible(*section->header);
        section->body.addAndMakeVisible(*section->typeControl);
        section->body.addAndMakeVisible(*section->orderControl);
        section->body.addAndMakeVisible(*section->frequencyControl);
        section->body.addAndMakeVisible(*section->bandwidthControl);
        section->body.addAndMakeVisible(*section->gainControl);
        filterSections[static_cast<size_t>(filterIndex)] = std::move(section);

        normalizeOrderForType(filterIndex);
    }

    sortFiltersButton = std::make_unique<BoxTextButton>();
    sortFiltersButton->setButtonText("SORT");
    sortFiltersButton->setComponentID("eql-sort-filters");
    sortFiltersButton->getProperties().set("controlHelp", "Sorts the filters by frequency");
    sortFiltersButton->getProperties().set("foregroundOccluder", true);
    sortFiltersButton->onClick = [this] { sortFilterSections(); clearKeyboardFocus(*this); };

    addFilterButton = std::make_unique<PushControl>("ADD");
    addFilterButton->setComponentID("eql-filter-add");
    addFilterButton->getProperties().set("foregroundOccluder", true);
    addFilterButton->setBypassIndicatorVisible(false);
    addFilterButton->onTrigger = [this]
    {
        const juce::ScopedValueSetter<bool> suppressHandlers(suppressFilterSectionValueChangeHandlers, true);
        auto* eqlProcessor = audioProcessor.getEqlModuleProcessor();

        if (eqlProcessor != nullptr && eqlProcessor->addFilter())
        {
            const auto newFilterIndex = getActiveFilterCount() - 1;
            filterDisplayOrder[static_cast<size_t>(newFilterIndex)] = newFilterIndex;
            filterCells = shell_filter_order_state::fitCells(filterCells, newFilterIndex);
            shell_filter_order_state::placeNewFilter(filterDisplayOrder, filterCells,
                                                     newFilterIndex + 1, eqlAddCell);
            resetFilterSectionUiState(getActiveFilterCount() - 1);
            enforceSingleExpandedFilterSection(newFilterIndex);
            storeEditorUiState();
            storeFilterDisplayOrderToValueTree();
            selectFilterSection(newFilterIndex);
        }

        clearKeyboardFocus(*this);
    };
    // Kept as an action delegate; the visible ADD action lives in FILTERS SCROLL.
    filterContent.addChildComponent(*addFilterButton);
    deleteFilterButton = std::make_unique<PushControl>("DELETE");
    deleteFilterButton->setComponentID("eql-filter-delete");
    deleteFilterButton->setBypassIndicatorVisible(false);
    deleteFilterButton->onTrigger = [this]
    {
        auto* processor = audioProcessor.getEqlModuleProcessor();
        if (processor == nullptr) return;
        auto selectedIndex = -1;
        for (int index = 0; index < getActiveFilterCount(); ++index)
            if (filterSections[size_t(index)] != nullptr && filterSections[size_t(index)]->expanded)
                selectedIndex = index;
        if (selectedIndex < 0) return;
        dismissTextPrompt();
        const auto orderPosition = getFilterOrderPositionForIndex(selectedIndex);
        const juce::ScopedValueSetter<bool> suppressHandlers(suppressFilterSectionValueChangeHandlers, true);
        filterCells = shell_filter_order_state::fitCells(filterCells, getActiveFilterCount());
        const auto mapping = processor->removeFilter(selectedIndex);
        if (!mapping) return;
        // The other filters keep their cells.
        if (juce::isPositiveAndBelow(orderPosition, int(filterCells.size())))
            filterCells.erase(filterCells.begin() + orderPosition);

        filterDisplayOrder.erase(std::remove_if(filterDisplayOrder.begin(), filterDisplayOrder.end(),
            [&] (int index) { return (*mapping)[size_t(index)] < 0; }), filterDisplayOrder.end());
        for (auto& index : filterDisplayOrder)
            index = (*mapping)[size_t(index)];
        filterDisplayOrder.push_back(EqlModuleProcessor::maxFilterCount - 1);
        for (auto& section : filterSections)
            if (section != nullptr) section->refreshTypeDependentControls();
        const auto nextIndex = getFilterIndexForOrderPosition(juce::jmin(orderPosition, getActiveFilterCount() - 1));
        enforceSingleExpandedFilterSection(nextIndex);
        storeEditorUiState();
        storeFilterDisplayOrderToValueTree();
        updateSectionStates();
        resized();
        if (nextIndex >= 0) selectFilterSection(nextIndex);
        scheduleHistorySnapshot();
        clearKeyboardFocus(*this);
    };
    eqlContent.addChildComponent(*deleteFilterButton);
}
