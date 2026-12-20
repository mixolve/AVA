#pragma once

#include "ModuleActions.h"
#include "UiSvg.h"

#include "Processor.h"
#include "../modules/shared/BlockCatalog.h"
#include "../modules/gn/Order.h"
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

class DockSlotContent final : public juce::Component
{
public:
    int countFittingSlots(int length) const
    {
        const auto gap = getUiGap(*this);
        return (length + gap) / (getSquareControlSize(*this) + gap);
    }

    void layoutTrailingSlots(int occupied, int visibleLength, int minimumSlots = 0, bool vertical = false)
    {
        const auto side = getSquareControlSize(*this);
        const auto gap = getUiGap(*this);
        const auto step = side + gap;
        const auto count = juce::jmax(occupied, minimumSlots, countFittingSlots(visibleLength));
        std::vector<juce::Rectangle<int>> slots;
        slots.reserve(size_t(count - occupied));
        for (int index = occupied; index < count; ++index)
            slots.push_back(vertical ? juce::Rectangle<int>(0, index * step, side, side)
                                     : juce::Rectangle<int>(index * step, 0, side, side));
        setEmptySlots(std::move(slots));
        const auto length = juce::jmax(visibleLength, count * step - gap);
        setSize(vertical ? side : length, vertical ? length : side);
    }

    const std::vector<juce::Rectangle<int>>& getEmptySlots() const noexcept { return emptySlots; }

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

class HorizontalControlViewport final : public UiScrollViewport
{
public:
    HorizontalControlViewport() { setOpaque(false); }
    // Transparent on purpose: horizontal row gaps show the same root wallpaper,
    // including while the child controls scroll independently.
};

class HeaderControlRow final
{
public:
    explicit HeaderControlRow(ControlBlockComponent& blockIn);
    ~HeaderControlRow();

    void attach(const juce::String& name, bool withScrollControl = true);
    void layoutInline(juce::Rectangle<int> bounds, std::span<juce::Component* const> controls,
                      bool visible = true, std::span<const int> columnSpans = {});
    void setScrollLabel(const juce::String& label);
    void setModuleActions(const ModuleActions& actions,
                          const juce::String& copyId = "module-copy-settings",
                          const juce::String& pasteId = "module-paste-settings",
                          bool permanentFooter = false);
    struct ScrollAction
    {
        juce::String label, componentId;
        std::function<void()> trigger;
        std::function<bool()> isActive = {};
    };
    void setScrollAction(ScrollAction action);
    void setScrollActions(ScrollAction first, ScrollAction second, bool permanentFooter = false);
    // `pinned` stays beside MENU; the others are on the MENU page.
    void setScrollMenu(ScrollAction pinned, std::array<ScrollAction, 4> menu);
    void setNameAction(std::function<void()> action);
    // Buttons that fill the name row of the scroll tile.
    void setNameTabs(std::initializer_list<ParameterField::BottomAction> tabs);
    bool containsTarget(const juce::Component* target) const;
    void setScrollActionEnabled(const juce::String& label, bool enabled);
    void repaintScrollAction(const juce::String& label);
    void layoutModuleControls(juce::Rectangle<int> bounds, std::vector<juce::Component*>& controls,
                              std::span<const int> columnSpans = {},
                              std::span<const int> cellWidths = {});
    void syncScrollControl();

    DockSlotContent content;
    HorizontalControlViewport viewport;

private:
    void scrollToPosition();
    void layoutRow(juce::Rectangle<int> bounds, std::span<juce::Component* const> controls,
                   bool visible, std::span<const int> columnSpans,
                   std::span<const int> cellWidths = {});

    ControlBlockComponent& block;
    std::unique_ptr<LocalContinuousControl> scrollControl;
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
    void setExpandedWindowRows(int rows);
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
    void removeParameterLink();
    void dragParameterLink(int cell, const juce::MouseEvent&, bool released);
    void refreshQuickAccessControls();
    void openAnaSnapshotsPage(juce::Component& panel);
    void closeAnaSnapshotsPage();
    void detachAnaSnapshotsPage(juce::Component* panel);

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    class AvaLookAndFeel;
    struct PresetsSection;
    struct FilterSection;
    class EqlCopyEditor;

