#include "RangePage.h"
#include <array>
#include "UiSupport.h"
#include "../shell/EditorSetup.h"
#include "../shell/Editor.h"
#include "../shell/EditorStateSchema.h"

#include <algorithm>
#include <cstddef>

using namespace crossover_ui;
namespace blocks = ava::modules::chain::blocks;
using ControlKind = CrossoverModuleComponent::ControlKind;

namespace
{
template <typename Rows>
std::vector<ModuleControlItem> collectModuleControls(const Rows& rows)
{
    std::vector<ModuleControlItem> controls;
    bool lineBreak = false; // kept while the row that starts a line is hidden
    for (const auto& row : rows)
    {
        lineBreak = lineBreak || row->startsLine;
        if (!row->hiddenForMode)
            controls.push_back({row.get(), row->cellSpan, std::exchange(lineBreak, false), row->lastColumn,
                                tileHeightForRows(2)});
    }
    return controls;
}

// A tile of two rows: its extra buttons are in the menu cell only.
void makeTwoRowTile(juce::Component& member)
{
    member.getProperties().set("tileRows", 2);
    const auto twoRows = [](juce::Component& item)
    {
        item.getProperties().set("tileRows", 2);
        item.getProperties().set("menuOnlyFooter", true);
    };
    for (auto* child : member.getChildren())
    {
        twoRows(*child);
        // A custom tile is a wrapper: the control is inside it.
        if (dynamic_cast<ParameterField*>(child) == nullptr && dynamic_cast<BoxTextButton*>(child) == nullptr)
            for (auto* inner : child->getChildren()) twoRows(*inner);
    }
}

// The last `pinned` tiles stand in the bottom right corner of the view:
// free cells fill the grid before them.
std::vector<ModuleControlItem> pinToCorner(const juce::Component& owner, std::vector<ModuleControlItem> controls,
                                           int pinned, int width, int viewHeight)
{
    const auto step = getSquareControlSize(owner) + getUiGap(owner);
    const auto line = tileHeightForRows(2) + getUiGap(owner);
    const int columns = juce::jmax(1, (width + getUiGap(owner)) / step);
    if (int(controls.size()) <= pinned) return controls;
    // The cells the others take, with the lines they break.
    int row = 0, column = 0;
    for (auto item = controls.begin(); item != controls.end() - pinned; ++item)
    {
        if (column > 0 && (item->newRow || column + item->span > columns)) { ++row; column = 0; }
        column += item->span;
    }
    const int used = row * columns + column;
    const int lines = juce::jmax((viewHeight + getUiGap(owner)) / line, (used + pinned + columns - 1) / columns);
    controls.insert(controls.end() - pinned, size_t(lines * columns - used - pinned),
                        ModuleControlItem {nullptr, 1, false, false, tileHeightForRows(2)});
    return controls;
}

int moduleGridWidth(const juce::Component& owner, int width)
{
    return width > 0 ? width : (viewportControlColumns - 1) * getSquareControlSize(owner)
                                + (viewportControlColumns - 2) * getUiGap(owner);
}

}

CrossoverRangePage::ParameterGroup::ParameterGroup(const blocks::Description& block,
    std::vector<std::unique_ptr<RowBase>> membersIn)
    : members(std::move(membersIn)), grid(std::make_unique<HeaderControlRow>(*this))
{
    setName("group-block." + juce::String(int(block.id)));
    blockIndex = int(block.id);
    label = block.name;
    for (auto& member : members) addAndMakeVisible(*member);
    grid->attach(label.toLowerCase(), true, true);
    grid->setScrollLabel(label);
}

CrossoverRangePage::ParameterGroup::~ParameterGroup() = default;

int CrossoverRangePage::ParameterGroup::getHeightForWidth(int width) const
{
    return grid->measureModuleControls(moduleGridWidth(*this, width), collectModuleControls(members));
}

void CrossoverRangePage::ParameterGroup::refreshExternalState()
{
    for (auto& member : members) member->refreshExternalState();
}

void CrossoverRangePage::ParameterGroup::resized()
{
    for (const auto& member : members) member->setVisible(!member->hiddenForMode);
    grid->layoutModuleControls(getLocalBounds(), collectModuleControls(members));
}

