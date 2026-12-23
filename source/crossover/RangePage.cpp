#include "RangePage.h"
#include <array>
#include "UiSupport.h"
#include "../shell/EditorSetup.h"
#include "../shell/Editor.h"
#include "../shell/EditorStateSchema.h"

#include <algorithm>
#include <cstddef>

using namespace crossover_ui;
using ControlKind = CrossoverModuleComponent::ControlKind;

namespace
{
template <typename Rows>
size_t fieldsInRow(const Rows& rows, size_t index, size_t last)
{
    if (!rows[index]->isValueField())
        return juce::jlimit<size_t>(1, last - index, size_t(juce::jmax(1, rows[index]->controlsInRow)));
    size_t count = 1;
    while (index + count < last)
    {
        const auto& next = *rows[index + count];
        if (!next.isValueField() || next.blockIndex != rows[index]->blockIndex
            || bool(next.getProperties().getWithDefault("startNewControlRow", false))) break;
        ++count;
    }
    return count;
}

template <typename Rows, typename Place>
juce::Point<int> visitRows(const Rows& rows, size_t first, size_t last, int availableWidth,
                           int columns, Place&& place)
{
    int y = 0, widest = 0;
    bool firstVisible = first == 0;
    for (auto index = first; index < last;)
    {
        auto count = fieldsInRow(rows, index, last);
        if (columns > 0 && rows[index]->isValueField()) count = juce::jmin(count, size_t(columns));
        if (availableWidth > 0 && rows[index]->isValueField())
        {
            int used = 0;
            size_t fitting = 0;
            while (fitting < count)
            {
                const auto width = rows[index + fitting]->getPreferredWidth();
                const auto next = used + (fitting > 0 ? getUiGap(*rows[index + fitting]) : 0) + width;
                if (fitting > 0 && next > availableWidth) break;
                used = next;
                ++fitting;
            }
            count = fitting;
        }
        int topGap = 0, height = 0;
        for (size_t offset = 0; offset < count; ++offset)
        {
            topGap = juce::jmax(topGap, rows[index + offset]->getTopGap());
            height = juce::jmax(height, rows[index + offset]->getLayoutHeight(availableWidth));
        }
        if (firstVisible) { topGap = 0; firstVisible = false; }
        else if (rows[index]->isValueField()) topGap = getUiRowGap(*rows[index]);
        y += topGap;
        int x = 0;
        for (size_t offset = 0; offset < count; ++offset)
        {
            auto& field = *rows[index + offset];
            const auto width = field.getPreferredWidth();
            place(field, juce::Rectangle<int>(x, y,
                field.isValueField() ? juce::jmin(width, availableWidth > 0 ? availableWidth : width)
                    : (availableWidth > 0 ? availableWidth : width), field.getLayoutHeight(availableWidth)));
            widest = juce::jmax(widest, x + width);
            x += width + getUiGap(field);
        }
        y += height;
        index += count;
    }
    return { widest, y };
}

template <typename Rows>
juce::Point<int> measureRows(const Rows& rows, int columns = 0, int availableWidth = 0)
{
    return visitRows(rows, 0, rows.size(), availableWidth, columns, [](auto&, auto) {});
}

template <typename Rows>
void layoutRows(Rows& rows, size_t first, size_t last, juce::Rectangle<int> bounds, int columns = 0)
{
    visitRows(rows, first, last, bounds.getWidth(), columns, [&bounds](auto& field, auto cell)
    {
        field.setBounds(cell.translated(bounds.getX(), bounds.getY()));
    });
}

}

CrossoverRangePage::ParameterGroup::ParameterGroup(juce::String name,
    std::vector<std::unique_ptr<RowBase>> membersIn)
    : members(std::move(membersIn))
{
    setName("group-" + name);
    hasTopGap = members.front()->hasTopGap;
    members.front()->hasTopGap = false;
    for (auto& member : members) addAndMakeVisible(*member);

}

CrossoverRangePage::ParameterGroup::~ParameterGroup() = default;

