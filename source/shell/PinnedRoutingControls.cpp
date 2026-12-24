#include "Editor.h"
#include "InstanceLink.h"
#include "../routing/Panel.h"
#include "ChoiceControl.h"
#include "ViewportScrollControl.h"
#include "ParameterControl.h"
#include "ClipboardTransfer.h"
#include "EditorStateSchema.h"
#include "../routing/State.h"
#include "PinnedRoutingOrder.h"

#include <algorithm>
#include <array>
#include <limits>

namespace
{
std::vector<int> pinnedInstanceIds(const ava::routing::State& topology, const juce::ValueTree& rootState)
{
    std::vector<int> available;
    available.reserve(topology.nodes.size());
    for (const auto& node : topology.nodes)
        if (!node.container) available.push_back(node.id);

    std::vector<int> saved;
    const auto tokens = juce::StringArray::fromTokens(
        rootState.getProperty(shell_editor_ui::key("pinned_routing_order")).toString(), "|", "");
    for (const auto& item : tokens)
    {
        // Old/corrupt presets must never inject invalid routing identifiers.
        const auto id = item.getLargeIntValue();
        if (item.length() <= 10 && item.containsOnly("0123456789")
            && id > 0 && id <= std::numeric_limits<int>::max()
            && item == juce::String(id))
            saved.push_back(static_cast<int>(id));
    }
    return ava::pinned_routing::arrange(available, saved);
}
}

void AvaAudioProcessorEditor::switchPinnedRoutingInstance(const int instanceId)
{
    // A nested editor may be destroyed when a different routing node opens.
    // Do not change the active editor from inside one of its own button callbacks.
    auto* root = getNavigationHost()->getDisplayedUnitView();
    if (root == nullptr) return;
    juce::MessageManager::callAsync(
        [safeRoot = juce::Component::SafePointer<AvaAudioProcessorEditor>(root), instanceId]
        {
            if (safeRoot == nullptr || safeRoot->getNavigationHost()->getDisplayedUnitView() != safeRoot.getComponent()) return;
            // An instance is chosen to see its modules: leave ROUTING, CONNECT or ABOUT.
            safeRoot->getNavigationHost()->getVisibleEditor()->closeViewportPage();
            safeRoot->closeViewportPage();
            const auto state = ava::routing::readState(safeRoot->audioProcessor.getValueTreeState().state);
            if (instanceId == state.rootInstanceId)
            {
                if (safeRoot->activeInstanceId != 0) safeRoot->closeRoutingInstance();
                return;
            }
            const auto found = std::find_if(state.nodes.begin(), state.nodes.end(),
                [instanceId](const auto& node) { return node.id == instanceId && !node.container; });
            if (found == state.nodes.end() || safeRoot->activeInstanceId == instanceId) return;
            safeRoot->openRoutingInstance(instanceId);
        });
}

// A click on the ROUTING page: the instance becomes the shown one, the page stays.
void AvaAudioProcessorEditor::selectRoutingInstance(const int instanceId)
{
    auto* root = getNavigationHost()->getDisplayedUnitView();
    if (root == nullptr) return;
    // The clicked tile may belong to an instance editor that is replaced here.
    juce::MessageManager::callAsync(
        [safeRoot = juce::Component::SafePointer<AvaAudioProcessorEditor>(root), instanceId]
        {
            if (safeRoot == nullptr) return;
            auto* host = safeRoot->getNavigationHost();
            if (host->getDisplayedUnitView() != safeRoot.getComponent()) return;
            const auto state = ava::routing::readState(safeRoot->audioProcessor.getValueTreeState().state);
            const auto current = safeRoot->activeInstanceId != 0 ? safeRoot->activeInstanceId : state.rootInstanceId;
            if (instanceId == current) return;
            if (instanceId == state.rootInstanceId) safeRoot->closeRoutingInstance();
            else
            {
                if (std::none_of(state.nodes.begin(), state.nodes.end(),
                        [instanceId](const auto& node) { return node.id == instanceId && !node.container; })) return;
                safeRoot->closeViewportPage();
                safeRoot->openRoutingInstance(instanceId);
            }
            auto* visible = host->getVisibleEditor();
            visible->showUnitPage(UnitPage::routing);
            if (visible->routingPanel == nullptr) return;
            visible->routingPanel->restoreUiState(); // the same place of the graph
            if (auto* tile = visible->routingPanel->findInstanceTile(instanceId))
                visible->showControlMenu(*tile);
        });
}

