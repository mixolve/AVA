#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <vector>

namespace ana::ui
{
// JUCE lines are anti-aliased, so draw individual pixels for the aliased mode.
inline void drawAliasedGraph(juce::Graphics& graphics,
                             const std::vector<juce::Point<int>>& aliasedPoints,
                             float fillBaseline, juce::Colour lineColour,
                             juce::Colour fillColour, bool shouldFill,
                             bool skipBaselineSegments)
{
    const auto rasteriseLine = [&graphics] (juce::Point<int> from, juce::Point<int> to)
    {
        auto x0 = from.x;
        auto y0 = from.y;
        const auto x1 = to.x;
        const auto y1 = to.y;
        const auto dx = std::abs(x1 - x0);
        const auto sx = x0 < x1 ? 1 : -1;
        const auto dy = -std::abs(y1 - y0);
        const auto sy = y0 < y1 ? 1 : -1;
        auto error = dx + dy;

        for (;;)
        {
            graphics.fillRect(x0, y0, 1, 1);
            if (x0 == x1 && y0 == y1)
                break;

            const auto twiceError = error * 2;
            if (twiceError >= dy)
            {
                error += dy;
                x0 += sx;
            }
            if (twiceError <= dx)
            {
                error += dx;
                y0 += sy;
            }
        }
    };

    if (shouldFill && ! aliasedPoints.empty())
    {
        const auto baselineY = juce::roundToInt(fillBaseline);
        juce::Path steppedFill;
        const auto appendColumn = [&steppedFill, baselineY] (const int x, const int y)
        {
            const auto top = static_cast<float>(std::min(y, baselineY));
            const auto left = static_cast<float>(x);
            if (steppedFill.isEmpty())
                steppedFill.startNewSubPath(left, top);
            else
                steppedFill.lineTo(left, top);
            steppedFill.lineTo(left + 1.0f, top);
        };

        appendColumn(aliasedPoints.front().x, aliasedPoints.front().y);
        for (size_t index = 1; index < aliasedPoints.size(); ++index)
        {
            const auto from = aliasedPoints[index - 1];
            const auto to = aliasedPoints[index];
            const auto xDistance = to.x - from.x;

            // Adjacent segments share a column. Fill it only once, otherwise
            // the graph opacity compounds and leaves vertical stripes.
            for (auto x = from.x + 1; x <= to.x; ++x)
            {
                const auto proportion = static_cast<float>(x - from.x)
                    / static_cast<float>(xDistance);
                const auto y = juce::roundToInt(juce::jmap(proportion,
                                                           static_cast<float>(from.y),
                                                           static_cast<float>(to.y)));
                appendColumn(x, y);
            }
        }
        steppedFill.lineTo(static_cast<float>(aliasedPoints.back().x + 1), static_cast<float>(baselineY));
        steppedFill.lineTo(static_cast<float>(aliasedPoints.front().x), static_cast<float>(baselineY));
        steppedFill.closeSubPath();
        graphics.setColour(fillColour);
        graphics.fillPath(steppedFill);
    }

    graphics.setColour(lineColour);
    if (aliasedPoints.size() == 1)
    {
        graphics.fillRect(aliasedPoints.front().x, aliasedPoints.front().y, 1, 1);
        return;
    }

    const auto baselineY = juce::roundToInt(fillBaseline);
    for (size_t index = 1; index < aliasedPoints.size(); ++index)
        if (!skipBaselineSegments || aliasedPoints[index - 1].y < baselineY
            || aliasedPoints[index].y < baselineY)
            rasteriseLine(aliasedPoints[index - 1], aliasedPoints[index]);
}
}