void CrossoverRangePage::ParameterGroup::enableHorizontalLayout()
{
    horizontalRow = std::make_unique<HeaderControlRow>(*this);
    horizontalRow->attach(label.toLowerCase());
    horizontalRow->setScrollLabel(label);
    const auto isSat = blockIndex == int(ava::modules::chain::blocks::Id::sat);
    const auto isNst = blockIndex == int(ava::modules::chain::blocks::Id::nst);
    if (isNst)
    {
        secondaryRow = std::make_unique<HeaderControlRow>(*this);
        secondaryRow->attach("nst-actions");
        secondaryRow->setScrollLabel("ACTIONS");
        tertiaryRow = std::make_unique<HeaderControlRow>(*this);
        tertiaryRow->attach("nst-prompts", false);
    }
    else if (isSat)
    {
        secondaryRow = std::make_unique<HeaderControlRow>(*this);
        secondaryRow->attach("sat-harmonics", true);
        secondaryRow->setScrollLabel("HARMNCS");
        tertiaryRow = std::make_unique<HeaderControlRow>(*this);
        tertiaryRow->attach("sat-dynamics", true);
        tertiaryRow->setScrollLabel("DYNAMIC");
    }
    else if (blockIndex == int(ava::modules::chain::blocks::Id::mts))
    {
        secondaryRow = std::make_unique<HeaderControlRow>(*this);
        secondaryRow->attach("mts-side", true);
        secondaryRow->setScrollLabel("SATURN");
    }
}

int CrossoverRangePage::ParameterGroup::getPreferredHeight() const
{
    const auto side = getSquareControlSize(*this);
    return tertiaryRow != nullptr ? 3 * side + 2 * getUiRowGap(*this)
        : secondaryRow != nullptr ? 2 * side + getUiRowGap(*this) : side;
}

int CrossoverRangePage::ParameterGroup::getPreferredWidth() const
{
    return 6 * getSquareControlSize(*this) + 5 * getUiGap(*this)
        + 2 * controlBlockPadding;
}

int CrossoverRangePage::ParameterGroup::getTopGap() const noexcept
{
    return 0;
}

void CrossoverRangePage::ParameterGroup::refreshExternalState()
{
    for (auto& member : members) member->refreshExternalState();
}

void CrossoverRangePage::ParameterGroup::resized()
{
    if (horizontalRow == nullptr) return;
    std::vector<juce::Component*> controls;
    std::vector<int> spans;
    std::vector<juce::Component*> secondaryControls, tertiaryControls;
    std::vector<int> secondarySpans, tertiarySpans;
    int rowIndex = 0;
    for (const auto& member : members)
    {
        if (secondaryRow != nullptr
            && bool(member->getProperties().getWithDefault("startNewControlRow", false)))
            rowIndex = juce::jmin(rowIndex + 1, tertiaryRow != nullptr ? 2 : 1);
        auto& rowControls = rowIndex == 0 ? controls : rowIndex == 1 ? secondaryControls : tertiaryControls;
        auto& rowSpans = rowIndex == 0 ? spans : rowIndex == 1 ? secondarySpans : tertiarySpans;
        // Also a member that never reached a row must not stay on screen.
        member->setVisible(!member->hiddenForMode);
        if (member->hiddenForMode) continue;
        rowControls.push_back(member.get());
        rowSpans.push_back(member->getCellSpan());
    }
    const auto side = getSquareControlSize(*this);
    const auto gap = getUiRowGap(*this);
    horizontalRow->layoutModuleControls(getLocalBounds().withHeight(side), controls, spans);
    if (secondaryRow != nullptr)
        secondaryRow->layoutModuleControls(
            getLocalBounds().withTrimmedTop(side + gap).withHeight(side),
            secondaryControls, secondarySpans);
    if (tertiaryRow != nullptr)
    {
        const auto bounds = getLocalBounds().withTrimmedTop(2 * (side + gap)).withHeight(side);
        if (blockIndex == int(ava::modules::chain::blocks::Id::nst) && tertiaryControls.size() == 2)
        {
            // Both text fields occupy exactly three standard cells, with
            // no reserved PROMPTS scroll tile.
            const std::array fieldSpans{3, 3};
            tertiaryRow->layoutModuleControls(bounds, tertiaryControls, fieldSpans);
        }
        else tertiaryRow->layoutModuleControls(bounds, tertiaryControls, tertiarySpans);
    }
}

void CrossoverRangePage::configureModuleScrollTile(juce::Component& block, const juce::String& caption,
                                                  ModuleActions actions)
{
    HeaderControlRow* row = nullptr;
    bool includeBypass = true;
    if (auto* group = dynamic_cast<ParameterGroup*>(&block))
    {
        row = group->horizontalRow.get();
        includeBypass = group->blockIndex != int(ava::modules::chain::blocks::Id::nst);
    }
    else if (auto* page = dynamic_cast<CrossoverRangePage*>(&block))
        row = page->dynRow.get();
    if (row != nullptr)
    {
        row->setScrollLabel(caption);
        if (!includeBypass) actions.toggleBypass = {};
        row->setModuleActions(actions, "module-copy-settings", "module-paste-settings", !includeBypass);
    }
}

