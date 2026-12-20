#pragma once
#include "../crossover/UiStateSchema.h"
#include "Metrics.h"
#include "ModuleColourSettings.h"
#include <optional>
#include <array>
#include <algorithm>

namespace shell_editor_ui
{
inline juce::Identifier key(const juce::String& name) { return juce::Identifier("ava.editor.ui." + name); }

inline const juce::Identifier inactiveModulesOrderKey = key("modules_inactive_order");
inline const juce::Identifier pinnedUnitOrderKey = key("pinned_unit_order");
inline bool validPinnedUnitIdentity(const juce::String& id)
{
    return id.length() == 32 && id.containsOnly("0123456789abcdefABCDEF");
}
inline constexpr auto controlTextureSeedProperty = "ava.editor.ui.control_texture_seed";
inline const juce::Identifier controlTextureSeedKey { controlTextureSeedProperty };
inline int newControlTextureSeed()
{
    // A UNIT owns its seed; never generate one in an editor or during paint.
    return juce::Random().nextInt(std::numeric_limits<int>::max()) + 1;
}
inline bool validControlTextureSeed(const juce::var& value)
{
    return crossover_ui::hasExactIntegerValue(value, 1, std::numeric_limits<int>::max());
}

inline constexpr int maxEditorColumns = 12;
// Six independent cells per catalog tile; preserve vacant positions.
inline constexpr int catalogCells = module_order::catalogColumns * 6;
// Projects saved before the catalog was fixed at four tiles stored more cells.
inline constexpr int legacyCatalogCells = (maxEditorColumns - 1) * 6;
using CatalogLayout = std::array<int, catalogCells>;

inline bool parseCatalogLayout(juce::String text, CatalogLayout& layout)
{
    const juce::String symbols("0123456789ABCDEFGHI");
    if (text.isEmpty() || text.length() > legacyCatalogCells) return false;
    CatalogLayout decoded;
    decoded.fill(-1);
    std::array<bool, module_order::descriptions.size()> seen {};
    size_t cell = 0;
    bool beyondCatalog = false;
    for (const auto symbol : text)
    {
        if (symbol == '.') { ++cell; continue; }
        const auto type = symbols.indexOfChar(symbol);
        if (!juce::isPositiveAndBelow(type, int(seen.size())) || seen[size_t(type)]) return false;
        if (cell < decoded.size()) decoded[cell] = type;
        else beyondCatalog = true;
        ++cell;
        seen[size_t(type)] = true;
    }
    // A layout that used the removed tiles falls back to the default placement.
    if (beyondCatalog)
    {
        layout = module_order::defaultCatalogCells;
        return true;
    }
    for (const int type : module_order::defaultCatalogOrder)
        if (!seen[size_t(type)])
        {
            const auto empty = std::find(decoded.begin(), decoded.end(), -1);
            if (empty == decoded.end()) return false;
            *empty = type;
        }
    layout = decoded;
    return true;
}

inline juce::String serialiseCatalogLayout(const CatalogLayout& layout)
{
    juce::String result;
    const juce::String symbols("0123456789ABCDEFGHI");
    for (const int type : layout) result += type < 0 ? juce::juce_wchar('.') : symbols[type];
    return result;
}

inline CatalogLayout inactiveModulesOrder(const juce::ValueTree& state)
{
    CatalogLayout layout;
    if (!parseCatalogLayout(state.getProperty(inactiveModulesOrderKey).toString(), layout))
    {
        layout = module_order::defaultCatalogCells;
    }
    return layout;
}

// Persist eighths of the base size: controls and gaps stay whole pixels.
inline constexpr std::array<int, 8> zoomSteps { 6, 7, 8, 10, 12, 16, 20, 24 };
inline constexpr int defaultZoomStep = 8;
inline int zoomChoiceIndex(int step)
{
    for (int index = 0; index < int(zoomSteps.size()); ++index)
        if (step == zoomSteps[size_t(index)]) return index;
    return 2; // 100% if the property has not been initialised yet.
}
inline int zoomStepForChoice(int index)
{
    return zoomSteps[size_t(juce::jlimit(0, int(zoomSteps.size()) - 1, index))];
}
inline int zoomStep(const juce::ValueTree& state)
{
    const auto step = static_cast<int>(state.getProperty(key("zoom_step"), defaultZoomStep));
    return zoomStepForChoice(zoomChoiceIndex(step));
}
inline juce::StringArray zoomChoices()
{
    juce::StringArray choices;
    for (int step : zoomSteps)
        choices.add(juce::String(step * 12.5, step % 2 != 0 ? 1 : 0));
    return choices;
}

inline constexpr int minEditorColumns = 6;
inline int editorColumns(const juce::ValueTree& state)
{
    // The width is fixed; projects may still carry a wider saved value.
    juce::ignoreUnused(state);
    return viewportControlColumns;
}

// Height is persisted as a row count, independently of width and zoom.
inline int editorRows(const juce::ValueTree& state)
{
    return juce::jlimit(minEditorRows, maxEditorRows,
        int(state.getProperty(key("editor_rows"), defaultEditorRows)));
}
inline juce::StringArray windowHeightChoices()
{
    juce::StringArray choices;
    for (int rows = minEditorRows; rows <= maxEditorRows; ++rows)
        choices.add(juce::String(rows));
    return choices;
}

inline int dockControlCount(const juce::ValueTree& state)
{
    return juce::jlimit(1, 12, int(state.getProperty(key("dock_count"), 6)));
}

// True when this plugin window has keyboard focus. Realtime modifier polls must
// be gated on this so that key presses meant for the host are not interpreted here.
inline bool hasPluginKeyboardFocus(const juce::Component& component)
{
    const auto* topLevel = component.getTopLevelComponent();

    if (topLevel == nullptr)
        return false;

    if (auto* peer = topLevel->getPeer())
        return peer->isFocused();

    return topLevel->hasKeyboardFocus(true);
}

inline std::optional<bool> validate(const juce::Identifier& property, const juce::var& value)
{
    const auto selectionPrefix = key("selected.").toString();
    if (property.toString().startsWith(selectionPrefix))
    {
        const auto id = property.toString().substring(selectionPrefix.length());
        return id.isNotEmpty() && id.length() % 2 == 0 && id.containsOnly("0123456789abcdefABCDEF")
            && crossover_ui::hasExactBooleanValue(value);
    }
    if (property.toString().startsWith(key("dock.meta.").toString()))
    {
        const auto id = property.toString().substring(key("dock.meta.").toString().length());
        return id.isNotEmpty() && id.length() % 2 == 0
            && id.containsOnly("0123456789abcdefABCDEF") && value.isString()
            && value.toString().length() <= 2048;
    }
    if (property == key("quick_access"))
    {
        if (!value.isString() || value.toString().length() > 32768) return false;
        const auto order = juce::StringArray::fromTokens(value.toString(), "|", "");
        if (order.size() > 64) return false;
        for (const auto& id : order)
            if (id.isEmpty() || (id.length() % 2) != 0 || !id.containsOnly("0123456789abcdefABCDEF"))
                return false;
        return true;
    }
    if (property == controlTextureSeedKey) return validControlTextureSeed(value);
    if (property == module_colours::stateKey) return module_colours::decode(value).has_value();
    if (property == inactiveModulesOrderKey)
    {
        CatalogLayout layout {};
        return value.isString() && parseCatalogLayout(value.toString(), layout);
    }
    if (property == pinnedUnitOrderKey)
    {
        if (!value.isString() || value.toString().length() > 32768) return false;
        const auto raw = value.toString();
        const auto order = juce::StringArray::fromTokens(raw, "|", "");
        juce::StringArray seen;
        for (const auto& id : order)
        {
            if (!validPinnedUnitIdentity(id) || seen.contains(id)) return false;
            seen.add(id);
        }
        return order.joinIntoString("|") == raw;
    }
    if (property == key("pinned_routing_order"))
    {
        if (!value.isString() || value.toString().length() > 704) return false;
        const auto raw = value.toString();
        const auto order = juce::StringArray::fromTokens(raw, "|", "");
        if (order.size() > 64 || (raw.isNotEmpty() && order.isEmpty())) return false;
        juce::StringArray seen;
        for (const auto& item : order)
        {
            const auto id = item.getLargeIntValue();
            if (item.isEmpty() || item.length() > 10 || !item.containsOnly("0123456789")
                || id <= 0 || id > std::numeric_limits<int>::max()
                || item != juce::String(id) || seen.contains(item)) return false;
            seen.add(item);
        }
        return order.joinIntoString("|") == raw;
    }
    if (property == key("plink"))
        return value.isString() && value.toString().length() <= 262144;
    if (property == key("unit_preset"))
        return value.isString() && value.toString().length() <= 255;
    if (property == key("modules_collapsed"))
        return value.isString() && value.toString().length() <= 32768;
    if (property == key("control_help_enabled"))
        return crossover_ui::hasExactBooleanValue(value);
    if (property == key("editor_columns"))
        return crossover_ui::hasExactIntegerValue(value, minEditorColumns, maxEditorColumns);
    if (property == key("editor_rows"))
        return crossover_ui::hasExactIntegerValue(value, minEditorRows, maxEditorRows);
    if (property == key("dock_count")) return crossover_ui::hasExactIntegerValue(value, 1, 12);
    if (property == key("zoom_step"))
    {
        for (const auto step : zoomSteps)
            if (value.toString() == juce::String(step)) return true;
        return false;
    }
    for (const auto* name : { "about.expanded", "dock_only", "dock_vertical", "dock_hidden", "routing.containers" })
        if (property == key(name)) return crossover_ui::hasExactBooleanValue(value);
    for (const auto* name : { "active_instance", "scroll.eql", "scroll.routing.x", "scroll.routing.y" })
        if (property == key(name)) return crossover_ui::hasExactIntegerValue(value, 0, std::numeric_limits<int>::max());
    for (size_t i = 0; i < ava::crossover::Splitter::numRanges; ++i)
        if (property == key("eql.expanded." + juce::String(static_cast<int>(i))))
            return crossover_ui::hasExactIntegerValue(value, -1, 63);
    return std::nullopt;
}
}