    juce::Identifier controlSelectionStateKey(const juce::Component& component) const;
    enum class UnitPage { main, about, routing, colours, anaSnapshots, linking };
    bool hasUnitPage() const noexcept { return unitPage != UnitPage::main; }
    void showUnitPage(UnitPage page);
    void layoutUnitPage(juce::Rectangle<int> bounds);
    void openRoutingInstance(int instanceId);
    void closeRoutingInstance();
    void selectFilterSection(int filterIndex);
    void refreshFilterPresetList();
    void reloadFilterPresetFromProcessor();
    void commitFilterDisplayOrderToProcessor();
    void addFilterPreset();
    void saveFilterPreset();
    bool renameFilterPreset(const juce::String& sourcePresetName, const juce::String& newPresetName);
    void setDefaultFilterPreset();
    void deleteSelectedFilterPreset();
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
    void setReturnToRoutingAction(std::function<void()> action);
    void configureReaperSidechainControl(ChoiceControl&);
private:
    void dismissTextPrompt();
    void prepareChildPrompt();
    void closeTextPrompt();
    void ensureModuleCatalog();
    void moveModule(size_t range, int uid, int direction);
    bool canMoveModule(size_t range, int uid, int direction) const;
    void removeModule(size_t range, int uid);
    void dragModule(size_t range, int uid, const juce::MouseEvent& event, bool released);
    void moveModuleTo(size_t range, int uid, int targetUid);
    // Shown module tiles in chain order, rebuilt by every layout.
    std::vector<std::pair<int, juce::Component::SafePointer<juce::Component>>> moduleBlocks;
    // Folded modules show only a name tile, keyed by slot uid.
    std::map<int, std::unique_ptr<BoxTextButton>> collapsedModuleTiles;
    bool isModuleCollapsed(size_t range, int uid, int created) const;
    void setModuleCollapsed(size_t range, int uid, int created, bool collapsed);
    bool areAllModulesCollapsed(size_t range) const;
    void toggleAllModulesCollapsed(size_t range);
    void refreshInstanceLinkControls();
    void configureUnitLinkActions(ChoiceField& field);
    void refreshReaperSidechainControls();
    std::vector<juce::Component::SafePointer<ChoiceControl>> reaperSidechainControls;
    juce::StringArray reaperSidechainLabels;
    uint32_t lastReaperSidechainRefresh = 0;
    void refreshRoutingLinkControl();
    void changeRoutingLinkDestination();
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
    void setPresetsVisible(bool shouldShow);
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
    void rebindActiveModuleEditors();
    void setupShellControls();
    void setupPresetControls();
    void setupEqlControls(juce::AudioProcessorValueTreeState& initialEqlState);
    EqlModuleProcessor* getActiveEqlProcessor() noexcept;
    const EqlModuleProcessor* getActiveEqlProcessor() const noexcept;
    void scheduleHistorySnapshot(bool notifyHost = true);
    void commitPendingHistorySnapshot(bool force = false);
    void recordPresetHistoryChange(const juce::MemoryBlock& before,
                                   const juce::MemoryBlock& after,
                                   int instanceId,
                                   const juce::MemoryBlock& eqlBefore,
                                   const juce::MemoryBlock& eqlAfter);
    bool applyEqlPresetHistoryState(int instanceId,
                                    const juce::MemoryBlock& bankState,
                                    juce::MemoryBlock& previousBank);
    bool applyHistorySnapshot(const juce::MemoryBlock& snapshot);
    void updateUndoRedoButtons();
    int getActiveFilterContentHeight() const;
    void handleEqlBackgroundClick(const juce::MouseEvent& event);
    int getActiveFilterCount() const noexcept;
    void layoutQuickAccessStrip();
    int getDockStripHeight() const noexcept;
    int getMainViewportTop() const noexcept;
    int getHeaderRowTop() const noexcept;
    std::array<juce::Component*, 4> getHeaderRows() noexcept;
    int getExpandedMinimumEditorHeight() const;
    void syncQuickAccessControls();
    void layoutCrossoverSection(juce::Rectangle<int>& bounds);
    void finalizeLayout() noexcept;
    void applyPromptVisibility();
    void layoutUnifiedBlocks(juce::Rectangle<int>& bounds);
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
    void showPinnedTab(bool presets, bool units);
    void ensureUnitPresets();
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
    void bindPinnedNavigationDrag(BoxTextButton& tile, uint64_t id);
    void handlePinnedRoutingDrag(uint64_t sourceId, const juce::MouseEvent& event, bool released);
    void persistPinnedUnitOrder(const std::vector<uint64_t>& ids);
    void movePinnedUnitByStep(uint64_t id, int delta);
    void movePinnedInstanceByStep(uint64_t id, int delta);
    void persistPinnedInstanceOrder(const std::vector<uint64_t>& ids);
    void layoutEqlModuleSections(juce::Rectangle<int>& bounds);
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
    std::unique_ptr<LocalChoiceControl> linkInstanceControl;
    std::vector<uint64_t> routingPeerIds;
    juce::StringArray routingPeerNames;
    uint64_t focusedRoutingPeerId = 0;
    bool focusedRoutingAll = false;
    std::unique_ptr<juce::Component> crossoverEditor;
    std::unique_ptr<PushControl> addFilterButton;
    std::unique_ptr<PushControl> deleteFilterButton;
    std::unique_ptr<PushControl> copyFilterButton;
    std::unique_ptr<PushControl> pasteFilterButton;
    std::unique_ptr<PresetsSection> presetsSection;
    bool restoringEditorUiState = true;
    bool layingOutEditor = false;
    std::unique_ptr<ParameterControl> globalBypassButton;
    std::unique_ptr<PushControl> historyControl;
    std::unique_ptr<LocalChoiceControl> abControl;
    std::unique_ptr<LocalChoiceControl> unitZoomControl;
    std::unique_ptr<LocalChoiceControl> unitHeightControl;
    std::unique_ptr<LocalChoiceControl> unitDockSizeControl;
    std::unique_ptr<SquareTextLabel> unitSampleRateLabel, clipCountControl, instanceClipCountControl, linkStatusControl;
    std::array<std::unique_ptr<BoxTextButton>, AvaAudioProcessor::hostAutomationSlotCount> hostSlotButtons;
    std::array<std::unique_ptr<FilterSection>, EqlModuleProcessor::maxFilterCount> filterSections;
    juce::AudioProcessorValueTreeState* boundEqlState = nullptr;
    BackgroundClickComponent linkingContent;
    HeaderControlRow slotsRow {linkingContent};
    HeaderControlRow linkingRow {linkingContent};
    UiScrollViewport linkingViewport;
    std::unique_ptr<PushControl> linkingBackControl;
    std::unique_ptr<LocalContinuousControl> linkingVerticalScrollControl;
    void syncLinkingVerticalScrollControl();
    void syncVerticalScrollControl();
    int getVerticalScrollMaximum() const;
    UiScrollViewport filterViewport;
    BackgroundClickComponent moduleContent;
    QuickAccessStrip quickAccessStrip;
    struct DockControls final : juce::Component
    {
        DockControls();
        void resized() override;
        InternalControlButton collapse {"dock-collapse", InternalControlButton::Mode::toggle};
        InternalControlButton vertical {"dock-vertical", InternalControlButton::Mode::toggle};
        InternalControlButton add {"dock-link-add", InternalControlButton::Mode::action};
        InternalControlButton del {"dock-link-del", InternalControlButton::Mode::action};
        void setLinkMode(bool links) { if (linkMode == links) return; linkMode = links; resized(); }
        bool linkMode = false;
    } dockControls;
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
    juce::String controlHelpText, nstStatusText;
    bool controlHelpOverlayVisible = false;
    bool controlHelpInDock = false;
    juce::Rectangle<int> getControlHelpTopBounds() const;
    void paintControlHelpOverlay(juce::Graphics&);
    void updateControlHelp();
    void updateNstHoverStatus();
    std::unique_ptr<ControlSearchPanel> controlSearchPanel;
    uint32_t lastHostTrackNameRefreshMs = 0;
    HorizontalControlViewport pinnedRoutingViewport;
    std::unique_ptr<LocalContinuousControl> pinnedRoutingScrollControl;
    std::unique_ptr<LocalContinuousControl> pinnedVerticalScrollControl;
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
    // Three switchable pages in one horizontally scrolling header row.
    BackgroundClickComponent unitMainContent;
    HeaderControlRow unitMainRow {unitMainContent};
    BackgroundClickComponent mainContent;
    HeaderControlRow instanceMainRow {mainContent};
    BackgroundClickComponent xoverMainContent;
    HeaderControlRow xoverMainRow {xoverMainContent};
    enum class MainHeaderPage { modules, unit, instance, xover };
    MainHeaderPage mainHeaderPage = MainHeaderPage::modules;
    void showMainHeaderPage(MainHeaderPage page);
    void addMainHeaderTabs(HeaderControlRow& row);
    void updateMainHeaderVisibility();
    std::unique_ptr<ModuleCatalog> moduleCatalog;
    int moduleCatalogBand = -1;
    BackgroundClickComponent instanceContent;
    BackgroundClickComponent eqlContent;
    inline static constexpr std::array eqlScrollLabels {"EQL", "FILTERS"};
    using EqlScrollRows = std::array<std::unique_ptr<HeaderControlRow>, eqlScrollLabels.size()>;
    static int layoutEqlControlRows(const EqlScrollRows& scrollRows,
                                    std::array<std::vector<juce::Component*>, eqlScrollLabels.size()>& rows,
                                    juce::Rectangle<int> grid);
    EqlScrollRows eqlScrollRows;
    BackgroundClickComponent filterContent;
    std::unique_ptr<juce::MouseListener> hostStateActionTracker;
    std::unique_ptr<juce::MouseListener> windowMoveGesture;
    std::unique_ptr<PushControl> opens1Control;
    std::unique_ptr<juce::Component> aboutPanel;
    std::unique_ptr<juce::Component> coloursPanel;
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
    bool presetNavigation = false;
    bool linkNavigation = false;
    std::shared_ptr<ParameterLinks> parameterLinks;
    std::unique_ptr<PresetsSection> unitPresets;
    int unitNavigationScroll = 0, instanceNavigationScroll = 0;
    std::function<void()> returnToRoutingAction;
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
    AvaAudioProcessor::ActiveModule displayedModule = AvaAudioProcessor::ActiveModule::none;
    UnitPage unitPage = UnitPage::main;
    bool updatingEditorResizeLimits = false;
    // Keep the expanded window height independently of the compact dock size.
    std::vector<int> filterDisplayOrder;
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
