#include "Editor.h"
#include "PresetSection.h"
#include "ViewportScrollControl.h"
#include "FilterSection.h"
#include "../crossover/Editor.h"
#include "Metrics.h"
#include "ModuleCatalog.h"
#include "EditorSetup.h"
#include "../routing/Panel.h"
#include "OscPanel.h"
#include "EditorStateSchema.h"

#include <algorithm>

namespace
{
constexpr int frameShadowReach = 12;

// A viewport clips the tile itself, not the shadow of a fully visible edge.
// Keep the original frame as the shadow caster. If an edge has scrolled out
// of view, clip that side strictly rather than exposing its hidden shadow.
juce::Rectangle<int> shadowClipForFrame(juce::Rectangle<int> area,
                                        juce::Rectangle<int> frame)
{
    const auto left = area.getX() - (frame.getX() >= area.getX() ? frameShadowReach : 0);
    const auto top = area.getY() - (frame.getY() >= area.getY() ? frameShadowReach : 0);
    const auto right = area.getRight() + (frame.getRight() <= area.getRight() ? frameShadowReach : 0);
    const auto bottom = area.getBottom() + (frame.getBottom() <= area.getBottom() ? frameShadowReach : 0);
    return {left, top, right - left, bottom - top};
}

struct FrameShadowTarget
{
    juce::Rectangle<int> frame;       // Complete frame, in editor coordinates.
    juce::Rectangle<int> visible;     // Only the on-screen portion of this frame.
    juce::Rectangle<int> viewportClip; // Only cut off edges hidden by scrolling.
    const juce::Component* owner = nullptr;
};

void paintControlFrameShadows(juce::Graphics& graphics, juce::Component& root,
                              const juce::Component* prompt,
                              const std::function<bool(const juce::Component&)>& include = {})
{
    const auto foreground = getForegroundOccluders(root);
    const auto editorBounds = root.getLocalBounds().reduced(2);
    if (editorBounds.isEmpty()) return;

    static const juce::Identifier compensationKey("routingCompensationButton");
    const auto dirtyBounds = graphics.getClipBounds();
    std::vector<FrameShadowTarget> frames;
    frames.reserve(96);

    // Collect before painting so shadows are excluded from ALL visible frames,
    // not just the frame that casts the shadow. This removes black strips over
    // adjacent controls when tight gaps or partially scrolled tiles overlap.
    const auto visit = [&](const auto& self, juce::Component& item) -> void
    {
        if (!item.isVisible() || (include && !include(item))) return;
        if (bool(item.getProperties().getWithDefault("embeddedValueRow", false))
            && !bool(item.getProperties().getWithDefault("moduleCatalogTile", false))) return;
        const auto visible = getVisibleControlBounds(item, root);
        if (visible.isEmpty()) return;

        const auto add = [&](juce::Rectangle<int> localBounds)
        {
            const auto frame = root.getLocalArea(&item, localBounds).reduced(1);
            const auto visibleFrame = frame.getIntersection(visible);
            if (frame.isEmpty() || visibleFrame.isEmpty()) return;

            auto viewportClip = editorBounds;
            for (auto* ancestor = item.getParentComponent(); ancestor != nullptr && ancestor != &root;
                 ancestor = ancestor->getParentComponent())
            {
                const auto* viewport = dynamic_cast<const juce::Viewport*>(ancestor);
                if (viewport == nullptr) continue;

                const auto area = root.getLocalArea(viewport, viewport->getLocalBounds());
                viewportClip = viewportClip.getIntersection(shadowClipForFrame(area, frame));
            }
            if (viewportClip.isEmpty()
                || !dirtyBounds.intersects(frame.expanded(frameShadowReach)
                                                       .getIntersection(viewportClip)))
                return;
            frames.push_back({frame, visibleFrame, viewportClip, &item});
        };

        if (const auto* slots = dynamic_cast<const DockSlotContent*>(&item))
            for (const auto& cell : slots->getEmptySlots()) add(cell);

        const auto* button = dynamic_cast<const BoxTextButton*>(&item);
        if (button != nullptr && !bool(button->getProperties().getWithDefault(compensationKey, false)))
            add(item.getLocalBounds());
        else if (dynamic_cast<const SquareTextLabel*>(&item) != nullptr
                 || bool(item.getProperties().getWithDefault("emptyModuleCell", false)))
            add(item.getLocalBounds());

        if (dynamic_cast<const ParameterField*>(&item) != nullptr)
        {
            for (auto* child : item.getChildren())
                if (auto* value = dynamic_cast<ValueBoxComponent*>(child); value != nullptr && value->isVisible())
                    add(item.getLocalArea(value, value->getValueBounds()));
        }
        else if (const auto* value = dynamic_cast<const ValueBoxComponent*>(&item);
                 value != nullptr && value->findParentComponentOfClass<ParameterField>() == nullptr)
            add(value->getValueBounds());

        for (auto* child : item.getChildren()) self(self, *child);
    };
    visit(visit, root);
    if (frames.empty()) return;

    // Collect prompt occlusion once. The same rectangles will be subtracted
    // from each local shadow region, without modifying the native graphics
    // clip for every frame in the scene.
    std::vector<juce::Rectangle<int>> promptMasks;
    if (prompt != nullptr && prompt->isVisible())
    {
        const auto collectPrompt = [&](const auto& self, const juce::Component& item) -> void
        {
            if (!item.isVisible()) return;
            if (item.isOpaque() || dynamic_cast<const ReliefTextEditor*>(&item) != nullptr)
            {
                const auto bounds = getVisibleControlBounds(item, root);
                if (!bounds.isEmpty()) promptMasks.push_back(bounds);
                return;
            }
            for (const auto* child : item.getChildren()) self(self, *child);
        };
        collectPrompt(collectPrompt, *prompt);
    }

    struct ForegroundMask
    {
        const juce::Component* component;
        juce::Rectangle<int> bounds;
        bool useActualFrames;
    };
    std::vector<ForegroundMask> masks;
    masks.reserve(foreground.size());
    for (const auto* cover : foreground)
    {
        const auto bounds = getVisibleControlBounds(*cover, root);
        if (bounds.isEmpty()) continue;
        const bool transparentContainer = !cover->isOpaque()
            && (dynamic_cast<const QuickAccessStrip*>(cover) != nullptr
                || dynamic_cast<const juce::Viewport*>(cover) != nullptr);
        const bool framedControl = !cover->isOpaque()
            && std::any_of(frames.begin(), frames.end(), [cover](const auto& frame)
                { return frame.owner == cover; });
        masks.push_back({cover, bounds, transparentContainer || framedControl});
    }

    for (const auto& target : frames)
    {
        const auto reach = target.frame.expanded(frameShadowReach);
        const auto area = reach.getIntersection(target.viewportClip)
                               .getIntersection(editorBounds).getIntersection(dirtyBounds);
        if (area.isEmpty()) continue;
        juce::RectangleList<int> clip;
        clip.add(area);
        // Equivalent to the old common frame exclusion, restricted to this
        // caster's local region. Never paint onto any other visible frame.
        for (const auto& other : frames)
            if (area.intersects(other.visible)) clip.subtract(other.visible);
        for (const auto& bounds : promptMasks)
            if (area.intersects(bounds)) clip.subtract(bounds);

        // Preserve the original transparent-container/foreground rules.
        for (const auto& mask : masks)
        {
            const auto* cover = mask.component;
            if (cover == target.owner || cover->isParentOf(target.owner)) continue;
            if (mask.useActualFrames && !target.frame.intersects(mask.bounds)) continue;
            if (area.intersects(mask.bounds)) clip.subtract(mask.bounds);
        }
        if (clip.isEmpty()) continue;
        const juce::Graphics::ScopedSaveState controlClip(graphics);
        // Intersect, rather than replace, the actual JUCE dirty region.
        if (graphics.reduceClipRegion(clip))
        {
            ava::ui_pixel_context::applyScrollOverlayCorrection(graphics, *target.owner, root);
            ava::ui_svg::paintControlFrameShadow(graphics, target.frame);
        }
    }
}

}