void CrossoverRangePage::groupBlockControls()
{
    if (owner.config.moduleKey != "chain") return;
    for (const auto& block : ava::modules::chain::blocks::descriptions)
    {
        const auto first = std::find_if(rows.begin(), rows.end(), [&] (const auto& row) { return row->blockIndex == int(block.id); });
        if (first == rows.end()) continue;
        const auto last = std::find_if(first, rows.end(), [&] (const auto& row) { return row->blockIndex != int(block.id); });
        const auto insertIndex = size_t(first - rows.begin());
        std::vector<std::unique_ptr<RowBase>> members;
        for (auto iter = first; iter != last; ++iter) members.push_back(std::move(*iter));
        auto group = std::make_unique<ParameterGroup>( "block." + juce::String(int(block.id)), std::move(members));
        group->blockIndex = int(block.id);
        group->label = block.name;
        rows.erase(first, last);
        addAndMakeVisible(*group);
        // Every independent CHAIN module gets the same pinned first SCROLL
        // control; wide or repeated parameter rows remain horizontally usable.
        group->enableHorizontalLayout();
        // SATURN carries the oversampling of its row in its own third line.
        if (block.id == ava::modules::chain::blocks::Id::mts)
            group->secondaryRow->setFooterField(std::make_unique<ChoiceControl>(owner.valueTreeState,
                owner.config.makeRangeParameterId(rangeIndex, "mts.oversample"), "OVERSMP"));
        rows.insert(rows.begin() + std::ptrdiff_t(insertIndex), std::move(group));
    }
}

CrossoverRangePage::CrossoverRangePage(CrossoverModuleComponent& ownerIn,
                                       const size_t rangeIndexIn)
    : owner(ownerIn),
      rangeIndex(rangeIndexIn)
{
    setName("page-" + juce::String(static_cast<int>(rangeIndex) + 1));
    addControlSpecs(owner.config.rangeControls, *this);
    if (owner.config.moduleKey == "chain") {
        jassert(rows.size() == owner.config.rangeControls.size());
        int gainIndex = 0;
        for (size_t index = 0; index < rows.size(); ++index)
        {
            auto& row = *rows[index];
            row.blockIndex = owner.config.rangeControls[index].blockIndex;
            if (row.blockIndex == int(ava::modules::chain::blocks::Id::gain))
                row.gainIndex = gainIndex++;
        }
        groupBlockControls();
        if(owner.config.getGainOrder) applyGainOrder(owner.config.getGainOrder(rangeIndex));
        bindGainNameDrag();
    }
    if (owner.config.moduleKey == "dyn")
    {
        dynRow = std::make_unique<HeaderControlRow>(*this);
        dynRow->attach("dyn");
        dynRow->setScrollLabel("DYN");
        dynDetectRow = std::make_unique<HeaderControlRow>(*this);
        dynDetectRow->attach("dyn-detect");
        dynDetectRow->setScrollLabel("DETECT");
        dynTimeRow = std::make_unique<HeaderControlRow>(*this);
        dynTimeRow->attach("dyn-time");
        dynTimeRow->setScrollLabel("TIME");
    }
    refreshRows();
}

CrossoverRangePage::~CrossoverRangePage()
{
    cancelPendingUpdate();
    for (const auto& parameterId : listenedParameterIds)
        owner.valueTreeState.removeParameterListener(parameterId, this);
}

void CrossoverRangePage::refreshExternalState()
{
    if(owner.config.getGainOrder)
        applyGainOrder(owner.config.getGainOrder(rangeIndex));
    const auto previousPreferredHeight = getPreferredHeight();
    refreshRows();

    if (previousPreferredHeight != getPreferredHeight()) {
        owner.resized();
        resized();
    }
}

int CrossoverRangePage::getPreferredHeight() const
{
    if (dynRow != nullptr) return 3 * getSquareControlSize(*this) + 2 * getUiRowGap(*this);
    return measureRows(rows, 0, juce::jmax(1, getWidth() - int(getProperties().getWithDefault("contentRightInset", 0)))).y
        + 2 * (getEditorContentInset(*this) - 2 * getUiGap(*this));
}

