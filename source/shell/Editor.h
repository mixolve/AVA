#pragma once

#include "ModuleActions.h"
#include "UiSvg.h"

#include "Processor.h"
#include "../modules/shared/BlockCatalog.h"
#include "../modules/gains/Order.h"
#include "Style.h"
#include "Controls.h"
#include "ControlSearch.h"
#include "../modules/eql/Processor.h"

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <span>
#include <vector>

class BoxTextButton;
class ChoiceControl;
class ChoiceField;
class LocalChoiceControl;
class LocalContinuousControl;
class PushControl;
class ParameterControl;
class RoutingPanel;
class OscPanel;
class ModuleCatalog;

// Implemented by the zoom/DPI wrapper that owns the host-facing editor window.
class DockWindowResizer
{
public:
    virtual ~DockWindowResizer() = default;
    virtual void resizeDockContent(int width, int height) = 0;
};

class BackgroundClickComponent : public ControlBlockComponent
{
public:
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (onBackgroundClick != nullptr) onBackgroundClick(event);
        ControlBlockComponent::mouseDown(event);
    }
    void paint(juce::Graphics& graphics) override
    {
        if (isOpaque())
        {
            paintPluginBackground(graphics, getLocalBounds());
            
        }
    }
    std::function<void(const juce::MouseEvent&)> onBackgroundClick;
};

// A free cell of FILTERS: a click adds a filter in this very cell.
class EqlEmptyCell final : public juce::Component
{
public:
    explicit EqlEmptyCell(std::function<void(int)> actionIn) : action(std::move(actionIn))
    {
        getProperties().set("emptyModuleCell", true);
    }
    void setCell(int index, bool canAdd)
    {
        cell = index;
        getProperties().set("controlHelp", canAdd ? "Click to add a filter" : "");
        setMouseCursor(canAdd ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void paint(juce::Graphics& graphics) override
    {
        const ControlAppearance style;
        style.paintBackground(graphics, getLocalBounds(), this);
        style.paintFrame(graphics, getLocalBounds());
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (action && !event.mods.isPopupMenu() && getLocalBounds().contains(event.getPosition())) action(cell);
    }

private:
    std::function<void(int)> action;
    int cell = 0;
};

struct EqlEmptyCells
{
    std::vector<std::unique_ptr<EqlEmptyCell>> cells;
    std::vector<juce::Component*> field; // what stands in every cell of FILTERS
    std::function<void(int)> add;
    int available = 0; // how many filters can still be added

    int cellAt(juce::Point<float> screen) const
    {
        for (size_t index = 0; index < field.size(); ++index)
            if (field[index]->isShowing() && field[index]->getScreenBounds().toFloat().contains(screen))
                return int(index);
        return -1;
    }
};

class DockSlotContent final : public juce::Component
{
public:
    int countFittingSlots(int length, int slot = 0) const
    {
        const auto gap = getUiGap(*this);
        return (length + gap) / ((slot > 0 ? slot : getSquareControlSize(*this)) + gap);
    }

    void layoutTrailingSlots(int occupied, int visibleLength, int minimumSlots = 0, bool vertical = false,
                             int cellHeight = 0)
    {
        const auto side = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        const auto height = cellHeight > 0 ? cellHeight : side;
        const auto along = vertical ? height : side;
        const auto step = along + gap;
        const auto count = juce::jmax(occupied, minimumSlots, countFittingSlots(visibleLength, along));
        std::vector<juce::Rectangle<int>> slots;
        slots.reserve(size_t(count - occupied));
        for (int index = occupied; index < count; ++index)
            slots.push_back(vertical ? juce::Rectangle<int>(0, index * step, side, height)
                                     : juce::Rectangle<int>(index * step, 0, side, height));
        setEmptySlots(std::move(slots));
        const auto length = juce::jmax(visibleLength, count * step - gap);
        setSize(vertical ? side : length, vertical ? length : height);
    }

    const std::vector<juce::Rectangle<int>>& getEmptySlots() const noexcept { return emptySlots; }
    std::function<void()> onEmptyClick; // a click on a free cell
    bool isClickableAt(juce::Point<int> point) const
    {
        return onEmptyClick && std::any_of(emptySlots.begin(), emptySlots.end(),
            [point](const auto& slot) { return slot.contains(point); });
    }
    void mouseMove(const juce::MouseEvent& event) override
    {
        setMouseCursor(isClickableAt(event.getPosition()) ? juce::MouseCursor::PointingHandCursor
                                                          : juce::MouseCursor::NormalCursor);
    }
    // The tiles standing here inherit the cursor of this component.
    void mouseExit(const juce::MouseEvent&) override { setMouseCursor(juce::MouseCursor::NormalCursor); }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!event.mouseWasDraggedSinceMouseDown() && isClickableAt(event.getPosition())) onEmptyClick();
    }

