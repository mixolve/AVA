#pragma once

inline constexpr int uiGap = 8;
inline constexpr int uiGapDouble = uiGap * 2;
inline constexpr int viewportControlColumns = 7;
inline constexpr int squareControlSize = 80;
inline constexpr int editorRows = 7;
inline constexpr int controlBlockPadding = uiGap;

inline constexpr int controlInnerGap = 2;
// A 1px outer frame inset plus its edge thickness. Keep the same extra
// 1px clearance from frame to content for every populated control.
inline constexpr int controlEdgeInset = controlInnerGap + 3;

// A tile cut down to one row (name) or two (name and value).
inline constexpr int tileHeightForRows(int rows) noexcept
{
    return rows * 22 + (rows - 1) * controlInnerGap + 2 * controlEdgeInset;
}

// The viewport holds whole two row tiles. Above it is the pinned INSTS/UNITS
// row and below it the DOCK, each a two row tile with a gap on both sides.
inline constexpr int expandedHeightForRows(int rows) noexcept
{
    return 2 * (tileHeightForRows(2) + 2 * uiGap) + rows * tileHeightForRows(2) + (rows - 1) * uiGap;
}

inline constexpr int backgroundArtworkWidth = 2 * uiGap + 12 * squareControlSize + 11 * uiGap;
inline constexpr int maximumEditorHeight = expandedHeightForRows(editorRows);
// Keep the existing artwork scale after reducing the top margin by one gap.
inline constexpr int backgroundCacheSide = maximumEditorHeight + uiGap > backgroundArtworkWidth
    ? maximumEditorHeight + uiGap : backgroundArtworkWidth;

// The left column: M/U/I, then ten one row names. These gaps make it exactly
// as high as seven two row tiles of the viewport.
inline constexpr int sidebarTopGap = 10; // under M/U/I
inline constexpr int sidebarGap = 6;     // between the names
static_assert(tileHeightForRows(2) + sidebarTopGap + 10 * tileHeightForRows(1) + 9 * sidebarGap
              == 7 * tileHeightForRows(2) + 6 * uiGap);

// One common row for values and internal controls on a full-size tile.
inline constexpr int controlContentRowHeight(int height) noexcept
{
    if (height == tileHeightForRows(1) || height == tileHeightForRows(2)) return 22;
    const int available = height - 2 * controlEdgeInset - 2 * controlInnerGap;
    return available > 0 ? available / 3 : 0;
}
static_assert(controlContentRowHeight(squareControlSize) == 22);

inline constexpr int controlBlockHeaderButtonInset = 4;
