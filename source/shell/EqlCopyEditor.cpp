#include "EqlCopyEditor.h"
#include "FilterOrderState.h"
#include "Metrics.h"
#include "../modules/eql/FilterSupport.h"
#include <algorithm>
#include <cmath>

namespace
{
using ParameterId = juce::String (*)(int);
constexpr std::array<ParameterId, 7> filterParameterIds {
    &EqlModuleProcessor::getFilterTypeParamId,
    &EqlModuleProcessor::getFilterPhaseParamId,
    &EqlModuleProcessor::getFilterFrequencyParamId,
    &EqlModuleProcessor::getFilterBandwidthParamId,
    &EqlModuleProcessor::getFilterOrderParamId,
    &EqlModuleProcessor::getFilterGainParamId,
    &EqlModuleProcessor::getFilterBypassParamId
};
constexpr auto allFiltersClipboard = "AVA-EQL-FILTERS-V1\n";

}

AvaAudioProcessorEditor::EqlCopyEditor::EqlCopyEditor(
    AvaAudioProcessorEditor& ownerIn, EqlModuleProcessor& processorIn,
    int uidIn, int bandIn)
    : owner(ownerIn), processor(processorIn), uid(uidIn), band(bandIn)
{
    getProperties().set("moduleCopyUid", uid);
    getProperties().set("moduleCopyBand", band);
    displayOrder = shell_filter_order_state::makeIdentity(EqlModuleProcessor::maxFilterCount);
    restoreOrder();
    initializeControls();
    for (size_t index = 0; index < scrollRows.size(); ++index)
    {
        scrollRows[index] = std::make_unique<HeaderControlRow>(*this);
        scrollRows[index]->attach("eql-copy-" + juce::String(uid)
            + "-row-" + juce::String(index == 0 ? 1 : 3), true, index == 0);
        scrollRows[index]->setScrollLabel(eqlScrollLabels[index]);
    }
    sortButton = std::make_unique<BoxTextButton>();
    sortButton->setButtonText("SORT");
    sortButton->setComponentID("eql-sort-all-filters");
    sortButton->getProperties().set("controlHelp", "Sorts the filters by frequency");
    sortButton->onClick = [this] { sortFilters(); };
}

AvaAudioProcessorEditor::EqlCopyEditor::~EqlCopyEditor() = default;