void AvaAudioProcessorEditor::paint(juce::Graphics& g)
{
    paintPluginBackground(g, getLocalBounds());
}

void AvaAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    ava::manual_text::Scope manualText(*this);
    const auto paintOuterFrame = [this, &g]
    {
        const auto bounds = getLocalBounds();
        constexpr int thickness = 2;
        if (bounds.getWidth() < thickness * 2 || bounds.getHeight() < thickness * 2) return;
        ava::ui_svg::stroke(g, ava::ui_svg::Element::pluginFrame,
                            bounds.toFloat().reduced(float(thickness) * 0.5f),
                            juce::Colour(0xff222222), float(thickness));
    };
    if (getVisibleEditor() != this)
    {
        // The nested editor paints its own page shadows. The fixed INSTS
        // row belongs to this editor, so it still needs its own overlay pass.
        const auto isPinned = [this](const juce::Component& item)
        {
            if (&item == this) return true;
            for (auto* pin : std::array<const juce::Component*, 3>{
                     &pinnedRoutingViewport, pinnedRoutingScrollControl.get(), &pinnedCorner})
                if (pin != nullptr && (&item == pin || pin->isParentOf(&item))) return true;
            return false;
        };
        paintControlFrameShadows(g, *this, textPromptOverlay.get(), isPinned);
        ValueBoxComponent::paintRangeActivityOverlays(g, *this, isPinned);
        paintOuterFrame();
        paintControlHelpOverlay(g);
        return;
    }
    paintControlFrameShadows(g, *this, textPromptOverlay.get());
    const auto modulePageVisible = !hasUnitPage();
    {
    const juce::Graphics::ScopedSaveState saved(g);
    // Arrangement rows are intentionally not opaque. Do not paint the module's
    // range indicators over their surface during the editor's overlay pass.
    // The scrolling module viewport remains outside this clipped region.
    if (textPromptOverlay != nullptr
        && bool(textPromptOverlay->getProperties().getWithDefault("hidesModuleContent", false))
        && !bool(textPromptOverlay->getProperties().getWithDefault("paintControlIndicators", false)))
        g.excludeClipRegion(getModuleViewportBounds().expanded(0, 2 * getUiGap(*this)));
    ValueBoxComponent::paintRangeIndicators(g, *this, [this, modulePageVisible] (const juce::Component& component)
    {
        return &component != &quickAccessStrip
            && (modulePageVisible || (&component != crossoverEditor.get() && &component != blockChainModuleEditor.get()
                && &component != dynModuleEditor.get() && &component != &filterViewport));
    });
    // Includes DOCK, whose own layer clips to the tile viewport.
    ValueBoxComponent::paintRangeActivityOverlays(g, *this, [this, modulePageVisible] (const juce::Component& component)
    {
        return modulePageVisible || (&component != crossoverEditor.get() && &component != blockChainModuleEditor.get()
            && &component != dynModuleEditor.get() && &component != &filterViewport);
    });
    if (searchFlashOn)
        if (auto* target = searchFlashTarget.getComponent(); target != nullptr && target->isShowing())
        {
            auto region = getLocalArea(target, target->getLocalBounds());
            auto clip = unitPage == UnitPage::linking
                    ? linkingViewport.getBounds()
                    : filterViewport.getBounds();
            for (auto* row : getHeaderRows())
                if (row != nullptr && row->isParentOf(target))
                    clip = getLocalArea(row, row->getLocalBounds());
            if (unitPage == UnitPage::linking && slotsRow.content.isParentOf(target))
                clip = clip.getIntersection(getLocalArea(&slotsRow.viewport, slotsRow.viewport.getLocalBounds()));
            if (unitPage == UnitPage::linking && linkingRow.content.isParentOf(target))
                clip = clip.getIntersection(getLocalArea(&linkingRow.viewport, linkingRow.viewport.getLocalBounds()));
            if (!clip.isEmpty() && clip.intersects(region))
            {
                const juce::Graphics::ScopedSaveState searchFlashClip(g);
                g.reduceClipRegion(clip);
                ava::ui_pixel_context::applyScrollOverlayCorrection(g, *target, *this);
                const auto colour = ava::ui_svg::paletteColour(ava::ui_svg::Palette::searchFlash);
                const auto bounds = region.toFloat();
                ava::ui_svg::fill(g, ava::ui_svg::Element::controlBackground, bounds, colour.withMultipliedAlpha(0.2f),
                                  ava::ui_svg::ColourSource::state);
                ava::ui_svg::stroke(g, ava::ui_svg::Element::controlFrame, bounds.reduced(1.0f), colour, 2.0f,
                                    ava::ui_svg::ColourSource::state);
            }
        }
    }
    // This is the final editor overlay so child panels cannot cover the
    // two-pixel #222222 plugin frame. It does not change window dimensions.
    paintOuterFrame();
    paintControlHelpOverlay(g);
}