void AvaAudioProcessorEditor::bindPinnedNavigationDrag(BoxTextButton& tile, const uint64_t id)
{
    tile.setDragRequiresControl(false);
    tile.setDragFromNameOnly(true);
    tile.onControlDragStarted = [this, id, button = &tile]
    {
        pinnedRoutingDragSourceId = id;
        for (auto& item : pinnedRoutingButtons)
        {
            item->getProperties().set("routing.instance.dragging", item.get() == button);
            item->repaint();
        }
        juce::Component::beginDragAutoRepeat(40);
    };
    tile.onControlDrag = [this, id](const juce::MouseEvent& event, bool released)
    {
        handlePinnedRoutingDrag(id, event, released);
    };
}

void AvaAudioProcessorEditor::handlePinnedRoutingDrag(const uint64_t sourceId,
    const juce::MouseEvent& event, const bool released)
{
    if (sourceId != pinnedRoutingDragSourceId || pinnedRoutingButtons.empty()) return;

    // Match the DOCK/MODULES interaction: rearrange the actual tiles as the
    // pointer crosses each position. There is no extra insertion stripe.
    if (!released && pinnedRoutingViewport.isVisible())
    {
        const auto inViewport = pinnedRoutingViewport.getLocalPoint(event.eventComponent, event.getPosition());
        const auto limit = juce::jmax(0, pinnedRoutingContent.getWidth() - pinnedRoutingViewport.getWidth());
        const int edge = juce::jmax(8, getUiGap(*this) * 2);
        const int step = juce::jmax(4, getUiGap(*this));
        int nextX = pinnedRoutingViewport.getViewPositionX();
        if (inViewport.y >= 0 && inViewport.y < pinnedRoutingViewport.getHeight())
        {
            if (inViewport.x >= 0 && inViewport.x < edge) nextX -= step;
            else if (inViewport.x < pinnedRoutingViewport.getWidth()
                     && inViewport.x >= pinnedRoutingViewport.getWidth() - edge) nextX += step;
        }
        pinnedRoutingViewport.setViewPosition(juce::jlimit(0, limit, nextX), 0);
    }

    const auto position = pinnedRoutingContent.getLocalPoint(event.eventComponent, event.getPosition());
    const int count = int(pinnedRoutingButtonIds.size());
    const auto source = std::find(pinnedRoutingButtonIds.begin(), pinnedRoutingButtonIds.end(), sourceId);
    if (source == pinnedRoutingButtonIds.end()) return;
    const int sourceIndex = int(std::distance(pinnedRoutingButtonIds.begin(), source));

    if (!released && position.y >= 0 && position.y < pinnedRoutingContent.getHeight())
    {
        const int firstX = pinnedRoutingButtons.front()->getX();
        const int side = getSquareControlSize(*this);
        const int step = side + getUiGap(*this);
        const int targetIndex = juce::jlimit(0, count - 1,
            (position.x - firstX + side / 2) / juce::jmax(1, step));
        if (sourceIndex != targetIndex)
        {
            // unique_ptr moves preserve the source button under the mouse,
            // including the MUTE callback and its parameter ID.
            ava::pinned_routing::moveToIndex(pinnedRoutingButtons, sourceIndex, targetIndex);
            ava::pinned_routing::moveToIndex(pinnedRoutingButtonIds, sourceIndex, targetIndex);
            for (int i = 0, x = firstX; i < count; ++i, x += step)
                pinnedRoutingButtons[size_t(i)]->setBounds(x, 0, side, tileHeightForRows(2));
        }
    }

    if (!released) return;
    pinnedRoutingDragSourceId = 0;
    juce::Component::beginDragAutoRepeat(0);
    for (auto& button : pinnedRoutingButtons)
    {
        button->getProperties().set("routing.instance.dragging", false);
        button->repaint();
    }

    // Defer writing state until after the source BoxTextButton::mouseUp.
    // Sorting is presentational; no routing graph or parameter changes.
    if (unitNavigation)
    {
        juce::MessageManager::callAsync(
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), ids = pinnedRoutingButtonIds]
            { if (safe != nullptr) safe->persistPinnedUnitOrder(ids); });
        return;
    }

    const auto session = getDisplayedUnitView()->audioProcessor.getLinkSessionId();
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), ids = pinnedRoutingButtonIds, session]
        {
            if (safe != nullptr && !safe->unitNavigation
                && safe->getDisplayedUnitView()->audioProcessor.getLinkSessionId() == session)
                safe->persistPinnedInstanceOrder(ids);
        });
}