void AvaAudioProcessorEditor::EqlCopyEditor::initializeControls()
{
    auto& state = processor.getValueTreeState();
    for (int i = 0; i < EqlModuleProcessor::maxFilterCount; ++i)
    {
        auto section = std::make_unique<FilterSection>(state, i);
        section->header->onTrigger = [this, i] { selectFilter(i); };
        const auto moveFilter = [this, i](int delta)
        {
            const auto count = processor.getActiveFilterCount();
            const auto found = std::find(displayOrder.begin(), displayOrder.begin() + count, i);
            if (found == displayOrder.begin() + count) return;
            const auto position = size_t(found - displayOrder.begin());
            cells = shell_filter_order_state::fitCells(cells, count);
            moveFilterToCell(i, cells[position] + delta);
        };
        section->header->setBottomActions({{"TOL", [moveFilter] { moveFilter(-1); }},
                                           {"TOR", [moveFilter] { moveFilter(1); }}});
        section->deleteButton->onClick = [this, i] {
            currentFilter = i;
            deleteFilter();
            if (auto* next = filters[size_t(currentFilter)].get())
                owner.showControlMenu(static_cast<ParameterField&>(*next->header));
        };
        section->header->setDragAction(
            [this, i](const juce::MouseEvent& event, bool released)
            {
                auto& rowViewport = owner.filterViewport;
                const auto screen = event.getScreenPosition().toFloat();
                const auto rowPoint = rowViewport.getLocalPoint(nullptr, screen);
                const bool inRow = rowViewport.getLocalBounds().toFloat().contains(rowPoint);
                if (!released && inRow)
                    rowViewport.autoScroll(juce::roundToInt(rowPoint.x), juce::roundToInt(rowPoint.y),
                        2 * getUiGap(*this), getUiGap(*this));
                for (int j = 0; j < processor.getActiveFilterCount(); ++j)
                    if (filters[size_t(j)] != nullptr)
                        filters[size_t(j)]->header->setDragTargetHighlighted(!released && inRow && j != i
                            && filters[size_t(j)]->header->isShowing()
                            && filters[size_t(j)]->header->getScreenBounds().toFloat().contains(screen));
                if (released && inRow)
                    if (const auto cell = emptyCells.cellAt(screen); cell >= 0)
                        moveFilterToCell(i, cell);
            }, [this] {
                for (auto& filter : filters)
                    if (filter != nullptr) filter->header->setDragTargetHighlighted(false);
            });
        section->typeControl->onValueChanged = [this, i] {
            if (updating) return;
            filters[size_t(i)]->refreshTypeDependentControls();
            notifyChange();
        };
        section->orderControl->onValueChanged = [this, i] {
            if (updating) return;
            if (filters[size_t(i)]->getFilterType() == EqlModuleProcessor::FilterType::bell
                && filters[size_t(i)]->orderControl->getSelectedChoiceIndex() == 0)
            {
                const juce::ScopedValueSetter<bool> guard(updating, true);
                filters[size_t(i)]->orderControl->setSelectedChoiceIndex(
                    EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(EqlModuleProcessor::fixedSlopeDbPerOct), true);
            }
            notifyChange();
        };
        for (auto* control : std::array<ParameterControl*, 3> {
                section->frequencyControl.get(), section->bandwidthControl.get(), section->gainControl.get()})
            control->onValueChanged = [this] { if (!updating) owner.scheduleHistorySnapshot(); };
        section->frequencyControl->onResetRequested = [this, i] {
            filters[size_t(i)]->frequencyControl->setValue(defaultFilterFrequencyHz, true);
        };
        section->bandwidthControl->onResetRequested = [this, i] {
            filters[size_t(i)]->bandwidthControl->setValue(defaultFilterBandwidthOctaves, true);
        };
        section->gainControl->onResetRequested = [this, i] {
            filters[size_t(i)]->gainControl->setValue(0.0, true);
        };
        section->orderControl->onResetRequested = [this, i] {
            filters[size_t(i)]->orderControl->setSelectedChoiceIndex(
                EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(defaultFilterSlopeDbPerOct), true);
        };
        addAndMakeVisible(*section->header);
        for (auto* control : std::array<juce::Component*, 5> {
                 section->typeControl.get(), section->orderControl.get(), section->frequencyControl.get(),
                 section->bandwidthControl.get(), section->gainControl.get()})
        {
            control->getProperties().set("foregroundOccluder", true);
            addAndMakeVisible(*control);
        }
        filters[size_t(i)] = std::move(section);
    }
    lastActiveCount = processor.getActiveFilterCount();
    currentFilter = juce::jlimit(0, juce::jmax(0, lastActiveCount - 1), currentFilter);
}

void AvaAudioProcessorEditor::EqlCopyEditor::notifyChange()
{
    owner.scheduleHistorySnapshot();
    owner.audioProcessor.notifyHostOfStateChange();
    owner.resized();
}