int AvaAudioProcessorEditor::getActiveFilterContentHeight() const
{
    return moduleContent.getHeight();
}

void AvaAudioProcessorEditor::applyPromptVisibility()
{
    if (textPromptOverlay != nullptr
        && bool(textPromptOverlay->getProperties().getWithDefault("hidesModuleContent", false)))
    {
        for (auto* component : { blockChainModuleEditor.get(), dynModuleEditor.get() })
            if (component != nullptr) component->setVisible(false);
        filterViewport.setVisible(false);
        updateMainHeaderVisibility();
    }
}

void AvaAudioProcessorEditor::raisePinnedControls()
{
    std::array<juce::Component*, 5> ordered {};
    int count = 0;
    for (auto* component : std::array<juce::Component*, 5>{
             &pinnedRoutingViewport, pinnedRoutingScrollControl.get(),
             controlSearchPanel != nullptr ? &controlSearchPanel->getResultsZone() : nullptr, &pinnedCorner, controlSearchPanel.get()})
        if (component != nullptr && component->isVisible() && component->getParentComponent() == this)
            ordered[size_t(count++)] = component;
    if (count == 0) return;
    const auto isUpperOverlay = [this](const juce::Component* child)
    {
        if (child == windowDragHandle.get() || child == textPromptOverlay.get()
            || child->getName() == "text-edit-context-menu") return true;
        return std::any_of(suspendedPromptOverlays.begin(), suspendedPromptOverlays.end(),
            [child](const auto& prompt) { return prompt.get() == child; });
    };
    // The visible suffix is pins (in their canonical order), followed by
    // the drag handle and modal overlays (in their existing relative order).
    // Invisible children cannot invalidate that order.
    std::vector<juce::Component*> suffix;
    suffix.reserve(size_t(count) + 4);
    suffix.insert(suffix.end(), ordered.begin(), ordered.begin() + count);
    for (auto* child : getChildren())
        if (child->isVisible() && isUpperOverlay(child)) suffix.push_back(child);

    juce::Component* anchor = nullptr;
    for (auto it = suffix.rbegin(); it != suffix.rend(); ++it)
    {
        auto* component = *it;
        juce::Component* nextVisible = nullptr;
        for (int i = getIndexOfChildComponent(component) + 1; i < getNumChildComponents(); ++i)
            if (auto* child = getChildComponent(i); child->isVisible())
            { nextVisible = child; break; }
        if (nextVisible != anchor)
        {
            if (anchor != nullptr) component->toBehind(anchor);
            else component->toFront(false);
        }
        anchor = component;
    }
}

void AvaAudioProcessorEditor::finalizeLayout() noexcept
{
    applyPromptVisibility();
    applyDockVisibility();
    // Keep the fixed quick-access row in front of the scrolling page but
    // behind prompts and the active nested editor.
    quickAccessStrip.toFront(false);
    updatePinnedSearchPosition();
    // Clear the previous positions when controls move or pages change.
    repaint();
    if (crossoverEditor != nullptr && !hasUnitPage())
        crossoverEditor->toFront(false);
    if (activeInstanceEditor != nullptr)
    {
        activeInstanceEditor->setVisible(foreignUnitEditor == nullptr);
        activeInstanceEditor->setBounds(getLocalBounds());
        activeInstanceEditor->toFront(false);
    }
    if (foreignUnitEditor != nullptr)
    {
        foreignUnitEditor->setBounds(getLocalBounds());
        foreignUnitEditor->toFront(false);
    }
    if (windowDragHandle != nullptr) windowDragHandle->toFront(false);
    for (auto& prompt : suspendedPromptOverlays)
    {
        prompt->setBounds(getLocalBounds());
        prompt->toFront(false);
    }
    if (textPromptOverlay != nullptr)
    {
        textPromptOverlay->setBounds(getLocalBounds());
        textPromptOverlay->toFront(false);
    }
    raisePinnedControls();

    storeEditorUiState();
}