void AvaAudioProcessorEditor::persistPinnedInstanceOrder(const std::vector<uint64_t>& ids)
{
    if (unitNavigation) return;
    auto* unit = getDisplayedUnitView();
    auto& rootState = unit->getRootWindowState();
    const auto topology = ava::routing::readState(rootState);
    std::vector<int> available, order;
    for (const auto& node : topology.nodes)
        if (!node.container) available.push_back(node.id);
    order.reserve(ids.size());
    for (const auto id : ids) order.push_back(static_cast<int>(id));
    const auto reconciled = ava::pinned_routing::arrange(available, order);
    if (reconciled != pinnedInstanceIds(topology, rootState))
    {
        juce::StringArray tokens;
        for (const auto id : reconciled) tokens.add(juce::String(id));
        rootState.setProperty(shell_editor_ui::key("pinned_routing_order"), tokens.joinIntoString("|"), nullptr);
        unit->audioProcessor.notifyHostOfStateChange();
    }
    refreshPinnedRoutingStrip();
}

void AvaAudioProcessorEditor::movePinnedInstanceByStep(uint64_t id, int delta)
{
    if (unitNavigation || pinnedRoutingDragSourceId != 0) return;
    auto order = pinnedRoutingButtonIds;
    const auto found = std::find(order.begin(), order.end(), id);
    if (found == order.end()) return;
    const auto from = int(found - order.begin());
    if (ava::pinned_routing::moveToIndex(order, from, from + delta)) persistPinnedInstanceOrder(order);
}