void AvaAudioProcessorEditor::EqlCopyEditor::refreshFilterControls()
{
    const juce::ScopedValueSetter<bool> guard(updating, true);
    const int count = processor.getActiveFilterCount();
    for (int i = 0; i < EqlModuleProcessor::maxFilterCount; ++i)
    {
        auto* f = filters[size_t(i)].get();
        if (f == nullptr) continue;
        const auto type = f->getFilterType();
        f->refreshTypeDependentControls(false);
        f->updatePhaseForType(false);
        const auto availability = getFilterControlAvailability(type, f->orderControl->getSelectedChoiceIndex());
        f->orderControl->setInteractionEnabled(availability.order);
        if (availability.order) f->orderControl->clearOverrideText();
        else f->orderControl->setOverrideText("OFF");
        f->updateFrequencyRangeForType();
        f->frequencyControl->setInteractionEnabled(availability.frequency);
        if (availability.frequency) f->frequencyControl->clearOverrideText();
        else f->frequencyControl->setOverrideText("OFF");
        f->bandwidthControl->setInteractionEnabled(availability.bandwidth);
        if (availability.bandwidth) f->bandwidthControl->clearOverrideText();
        else f->bandwidthControl->setOverrideText("OFF");
        f->gainControl->setInteractionEnabled(availability.gain);
        if (availability.gain) f->gainControl->clearOverrideText();
        else f->gainControl->setOverrideText("OFF");
        f->setGainDisplaysDegrees(f->isPhaseEnabled() && availability.gain);
    }
    sortButton->setEnabled(count > 1);
    if (lastActiveCount != count)
    {
        lastActiveCount = count;
        if (currentFilter >= count) currentFilter = juce::jmax(0, count - 1);
        if (!shell_filter_order_state::decode(shell_filter_order_state::encode(displayOrder, count),
                                               count, EqlModuleProcessor::maxFilterCount))
            displayOrder = shell_filter_order_state::makeIdentity(EqlModuleProcessor::maxFilterCount);
    }
}

void AvaAudioProcessorEditor::EqlCopyEditor::updateLayout(int width)
{
    refreshFilterControls();
    std::vector<juce::Component*> controls, headers;
    if (auto* selected = filters[size_t(currentFilter)].get())
        controls = {selected->typeControl.get(), selected->orderControl.get(), selected->frequencyControl.get(),
            selected->bandwidthControl.get(), selected->gainControl.get()};

    const int count = processor.getActiveFilterCount();
    cells = shell_filter_order_state::fitCells(cells, count);
    for (int position = 0; position < count; ++position)
    {
        const int i = displayOrder[size_t(position)];
        auto* f = filters[size_t(i)].get();
        if (!f) continue;
        f->header->setTitleText(processor.getFilterHeaderText(i, position));
        const bool selected = i == currentFilter;
        f->setSelected(selected);
        f->deleteButton->setEnabled(count > 1);
        f->header->setBottomActionEnabled("TOL", cells[size_t(position)] > 0);
        f->header->setBottomActionEnabled("TOR", cells[size_t(position)] + 1 < shell_filter_order_state::cellCount);
        for (auto* control : std::array<juce::Component*, 5> {
                f->typeControl.get(), f->orderControl.get(), f->frequencyControl.get(),
                f->bandwidthControl.get(), f->gainControl.get()})
            control->setVisible(selected);
        headers.push_back(f->header.get());
    }
    for (int i = count; i < EqlModuleProcessor::maxFilterCount; ++i)
    {
        auto* f = filters[size_t(i)].get();
        if (!f) continue;
        f->header->setVisible(false);
        for (auto* control : std::array<juce::Component*, 5> {
                f->typeControl.get(), f->orderControl.get(), f->frequencyControl.get(),
                f->bandwidthControl.get(), f->gainControl.get()})
            control->setVisible(false);
    }
    const juce::Rectangle<int> grid {0, 0, width, getSquareControlSize(*this)};
    emptyCells.available = EqlModuleProcessor::maxFilterCount - count;
    emptyCells.add = [this](int cell) { addFilter(cell); };
    setSize(width, layoutEqlControlRows(scrollRows, controls, headers, cells, *sortButton, grid,
                                        emptyCells));
}

void AvaAudioProcessorEditor::EqlCopyEditor::revealTarget(const juce::Component*)
{
}

LocalContinuousControl* AvaAudioProcessorEditor::EqlCopyEditor::configureScrollTile(const juce::String& caption,
    ModuleActions actions)
{
    scrollRows.front()->setScrollLabel(caption);
    actions.copy = [this] { copyAllFilters(); };
    actions.paste = [this] { pasteAllFilters(); };
    scrollRows.front()->setModuleActions(actions, "ALL\nCOPY", "ALL\nPASTE");
    return scrollRows.front()->getScrollControl();
}