void AvaAudioProcessorEditor::resized()
{
    if (controlHelpClickShield != nullptr) controlHelpClickShield->setBounds(getLocalBounds());
    if (globalBypassButton == nullptr
        || oscPanel == nullptr
        || historyControl == nullptr
        || abControl == nullptr
        || opens1Control == nullptr)
        return;

    if (addFilterButton == nullptr)
        return;

    for (const auto& section : filterSections)
    {
        if (section == nullptr)
            return;
    }

    if (updateEditorResizeLimits()) return;
    // setBounds/setSize can clamp the viewport before moduleContent is laid
    // out. Do not treat that temporary position as a user scroll change.
    const juce::ScopedValueSetter<bool> layoutGuard(layingOutEditor, true);
    auto bounds = getLocalBounds();

    const auto editorInsetTop = getUiGap(*this);
    const auto editorInsetBottom = getEditorContentInset(*this);

    bounds.removeFromLeft(getUiGap(*this));
    bounds.removeFromRight(getUiGap(*this));

    bounds.removeFromBottom(editorInsetBottom);
    bounds.removeFromTop(editorInsetTop);

    if (windowDragHandle != nullptr) windowDragHandle->setBounds(getLocalBounds());
    layoutQuickAccessStrip();
    const auto canvas = getLocalBounds();
    bounds = bounds.withY(canvas.getY() + editorInsetTop)
        .withHeight(canvas.getHeight() - editorInsetTop - editorInsetBottom);
    if (hasUnitPage())
    {
        const auto popupBounds = canvas.withTrimmedTop(editorInsetTop)
            .withTrimmedBottom(getUiGap(*this)).reduced(getUiGap(*this), 0);
        layoutUnitPage(popupBounds);
        finalizeLayout();
        return;
    }
    bounds.setRight(canvas.getRight() - getUiGap(*this));
    layoutCrossoverSection(bounds);

    layoutUnifiedBlocks();

    // Reposition the UNIT-owned PIN INSTS tiles in this same layout pass.
    // Otherwise the first expanded frame paints their compact-dock positions
    // and the periodic timer visibly moves them to the right afterwards.
    if (routingInstanceId == 0 && !isDockOnly())
        refreshPinnedRoutingStrip();

    finalizeLayout();
}

void AvaAudioProcessorEditor::layoutUnitPage(juce::Rectangle<int> bounds)
{
    const auto dockBottomLimit = quickAccessStrip.getY();
    bounds.setBottom(juce::jmax(bounds.getY(), juce::jmin(bounds.getBottom(), dockBottomLimit)));
    if (unitPage == UnitPage::about)
    {
        if (aboutPanel != nullptr) aboutPanel->setBounds(bounds);
        return;
    }
    if (unitPage == UnitPage::anaSnapshots)
    {
        if (auto* panel = anaSnapshotsPanel.getComponent()) panel->setBounds(bounds);
        return;
    }
    if (unitPage == UnitPage::routing)
    {
        routingPanel->setLayoutBounds(bounds,
                                      getLocalBounds().getCentreY() - bounds.getY());
        return;
    }

    const auto side = getSquareControlSize(*this);
    const auto gap = getUiGap(*this);
    const auto scrollRow = bounds.removeFromTop(juce::jmin(side, bounds.getHeight()));
    if (unitPage == UnitPage::linking)
    {
        linkingBackControl->setBounds(scrollRow.withWidth(juce::jmin(side, scrollRow.getWidth())));
        linkingVerticalScrollControl->setBounds(scrollRow.withTrimmedLeft(juce::jmax(0, scrollRow.getWidth() - side)));
        bounds.removeFromTop(juce::jmin(gap, bounds.getHeight()));
        const auto previousY = linkingViewport.getViewPositionY();
        linkingViewport.setBounds(bounds);
        const int step = side + gap;
        const int columns = juce::jmax(1, (bounds.getWidth() + gap) / step);
        // OSC, HOST (up to five cells), IN-PORT and OUT-PORT, wrapping when narrow.
        const auto oscControls = oscPanel->getControls();
        const auto hostSpan = juce::jlimit(1, 5, columns - 3);
        int column = 0, row = 0;
        for (size_t index = 0; index < oscControls.size(); ++index)
        {
            const int span = index == 1 ? hostSpan : 1;
            if (column > 0 && column + span > columns) { column = 0; ++row; }
            oscControls[index]->setBounds(column * step, row * step, span * step - gap, side);
            column += span;
        }
        const auto oscRows = row + 1;
        std::vector<juce::Component*> slotControls;
        slotControls.reserve(hostSlotButtons.size());
        for (auto& slot : hostSlotButtons) slotControls.push_back(slot.get());
        std::vector<juce::Component*> links {unitNumberControl.get(), linkStatusControl.get()};
        for (int index : visibleOutgoingLinks) links.push_back(linkToControls[size_t(index)].get());
        for (auto& incoming : incomingLinkControls) links.push_back(incoming.get());
        // Fill only the available complete cells; placeholders never create overflow.
        links.resize(juce::jmax(links.size(), size_t(juce::jmax(0, columns - 1))), nullptr);
        const int slotsY = oscRows * step;
        const int linksY = (oscRows + 1) * step;
        linkingContent.setSize(bounds.getWidth(), linksY + side);
        slotsRow.layoutInline({0, slotsY, bounds.getWidth(), side}, slotControls);
        linkingRow.layoutInline({0, linksY, bounds.getWidth(), side}, links);
        linkingViewport.setViewPosition(0, previousY);
        syncLinkingVerticalScrollControl();
        return;
    }
}

void AvaAudioProcessorEditor::layoutCrossoverSection(juce::Rectangle<int>& bounds)
{
    auto* editor = dynamic_cast<CrossoverModuleComponent*>(crossoverEditor.get());

    if (editor == nullptr)
        return;

    editor->getMainControls();
    editor->setInterceptsMouseClicks(false, true);
    editor->setBounds(bounds.withY(0).withHeight(getHeight()));
    editor->setVisible(true);

}

bool AvaAudioProcessorEditor::updateEditorResizeLimits()
{
    // Applying resize limits may synchronously call resized() again.
    if (updatingEditorResizeLimits)
        return false;

    const juce::ScopedValueSetter<bool> guard(updatingEditorResizeLimits, true);

    if (auto* outer = dynamic_cast<AvaAudioProcessorEditor*>(getParentComponent());
        outer != nullptr && (outer->activeInstanceEditor.get() == this || outer->foreignUnitEditor.get() == this))
    {
        outer->updateEditorResizeLimits();
        if (getBounds() != outer->getLocalBounds())
        {
            setBounds(outer->getLocalBounds());
            return true;
        }
    }

    auto* constrainer = getConstrainer();
    if (constrainer == nullptr)
        return false;

    const auto width = getEditorWidth(*this);
    constrainer->setFixedAspectRatio(0.0);
    if (constrainer->getMinimumWidth() != width
        || constrainer->getMinimumHeight() != getMinimumEditorHeight()
        || constrainer->getMaximumWidth() != width
        || constrainer->getMaximumHeight() != getMaximumEditorHeight())
        setResizeLimits(width, getMinimumEditorHeight(), width, getMaximumEditorHeight());

    const auto height = juce::jlimit(getMinimumEditorHeight(), getMaximumEditorHeight(),
                                     getHeight() > 0 ? getHeight() : getEditorHeight(*this));
    if (width == getWidth() && height == getHeight()) return false;
    setSize(width, height);
    return true;
}