LocalContinuousControl* CrossoverRangePage::configureModuleScrollTile(juce::Component& block, const juce::String& caption,
                                                  ModuleActions actions)
{
    HeaderControlRow* row = nullptr;
    if (auto* group = dynamic_cast<ParameterGroup*>(&block))
    {
        row = group->grid.get();
        if (group->blockIndex == int(blocks::Id::nst)) actions.toggleBypass = {};
    }
    else if (auto* page = dynamic_cast<CrossoverRangePage*>(&block))
        row = page->dynGrid.get();
    if (row == nullptr) return nullptr;
    row->setScrollLabel(caption);
    row->setModuleActions(actions, "module-copy-settings", "module-paste-settings");
    return row->getScrollControl();
}

void CrossoverRangePage::groupBlockControls()
{
    for (const auto& block : blocks::descriptions)
    {
        const auto first = std::find_if(rows.begin(), rows.end(), [&] (const auto& row) { return row->blockIndex == int(block.id); });
        if (first == rows.end()) continue;
        const auto last = std::find_if(first, rows.end(), [&] (const auto& row) { return row->blockIndex != int(block.id); });
        const auto insertIndex = first - rows.begin();
        std::vector<std::unique_ptr<RowBase>> members(std::make_move_iterator(first), std::make_move_iterator(last));
        for (auto& member : members)
        {
            for (auto* child : member->getChildren())
            {
                // H2-H8 and IMPACT: two buttons on the first menu line, BYPASS on the second.
                if (block.id == blocks::Id::sat || block.id == blocks::Id::shear)
                    child->getProperties().set("menuFirstRow", 2);
                // LCR: MUTE and BYPASS, one menu line each.
                if (block.id == blocks::Id::lcr) child->getProperties().set("menuStackedRows", true);
            }
            makeTwoRowTile(*member);
        }
        auto group = std::make_unique<ParameterGroup>(block, std::move(members));
        addAndMakeVisible(*group);
        rows.erase(first, last);
        rows.insert(rows.begin() + insertIndex, std::move(group));
    }
}

CrossoverRangePage::CrossoverRangePage(CrossoverModuleComponent& ownerIn,
                                       const size_t rangeIndexIn)
    : owner(ownerIn),
      rangeIndex(rangeIndexIn)
{
    setName("page-" + juce::String(static_cast<int>(rangeIndex) + 1));
    int gainIndex = 0;
    for (const auto& spec : owner.config.rangeControls)
    {
        auto row = makeRow(spec);
        row->label = spec.label;
        row->setName(spec.label);
        row->cellSpan = spec.cellSpan;
        row->startsLine = spec.startsLine;
        row->lastColumn = spec.lastColumn;
        row->blockIndex = spec.blockIndex;
        if (row->blockIndex == int(blocks::Id::gain)) row->gainIndex = gainIndex++;
        addAndMakeVisible(*row);
        rows.push_back(std::move(row));
    }
    if (owner.config.moduleKey == "chain")
    {
        groupBlockControls();
        if (owner.config.getGainOrder) applyGainOrder(owner.config.getGainOrder(rangeIndex));
        bindGainNameDrag();
    }
    if (owner.config.moduleKey == "dyn")
    {
        dynGrid = std::make_unique<HeaderControlRow>(*this);
        dynGrid->attach("dyn", true, true);
        dynGrid->setScrollLabel("DYN");
        for (auto& row : rows) makeTwoRowTile(*row);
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
    // The shell measures the CHAIN modules one by one.
    if (dynGrid == nullptr) return 0;
    const auto width = moduleGridWidth(*this, getWidth());
    return dynGrid->measureModuleControls(width, pinToCorner(*this, collectModuleControls(rows), 4, width,
        int(owner.getProperties().getWithDefault("fillHeight", 0))));
}

void CrossoverRangePage::resized()
{
    if (dynGrid == nullptr) return;
    for (const auto& row : rows) row->setVisible(!row->hiddenForMode);
    dynGrid->layoutModuleControls(getLocalBounds(),
        pinToCorner(*this, collectModuleControls(rows), 4, getWidth(),
                    int(owner.getProperties().getWithDefault("fillHeight", 0))));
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
    const bool hadLayout = !laidOutHidden.empty();
    laidOutHidden = std::move(hidden);
    for (auto* group : groups) group->resized();
    if (dynGrid != nullptr) resized();
    if (hadLayout)
        if (auto* editor = owner.findParentComponentOfClass<AvaAudioProcessorEditor>())
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(editor)]
                { if (safe != nullptr) safe->resized(); });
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