void AvaAudioProcessorEditor::EqlCopyEditor::selectFilter(int filterIndex)
{
    if (!juce::isPositiveAndBelow(filterIndex, processor.getActiveFilterCount())) return;
    currentFilter = filterIndex;
    owner.resized();
}

void AvaAudioProcessorEditor::EqlCopyEditor::addFilter(int cell)
{
    cells = shell_filter_order_state::fitCells(cells, processor.getActiveFilterCount());
    if (!processor.addFilter()) return;
    const int count = processor.getActiveFilterCount();
    currentFilter = count - 1;
    displayOrder[size_t(count - 1)] = currentFilter;
    shell_filter_order_state::placeNewFilter(displayOrder, cells, count, cell);
    rememberOrder();
    notifyChange();
}

void AvaAudioProcessorEditor::EqlCopyEditor::moveFilterToCell(int filterIndex, int cell)
{
    const auto count = processor.getActiveFilterCount();
    const auto found = std::find(displayOrder.begin(), displayOrder.begin() + count, filterIndex);
    if (cell < 0 || found == displayOrder.begin() + count) return;
    cells = shell_filter_order_state::fitCells(cells, count);
    shell_filter_order_state::moveToCell(displayOrder, cells, int(found - displayOrder.begin()), cell);
    rememberOrder();
    notifyChange();
}

void AvaAudioProcessorEditor::EqlCopyEditor::deleteFilter()
{
    const auto count = processor.getActiveFilterCount();
    if (count <= 1) return;
    const auto found = std::find(displayOrder.begin(), displayOrder.begin() + count, currentFilter);
    const int position = found == displayOrder.begin() + count ? 0 : int(found - displayOrder.begin());
    cells = shell_filter_order_state::fitCells(cells, count);
    const auto mapping = processor.removeFilter(currentFilter);
    if (!mapping) return;
    // The other filters keep their cells.
    cells.erase(cells.begin() + position);
    displayOrder.erase(std::remove_if(displayOrder.begin(), displayOrder.end(),
        [&](int index) { return (*mapping)[size_t(index)] < 0; }), displayOrder.end());
    for (auto& index : displayOrder) index = (*mapping)[size_t(index)];
    displayOrder.push_back(EqlModuleProcessor::maxFilterCount - 1);
    for (auto& section : filters)
        if (section != nullptr) section->refreshTypeDependentControls();
    currentFilter = displayOrder[size_t(juce::jmin(position, processor.getActiveFilterCount() - 1))];
    rememberOrder();
    notifyChange();
}

void AvaAudioProcessorEditor::EqlCopyEditor::sortFilters()
{
    const int count = processor.getActiveFilterCount();
    std::vector<int> indices;
    for (int i = 0; i < count; ++i) indices.push_back(i);
    std::stable_sort(indices.begin(), indices.end(), [this](int a, int b) {
        auto* left = filters[size_t(a)].get();
        auto* right = filters[size_t(b)].get();
        const bool lPhase = left->isPhaseEnabled();
        const bool rPhase = right->isPhaseEnabled();
        if (lPhase != rPhase) return !lPhase;
        const double lf = left->getFilterType() == EqlModuleProcessor::FilterType::volume ? 0.0 : left->getFrequency();
        const double rf = right->getFilterType() == EqlModuleProcessor::FilterType::volume ? 0.0 : right->getFrequency();
        return lf < rf;
    });
    std::copy(indices.begin(), indices.end(), displayOrder.begin());
    rememberOrder();
    owner.resized();
}

void AvaAudioProcessorEditor::EqlCopyEditor::rememberOrder()
{
    const auto count = processor.getActiveFilterCount();
    const auto key = "ava.editor.ui.eql.copy.order.band-" + juce::String(band + 1) + ".uid-" + juce::String(uid);
    cells = shell_filter_order_state::fitCells(cells, count);
    owner.valueTreeState.state.setProperty(juce::Identifier(key + ".cells"),
                                           shell_filter_order_state::encodeCells(cells), nullptr);
    const auto encoded = shell_filter_order_state::encode(displayOrder, count);
    if (encoded.isNotEmpty())
        owner.valueTreeState.state.setProperty(juce::Identifier(key), encoded, nullptr);
}