juce::Rectangle<int> AvaAudioProcessorEditor::getModuleViewportBounds() const
{
    return filterViewport.getBounds();
}

int AvaAudioProcessorEditor::getVerticalScrollMaximum() const
{
    return viewport_scroll::extent(filterViewport, viewport_scroll::Axis::vertical);
}

void AvaAudioProcessorEditor::syncLinkingVerticalScrollControl()
{
    if (linkingVerticalScrollControl != nullptr)
        viewport_scroll::sync(*linkingVerticalScrollControl, linkingViewport, viewport_scroll::Axis::vertical);
}

HeaderControlRow::HeaderControlRow(ControlBlockComponent& blockIn, bool vertical)
    : viewport(vertical), block(blockIn)
{
}

HeaderControlRow::~HeaderControlRow()
{
    viewport.onViewChanged = {};
    viewport.setViewedComponent(nullptr, false);
}

void HeaderControlRow::attach(const juce::String& name, bool withScrollControl, bool externalScrollControl)
{
    scrollControlExternal = withScrollControl && externalScrollControl;
    viewport.setName(name + "-row");
    viewport.setViewedComponent(&content, false);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    viewport.setWantsKeyboardFocus(false);
    block.addAndMakeVisible(viewport);
    viewport.onViewChanged = [this]
    {
        // Wherever the view was sent, it settles on the page holding that spot.
        if (scrollControl != nullptr && !viewport.isVertical() && !viewportScroll)
        {
            const auto start = pageStarts[size_t(getPage())];
            if (viewport.getViewPositionX() != start) { viewport.setViewPosition(start, 0); return; }
        }
        syncScrollControl();
    };
    if (!withScrollControl) return;

    // A permanently pinned, non-wrapping continuous scroll tile (00–99).
    // It occupies the first slot even when the row fits the viewport.
    scrollControl = std::make_unique<LocalContinuousControl>("ROW");
    scrollControl->setName("row");
    scrollControl->setComponentID(name + "-scroll");
    scrollControl->getProperties().set("disableDockSelection", true);
    if (viewport.isVertical())
    {
        scrollControl->onValueChanged = [this]
        {
            viewport_scroll::scroll(viewport, *scrollControl, viewport_scroll::Axis::vertical);
        };
        scrollControl->onStepRequested = [this] (int direction)
        {
            viewport_scroll::step(viewport, viewport_scroll::Axis::vertical, direction, *scrollControl,
                                  {columnStride, columnGap});
        };
    }
    else
    {
        scrollControl->onValueChanged = [this] { scrollToPosition(); };
        scrollControl->onStepRequested = [this] (int direction) { showPage(getPage() + direction); };
    }
    if (scrollControlExternal)
    {
        scrollControl->getProperties().set("namePicked", true);
        scrollControl->setVisible(true);
    }
    else block.addAndMakeVisible(*scrollControl);
}

void HeaderControlRow::useViewportScroll()
{
    if (scrollControl == nullptr) return;
    viewportScroll = true;
    scrollControl->onValueChanged = [this]
    {
        viewport_scroll::scroll(viewport, *scrollControl, viewport_scroll::Axis::horizontal);
    };
    viewport_scroll::enableClickSteps(*scrollControl, viewport, viewport_scroll::Axis::horizontal);
}

void HeaderControlRow::setScrollLabel(const juce::String& label)
{
    if (scrollControl == nullptr) return;
    // Preserve the fixed internal component ID, but display concise row names.
    const auto displayName = label.equalsIgnoreCase("VERTICAL\nSCROLL")
        ? juce::String("VSCR") : label.replace("\nSCROLL", "");
    scrollControl->setTitleText(displayName);
    scrollControl->setName(displayName.replaceCharacter('\n', ' ').toLowerCase());
}

void HeaderControlRow::setModuleActions(const ModuleActions& actions, const juce::String& copyId,
                                        const juce::String& pasteId, bool permanentFooter)
{
    if (scrollControl == nullptr) return;
    scrollControl->setPermanentFooterActions(permanentFooter);
    scrollControl->getProperties().set("moduleHeader", true);
    // In the M column a module is its name alone; its buttons are in the menu.
    scrollControl->getProperties().set("tileRows", 1);
    scrollControl->getProperties().set("menuOnlyFooter", true);
    scrollControl->setNameDragAction(actions.drag);
    // MENU page: order actions in row one, settings in row two.
    const auto up = [move = actions.move] { move(-1); };
    const auto down = [move = actions.move] { move(1); };
    if (actions.toggleBypass)
        scrollControl->setBottomActions({{"UP", up}, {"DL", actions.remove}, {"DN", down},
            {"BP", actions.toggleBypass, actions.isBypassed, -1, false, "module-slot-bypass"},
            {"CP", actions.copy}, {"PT", actions.paste}});
    else
        scrollControl->setBottomActions({{"UP", up}, {"DL", actions.remove}, {"DN", down},
            {"CP", actions.copy}, {"PT", actions.paste}});
    for (auto* child : scrollControl->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child))
        {
            const auto text = button->getButtonText();
            if (text == "UP") button->setComponentID("module-up");
            else if (text == "DL") button->setComponentID("module-delete");
            else if (text == "DN") button->setComponentID("module-down");
            else if (text == "CP") button->setComponentID(copyId);
            else if (text == "PT") button->setComponentID(pasteId);
        }
    if (actions.select) scrollControl->setNameAction(actions.select);
    scrollControl->setBottomActionEnabled("UP", actions.canMove(-1));
    scrollControl->setBottomActionEnabled("DN", actions.canMove(1));
}