void AvaAudioProcessorEditor::refreshPinnedRoutingStrip()
{
    // Do not restore the persisted order halfway through a drag gesture.
    if (pinnedRoutingDragSourceId != 0 || pinnedRoutingContent.isMouseButtonDown(true)) return;
    // The compact dock has no pinned routing strip. Keep its existing tiles
    // untouched until the expanded geometry has been calculated again.
    if (getNavigationHost() != this || isDockOnly()) return;
    const auto own = audioProcessor.getLinkSessionId();
    if (foreignUnitEditor != nullptr
        && InstanceLinkRegistry::instance().isUnitOffline(foreignUnitEditor->audioProcessor.getLinkSessionId()))
    {
        selectUnit(own);
        return;
    }
    if (unitNavigation) { refreshPinnedUnitStrip(); return; }

    auto* unit = getDisplayedUnitView();
    const auto topology = ava::routing::readState(unit->getRootWindowState());
    const auto selected = unit->activeInstanceId != 0 ? unit->activeInstanceId : topology.rootInstanceId;
    const auto orderedIds = pinnedInstanceIds(topology, unit->getRootWindowState());
    const int gap = getUiGap(*this);
    const int side = getSquareControlSize(*this);
    const int firstX = 0; // The optional SCROLL slot is outside this content viewport.
    juce::String signature = "I:" + juce::String(static_cast<juce::int64>(unit->audioProcessor.getLinkSessionId()))
        + ":" + juce::String(shell_editor_ui::zoomStep(getWindowGeometryState()));
    for (const auto id : orderedIds)
        signature << "|" << id << ":" << ava::routing::getDisplayName(topology, id);
    if (signature == pinnedRoutingSignature)
    {
        size_t index = 0;
        for (const auto id : orderedIds)
        {
            if (index < pinnedRoutingButtons.size())
            {
                auto& button = *pinnedRoutingButtons[index];
                button.setSelectionHighlighted(id == selected);
                // These switches read parameters directly rather than using
                // attachments. A peer automation change must repaint an
                // otherwise unchanged tile as well as update its audio state.
                button.refreshBottomIndicatorStates();
            }
            ++index;
        }
        // Geometry and stacking are owned by actual layout/visibility changes.
        // Polling a stable routing topology must not invalidate the editor.
        // Keep the value-only sync for external changes in scroll extent.
        syncPinnedRoutingScrollControl();
        return;
    }
    pinnedRoutingSignature = signature;
    if (pinnedRoutingDragSourceId != 0)
        juce::Component::beginDragAutoRepeat(0);
    pinnedRoutingDragSourceId = 0;

    const int previousScrollX = pinnedRoutingViewport.getViewPositionX();
    pinnedRoutingContent.removeAllChildren();
    pinnedRoutingButtons.clear();
    pinnedRoutingButtonIds.clear();
    int x = firstX;
    const auto unitView = juce::Component::SafePointer<AvaAudioProcessorEditor>(unit);
    for (const auto id : orderedIds)
    {
        const auto label = ava::routing::getDisplayName(topology, id);
        auto button = std::make_unique<BoxTextButton>();
        button->setButtonText(label);
        button->setTextJustification(juce::Justification::centred);
        button->getProperties().set("routingPinnedTile", true);
        button->setSelectionHighlighted(id == selected);
        button->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
        bindPinnedNavigationDrag(*button, static_cast<uint64_t>(id));
        button->onClick = [this, id, unitView]
        {
            if (unitView != nullptr && !unitNavigation && getDisplayedUnitView() == unitView.getComponent())
                switchPinnedRoutingInstance(id);
        };
        const auto bindSwitch = [this, id, unitView, tile = button.get()](int index, const char* parameterId, const char* switchLabel)
        {
            const auto targetId = ava::routing::parameterTargetId(id, parameterId);
            tile->setBottomIndicator(index, {
                [this, targetId, unitView] {
                    if (unitView == nullptr || getDisplayedUnitView() != unitView.getComponent()) return -1;
                    auto* parameter = unitView->audioProcessor.findHostSlotTarget(targetId);
                    return parameter != nullptr ? (parameter->getValue() >= 0.5f ? 1 : 0) : -1;
                },
                [this, targetId, unitView](bool enabled) {
                    if (unitView == nullptr || getDisplayedUnitView() != unitView.getComponent()) return;
                    if (auto* parameter = unitView->audioProcessor.findHostSlotTarget(targetId)) {
                        parameter->beginChangeGesture();
                        parameter->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
                        parameter->endChangeGesture();
                    }
                },
                [targetId, unitView]() -> HostSlotGesture::Assignment {
                    return [targetId, unitView] { return unitView != nullptr ? unitView->handleHostSlotAssignRequest(targetId)
                        : ava::HostSlotAssignmentResult::unchanged; };
                }
            }, switchLabel);
        };
        bindSwitch(0, AvaAudioProcessor::paramInstanceMuteId, "MUTE");
        const auto bindMove = [this, id, unitView, tile = button.get()](int index, int delta, const char* caption)
        {
            tile->setBottomIndicator(index, {
                [this, id, unitView, delta]
                {
                    if (unitNavigation || unitView == nullptr || getDisplayedUnitView() != unitView.getComponent()) return -1;
                    const auto found = std::find(pinnedRoutingButtonIds.begin(), pinnedRoutingButtonIds.end(), static_cast<uint64_t>(id));
                    if (found == pinnedRoutingButtonIds.end()) return -1;
                    const auto to = int(found - pinnedRoutingButtonIds.begin()) + delta;
                    return juce::isPositiveAndBelow(to, int(pinnedRoutingButtonIds.size())) ? 0 : -1;
                },
                [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), id, unitView, delta](bool)
                {
                    juce::MessageManager::callAsync([safe, id, unitView, delta]
                    {
                        if (safe != nullptr && !safe->unitNavigation && unitView != nullptr
                            && safe->getDisplayedUnitView() == unitView.getComponent())
                            safe->movePinnedInstanceByStep(static_cast<uint64_t>(id), delta);
                    });
                }
            }, caption);
        };
        bindMove(1, -1, "TOL");
        bindMove(2, 1, "TOR");
        button->getProperties().set("tileRows", 2);
        button->getProperties().set("menuOnlyFooter", true);
        button->setBounds(x, 0, side, tileHeightForRows(2));
        pinnedRoutingContent.addAndMakeVisible(*button);
        pinnedRoutingButtons.push_back(std::move(button));
        pinnedRoutingButtonIds.push_back(static_cast<uint64_t>(id));
        x += side + gap;
    }
    updatePinnedSearchPosition();
    pinnedRoutingViewport.setViewPosition(previousScrollX, 0);
    syncPinnedRoutingScrollControl();
}

