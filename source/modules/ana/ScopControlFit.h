#pragma once
#include <algorithm>

namespace ana::scop
{
// Optional overlays must fit entirely within their lane. The upper tools
// keep priority; at the bottom, ZOOM-H keeps priority over RO-H.
constexpr bool upperControlRowFits(int laneHeight, int controlHeight, int gap) noexcept
{
    return laneHeight >= controlHeight + 2 * gap;
}

struct OfflineControlRows
{
    int rangeY = 0;
    int readoutY = 0;
    bool showRange = false;
    bool showReadouts = false;
};

constexpr OfflineControlRows fitOfflineControlRows(int laneTop, int laneBottom,
    int upperControlsBottom, int width, int readoutWidth, int controlHeight,
    int rangeHeight, int gap, bool wantsRange, bool wantsReadouts) noexcept
{
    OfflineControlRows rows;
    const auto firstFreeY = std::max(laneTop + gap, upperControlsBottom + gap);
    rows.rangeY = laneBottom - gap - rangeHeight;
    rows.showRange = wantsRange && width > 0 && rows.rangeY >= firstFreeY;
    rows.readoutY = (rows.showRange ? rows.rangeY - gap : laneBottom - gap) - controlHeight;
    rows.showReadouts = wantsReadouts && width >= 2 * readoutWidth + gap
        && rows.readoutY >= firstFreeY;
    return rows;
}
}