void AvaAudioProcessorEditor::EqlCopyEditor::restoreOrder()
{
    const auto count = processor.getActiveFilterCount();
    const auto key = "ava.editor.ui.eql.copy.order.band-" + juce::String(band + 1) + ".uid-" + juce::String(uid);
    cells = shell_filter_order_state::fitCells(shell_filter_order_state::decodeCells(
        owner.valueTreeState.state.getProperty(juce::Identifier(key + ".cells")).toString()), count);
    const auto encoded = owner.valueTreeState.state.getProperty(juce::Identifier(key)).toString();
    if (const auto decoded = shell_filter_order_state::decode(encoded, count, EqlModuleProcessor::maxFilterCount))
        displayOrder = *decoded;
}

void AvaAudioProcessorEditor::EqlCopyEditor::copyAllFilters()
{
    const int count = processor.getActiveFilterCount();
    if (count < 1) return;
    const auto order = shell_filter_order_state::encode(displayOrder, count);
    if (order.isEmpty()) return;
    juce::Array<juce::var> rows;
    auto& state = processor.getValueTreeState();
    for (int f = 0; f < count; ++f)
    {
        juce::Array<juce::var> values;
        for (auto id : filterParameterIds)
        {
            auto* parameter = state.getParameter(id(f));
            if (!parameter) return;
            values.add(double(parameter->convertFrom0to1(parameter->getValue())));
        }
        rows.add(juce::var(values));
    }
    juce::Array<juce::var> data;
    data.add(count);
    data.add(juce::var(rows));
    data.add(order);
    juce::SystemClipboard::copyTextToClipboard(juce::String(allFiltersClipboard)
        + juce::JSON::toString(juce::var(data), true));
}

void AvaAudioProcessorEditor::EqlCopyEditor::pasteAllFilters()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard();
    if (!text.startsWith(allFiltersClipboard)) return;
    const auto parsed = juce::JSON::parse(text.substring(juce::String(allFiltersClipboard).length()));
    const auto* data = parsed.getArray();
    if (!data || data->size() != 3 || !data->getReference(0).isInt()) return;
    const int count = int(data->getReference(0));
    if (count < 1 || count > EqlModuleProcessor::maxFilterCount) return;
    const auto* rows = data->getReference(1).getArray();
    if (!rows || rows->size() != count) return;
    const auto order = shell_filter_order_state::decode(data->getReference(2).toString(),
        count, EqlModuleProcessor::maxFilterCount);
    if (!order) return;
    auto& state = processor.getValueTreeState();
    std::vector<std::array<float, filterParameterIds.size()>> values(static_cast<size_t>(count));
    for (int f = 0; f < count; ++f)
    {
        const auto* row = rows->getReference(f).getArray();
        if (!row || row->size() != int(filterParameterIds.size())) return;
        for (size_t i = 0; i < filterParameterIds.size(); ++i)
        {
            const auto& v = row->getReference(int(i));
            if (!(v.isInt() || v.isInt64() || v.isDouble()) || !std::isfinite(double(v))) return;
            auto* parameter = state.getParameter(filterParameterIds[i](f));
            if (!parameter) return;
            values[size_t(f)][i] = parameter->convertTo0to1(float(double(v)));
            if (!std::isfinite(values[size_t(f)][i])) return;
        }
    }
    const juce::ScopedValueSetter<bool> guard(updating, true);
    while (processor.getActiveFilterCount() > count)
        if (!processor.removeFilter(processor.getActiveFilterCount() - 1)) return;
    while (processor.getActiveFilterCount() < count)
        if (!processor.addFilter()) return;
    for (int f = 0; f < count; ++f)
        for (size_t i = 0; i < filterParameterIds.size(); ++i)
        {
            auto* parameter = state.getParameter(filterParameterIds[i](f));
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, values[size_t(f)][i]));
            parameter->endChangeGesture();
        }
    displayOrder = *order;
    currentFilter = displayOrder[0];
    rememberOrder();
    notifyChange();
}