void AvaAudioProcessorEditor::syncPinnedRoutingScrollControl()
{
    if (pinnedRoutingScrollControl == nullptr) return;
    pinnedRoutingScrollControl->setTitleText(unitNavigation ? "UNITS" : "INSTS");
    viewport_scroll::sync(*pinnedRoutingScrollControl, pinnedRoutingViewport,
                          viewport_scroll::Axis::horizontal);
}

void AvaAudioProcessorEditor::toggleUnitNavigation()
{
    if (getNavigationHost() != this) return;
    if (pinnedRoutingDragSourceId != 0) return;
    if (unitNavigation) unitNavigationScroll = pinnedRoutingViewport.getViewPositionX();
    else instanceNavigationScroll = pinnedRoutingViewport.getViewPositionX();
    unitNavigation = !unitNavigation;
    pinnedRoutingSignature.clear();
    refreshPinnedRoutingStrip();
    pinnedRoutingViewport.setViewPosition(unitNavigation ? unitNavigationScroll : instanceNavigationScroll, 0);
    syncPinnedRoutingScrollControl();
}

void AvaAudioProcessorEditor::persistPinnedUnitOrder(const std::vector<uint64_t>& ids)
{
    const auto units = InstanceLinkRegistry::instance().navigationUnits(audioProcessor.getLinkSessionId());
    juce::StringArray ordered;
    for (const auto id : ids)
    {
        const auto item = std::find_if(units.begin(), units.end(),
            [id](const auto& unit) { return unit.id == id; });
        if (item != units.end() && shell_editor_ui::validPinnedUnitIdentity(item->uuid)
            && !ordered.contains(item->uuid)) ordered.add(item->uuid);
    }
    auto& state = audioProcessor.getValueTreeState().state;
    const auto encoded = ordered.joinIntoString("|");
    if (encoded.length() <= 32768 && state.getProperty(shell_editor_ui::pinnedUnitOrderKey).toString() != encoded)
    {
        state.setProperty(shell_editor_ui::pinnedUnitOrderKey, encoded, nullptr);
        audioProcessor.notifyHostOfStateChange();
    }
    if (unitNavigation) refreshPinnedRoutingStrip();
}

void AvaAudioProcessorEditor::movePinnedUnitByStep(uint64_t id, int delta)
{
    if (!unitNavigation || pinnedRoutingDragSourceId != 0) return;
    auto order = pinnedRoutingButtonIds;
    const auto found = std::find(order.begin(), order.end(), id);
    if (found == order.end()) return;
    const auto from = int(found - order.begin()), to = from + delta;
    if (ava::pinned_routing::moveToIndex(order, from, to)) persistPinnedUnitOrder(order);
}

