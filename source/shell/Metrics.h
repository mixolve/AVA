#pragma once

inline constexpr int uiGap = 8;
inline constexpr int uiGapDouble = uiGap * 2;
inline constexpr int viewportControlColumns = 6;
inline constexpr int squareControlSize = 80;
inline constexpr int controlBlockHeaderHeight = 22;
inline constexpr int minEditorRows = 6;
inline constexpr int maxEditorRows = 12;
inline constexpr int defaultEditorRows = 6;
// Count complete tile rows, including the fixed INSTS and DOCK rows.
// Search sits above the tile grid. Each extra row adds exactly one tile + gap.
inline constexpr int expandedHeightForRows(int rows) noexcept
{
    const int count = rows < minEditorRows ? minEditorRows
                     : rows > maxEditorRows ? maxEditorRows : rows;
    return controlBlockHeaderHeight + 2 * uiGap + count * (squareControlSize + uiGap);
}
inline constexpr int maximumExpandedEditorWidth = 2 * uiGap + 12 * squareControlSize + 11 * uiGap;
inline constexpr int maximumEditorHeight = expandedHeightForRows(maxEditorRows);
// Keep the existing artwork scale after reducing the top margin by one gap.
inline constexpr int backgroundCacheSide = maximumEditorHeight + uiGap > maximumExpandedEditorWidth
    ? maximumEditorHeight + uiGap : maximumExpandedEditorWidth;
inline constexpr int controlBlockFrameThickness = 2;
inline constexpr int controlBlockPadding = uiGap;

inline constexpr int controlInnerGap = 2;
// A 1px outer frame inset plus its edge thickness. Keep the same extra
// 1px clearance from frame to content for every populated control.
inline constexpr int controlEdgeInset = controlInnerGap + 3;

// One common row for values and internal controls on a full-size tile.
inline constexpr int controlContentRowHeight(int height) noexcept
{
    const int available = height - 2 * controlEdgeInset - 2 * controlInnerGap;
    return available > 0 ? available / 3 : 0;
}
static_assert(controlContentRowHeight(squareControlSize) == 22);

inline constexpr int controlBlockHeaderButtonInset = 4;