void HeaderControlRow::setScrollActions(ScrollAction first, ScrollAction second, bool permanentFooter)
{
    if (scrollControl == nullptr) return;
    scrollControl->setPermanentFooterActions(permanentFooter);
    // Use the same embedded buttons as the other parameter controls.
    scrollControl->setBottomActions({{first.label, first.trigger, first.isActive},
                                     {second.label, second.trigger, second.isActive}});
    for (auto* child : scrollControl->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child))
        {
            if (button->getButtonText() == first.label) button->setComponentID(first.componentId);
            else if (button->getButtonText() == second.label) button->setComponentID(second.componentId);
        }
}

void HeaderControlRow::setNameTabs(std::initializer_list<ParameterField::BottomAction> tabs)
{
    if (scrollControl == nullptr) return;
    scrollControl->getProperties().set("middleActionsInName", true);
    scrollControl->getProperties().set("tileRows", 2);
    scrollControl->getProperties().set("menuOnlyFooter", true);
    scrollControl->setMiddleActions(tabs);
}

void HeaderControlRow::setHeaderActions(const std::vector<ParameterField::BottomAction>& clipboard,
                                        const juce::String& copyId, const juce::String& pasteId,
                                        ParameterField::BottomAction about, ParameterField::BottomAction help)
{
    if (scrollControl == nullptr) return;
    scrollControl->getProperties().set("flatFooter", true);
    if (clipboard.size() == 2)
        scrollControl->setBottomActions({clipboard[0], clipboard[1], about, help});
    else
        scrollControl->setBottomActions({about, help});
    for (auto* child : scrollControl->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child))
        {
            const auto text = button->getButtonText();
            if (text == "C") button->setComponentID(copyId);
            else if (text == "P") button->setComponentID(pasteId);
            else if (text == about.label) button->getProperties().set("controlHelp", about.help);
            else if (text == help.label) button->getProperties().set("controlHelp", help.help);
        }
}

void HeaderControlRow::setNameAction(std::function<void()> action)
{
    if (scrollControl != nullptr) scrollControl->setNameAction(std::move(action));
}

bool HeaderControlRow::containsTarget(const juce::Component* target) const
{
    if (target == nullptr) return false;
    return target == &viewport || viewport.isParentOf(target)
        || (scrollControl != nullptr && (target == scrollControl.get() || scrollControl->isParentOf(target)));
}

void HeaderControlRow::setScrollActionEnabled(const juce::String& label, bool enabled)
{
    if (scrollControl != nullptr) scrollControl->setBottomActionEnabled(label, enabled);
}

void HeaderControlRow::repaintScrollAction(const juce::String& label)
{
    if (scrollControl == nullptr) return;
    for (auto* child : scrollControl->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText() == label)
            button->repaint();
}

namespace
{
struct ModuleGrid
{
    std::vector<juce::Rectangle<int>> cells;
    int height = 0;
};

ModuleGrid makeModuleGrid(const juce::Component& owner, int width,
                          std::span<const ModuleControlItem> controls)
{
    const auto side = getSquareControlSize(owner);
    const auto gap = getUiGap(owner);
    const auto step = side + gap;
    const auto columns = juce::jmax(1, (width + gap) / step);
    ModuleGrid grid;
    grid.cells.reserve(controls.size());
    // A line is as tall as its tallest cell, so the gap between lines is
    // always the standard one.
    int column = 0, y = 0, lineHeight = 0;
    for (const auto& item : controls)
    {
        const int span = juce::jlimit(1, columns, item.span);
        if (column > 0 && (item.newRow || column + span > columns))
        {
            column = 0;
            y += lineHeight + gap;
            lineHeight = 0;
        }
        if (item.lastColumn) column = juce::jmax(column, columns - span);
        const int height = item.height > 0 ? item.height : side;
        grid.cells.emplace_back(column * step, y, span * step - gap, height);
        lineHeight = juce::jmax(lineHeight, height);
        column += span;
    }
    if (!controls.empty()) grid.height = y + lineHeight;
    return grid;
}
}

int HeaderControlRow::measureModuleControls(int width, std::span<const ModuleControlItem> controls) const
{
    return makeModuleGrid(block, width, controls).height;
}

void HeaderControlRow::disableModuleScroll()
{
    moduleGridLayout = true;
    pageStarts.assign(1, 0);
    viewport.setVisible(false);
    viewport.setViewPosition(0, 0);
    syncScrollControl();
}

int HeaderControlRow::layoutModuleControls(juce::Rectangle<int> bounds,
                                           std::span<const ModuleControlItem> controls)
{
    moduleGridLayout = true;
    pageStarts.assign(1, 0);
    const auto grid = makeModuleGrid(block, bounds.getWidth(), controls);
    content.setSize(bounds.getWidth(), grid.height);
    for (int index = content.getNumChildComponents(); --index >= 0;)
        if (std::none_of(controls.begin(), controls.end(), [child = content.getChildComponent(index)] (const auto& item)
            { return item.control == child; })) content.removeChildComponent(index);
    for (size_t index = 0; index < controls.size(); ++index)
        if (auto* control = controls[index].control)
        {
            if (control->getParentComponent() != &content) content.addAndMakeVisible(*control);
            control->setBounds(grid.cells[index]);
            control->setVisible(true);
        }
    std::vector<juce::Rectangle<int>> freeCells;
    for (size_t index = 0; index < controls.size(); ++index)
        if (controls[index].control == nullptr) freeCells.push_back(grid.cells[index]);
    content.setEmptySlots(std::move(freeCells));
    viewport.setBounds(bounds.withHeight(grid.height));
    viewport.setViewPosition(0, 0);
    viewport.setVisible(true);
    viewport.toFront(false);
    syncScrollControl();
    return grid.height;
}

