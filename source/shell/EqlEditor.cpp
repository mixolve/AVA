#include "EqlEditor.h"
#include "ChoiceControl.h"
#include "EditorStateSchema.h"
#include "FilterOrderState.h"
#include "Metrics.h"
#include "../modules/eql/FilterSupport.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace
{
namespace places = shell_filter_order_state;
using FilterType = EqlModuleProcessor::FilterType;
constexpr int maxFilterCount = EqlModuleProcessor::maxFilterCount;
static_assert(places::cellCount == maxFilterCount);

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
constexpr auto allFiltersClipboardHeader = "AVA-EQL-FILTERS-V1\n";

// A control that does not apply to the filter's type shows OFF.
template <typename Control>
void setApplicable(Control& control, bool applicable, bool showOff)
{
    control.setInteractionEnabled(applicable);
    if (showOff) control.setOverrideText("OFF");
    else control.clearOverrideText();
}
template <typename Control>
void setApplicable(Control& control, bool applicable) { setApplicable(control, applicable, !applicable); }
}

AvaAudioProcessorEditor::EqlEditor::EqlEditor(AvaAudioProcessorEditor& ownerIn, int uidIn)
    : owner(ownerIn), uid(uidIn), order(places::makeIdentity(maxFilterCount))
{
    const bool added = uid >= ava::module_stack::originalCount;
    setName("eql-page");
    onBackgroundClick = owner.moduleContent.onBackgroundClick;
    row.attach(added ? "eql-copy-" + juce::String(uid) + "-row-1" : juce::String("eql-row-1"), true, true);

    sortButton.setButtonText("SORT");
    sortButton.setComponentID(added ? "eql-sort-all-filters" : "eql-sort-filters");
    sortButton.getProperties().set("controlHelp", "Sorts the filters by frequency");
    sortButton.getProperties().set("foregroundOccluder", true);
    sortButton.onClick = [this] { sortFilters(); clearKeyboardFocus(owner); };
}

AvaAudioProcessorEditor::EqlEditor::~EqlEditor()
{
    cancelDrag();
}

void AvaAudioProcessorEditor::EqlEditor::bind(EqlModuleProcessor& newProcessor, size_t newBand)
{
    if (processor == &newProcessor && band == newBand) return;
    cancelDrag();
    processor = &newProcessor;
    band = newBand;
    if (uid >= ava::module_stack::originalCount)
    {
        getProperties().set("moduleCopyUid", uid);
        getProperties().set("moduleCopyBand", int(band));
    }

    const juce::ScopedValueSetter<bool> guard(updating, true);
    for (int index = 0; index < maxFilterCount; ++index)
    {
        auto& section = sections[size_t(index)];
        if (section != nullptr) { section->rebind(processor->getValueTreeState()); continue; }
        section = makeSection(index);
        normalizeOrderForType(index);
    }
    restoreOrder();
    restoreSelection();
}

void AvaAudioProcessorEditor::EqlEditor::detach()
{
    if (processor == nullptr) return;
    cancelDrag();
    for (auto& section : sections) section->detach();
    processor = nullptr;
}

std::unique_ptr<AvaAudioProcessorEditor::FilterSection> AvaAudioProcessorEditor::EqlEditor::makeSection(const int index)
{
    auto section = std::make_unique<FilterSection>(processor->getValueTreeState(), index);
    auto* filter = section.get();
    filter->frequencyControl->onResetRequested = [filter] { filter->frequencyControl->setValue(defaultFilterFrequencyHz, true); };
    filter->bandwidthControl->onResetRequested = [filter] { filter->bandwidthControl->setValue(defaultFilterBandwidthOctaves, true); };
    filter->gainControl->onResetRequested = [filter] { filter->gainControl->setValue(0.0, true); };
    filter->orderControl->onResetRequested = [filter]
    {
        filter->orderControl->setSelectedChoiceIndex(
            EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(defaultFilterSlopeDbPerOct), true);
    };

    const auto refreshOnChange = [this] { if (!updating) refresh(); };
    filter->frequencyControl->onValueChanged = refreshOnChange;
    filter->bandwidthControl->onValueChanged = refreshOnChange;
    filter->gainControl->onValueChanged = refreshOnChange;
    filter->phaseIndicator->onValueChanged = refreshOnChange;
    filter->typeControl->onValueChanged = [this, filter]
    {
        if (updating) return;
        filter->refreshTypeDependentControls();
        refresh();
        owner.resized();
    };
    filter->orderControl->onValueChanged = [this, index]
    {
        if (updating) return;
        normalizeOrderForType(index);
        refresh();
    };

    filter->header->onTrigger = [this, index] { selectFilter(index); };
    filter->header->setActions({{"TOL", [this, index] { moveFilterByStep(index, -1); }},
                                {"TOR", [this, index] { moveFilterByStep(index, 1); }}});
    filter->header->setDragAction([this, index](const juce::MouseEvent& event, bool released)
    {
        dragFilter(index, event.getScreenPosition().toFloat(), released);
    }, [this] { cancelDrag(); });
    filter->deleteButton->onClick = [this, index]
    {
        deleteFilter(index);
        if (juce::isPositiveAndBelow(selected, maxFilterCount))
            owner.showControlMenu(static_cast<ParameterField&>(*sections[size_t(selected)]->header));
    };
    for (auto* control : filter->getControls())
        control->getProperties().set("foregroundOccluder", true);
    return section;
}