void AvaAudioProcessorEditor::refreshPinnedUnitStrip()
{
    auto& registry = InstanceLinkRegistry::instance();
    const auto own = audioProcessor.getLinkSessionId();
    const auto selected = getDisplayedUnitView()->audioProcessor.getLinkSessionId();
    const auto available = registry.navigationUnits(own);
    const auto saved = juce::StringArray::fromTokens(audioProcessor.getValueTreeState().state
        .getProperty(shell_editor_ui::pinnedUnitOrderKey).toString(), "|", "");
    const auto units = ava::pinned_routing::arrangeByIdentity(available, saved,
        [](const auto& unit) { return unit.uuid; });

    // UNIT number / host track number / FX chain slot. Selection and ordering still use the
    // unique session ID, even when two AVA units share the same label.
    juce::String signature = "U:";
    for (const auto& item : units)
        signature << "|" << juce::String(static_cast<juce::int64>(item.id)) << ":" << item.number
                  << ":" << item.trackNumber << ":" << item.chainPosition << ":" << int(item.canSetBypass);
    if (signature == pinnedRoutingSignature)
    {
        for (size_t i = 0; i < units.size() && i < pinnedRoutingButtons.size(); ++i)
        {
            auto& tile = *pinnedRoutingButtons[i];
            tile.setEnabled(!units[i].offline);
            tile.setSelectionHighlighted(!units[i].offline && units[i].id == selected);
            tile.refreshBottomIndicatorStates();
        }
        syncPinnedRoutingScrollControl();
        return;
    }
    // Avoid deleting the button currently handling a mouse gesture when a
    // unit appears, disappears, or changes its number during that gesture.
    if (pinnedRoutingContent.isMouseButtonDown(true)) return;
    pinnedRoutingSignature = signature;
    const auto scroll = pinnedRoutingViewport.getViewPositionX();
    pinnedRoutingContent.removeAllChildren();
    pinnedRoutingButtons.clear();
    pinnedRoutingButtonIds.clear();
    const auto side = getSquareControlSize(*this), gap = getUiGap(*this);
    int x = 0;
    for (const auto& item : units)
    {
        auto tile = std::make_unique<BoxTextButton>();
        const auto track = item.trackNumber >= 0 ? juce::String(item.trackNumber).paddedLeft('0', 2)
                                                 : juce::String("--");
        const auto position = item.chainPosition >= 1 ? juce::String(item.chainPosition) : juce::String("-");
        tile->setButtonText(InstanceLinkRegistry::formatUnitNumber(item.number) + "/" + track + "/" + position);
        tile->setTextJustification(juce::Justification::centred);
        tile->getProperties().set("routingPinnedTile", true);
        tile->getProperties().set("unitNavigationTile", true);
        tile->getProperties().set("disableDockSelection", true);
        tile->setEnabled(!item.offline);
        tile->setSelectionHighlighted(!item.offline && item.id == selected);
        ValueBoxComponent::BottomIndicator bp;
        bp.read = [id = item.id] { return InstanceLinkRegistry::instance().unitHostBypass(id); };
        if (item.canSetBypass)
            bp.write = [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), id = item.id](bool bypass)
            {
                juce::MessageManager::callAsync([safe, id, bypass]
                {
                    if (safe != nullptr && safe->unitNavigation)
                        InstanceLinkRegistry::instance().setUnitHostBypass(safe->audioProcessor, id, bypass);
                });
            };
        tile->setBottomIndicator(0, std::move(bp), "BYPASS");
        const auto bindMove = [this, id = item.id, button = tile.get()](int index, int delta, const char* label)
        {
            button->setBottomIndicator(index, {
                [this, id, delta]
                {
                    if (!unitNavigation) return -1;
                    const auto found = std::find(pinnedRoutingButtonIds.begin(), pinnedRoutingButtonIds.end(), id);
                    if (found == pinnedRoutingButtonIds.end()) return -1;
                    const auto to = int(found - pinnedRoutingButtonIds.begin()) + delta;
                    return juce::isPositiveAndBelow(to, int(pinnedRoutingButtonIds.size())) ? 0 : -1;
                },
                [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), id, delta](bool)
                {
                    juce::MessageManager::callAsync([safe, id, delta]
                    { if (safe != nullptr) safe->movePinnedUnitByStep(id, delta); });
                }
            }, label);
        };
        bindMove(1, -1, "TOL");
        bindMove(2, 1, "TOR");
        tile->setClickOnRelease(BoxTextButton::ClickOnRelease::withoutFlash);
        bindPinnedNavigationDrag(*tile, item.id);
        tile->onClick = [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(this), id = item.id]
        {
            juce::MessageManager::callAsync([safe, id] { if (safe != nullptr && safe->unitNavigation) safe->selectUnit(id); });
        };
        tile->getProperties().set("tileRows", 2);
        tile->getProperties().set("menuOnlyFooter", true);
        tile->setBounds(x, 0, side, tileHeightForRows(2));
        pinnedRoutingContent.addAndMakeVisible(*tile);
        pinnedRoutingButtons.push_back(std::move(tile));
        pinnedRoutingButtonIds.push_back(item.id);
        x += side + gap;
    }
    updatePinnedSearchPosition();
    pinnedRoutingViewport.setViewPosition(scroll, 0);
    syncPinnedRoutingScrollControl();
}