void HeaderControlRow::layoutInline(juce::Rectangle<int> bounds,
                                    std::span<juce::Component* const> controls,
                                    bool visible, std::span<const int> columnSpans,
                                    std::span<const int> cellHeights)
{
    layoutRow(bounds, controls, visible, columnSpans, cellHeights);
}

void HeaderControlRow::layoutRow(juce::Rectangle<int> bounds,
                                 std::span<juce::Component* const> controls,
                                 bool visible, std::span<const int> columnSpans,
                                 std::span<const int> cellWidths)
{
    const auto side = getSquareControlSize(block);
    const auto vertical = viewport.isVertical();
    const auto gap = vertical && gapOverride > 0 ? gapOverride : getUiGap(block);
    const auto topGap = vertical && topGapOverride > 0 ? topGapOverride : gap;
    const auto step = side + gap;
    // A row that scrolls like a column is as high as the line it is given.
    const auto line = viewportScroll ? bounds.getHeight() : side;
    const auto previousScrollY = viewport.getViewPositionY();
    const auto previousScrollX = viewport.getViewPositionX();
    const auto cellLength = [&](size_t index)
    {
        if (index < cellWidths.size()) return cellWidths[index];
        const auto span = juce::jmax(1, index < columnSpans.size() ? columnSpans[index] : 1);
        return span * step - gap;
    };
    const auto cellBounds = [&](int offset, int length)
    {
        return vertical ? juce::Rectangle<int>(0, offset, side, length)
                        : juce::Rectangle<int>(offset, 0, length, line);
    };
    int contentLength = controls.empty() ? 0 : -gap;
    for (size_t index = 0; index < controls.size(); ++index)
        contentLength += cellLength(index) + gap;
    const auto usedLength = contentLength;
    const auto headerHeight = vertical && scrollControl != nullptr
        && int(scrollControl->getProperties().getWithDefault("tileRows", 3)) == 2 ? tileHeightForRows(2) : line;
    const auto inset = scrollControl != nullptr && !scrollControlExternal ? (vertical ? headerHeight + topGap : side + gap) : 0;
    auto viewLength = juce::jmax(0, (vertical ? bounds.getHeight() : bounds.getWidth()) - inset);
    if (vertical)
    {
        // A column shows whole cells only, so a page never starts half way.
        columnGap = gap;
        columnStride = (cellWidths.empty() ? side : cellWidths.front()) + gap;
        viewLength = juce::jmax(0, juce::jmax(1, (viewLength + gap) / columnStride) * columnStride - gap);
    }
    pageStarts.assign(1, 0);
    if (vertical)
    {
        // Whole pages: the last one is filled up with empty cells.
        const auto page = viewLength + gap;
        contentLength = viewLength + (juce::jmax(0, contentLength - viewLength) + page - 1) / page * page;
    }
    else if (scrollControl != nullptr && viewportScroll)
    {
        // Whole pages, as in a column.
        const auto page = juce::jmax(1, (viewLength + gap) / step) * step;
        if (contentLength > viewLength)
            contentLength = viewLength + (contentLength - viewLength + page - 1) / page * page;
    }
    else if (scrollControl != nullptr)
    {
        // Horizontal module rows keep their existing whole-page navigation.
        for (int index = 0, x = 0; index < int(controls.size()); x += cellLength(size_t(index)) + gap, ++index)
            if (x > pageStarts.back() && x + cellLength(size_t(index)) > pageStarts.back() + viewLength)
                pageStarts.push_back(x);
        if (pageStarts.size() > 1) contentLength = pageStarts.back() + viewLength;
    }
    contentLength = juce::jmax(0, contentLength);
    content.setSize(vertical ? side : contentLength, vertical ? contentLength : line);
    for (int index = content.getNumChildComponents(); --index >= 0;)
        if (std::find(controls.begin(), controls.end(), content.getChildComponent(index)) == controls.end())
            content.removeChildComponent(index);
    std::vector<juce::Rectangle<int>> emptySlots;
    int offset = 0;
    for (size_t index = 0; index < controls.size(); ++index)
    {
        const auto length = cellLength(index);
        const auto cell = cellBounds(offset, length);
        auto* control = controls[index];
        if (control == nullptr) emptySlots.push_back(cell);
        else
        {
            if (control->getParentComponent() != &content) content.addAndMakeVisible(*control);
            control->setBounds(cell);
        }
        offset += length + gap;
    }
    if (vertical || pageStarts.size() > 1 || (viewportScroll && contentLength > viewLength))
    {
        const auto fillLength = vertical && !cellWidths.empty() ? cellWidths.front() : side;
        for (int fill = controls.empty() ? 0 : usedLength + gap; fill + fillLength <= contentLength; fill += fillLength + gap)
            emptySlots.push_back(cellBounds(fill, fillLength));
    }
    content.setEmptySlots(std::move(emptySlots));
    if (scrollControl != nullptr && !scrollControlExternal)
    {
        scrollControl->setBounds(bounds.getX(), bounds.getY(), side, headerHeight);
        scrollControl->setVisible(visible);
    }
    if (vertical)
        viewport.setBounds(bounds.getX(), bounds.getY() + inset, side, viewLength);
    else
        viewport.setBounds(bounds.getX() + inset, bounds.getY(), viewLength, line);
    viewport.setVisible(visible);
    if (vertical)
        viewport.setViewPosition(0, juce::jlimit(0, contentLength - viewLength, previousScrollY));
    else if (content.getWidth() <= viewport.getWidth()) viewport.setViewPosition(0, 0);
    else if (viewportScroll)
        viewport.setViewPosition(juce::jlimit(0, content.getWidth() - viewport.getWidth(), previousScrollX), 0);
    else if (scrollControl != nullptr) viewport.setViewPosition(pageStarts[size_t(getPage())], 0);
    syncScrollControl();
    if (visible)
    {
        viewport.toFront(false);
        if (scrollControl != nullptr && !scrollControlExternal) scrollControl->toFront(false);
    }
}