int AvaAudioProcessorEditor::EqlEditor::getFilterCount() const noexcept
{
    return processor != nullptr ? processor->getActiveFilterCount() : 0;
}

int AvaAudioProcessorEditor::EqlEditor::getPosition(const int index) const noexcept
{
    const auto end = order.begin() + getFilterCount();
    const auto found = std::find(order.begin(), end, index);
    return found != end ? int(found - order.begin()) : -1;
}

// ---- Saved view ----

juce::String AvaAudioProcessorEditor::EqlEditor::getOrderKey() const
{
    if (uid < ava::module_stack::originalCount) return AvaAudioProcessor::getEditorFilterDisplayOrderStateKey(band);
    return "ava.editor.ui.eql.copy.order.band-" + juce::String(int(band) + 1) + ".uid-" + juce::String(uid);
}

juce::String AvaAudioProcessorEditor::EqlEditor::getSelectionKey() const
{
    return uid < ava::module_stack::originalCount
        ? shell_editor_ui::key("eql.expanded." + juce::String(int(band))).toString()
        : getOrderKey() + ".expanded";
}

bool AvaAudioProcessorEditor::EqlEditor::isOrderProperty(const juce::Identifier& property) const
{
    const auto key = getOrderKey();
    return processor != nullptr && (property.toString() == key || property.toString() == key + ".cells");
}

void AvaAudioProcessorEditor::EqlEditor::restoreOrder()
{
    if (processor == nullptr) return;
    cancelDrag();
    const auto count = getFilterCount();
    const auto key = getOrderKey();
    const auto& state = owner.valueTreeState.state;
    order = places::decode(state.getProperty(key).toString(), count, maxFilterCount)
        .value_or(places::makeIdentity(maxFilterCount));
    cells = places::fitCells(places::decodeCells(state.getProperty(key + ".cells").toString()), count);
}

void AvaAudioProcessorEditor::EqlEditor::storeOrder()
{
    auto& state = owner.valueTreeState.state;
    const auto key = getOrderKey();
    const auto count = getFilterCount();
    cells = places::fitCells(cells, count);
    const auto encodedOrder = places::encode(order, count);
    state.setProperty(key + ".cells", places::encodeCells(cells), nullptr);
    if (encodedOrder.isEmpty()) state.removeProperty(key, nullptr);
    else state.setProperty(key, encodedOrder, nullptr);
}

void AvaAudioProcessorEditor::EqlEditor::restoreSelection()
{
    if (processor == nullptr) return;
    const int saved = owner.valueTreeState.state.getProperty(getSelectionKey(), -1);
    if (juce::isPositiveAndBelow(saved, getFilterCount())) selected = saved;
    constrainSelection();
}

void AvaAudioProcessorEditor::EqlEditor::storeSelection()
{
    if (processor != nullptr) owner.valueTreeState.state.setProperty(getSelectionKey(), selected, nullptr);
}

void AvaAudioProcessorEditor::EqlEditor::constrainSelection()
{
    const auto count = getFilterCount();
    if (!juce::isPositiveAndBelow(selected, count)) selected = count > 0 ? order.front() : -1;
}

// ---- Presentation ----