void CrossoverRangePage::resized()
{
    if (bool(getProperties().getWithDefault("flatBlocks", false))) return;
    if (dynRow != nullptr)
    {
        std::vector<juce::Component*> controls, detectorControls, timeControls;
        std::vector<int> controlSpans, detectorSpans, timeSpans;
        int rowIndex = 0;
        for (const auto& row : rows)
        {
            if (bool(row->getProperties().getWithDefault("startNewControlRow", false)))
                rowIndex = juce::jmin(rowIndex + 1, 2);
            auto& destination = rowIndex == 0 ? controls : rowIndex == 1 ? detectorControls : timeControls;
            auto& spans = rowIndex == 0 ? controlSpans : rowIndex == 1 ? detectorSpans : timeSpans;
            row->setVisible(!row->hiddenForMode);
            if (row->hiddenForMode) continue;
            destination.push_back(row.get());
            spans.push_back(row->getCellSpan());
        }

        const auto side = getSquareControlSize(*this);
        const auto gap = getUiRowGap(*this);
        dynRow->layoutModuleControls(getLocalBounds().withHeight(side), controls, controlSpans);
        dynDetectRow->layoutModuleControls(
            getLocalBounds().withTrimmedTop(side + gap).withHeight(side), detectorControls, detectorSpans);
        dynTimeRow->layoutModuleControls(
            getLocalBounds().withTrimmedTop(2 * (side + gap)).withHeight(side), timeControls, timeSpans);
        return;
    }
    for (auto& row : rows) row->setVisible(true);
    auto bounds = getLocalBounds().withHeight(juce::jmax(getHeight(), getPreferredHeight()));
    bounds.removeFromTop(getEditorContentInset(*this) - 2 * getUiGap(*this));
    bounds.removeFromBottom(getEditorContentInset(*this));
    bounds.removeFromRight(int(getProperties().getWithDefault("contentRightInset", 0)));
    layoutRows(rows, 0, rows.size(), bounds);
}

void CrossoverRangePage::mouseDown(const juce::MouseEvent&)
{
    owner.clearFocus();
}

void CrossoverRangePage::handleAsyncUpdate()
{
    owner.synchroniseManualSoloMaskFromParameters();
    refreshExternalState();
    // The module header's BP follows bypass changes made from any of its controls.
    repaint();
}

void CrossoverRangePage::refreshRows()
{
    std::vector<bool> hidden;
    std::vector<ParameterGroup*> groups;
    for (auto& row : rows)
    {
        row->refreshExternalState();
        hidden.push_back(row->hiddenForMode);
        if (auto* group = dynamic_cast<ParameterGroup*>(row.get()))
        {
            groups.push_back(group);
            for (auto& member : group->members) hidden.push_back(member->hiddenForMode);
        }
    }
    if (hidden == laidOutHidden) return;
    laidOutHidden = std::move(hidden);
    for (auto* group : groups) group->resized();
    if (dynRow != nullptr) resized();
}

void CrossoverRangePage::parameterChanged(const juce::String& parameterID, float)
{
    if (std::find(listenedParameterIds.begin(), listenedParameterIds.end(), parameterID) == listenedParameterIds.end())
        return;

    triggerAsyncUpdate();
}

std::unique_ptr<CrossoverModulePage> makeCrossoverRangePage(CrossoverModuleComponent& owner,
                                                            const size_t rangeIndex)
{
    return std::make_unique<CrossoverRangePage>(owner, rangeIndex);
}

juce::String CrossoverRangePage::getCrossoverRangeParameterId(const CrossoverControlSpec& spec) const
{
    const auto sourceRange = spec.sourceRangeIndex >= 0
        ? static_cast<size_t>(juce::jlimit(0, static_cast<int>(CrossoverModuleComponent::numRanges - 1), spec.sourceRangeIndex))
        : rangeIndex;
    return owner.config.makeRangeParameterId(sourceRange, spec.suffix);
}

void CrossoverRangePage::listenToParameter(const juce::String& id)
{
    if (std::find(listenedParameterIds.begin(), listenedParameterIds.end(), id) != listenedParameterIds.end()) return;
    listenedParameterIds.push_back(id);
    owner.valueTreeState.addParameterListener(id, this);
}