void CrossoverRangePage::listenToParameter(const juce::String& id)
{
    if (std::find(listenedParameterIds.begin(), listenedParameterIds.end(), id) != listenedParameterIds.end()) return;
    listenedParameterIds.push_back(id);
    owner.valueTreeState.addParameterListener(id, this);
}

std::unique_ptr<CrossoverRangePage::RowBase> CrossoverRangePage::makeRow(const CrossoverControlSpec& spec)
{
    if (spec.kind == ControlKind::custom)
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
        return std::make_unique<CustomRow>(std::move(custom));
    }

    const auto idFor = [this](const char* suffix) { return owner.config.makeRangeParameterId(rangeIndex, suffix); };
    const auto policy = owner.config.getControlPolicy(rangeIndex, spec.suffix);
    for (const auto* dependency : policy.dependencies) listenToParameter(idFor(dependency));
    const auto id = idFor(spec.suffix);
    const auto auxiliaryId = policy.metadata.auxiliarySuffix[0] != '\0'
        ? idFor(policy.metadata.auxiliarySuffix) : juce::String {};

    switch (spec.kind)
    {
        case ControlKind::toggle:
            return std::make_unique<ToggleRow>(*this, id, auxiliaryId, spec);
        case ControlKind::choice:
            return std::make_unique<ChoiceRow>(owner, rangeIndex, id, auxiliaryId, spec);
        case ControlKind::time:
        {
            const auto modeId = idFor(policy.metadata.modeSuffix), noteId = idFor(policy.metadata.noteSuffix);
            for (const auto& dependency : {id, modeId, noteId}) listenToParameter(dependency);
            return std::make_unique<TimeRow>(owner, rangeIndex, id, modeId, noteId, spec);
        }
        case ControlKind::readout:
        {
            const auto flipId = idFor(spec.flipSuffix);
            for (const auto& dependency : {id, flipId})
                if (owner.valueTreeState.getParameter(dependency) != nullptr) listenToParameter(dependency);
            return std::make_unique<ReadoutRow>(owner, id, flipId, spec);
        }
        case ControlKind::parameter:
        case ControlKind::custom: break;
    }
    return std::make_unique<ParameterRow>(*this, id, auxiliaryId, spec);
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
            && group->blockIndex == int(blocks::Id::gain))
        { gainGroup = group; gainRows = &group->members; break; }
    const auto first=std::find_if(gainRows->begin(),gainRows->end(),[](const auto& row){return row->gainIndex>=0;});
    if(first==gainRows->end() || size_t(gainRows->end()-first)<order.size()) return;
    const auto last=first+std::ptrdiff_t(order.size());
    std::array<int,ava::modules::chain::gain::count> positions {};
    for(size_t i=0;i<order.size();++i) positions[size_t(order[i])]=int(i);
    std::stable_sort(first,last,[&](const auto& a,const auto& b){return positions[size_t(a->gainIndex)]<positions[size_t(b->gainIndex)];});
    displayedGainOrder=order;
    if (gainGroup != nullptr) gainGroup->resized();
    resized();repaint();
}
void CrossoverRangePage::hideBlocks()
{
    for (auto& row : rows) row->setVisible(false);
}

std::vector<std::pair<int, juce::Component*>> CrossoverRangePage::independentBlocks(juce::Component& parent, int width)
{
    std::vector<std::pair<int, juce::Component*>> result;
    for (auto& row : rows)
    {
        // The stack layout reveals only rows with an active slot. A deleted
        // original module can still have an editor row in this range.
        row->setVisible(false);
        // CHAIN rows are reparented out of CrossoverModuleComponent when
        // shown in MODULES; keep their local-thumb painting policy with them.
        row->getProperties().set("paintRangeLocally", true);
        if (row->getParentComponent() != &parent) parent.addChildComponent(*row);
        if (auto* group = dynamic_cast<ParameterGroup*>(row.get()))
            group->setSize(width, group->getHeightForWidth(width));
        result.emplace_back(row->blockIndex, row.get());
    }
    return result;
}