void AvaAudioProcessorEditor::EqlEditor::refresh()
{
    if (processor == nullptr) return;
    const juce::ScopedValueSetter<bool> guard(updating, true);
    const auto count = getFilterCount();
    if (int(cells.size()) != count)
    {
        // The number of filters was changed outside this page.
        if (places::encode(order, count).isEmpty()) order = places::makeIdentity(maxFilterCount);
        cells = places::fitCells(cells, count);
    }
    constrainSelection();
    if (dragSource >= count) cancelDrag();

    for (auto& section : sections)
    {
        const auto type = section->getFilterType();
        const auto orderChoice = section->orderControl->getSelectedChoiceIndex();
        const auto availability = getFilterControlAvailability(type, orderChoice);
        section->updatePhaseForType(false);
        setApplicable(*section->orderControl, availability.order,
                      !availability.order || (type == FilterType::bell && orderChoice == 0));
        section->updateFrequencyRangeForType();
        setApplicable(*section->frequencyControl, availability.frequency);
        setApplicable(*section->bandwidthControl, availability.bandwidth);
        section->setGainDisplaysDegrees(section->isPhaseEnabled() && availability.gain);
        setApplicable(*section->gainControl, availability.gain);
    }
    for (int position = 0; position < count; ++position)
    {
        const auto index = order[size_t(position)];
        auto& section = *sections[size_t(index)];
        section.header->setTitleText(processor->getFilterHeaderText(index, position));
        section.setSelected(index == selected);
        section.deleteButton->setEnabled(count > 1);
        section.header->setActionEnabled("TOL", cells[size_t(position)] > 0);
        section.header->setActionEnabled("TOR", cells[size_t(position)] + 1 < places::cellCount);
    }
    sortButton.setEnabled(count > 1);
}

void AvaAudioProcessorEditor::EqlEditor::updateLayout(const int width)
{
    refresh();
    const auto count = getFilterCount();
    std::vector<ModuleControlItem> items;
    const auto add = [&](juce::Component* control, bool newRow = false)
    { items.push_back({control, 1, newRow, false, tileHeightForRows(2)}); };
    if (juce::isPositiveAndBelow(selected, count))
        for (auto* control : sections[size_t(selected)]->getControls()) add(control);
    add(&sortButton); // follows GAIN
    field.clear();
    for (int cell = 0, position = 0, spare = 0; cell < places::cellCount; ++cell)
    {
        juce::Component* item = nullptr;
        if (position < count && cells[size_t(position)] == cell)
            item = sections[size_t(order[size_t(position++)])]->header.get();
        else
        {
            if (spare >= int(emptyCells.size()))
                emptyCells.push_back(std::make_unique<EqlEmptyCell>([this](int index) { addFilter(index); }));
            auto& free = *emptyCells[size_t(spare++)];
            free.setCell(cell, count < maxFilterCount);
            item = &free;
        }
        field.push_back(item);
        add(item, cell == 0); // the filters start a new line
    }
    setSize(width, row.layoutModuleControls({0, 0, width, getSquareControlSize(*this)}, items));
}

LocalContinuousControl* AvaAudioProcessorEditor::EqlEditor::configureScrollTile(const juce::String& caption,
                                                                                ModuleActions actions)
{
    row.setScrollLabel(caption);
    actions.copy = [this] { copyAllFilters(); };
    actions.paste = [this] { pasteAllFilters(); };
    row.setModuleActions(actions, "ALL\nCOPY", "ALL\nPASTE");
    return row.getScrollControl();
}

void AvaAudioProcessorEditor::EqlEditor::showSelectedFilter()
{
    refresh();
    owner.resized();
    if (selected < 0) return;
    const auto& control = *sections[size_t(selected)]->typeControl;
    const auto bounds = owner.moduleContent.getLocalArea(&control, control.getLocalBounds());
    auto& viewport = owner.filterViewport;
    const auto currentY = viewport.getViewPositionY();
    const auto height = viewport.getViewArea().getHeight();
    auto targetY = currentY;
    if (bounds.getY() < currentY) targetY = bounds.getY();
    else if (bounds.getBottom() > currentY + height) targetY = bounds.getBottom() - height;
    viewport.setViewPosition(0, juce::jlimit(0, juce::jmax(0, owner.moduleContent.getHeight() - height), targetY));
}

// ---- Edits ----

void AvaAudioProcessorEditor::EqlEditor::applyChange()
{
    owner.storeEditorUiState();
    storeOrder();
    showSelectedFilter();
    owner.scheduleHistorySnapshot();
    owner.audioProcessor.notifyHostOfStateChange();
}