void CrossoverRangePage::addControlSpecs(const std::vector<CrossoverControlSpec>& specs, juce::Component& parent)
{
    for (const auto& spec : specs)
    {
        if (spec.kind == ControlKind::custom && owner.config.makeCustomControl)
        {
            auto custom = owner.config.makeCustomControl(rangeIndex, spec.suffix);
            // Composite tiles dock as a whole. The two readouts already have their own DOCK form.
            const juce::String name(spec.suffix);
            if (custom != nullptr && name != "dcl.clicks" && name != "nst.progress")
            {
                custom->setComponentID("custom-" + name);
                custom->getProperties().set("customTile", name);
                custom->getProperties().set("customBand", int(rangeIndex));
            }
            auto row = std::make_unique<CustomRow>(std::move(custom));
            row->label = spec.label;
            row->setName(spec.label);
            row->hasTopGap = spec.hasTopGap;
            if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
            parent.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
            continue;
        }
        const auto policy = owner.config.getControlPolicy(rangeIndex, spec.suffix);
        for (const auto* dependency : policy.dependencies)
            listenToParameter(owner.config.makeRangeParameterId(rangeIndex, dependency));

        if (spec.kind == ControlKind::toggle)
        {
            auto row = std::make_unique<ToggleRow>(*this, owner, getCrossoverRangeParameterId(spec), spec);
            row->label = spec.label;
            row->setName(spec.label);
            row->controlsInRow = spec.controlsInRow;
            if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
            parent.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
            continue;
        }

        if (spec.kind == ControlKind::choice)
        {
            const auto auxiliaryId = juce::String(policy.metadata.auxiliarySuffix).isNotEmpty()
                ? owner.config.makeRangeParameterId(rangeIndex, policy.metadata.auxiliarySuffix) : juce::String {};
            auto row = std::make_unique<ChoiceRow>(owner, rangeIndex, getCrossoverRangeParameterId(spec), auxiliaryId, spec);
            row->label = spec.label;
            row->setName(spec.label);
            row->controlsInRow = spec.controlsInRow;
            if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
            parent.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
            continue;
        }

        if (spec.kind == ControlKind::time)
        {
            const auto valueId = getCrossoverRangeParameterId(spec);
            const auto modeId = owner.config.makeRangeParameterId(rangeIndex, policy.metadata.modeSuffix);
            const auto syncId = owner.config.makeRangeParameterId(rangeIndex, policy.metadata.noteSuffix);
            auto row = std::make_unique<TimeRow>(owner, rangeIndex, valueId, modeId, syncId, spec);
            row->label = spec.label;
            row->setName(spec.label);
            row->controlsInRow = spec.controlsInRow;
            if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
            for (const auto& id : {valueId, modeId, syncId}) listenToParameter(id);
            parent.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
            continue;
        }

        if (spec.kind == ControlKind::readout)
        {
            const auto degreeId = getCrossoverRangeParameterId(spec);
            const auto flipId = owner.config.makeRangeParameterId(rangeIndex, spec.modeSuffix);
            auto row = std::make_unique<ReadoutRow>(owner, degreeId, flipId, spec);
            row->label = spec.label;
            row->setName(spec.label);
            row->controlsInRow = spec.controlsInRow;
            if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
            for (const auto& id : {degreeId, flipId})
                if (owner.valueTreeState.getParameter(id) != nullptr) listenToParameter(id);
            parent.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
            continue;
        }

        const auto auxiliaryToggleId = policy.metadata.auxiliarySuffix != nullptr
                                           && juce::String(policy.metadata.auxiliarySuffix).isNotEmpty()
            ? owner.config.makeRangeParameterId(rangeIndex, policy.metadata.auxiliarySuffix)
            : juce::String {};
        auto row = std::make_unique<ParameterRow>(*this,
                                                  owner,
                                                  getCrossoverRangeParameterId(spec),
                                                  auxiliaryToggleId,
                                                  spec);
        row->label = spec.label;
        row->setName(spec.label);
        row->controlsInRow = spec.controlsInRow;
        if (spec.startNewControlRow) row->getProperties().set("startNewControlRow", true);
        parent.addAndMakeVisible(*row);
        rows.push_back(std::move(row));
    }

}

namespace
{
ValueBoxComponent* findValueBox(juce::Component& component)
{
    for (auto* child : component.getChildren())
    {
        if (auto* box = dynamic_cast<ValueBoxComponent*>(child)) return box;
        if (auto* box = findValueBox(*child)) return box;
    }
    return nullptr;
}
}

