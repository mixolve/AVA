#pragma once

#include "../modules/shared/StateValidation.h"

#include <algorithm>
#include <optional>
#include <vector>

namespace shell_filter_order_state
{
using ava::modules::state::isPermutation;

inline juce::String encode(const std::vector<int>& order, const int activeCount)
{
    if (activeCount <= 0 || ! isPermutation(order, activeCount))
        return {};

    juce::StringArray values;
    values.ensureStorageAllocated(activeCount);

    for (int orderIndex = 0; orderIndex < activeCount; ++orderIndex)
        values.add(juce::String(order[static_cast<size_t>(orderIndex)]));

    return values.joinIntoString(",");
}

inline std::optional<std::vector<int>> decode(const juce::String& text,
                                              const int activeCount,
                                              const int maximumCount)
{
    if (activeCount < 0 || activeCount > maximumCount)
        return std::nullopt;

    if (activeCount == 0)
        return text.isEmpty() ? std::optional<std::vector<int>> { std::vector<int> {} }
                              : std::nullopt;

    if (text.isEmpty())
        return std::nullopt;

    const auto tokens = juce::StringArray::fromTokens(text, ",", "");

    if (tokens.size() != activeCount)
        return std::nullopt;

    std::vector<int> order;
    order.reserve(static_cast<size_t>(maximumCount));

    for (const auto& token : tokens)
    {
        const auto filterIndex = token.getIntValue();

        if (token != juce::String(filterIndex))
            return std::nullopt;

        order.push_back(filterIndex);
    }

    if (! isPermutation(order, activeCount))
        return std::nullopt;

    for (int filterIndex = activeCount; filterIndex < maximumCount; ++filterIndex)
        order.push_back(filterIndex);

    return order;
}

inline bool isCurrentEncoding(const juce::String& text, const int maximumCount)
{
    if (text.isEmpty())
        return false;

    const auto tokens = juce::StringArray::fromTokens(text, ",", "");
    return decode(text, tokens.size(), maximumCount).has_value();
}

// FILTERS has a fixed number of cells, one per possible filter.
inline constexpr int cellCount = 36;

inline int firstFreeCell(const std::vector<int>& cells)
{
    int cell = 0;
    for (const int used : cells) { if (used != cell) break; ++cell; }
    return cell;
}

// The cell of every filter, by its place in the order: rising and without repeats.
// A filter without a cell takes the first free one.
inline std::vector<int> fitCells(std::vector<int> cells, int count)
{
    std::sort(cells.begin(), cells.end());
    cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
    cells.erase(std::remove_if(cells.begin(), cells.end(), [](int cell) { return cell < 0 || cell >= cellCount; }), cells.end());
    if (int(cells.size()) > count) cells.resize(size_t(juce::jmax(0, count)));
    while (int(cells.size()) < count)
    {
        const int cell = firstFreeCell(cells);
        cells.insert(std::lower_bound(cells.begin(), cells.end(), cell), cell);
    }
    return cells;
}

// The filter at `position` goes to `cell`. A filter already there takes its place.
inline void moveToCell(std::vector<int>& order, std::vector<int>& cells, int position, int cell)
{
    if (cell < 0 || cell >= cellCount) return;
    const auto found = std::lower_bound(cells.begin(), cells.end(), cell);
    if (found != cells.end() && *found == cell)
    {
        std::swap(order[size_t(position)], order[size_t(found - cells.begin())]);
        return;
    }
    const int filter = order[size_t(position)];
    order.erase(order.begin() + position);
    cells.erase(cells.begin() + position);
    const auto at = std::lower_bound(cells.begin(), cells.end(), cell);
    order.insert(order.begin() + (at - cells.begin()), filter);
    cells.insert(at, cell);
}

// The newest filter is last in the order; `cells` holds the ones before it.
inline void placeNewFilter(std::vector<int>& order, std::vector<int>& cells, int count, int cell)
{
    if (cell < 0 || std::binary_search(cells.begin(), cells.end(), cell)) cell = firstFreeCell(cells);
    const auto at = std::lower_bound(cells.begin(), cells.end(), cell);
    const auto position = at - cells.begin();
    cells.insert(at, cell);
    std::rotate(order.begin() + position, order.begin() + count - 1, order.begin() + count);
}

inline juce::String encodeCells(const std::vector<int>& cells)
{
    juce::StringArray values;
    for (const int cell : cells) values.add(juce::String(cell));
    return values.joinIntoString(",");
}

inline std::vector<int> decodeCells(const juce::String& text)
{
    std::vector<int> cells;
    for (const auto& token : juce::StringArray::fromTokens(text, ",", ""))
        cells.push_back(juce::jlimit(0, 4095, token.getIntValue()));
    return cells;
}

inline std::vector<int> makeIdentity(const int maximumCount)
{
    std::vector<int> order;
    order.reserve(static_cast<size_t>(juce::jmax(0, maximumCount)));

    for (int filterIndex = 0; filterIndex < maximumCount; ++filterIndex)
        order.push_back(filterIndex);

    return order;
}
}