void AvaAudioProcessorEditor::EqlEditor::selectFilter(const int index)
{
    if (!juce::isPositiveAndBelow(index, getFilterCount())) return;
    selected = index;
    owner.storeEditorUiState();
    showSelectedFilter();
}

void AvaAudioProcessorEditor::EqlEditor::addFilter(const int cell)
{
    {
        const juce::ScopedValueSetter<bool> guard(updating, true);
        if (processor == nullptr || !processor->addFilter()) return;
    }
    const auto count = getFilterCount();
    selected = count - 1;
    order[size_t(selected)] = selected;
    cells = places::fitCells(cells, count - 1);
    places::placeNewFilter(order, cells, count, cell);
    applyChange();
    clearKeyboardFocus(owner);
}

void AvaAudioProcessorEditor::EqlEditor::deleteFilter(const int index)
{
    const auto position = getPosition(index);
    if (position < 0) return;
    owner.dismissTextPrompt();
    {
        const juce::ScopedValueSetter<bool> guard(updating, true);
        cells = places::fitCells(cells, getFilterCount());
        const auto mapping = processor->removeFilter(index);
        if (!mapping) return;
        // The other filters keep their cells.
        cells.erase(cells.begin() + position);
        std::erase_if(order, [&](int old) { return (*mapping)[size_t(old)] < 0; });
        for (auto& old : order) old = (*mapping)[size_t(old)];
        order.push_back(maxFilterCount - 1);
        for (auto& section : sections) section->refreshTypeDependentControls();
    }
    selected = order[size_t(juce::jmin(position, getFilterCount() - 1))];
    applyChange();
    clearKeyboardFocus(owner);
}

void AvaAudioProcessorEditor::EqlEditor::moveFilterToCell(const int index, const int cell)
{
    const auto position = getPosition(index);
    if (position < 0 || cell < 0) return;
    cells = places::fitCells(cells, getFilterCount());
    places::moveToCell(order, cells, position, cell);
    applyChange();
}

void AvaAudioProcessorEditor::EqlEditor::moveFilterByStep(const int index, const int delta)
{
    const auto position = getPosition(index);
    if (position < 0) return;
    cells = places::fitCells(cells, getFilterCount());
    moveFilterToCell(index, cells[size_t(position)] + delta);
}

void AvaAudioProcessorEditor::EqlEditor::normalizeOrderForType(const int index)
{
    auto& section = *sections[size_t(index)];
    if (section.getFilterType() != FilterType::bell || section.orderControl->getSelectedChoiceIndex() != 0) return;
    const juce::ScopedValueSetter<bool> guard(updating, true);
    section.orderControl->setSelectedChoiceIndex(
        EqlModuleProcessor::getOrderChoiceForSlopeDbPerOct(EqlModuleProcessor::fixedSlopeDbPerOct), true);
}

void AvaAudioProcessorEditor::EqlEditor::sortFilters()
{
    // Phase filters follow all the others; VOL counts as 0 Hz.
    const auto sortKey = [this](int index)
    {
        const auto& section = *sections[size_t(index)];
        const auto type = section.getFilterType();
        const auto phase = section.isPhaseEnabled() && getFilterControlAvailability(type, 0).phase;
        return std::pair(phase, type == FilterType::volume ? 0.0 : section.getFrequency());
    };
    auto sorted = order;
    const auto end = sorted.begin() + getFilterCount();
    std::iota(sorted.begin(), end, 0);
    std::stable_sort(sorted.begin(), end, [&](int left, int right) { return sortKey(left) < sortKey(right); });
    if (sorted == order) return;
    order = std::move(sorted);
    applyChange();
}

// ---- Drag ----

void AvaAudioProcessorEditor::EqlEditor::cancelDrag()
{
    if (std::exchange(dragSource, -1) < 0) return;
    juce::Component::beginDragAutoRepeat(0);
    for (auto& section : sections) section->header->setDragTargetHighlighted(false);
}

int AvaAudioProcessorEditor::EqlEditor::cellAt(juce::Point<float> screen) const
{
    for (size_t cell = 0; cell < field.size(); ++cell)
        if (field[cell]->isShowing() && field[cell]->getScreenBounds().toFloat().contains(screen)) return int(cell);
    return -1;
}