void CrossoverRangePage::bindGainNameDrag()
{
    if (!owner.config.setGainOrder) return;
    const auto bind = [this](RowBase& row)
    {
        if (row.gainIndex < 0) return;
        if (auto* box = findValueBox(row))
            box->onNameDrag = [this, index = row.gainIndex](const juce::MouseEvent& event, bool released)
            { dragGainControl(index, event, released); };
    };
    for (auto& row : rows)
        if (auto* group = dynamic_cast<ParameterGroup*>(row.get()))
            for (auto& member : group->members) bind(*member);
        else bind(*row);
}

void CrossoverRangePage::dragGainControl(int gainIndex, const juce::MouseEvent& event, bool released)
{
    RowBase* target = nullptr;
    const auto visit = [&](RowBase& row)
    {
        if (row.gainIndex < 0) return;
        const bool over = row.gainIndex != gainIndex && row.isShowing()
            && row.getScreenBounds().contains(event.getScreenPosition());
        if (over) target = &row;
        if (auto* box = findValueBox(row)) box->setDragTargetHighlighted(over && !released);
    };
    for (auto& row : rows)
        if (auto* group = dynamic_cast<ParameterGroup*>(row.get()))
            for (auto& member : group->members) visit(*member);
        else visit(*row);
    if (!released || target == nullptr) return;

    auto order = owner.config.getGainOrder(rangeIndex);
    const auto from = std::find_if(order.begin(), order.end(),
        [&](auto id) { return int(id) == gainIndex; });
    const auto to = std::find_if(order.begin(), order.end(),
        [&](auto id) { return int(id) == target->gainIndex; });
    if (from == order.end() || to == order.end()) return;
    // The dragged one moves there; those in between shift by one.
    if (from < to) std::rotate(from, from + 1, to + 1);
    else std::rotate(to, from, from + 1);
    owner.config.setGainOrder(rangeIndex, order);
    applyGainOrder(order);
}

void CrossoverRangePage::applyGainOrder(const ava::modules::chain::gain::Order& order)
{
    if(!ava::modules::chain::gain::valid(order) || displayedGainOrder==order) return;
    auto* gainRows = &rows;
    ParameterGroup* gainGroup = nullptr;
    for (const auto& row : rows)
        if (auto* group = dynamic_cast<ParameterGroup*>(row.get()); group != nullptr
            && group->blockIndex == int(ava::modules::chain::blocks::Id::gain))
        { gainGroup = group; gainRows = &group->members; break; }
    const auto first=std::find_if(gainRows->begin(),gainRows->end(),[](const auto& row){return row->gainIndex>=0;});
    if(first==gainRows->end() || size_t(gainRows->end()-first)<order.size()) return;
    const auto last=first+std::ptrdiff_t(order.size());
    const auto topGap=(*first)->hasTopGap;
    std::array<int,ava::modules::chain::gain::count> positions {};
    for(size_t i=0;i<order.size();++i) positions[size_t(order[i])]=int(i);
    std::stable_sort(first,last,[&](const auto& a,const auto& b){return positions[size_t(a->gainIndex)]<positions[size_t(b->gainIndex)];});
    for(auto row=first;row!=last;++row) (*row)->hasTopGap = row != first || topGap;
    displayedGainOrder=order;
    if (gainGroup != nullptr) gainGroup->resized();
    resized();repaint();
}
void CrossoverRangePage::hideIndependentBlocks()
{
    if (!bool(getProperties().getWithDefault("flatBlocks", false))) return;
    for (auto& row : rows) row->setVisible(false);
}
std::vector<std::pair<int, juce::Component*>> CrossoverRangePage::independentBlocks(juce::Component& parent, int width)
{
    getProperties().set("flatBlocks", true);
    std::vector<std::pair<int, juce::Component*>> result;
    for (auto& row : rows)
    {
        // The stack layout reveals only rows with an active slot. A deleted
        // original module can still have an editor row in this range.
        row->setVisible(false);
        row->getProperties().set("independentBlock", true);
        // CHAIN rows are reparented out of CrossoverModuleComponent when
        // shown in MODULES; keep their local-thumb painting policy with them.
        row->getProperties().set("paintRangeLocally", true);
        if (row->getParentComponent() != &parent) parent.addChildComponent(*row);
        row->setSize(width, row->getLayoutHeight(width));
        result.emplace_back(row->blockIndex, row.get());
    }
    return result;
}