void HeaderControlRow::scrollToPosition()
{
    if (scrollControl == nullptr) return;
    showPage(juce::roundToInt(scrollControl->getValue() * double(pageStarts.size() - 1)));
}

int HeaderControlRow::getPage() const noexcept
{
    const auto x = viewport.getViewPositionX();
    int page = 0;
    while (page + 1 < int(pageStarts.size()) && pageStarts[size_t(page + 1)] <= x) ++page;
    return page;
}

void HeaderControlRow::showPage(int page)
{
    page = juce::jlimit(0, int(pageStarts.size()) - 1, page);
    viewport.setViewPosition(pageStarts[size_t(page)], 0);
}

void HeaderControlRow::syncScrollControl()
{
    if (scrollControl == nullptr) return;
    if (moduleGridLayout)
    {
        scrollControl->setValue(0.0, false);
        scrollControl->setInteractionEnabled(false);
        scrollControl->setValueText({});
        return;
    }
    if (viewportScroll)
    {
        viewport_scroll::sync(*scrollControl, viewport, viewport_scroll::Axis::horizontal);
        return;
    }
    if (viewport.isVertical())
    {
        viewport_scroll::sync(*scrollControl, viewport, viewport_scroll::Axis::vertical,
                              {columnStride, columnGap});
        return;
    }
    const auto last = int(pageStarts.size()) - 1;
    const auto page = getPage();
    // A drag inside one page keeps its own position, or it could never leave it.
    if (juce::roundToInt(scrollControl->getValue() * last) != page)
        scrollControl->setValue(last > 0 ? double(page) / double(last) : 0.0, false);
    scrollControl->setInteractionEnabled(scrollControl->isVisible() && last > 0);
    scrollControl->setValueText(last > 0 ? juce::String(page + 1) + "/" + juce::String(last + 1)
                                         : juce::String("SCRL"));
}

bool AvaAudioProcessorEditor::isDockOnly() const
{
    const auto& state = getWindowGeometryState();
    return getDisplayedDockCount() > 0
        && !bool(state.getProperty(shell_editor_ui::key("dock_hidden"), false))
        && bool(state.getProperty(shell_editor_ui::key("dock_only"), false));
}

int AvaAudioProcessorEditor::getHeaderRowTop() const noexcept
{
    // Below the pinned INSTS/UNITS row, whose tiles have two rows.
    return tileHeightForRows(2) + 2 * getUiGap(*this);
}

juce::Rectangle<int> AvaAudioProcessorEditor::getMainContentBounds() const noexcept
{
    const auto x = getSquareControlSize(*this) + getUiGap(*this);
    const auto y = getHeaderRowTop();
    return {x, y, juce::jmax(0, getWidth() - x),
            juce::jmax(0, quickAccessStrip.getY() - y)};
}

int AvaAudioProcessorEditor::getDockStripHeight() const noexcept
{
    return tileHeightForRows(2) + 2 * getUiGap(*this);
}

int AvaAudioProcessorEditor::getExpandedMinimumEditorHeight() const
{
    // Expanded windows reserve at least six tile rows. The compact DOCK
    // retains its independent minimum height.
    return expandedHeightForRows(editorRows);
}

int AvaAudioProcessorEditor::getMinimumEditorHeight() const
{
    if (!isDockOnly()) return getExpandedMinimumEditorHeight();
    const auto& state = getWindowGeometryState();
    return bool(state.getProperty(shell_editor_ui::key("dock_vertical"), false))
        ? getDockLength(getDisplayedDockCount(), tileHeightForRows(2))
        : getDockStripHeight();
}

int AvaAudioProcessorEditor::getMaximumEditorHeight() const
{
    return isDockOnly() ? getMinimumEditorHeight() : maximumEditorHeight;
}

bool AvaAudioProcessorEditor::shouldShowDock() const
{
    const auto* visibleEditor = getVisibleEditor();
    return !visibleEditor->hasUnitPage()
        && !bool(getWindowGeometryState().getProperty(shell_editor_ui::key("dock_hidden"), false))
        && shell_editor_ui::dockControlCount(getRootWindowState()) > 0;
}

void AvaAudioProcessorEditor::applyDockVisibility()
{
    const auto dockOnly = isDockOnly();
    const auto showDock = shouldShowDock();
    quickAccessStrip.setVisible(showDock);
    if (quickAccessScrollControl != nullptr) quickAccessScrollControl->setVisible(showDock);
    if (!dockOnly) return;
    filterViewport.setVisible(false);
    updateMainHeaderVisibility();
    if (controlSearchPanel != nullptr)
    {
        controlSearchPanel->setVisible(false);
        controlSearchPanel->getResultsZone().setVisible(false);
    }
    pinnedRoutingViewport.setVisible(false);
    if (pinnedRoutingScrollControl != nullptr) pinnedRoutingScrollControl->setVisible(false);
    pinnedCorner.setVisible(false);
    if (aboutPanel != nullptr) aboutPanel->setVisible(false);
    if (anaSnapshotsPanel != nullptr) anaSnapshotsPanel->setVisible(false);
    if (routingPanel != nullptr) routingPanel->setVisible(false);
    linkingViewport.setVisible(false);
    if (linkingBackControl != nullptr) linkingBackControl->setVisible(false);
    if (linkingVerticalScrollControl != nullptr) linkingVerticalScrollControl->setVisible(false);
    if (crossoverEditor != nullptr) crossoverEditor->setVisible(false);
    if (blockChainModuleEditor != nullptr) blockChainModuleEditor->setVisible(false);
    if (dynModuleEditor != nullptr) dynModuleEditor->setVisible(false);
}