void AvaAudioProcessorEditor::EqlEditor::dragFilter(const int index, juce::Point<float> screen, const bool released)
{
    if (owner.hasUnitPage() || !juce::isPositiveAndBelow(index, getFilterCount())) { cancelDrag(); return; }
    if (released && dragSource != index) return;
    if (!released && dragSource < 0) dragSource = index;
    auto& viewport = owner.filterViewport;
    const auto point = viewport.getLocalPoint(nullptr, screen);
    if (!released) viewport.autoScroll(juce::roundToInt(point.x), juce::roundToInt(point.y),
                                       2 * getUiGap(*this), getUiGap(*this));
    const auto cell = viewport.getLocalBounds().toFloat().contains(point) ? cellAt(screen) : -1;
    const auto* target = cell >= 0 ? field[size_t(cell)] : nullptr;
    for (int other = 0; other < getFilterCount(); ++other)
    {
        auto& header = *sections[size_t(other)]->header;
        header.setDragTargetHighlighted(&header == target && other != dragSource);
    }
    if (!released) return;
    const auto source = dragSource;
    cancelDrag();
    // Onto a free cell the filter moves; onto another filter the two change places.
    moveFilterToCell(source, cell);
}

// ---- Clipboard ----

void AvaAudioProcessorEditor::EqlEditor::copyAllFilters()
{
    const auto count = getFilterCount();
    const auto encodedOrder = places::encode(order, count);
    if (encodedOrder.isEmpty()) return;

    juce::Array<juce::var> filters;
    for (int filter = 0; filter < count; ++filter)
    {
        juce::Array<juce::var> values;
        for (auto id : filterParameterIds)
        {
            auto* parameter = processor->getValueTreeState().getParameter(id(filter));
            if (parameter == nullptr) return;
            values.add(double(parameter->convertFrom0to1(parameter->getValue())));
        }
        filters.add(juce::var(values));
    }
    const juce::Array<juce::var> payload {count, juce::var(filters), encodedOrder};
    juce::SystemClipboard::copyTextToClipboard(juce::String(allFiltersClipboardHeader)
        + juce::JSON::toString(juce::var(payload), true));
    clearKeyboardFocus(owner);
}

void AvaAudioProcessorEditor::EqlEditor::pasteAllFilters()
{
    if (processor == nullptr) return;
    const auto contents = juce::SystemClipboard::getTextFromClipboard();
    if (!contents.startsWith(allFiltersClipboardHeader)) return;
    const auto parsed = juce::JSON::parse(contents.substring(juce::String(allFiltersClipboardHeader).length()));
    const auto* root = parsed.getArray();
    if (root == nullptr || root->size() != 3 || !root->getReference(0).isInt()) return;
    const auto count = int(root->getReference(0));
    if (count < 1 || count > maxFilterCount) return;
    const auto* filters = root->getReference(1).getArray();
    if (filters == nullptr || filters->size() != count || !root->getReference(2).isString()) return;
    const auto pastedOrder = places::decode(root->getReference(2).toString(), count, maxFilterCount);
    if (!pastedOrder) return;

    // Validate every destination parameter/value *before* replacing the filter
    // collection. A wrong clipboard format must never remove existing filters.
    auto& state = processor->getValueTreeState();
    std::vector<std::pair<juce::RangedAudioParameter*, float>> values;
    for (int filter = 0; filter < count; ++filter)
    {
        const auto* source = filters->getReference(filter).getArray();
        if (source == nullptr || source->size() != int(filterParameterIds.size())) return;
        for (size_t i = 0; i < filterParameterIds.size(); ++i)
        {
            const auto& value = source->getReference(int(i));
            if (!(value.isInt() || value.isInt64() || value.isDouble()) || !std::isfinite(double(value))) return;
            auto* parameter = state.getParameter(filterParameterIds[i](filter));
            if (parameter == nullptr) return;
            const auto scaled = parameter->convertTo0to1(float(double(value)));
            if (!std::isfinite(scaled)) return;
            values.emplace_back(parameter, juce::jlimit(0.0f, 1.0f, scaled));
        }
    }

    {
        const juce::ScopedValueSetter<bool> guard(updating, true);
        while (getFilterCount() > count)
            if (!processor->removeFilter(getFilterCount() - 1)) return;
        while (getFilterCount() < count)
            if (!processor->addFilter()) return;
        for (const auto& [parameter, value] : values)
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(value);
            parameter->endChangeGesture();
        }
        for (auto& section : sections) section->refreshTypeDependentControls(false);
    }
    order = *pastedOrder; // Includes the unused slots after the active range.
    selected = order.front();
    applyChange();
    clearKeyboardFocus(owner);
}