    void setEmptySlots(std::vector<juce::Rectangle<int>> slots)
    {
        if (emptySlots == slots) return;
        emptySlots = std::move(slots);
        repaint();
        // Removed cells leave their editor-painted shadows in the margin.
        repaintViewportShadowOverlay(*this);
    }
    void paint(juce::Graphics& graphics) override
    {
        const ControlAppearance style;
        for (size_t index = 0; index < emptySlots.size(); ++index)
        {
            const auto bounds = emptySlots[index];
            style.paintBackground(graphics, bounds, this);
            style.paintFrame(graphics, bounds);
        }
    }
private:
    std::vector<juce::Rectangle<int>> emptySlots;
};

class QuickAccessStrip final : public juce::Component
{
public:
    QuickAccessStrip() { setOpaque(false); }
    // The editor paints plugin-background once in its own coordinate system.
    // Painting an opaque panel here would cover the artwork in every DOCK gap.
    void paintOverChildren(juce::Graphics&) override;
};

class ControlStripViewport final : public UiScrollViewport
{
public:
    explicit ControlStripViewport(bool verticalIn = false) : vertical(verticalIn) { setOpaque(false); }
    bool isVertical() const noexcept { return vertical; }
private:
    const bool vertical;
};

struct ModuleControlItem
{
    juce::Component* control = nullptr;
    int span = 1;
    bool newRow = false;
    bool lastColumn = false; // stands at the right edge of its line
    int height = 0; // 0: the full square
};

class HeaderControlRow final
{
public:
    explicit HeaderControlRow(ControlBlockComponent& blockIn, bool vertical = false);
    ~HeaderControlRow();

    void attach(const juce::String& name, bool withScrollControl = true, bool externalScrollControl = false);
    LocalContinuousControl* getScrollControl() const noexcept { return scrollControl.get(); }
    void layoutInline(juce::Rectangle<int> bounds, std::span<juce::Component* const> controls,
                      bool visible = true, std::span<const int> columnSpans = {},
                      std::span<const int> cellHeights = {});
    void setScrollLabel(const juce::String& label);
    void setModuleActions(const ModuleActions& actions,
                          const juce::String& copyId = "module-copy-settings",
                          const juce::String& pasteId = "module-paste-settings",
                          bool permanentFooter = false);
    // `pinned` stays beside MENU; the others are on the MENU page.
    void setNameAction(std::function<void()> action);
    // A second setting in the third line of the scroll tile.
    // Buttons that fill the name row of the scroll tile.
    void setNameTabs(std::initializer_list<ParameterField::BottomAction> tabs);
    // The M/U/I tile keeps its short buttons side by side, without a MENU page.
    void setHeaderActions(const std::vector<ParameterField::BottomAction>& clipboard,
                          const juce::String& copyId, const juce::String& pasteId,
                          ParameterField::BottomAction about, ParameterField::BottomAction help);
    bool containsTarget(const juce::Component* target) const;
    void repaintScrollAction(const juce::String& label);
    int measureModuleControls(int width, std::span<const ModuleControlItem> controls) const;
    int layoutModuleControls(juce::Rectangle<int> bounds, std::span<const ModuleControlItem> controls);
    void disableModuleScroll();
    void syncScrollControl();
    // A horizontal row that scrolls like the columns: drag and wheel move it
    // smoothly, only a click turns a whole page.
    void setColumnGaps(int top, int between) noexcept { topGapOverride = top; gapOverride = between; }
    void useViewportScroll();