void AvaAudioProcessorEditor::refreshNavigationView()
{
    if (getNavigationHost() != this) return;
    refreshPinnedRoutingStrip();
    updatePinnedSearchPosition();
    if (controlSearchPanel != nullptr)
    {
        controlSearchPanel->refreshMatches(true);
    }
    raisePinnedControls();
    repaint();
}

void AvaAudioProcessorEditor::selectUnit(uint64_t session)
{
    if (getNavigationHost() != this) return;
    const auto own = audioProcessor.getLinkSessionId();
    if (session == getDisplayedUnitView()->audioProcessor.getLinkSessionId()) return;
    if (session != own && InstanceLinkRegistry::instance().isUnitOffline(session)) return;
    std::unique_ptr<AvaAudioProcessorEditor> replacement;
    if (session != own)
    {
        const bool found = InstanceLinkRegistry::instance().visitUnit(own, session,
            [&](AvaAudioProcessor& processor)
            {
                replacement = std::make_unique<AvaAudioProcessorEditor>(processor, 0, nullptr, this);
            });
        if (!found) return;
    }
    // The shared SEARCH and fixed row are never removed or reconstructed.
    getVisibleEditor()->dismissTextPrompt();
    auto previous = std::move(foreignUnitEditor);
    if (previous != nullptr) previous->setVisible(false);
    foreignUnitEditor = std::move(replacement);
    if (foreignUnitEditor != nullptr)
    {
        addAndMakeVisible(*foreignUnitEditor);
        foreignUnitEditor->setBounds(getLocalBounds());
    }
    previous.reset();
    // Navigate to the regular page on a newly selected UNIT, not a restored
    // ABOUT popup that would hide the fixed navigation/search row.
    if (auto* visible = getVisibleEditor(); visible->unitPage != UnitPage::main)
        visible->showUnitPage(UnitPage::main);
    if (pinnedRoutingDragSourceId != 0)
    {
        pinnedRoutingDragSourceId = 0;
        juce::Component::beginDragAutoRepeat(0);
    }
    pinnedRoutingSignature.clear();
    instanceNavigationScroll = 0;
    resized();
    refreshNavigationView();
}

void AvaAudioProcessorEditor::releaseForeignUnitView()
{
    // Invoked before the viewed processor destroys its state, under the UI
    // lock. Never defer this destruction to a later timer callback.
    if (foreignViewHost != nullptr && foreignViewHost->foreignUnitEditor.get() == this)
    {
        auto* host = foreignViewHost;
        host->selectUnit(host->audioProcessor.getLinkSessionId());
    }
}