    DockSlotContent content;
    ControlStripViewport viewport;

private:
    void scrollToPosition();
    // A row with a scroll tile turns by whole pages: these are their left edges.
    std::vector<int> pageStarts { 0 };
    bool viewportScroll = false;
    // Cell height and gap of a sidebar column.
    int columnStride = 0, columnGap = 0;
    int topGapOverride = 0, gapOverride = 0; // a column's own gaps, when set
    int getPage() const noexcept;
    void showPage(int page);
    void layoutRow(juce::Rectangle<int> bounds, std::span<juce::Component* const> controls,
                   bool visible, std::span<const int> columnSpans,
                   std::span<const int> cellWidths = {});

    ControlBlockComponent& block;
    std::unique_ptr<LocalContinuousControl> scrollControl;
    bool scrollControlExternal = false;
    bool moduleGridLayout = false;
};

class AvaAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                      private juce::Timer,
                                      private juce::AudioProcessorValueTreeState::Listener,
                                      private juce::ValueTree::Listener
{
public:
    explicit AvaAudioProcessorEditor(AvaAudioProcessor&, int routingInstanceId = 0,
                                     AvaAudioProcessorEditor* routingViewOwner = nullptr,
                                     AvaAudioProcessorEditor* foreignViewHost = nullptr);
    void releaseForeignUnitView();
    juce::ValueTree& getWindowGeometryState() const;
    int getDisplayedDockCount() const;
    ~AvaAudioProcessorEditor() override;

    void prepareForProcessorStateRestore() { detachModuleEditorBindings(); }
    void requestStructureRestoreResync() { scheduleProcessorStateResync(); }
    // Capture the *visible* viewport position before DAW Undo replaces APVTS.
    // Scroll metadata can lag behind the viewport (e.g. thumb dragging).
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    juce::ValueTree& getRootWindowState() const;
    bool isDockOnly() const;
    int getMinimumEditorHeight() const;
    int getMaximumEditorHeight() const;
    void setDockOnly(bool dockOnly);
    void applyDockWindowSize(int width, int height);
    // Select a whole number of rows without enabling host resizing.
    bool shouldShowDock() const;
    void applyDockVisibility();
    bool isControlManuallySelected(const juce::Component& component) const;
    bool isControlLinkInverted(const juce::Component& component) const;
    bool isControlLinkMember(const juce::Component& component) const;
    bool isParameterLinkMode() const noexcept { return getNavigationHost()->linkNavigation; }
    void toggleControlManualSelection(juce::Component& component);
    // DCK / PLK tabs of the dock row.
    struct ParameterLinks;
    void showDockTab(bool links);
    void ensureParameterLinks();
    void syncParameterLinkCells();
    void updateParameterLinks();
    void rebaseParameterLinks();
    void detachParameterLinks();
    void toggleParameterLink(juce::Component& component);
    void renameParameterLink(int group);
    void addParameterLink();
    void removeParameterLink(int group);
    void dragParameterLink(int cell, const juce::MouseEvent&, bool released);
    void refreshQuickAccessControls();
    void openAnaSnapshotsPage(juce::Component& panel);
    void closeAnaSnapshotsPage();
    void detachAnaSnapshotsPage(juce::Component* panel);

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    class AvaLookAndFeel;
    struct FilterSection;
    class EqlCopyEditor;

    juce::Identifier controlSelectionStateKey(const juce::Component& component) const;
    struct PresetsSection;
    enum class UnitPage { main, about, routing, anaSnapshots, linking };
    // ABOUT, CONNECT and ROUTING only take the place of the modules in the viewport.
    bool hasViewportPage() const noexcept 
    { return unitPage == UnitPage::about || unitPage == UnitPage::linking || unitPage == UnitPage::routing; }
    bool hasUnitPage() const noexcept { return unitPage != UnitPage::main && !hasViewportPage(); }
    void closeViewportPage() { if (hasViewportPage()) showUnitPage(UnitPage::main); }
    void layoutLinkingPage();
    void showUnitPage(UnitPage page);
    void layoutUnitPage(juce::Rectangle<int> bounds);
    void openRoutingInstance(int instanceId);
    void closeRoutingInstance();
    void selectFilterSection(int filterIndex);
    void copyAllEqlFilters();
    void pasteAllEqlFilters();

public:
    bool hasActiveTextPrompt() const noexcept { return textPromptOverlay != nullptr; }
    ava::HostSlotAssignmentResult handleHostSlotAssignRequest(const juce::String& parameterId);
    void showTextPrompt(const juce::String& currentText,
                        std::function<bool(const juce::String&)> onCommit,
                        juce::Rectangle<int> anchorBounds = {},
                        std::function<void()> onClose = {},
                        std::function<void()> onDismiss = {},
                        bool uppercaseInput = true,
                        juce::Slider* numericControl = nullptr,
                        std::function<double(const juce::String&)> textToValue = {},
                        std::function<juce::String()> valueToText = {},
                        std::function<void()> resetAction = {},
                        juce::Component* anchorComponent = nullptr);
    void configureReaperSidechainControl(ChoiceControl&);
private:
    void dismissTextPrompt();
    void prepareChildPrompt();
    void closeTextPrompt();
    void ensureModuleCatalog();
    int getSelectedModuleUid(const ava::module_stack::Order& slots) const;
    void selectModule(int uid);
    void openModuleCell(int cell);
    void insertModuleInCell(int type);
    void moveModuleToCell(size_t range, int uid, int cell);
    void closeModulePicker();
    void moveModule(size_t range, int uid, int direction);
    bool canMoveModule(size_t range, int uid, int direction) const;
    void removeModule(size_t range, int uid);
    void dragModule(size_t range, int uid, const juce::MouseEvent& event, bool released);
    void refreshInstanceLinkControls();
    void configureUnitLinkActions(ChoiceField& field);
    void refreshReaperSidechainControls();
    std::vector<juce::Component::SafePointer<ChoiceControl>> reaperSidechainControls;
    juce::StringArray reaperSidechainLabels;
    uint32_t lastReaperSidechainRefresh = 0;
    static std::function<void()> makeScrollPreservingPromptClose(AvaAudioProcessorEditor& editor,
                                                                 std::function<void()> closeHandler);
    void timerCallback() override;
    void normalizeOrderForType(int filterIndex);
    void sortFilterSections();
    void handleFilterDrag(int filterIndex, juce::Point<float> screenPosition, bool released);
    void cancelFilterDrag();
    enum class HistoryAction { undo, redo };
    void performHistoryStep(HistoryAction action);
    void switchABState();
    void captureCurrentABState();
    bool restoreABStateSnapshot(const juce::MemoryBlock& snapshot);
    void refreshABCompareButton();
    void refreshABCompareCopyAction(ChoiceField& field);
    void refreshEqlFilterSectionsFromProcessor();
    void applyFilterSortOrder(const std::vector<int>& orderedIndices);
    void enforceSingleExpandedFilterSection(int preferredFilterIndex = -1);
    void restoreEditorStateFromValueTree();
    void restoreFilterDisplayOrderFromValueTree();
    void storeFilterDisplayOrderToValueTree() noexcept;
    bool canStoreEditorUiState() const noexcept;
    void storeEditorUiState();
    void restoreEditorUiState();
    void resetFilterSectionUiState(int filterIndex);
    void updateSectionStates();
    void updateInstanceScrollLabel();
    void updateEqlSectionStates(int activeFilterCount);
    bool updateEditorResizeLimits();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void valueTreePropertyChanged(juce::ValueTree& treeWhosePropertyHasChanged,
                                  const juce::Identifier& property) override;
    void valueTreeRedirected(juce::ValueTree& treeWhichHasBeenChanged) override;
    void scheduleProcessorStateResync();
    void scheduleModuleControlsRefresh(bool rebind);
    void resyncEditorFromProcessorState();
    void registerParameterListeners();
    void unregisterParameterListeners();
    void registerObservedModuleParameterListeners(juce::AudioProcessorValueTreeState& moduleValueTreeState);
    void refreshModuleStateListeners();
    void clearModuleStateListeners();
    void detachModuleEditorBindings();
    void rebindModuleEditors();
    void setupShellControls();
    void setupEqlControls(juce::AudioProcessorValueTreeState& initialEqlState);
    void scheduleHistorySnapshot(bool notifyHost = true);
    void commitPendingHistorySnapshot(bool force = false);
    bool applyHistorySnapshot(const juce::MemoryBlock& snapshot);
    void updateUndoRedoButtons();
    int getActiveFilterContentHeight() const;
    void handleEqlBackgroundClick(const juce::MouseEvent& event);
    int getActiveFilterCount() const noexcept;
    void layoutQuickAccessStrip();
    int getDockStripHeight() const noexcept;
    int getHeaderRowTop() const noexcept;
    juce::Rectangle<int> getMainContentBounds() const noexcept;
    std::array<juce::Component*, 3> getHeaderRows() noexcept;
    int getExpandedMinimumEditorHeight() const;
    void syncQuickAccessControls();
    void layoutCrossoverSection(juce::Rectangle<int>& bounds);
    void finalizeLayout() noexcept;
    void applyPromptVisibility();
    void layoutUnifiedBlocks();
    std::vector<ControlSearchEntry> findControls(const juce::String& query);
    void navigateToSearchResult(ControlSearchEntry result);
    void updateSearchFlash();
    ControlSearchPanel* getSharedSearchPanel() const noexcept;
    void refreshSharedSearchMatches();
    void updatePinnedSearchPosition();
    void raisePinnedControls();
    void refreshPinnedRoutingStrip();
    void refreshPinnedUnitStrip();
    void selectUnit(uint64_t session);
    void toggleUnitNavigation();
    // I / U / P tabs of the pinned strip.
    void showPinnedTab(bool units);
    void ensureUnitPresets();
    void togglePresets();
    int layoutPresets(int width);
    void loadChosenPreset();
    juce::File presetFolder();
    void refreshUnitPresetList();
    void setUnitPresetName(const juce::String& name);
    void storeUnitPreset(const juce::String& name);
    void loadUnitPreset(const juce::String& name);
    void refreshNavigationView();
    AvaAudioProcessorEditor* getUnitView() const noexcept;
    AvaAudioProcessorEditor* getNavigationHost() const noexcept;
    AvaAudioProcessorEditor* getDisplayedUnitView() const noexcept;
    AvaAudioProcessorEditor* getVisibleEditor() const noexcept;
    void syncPinnedRoutingScrollControl();
    void switchPinnedRoutingInstance(int instanceId);
    void selectRoutingInstance(int instanceId);
    void bindPinnedNavigationDrag(BoxTextButton& tile, uint64_t id);
    void handlePinnedRoutingDrag(uint64_t sourceId, const juce::MouseEvent& event, bool released);
    void persistPinnedUnitOrder(const std::vector<uint64_t>& ids);
    void movePinnedUnitByStep(uint64_t id, int delta);
    void movePinnedInstanceByStep(uint64_t id, int delta);
    void persistPinnedInstanceOrder(const std::vector<uint64_t>& ids);
    void layoutEqlModuleSections();
    juce::Rectangle<int> getModuleViewportBounds() const;
    void clearHostSlot(int slotIndex);
    void moveHostSlotAssignment(int slotIndex, int direction);
    void refreshHostSlotButtons();
    void armHostSlotMove(int slotIndex);
    void cancelHostSlotMove();
    void updateHostSlotMoveTargets();
    void refreshHostSlotClipboardState();
    void applyHostSlotMove(int destinationIndex);
    void handleHostSlotControlDrag(const juce::MouseEvent& event, bool released);

    struct ObservedModuleParameterListeners
    {
        juce::AudioProcessorValueTreeState* valueTreeState = nullptr;
        std::vector<juce::String> parameterIds;
    };

    AvaAudioProcessor& audioProcessor;
    juce::AudioProcessorValueTreeState& valueTreeState;
    std::vector<juce::ValueTree> observedModuleStates;
    std::vector<ObservedModuleParameterListeners> observedModuleParameterListeners;
    // Keep ANA's independently allocated APVTS alive until listeners detach.
    std::vector<std::shared_ptr<ava::modules::ana_module::Processor>> observedAnaProcessors;
    std::unique_ptr<AvaLookAndFeel> lookAndFeel;
    std::unique_ptr<juce::Component> windowDragHandle;
    std::unique_ptr<LocalChoiceControl> unitNumberControl;
    std::vector<std::unique_ptr<SquareTextLabel>> incomingLinkControls;
    juce::StringArray incomingLinkNames;
    std::vector<int> visibleOutgoingLinks;
    std::array<std::unique_ptr<SquareTextLabel>, 12> linkToControls;
    std::unique_ptr<juce::Component> crossoverEditor;
    std::unique_ptr<PushControl> addFilterButton;
    std::unique_ptr<PushControl> deleteFilterButton;
    EqlEmptyCells eqlEmptyCells;
    bool restoringEditorUiState = true;
    bool layingOutEditor = false;
    std::unique_ptr<ParameterControl> globalBypassButton;
    ParameterControl* globalCompensationControl = nullptr; // owned by BYPASS
    std::unique_ptr<PushControl> historyControl;
    std::unique_ptr<LocalChoiceControl> abControl;
    std::unique_ptr<LocalChoiceControl> unitZoomControl;
    std::unique_ptr<LocalChoiceControl> unitDockSizeControl;
    std::unique_ptr<SquareTextLabel> unitSampleRateLabel, clipCountControl, instanceClipCountControl, linkStatusControl;
    std::array<std::unique_ptr<BoxTextButton>, AvaAudioProcessor::hostAutomationSlotCount> hostSlotButtons;
    // DEL and ADR of every slot, shown in the menu cell.
    std::array<std::pair<std::unique_ptr<InternalControlButton>, std::unique_ptr<InternalControlButton>>,
               AvaAudioProcessor::hostAutomationSlotCount> hostSlotMenuButtons;
    std::array<std::unique_ptr<FilterSection>, EqlModuleProcessor::maxFilterCount> filterSections;
    juce::AudioProcessorValueTreeState* boundEqlState = nullptr;
    BackgroundClickComponent linkingContent;
    HeaderControlRow slotsRow {linkingContent};
    HeaderControlRow linkingRow {linkingContent};
    UiScrollViewport linkingViewport;
    int getVerticalScrollMaximum() const;
    UiScrollViewport filterViewport;
    BackgroundClickComponent moduleContent;
    QuickAccessStrip quickAccessStrip;
    void dragDockControl(juce::Component&, const juce::MouseEvent&, bool released);
    std::shared_ptr<juce::MouseListener> bindDockNameDrag(juce::Component&);
    UiScrollViewport quickAccessViewport;
    std::unique_ptr<LocalContinuousControl> quickAccessScrollControl;
    void syncQuickAccessScrollControl();
    DockSlotContent quickAccessContent;
    DockSlotContent linkSlotContent;
    UiScrollViewport linkViewport;
    UiScrollViewport& activeDockViewport() noexcept { return linkNavigation ? linkViewport : quickAccessViewport; }
    DockSlotContent& activeDockContent() noexcept { return linkNavigation ? linkSlotContent : quickAccessContent; }
    uint64_t lastBackgroundRasterRevision = 0;
    uint64_t lastControlTextureRasterRevision = 0;
    struct QuickAccessItem
    {
        juce::String key;
        juce::Component::SafePointer<juce::Component> source;
        // Hold the routing processor alive until its APVTS attachments detach.
        std::shared_ptr<AvaAudioProcessor> instanceHandle;
        // ANA owns a separate APVTS per BAND and slot. Keep it alive until
        // mirrored controls and their attachments are destroyed.
        std::shared_ptr<ava::modules::ana_module::Processor> anaHandle;
        std::unique_ptr<juce::Component> control;
        // Owned separately, but parented into the mirrored ParameterField.
        // Destruction order removes the accessory before its parent field.
        std::unique_ptr<juce::Component> accessory;
        std::shared_ptr<juce::MouseListener> nameDrag;
    };
    std::vector<QuickAccessItem> quickAccessItems;
    juce::String quickAccessOrderCache;
    std::unique_ptr<juce::TooltipWindow> dockTooltipWindow;
    std::unique_ptr<juce::Component> controlHelpClickShield;
    // Stops clicks reaching the INSTS/UNITS controls hidden under the hint.
    juce::Component controlHelpBlocker;
    juce::Rectangle<int> getControlHelpBounds() const;
    juce::String controlHelpText;
    bool controlHelpOverlayVisible = false;
    void paintControlHelpOverlay(juce::Graphics&);
    void updateControlHelp();
    std::unique_ptr<ControlSearchPanel> controlSearchPanel;
    ControlStripViewport pinnedRoutingViewport;
    std::unique_ptr<LocalContinuousControl> pinnedRoutingScrollControl;
    // The top left cell stays empty; SEARCH borrows it for its C and P.
    DockSlotContent pinnedCorner;
    std::unique_ptr<juce::Component> controlMenu;
    std::array<std::unique_ptr<BoxTextButton>, 2> searchClipboardButtons;
    bool searchClipboardOpen = false;
    DockSlotContent pinnedRoutingContent;
    std::vector<std::unique_ptr<BoxTextButton>> pinnedRoutingButtons;
    std::vector<uint64_t> pinnedRoutingButtonIds;
    uint64_t pinnedRoutingDragSourceId = 0;
    juce::String pinnedRoutingSignature;

    bool updatingPinnedSearchPosition = false;
    juce::Component::SafePointer<juce::Component> searchFlashTarget;
    uint32_t searchFlashStarted = 0;
    ava::ui_frame::Task searchFlashFrame{*this, [this] { updateSearchFlash(); }};
    bool searchFlashOn = false;
    // Three switchable pages in the fixed left-hand strip.
    BackgroundClickComponent unitMainContent;
    HeaderControlRow unitMainRow {unitMainContent, true};
    BackgroundClickComponent mainContent;
    HeaderControlRow instanceMainRow {mainContent, true};
    enum class MainHeaderPage { modules, unit, instance };
    MainHeaderPage mainHeaderPage = MainHeaderPage::modules;
    void showMainHeaderPage(MainHeaderPage page);
public:
    // MENU: shows the extra buttons of the clicked control in the top left cell.
    void showControlMenu(ParameterField& field);
    void showControlMenu(juce::Component& tile);
    // The SEARCH field sits in the menu cell while no menu is shown there.
    void placeSearch();
private:
    void addMainHeaderTabs(HeaderControlRow& row, const std::vector<ParameterField::BottomAction>& clipboard = {},
                           const juce::String& copyId = {}, const juce::String& pasteId = {});
    void updateMainHeaderVisibility();
    std::unique_ptr<ModuleCatalog> moduleCatalog;
    int pendingModuleCell = -1;
    size_t pendingModuleBand = 0;
    BackgroundClickComponent splitContent;
    bool splitsOpen = false;
    void toggleSplits();
    BackgroundClickComponent instanceContent;
    BackgroundClickComponent eqlContent;
    inline static constexpr std::array eqlScrollLabels {"EQL"};
    using EqlScrollRows = std::array<std::unique_ptr<HeaderControlRow>, eqlScrollLabels.size()>;
    static int layoutEqlControlRows(const EqlScrollRows& scrollRows,
                                    const std::vector<juce::Component*>& controls,
                                    const std::vector<juce::Component*>& filters,
                                    const std::vector<int>& cells, juce::Component& sort,
                                    juce::Rectangle<int> grid, EqlEmptyCells& empty);
    EqlScrollRows eqlScrollRows;
    BackgroundClickComponent filterContent;
    std::unique_ptr<juce::MouseListener> hostStateActionTracker;
    std::unique_ptr<juce::MouseListener> windowMoveGesture;
    std::unique_ptr<PushControl> opens1Control;
    std::unique_ptr<PushControl> connectControl;
    std::unique_ptr<juce::Component> aboutPanel;
    juce::Component::SafePointer<juce::Component> anaSnapshotsPanel;
    std::vector<std::unique_ptr<juce::Component>> suspendedPromptOverlays;
    std::unique_ptr<juce::Component> textPromptOverlay;
    std::unique_ptr<RoutingPanel> routingPanel;
    std::shared_ptr<AvaAudioProcessor> activeInstanceProcessor;
    std::unique_ptr<AvaAudioProcessorEditor> activeInstanceEditor;
    // Only the host editor owns a foreign UNIT view. Its nested routing views
    // use explicit owners rather than the processor's other open editor.
    AvaAudioProcessorEditor* routingViewOwner = nullptr;
    AvaAudioProcessorEditor* foreignViewHost = nullptr;
    std::unique_ptr<AvaAudioProcessorEditor> foreignUnitEditor;
    bool unitNavigation = false;
    bool linkNavigation = false;
    std::shared_ptr<ParameterLinks> parameterLinks;
    // PRESETS of the U column opens the preset control in the viewport.
    std::unique_ptr<PushControl> presetsControl;
    BackgroundClickComponent presetContent;
    std::unique_ptr<PresetsSection> unitPresets;
    bool presetsOpen = false, presetLoadPending = false;
    std::shared_ptr<juce::FileChooser> presetFolderChooser;
    int unitNavigationScroll = 0, instanceNavigationScroll = 0;
    int activeInstanceId = 0;
    int routingInstanceId = 0;
    std::unique_ptr<OscPanel> oscPanel;
    std::unique_ptr<juce::Component> blockChainModuleEditor;
    std::unique_ptr<juce::Component> dynModuleEditor;
    std::map<int, std::unique_ptr<juce::Component>> copiedModuleEditors;
    std::map<int, std::unique_ptr<juce::Component>> anaModuleEditors;
    std::map<int, std::unique_ptr<EqlCopyEditor>> eqlCopyEditors;
    // Newly added MODULES entries must also be shown on the underlying ALL page.
    // The popup obscures that page, so reveal the new entry when it closes.
    UnitPage unitPage = UnitPage::main;
    bool updatingEditorResizeLimits = false;
    // Keep the expanded window height independently of the compact dock size.
    std::vector<int> filterDisplayOrder;
    std::vector<int> filterCells; // the cell of every filter, in that order
    int eqlAddCell = -1;
    std::unique_ptr<BoxTextButton> sortFiltersButton;
    void moveFilterToCell(int filterIndex, int cell);
    int filterDragSourceIndex = -1;
    bool suppressFilterSectionValueChangeHandlers = false;
    bool initialKeyboardFocusPending = true;
    bool suppressProcessorStateResync = false;
    std::atomic<bool> suppressHistorySnapshots { false };
    bool shellStateListenerRegistered = false;
    std::atomic<bool> processorStateResyncPending { false };
    std::atomic<bool> moduleControlsRefreshPending { false };
    std::atomic<bool> moduleControlsRebindPending { false };
    juce::MemoryBlock& committedHistorySnapshot = audioProcessor.getHistoryState().committed;
    std::vector<AvaAudioProcessor::HistoryState::Entry>& undoHistory = audioProcessor.getHistoryState().undo;
    std::vector<AvaAudioProcessor::HistoryState::Entry>& redoHistory = audioProcessor.getHistoryState().redo;
    std::atomic<bool>& pendingHistorySnapshot = audioProcessor.getHistoryState().pending;
    std::atomic<uint32_t>& lastHistoryChangeTimeMs = audioProcessor.getHistoryState().lastChange;
    uint64_t observedStateRevision = 0;
    uint64_t observedEditorModelRevision = 0;
    size_t observedSelectedBand = 0;
    uint32_t lastClipIndicatorTimeMs = 0;
    uint32_t lastClipEventCount = 0;
    bool clipIndicatorShown = false;

    int hostSlotMoveSourceIndex = -1;
    int selectedHostSlot = -1;
    bool hostSlotClipboardMatches = false;
    uint32_t lastHostSlotClipboardCheckMs = 0;

    int getFilterIndexForOrderPosition(int orderIndex) const noexcept;
    int getFilterOrderPositionForIndex(int filterIndex) const noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AvaAudioProcessorEditor)
};
