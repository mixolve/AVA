#pragma once

inline constexpr int uiGap = 8;
inline constexpr int uiGapDouble = uiGap * 2;
inline constexpr int viewportControlColumns = 6;
inline constexpr int squareControlSize = 80;
inline constexpr int controlBlockHeaderHeight = 22;
inline constexpr int minEditorRows = 3;
inline constexpr int maxEditorRows = 12;
inline constexpr int defaultEditorRows = 6;
// Count complete tile rows, including the fixed INSTS and DOCK rows.
// Search sits above the tile grid. Each extra row adds exactly one tile + gap.
inline constexpr int expandedHeightForRows(int rows) noexcept
{
    const int count = rows < minEditorRows ? minEditorRows
                     : rows > maxEditorRows ? maxEditorRows : rows;
    return controlBlockHeaderHeight + 3 * uiGap + count * (squareControlSize + uiGap);
}
inline constexpr int maximumExpandedEditorWidth = 2 * uiGap + 12 * squareControlSize + 11 * uiGap;
inline constexpr int maximumEditorHeight = expandedHeightForRows(maxEditorRows);
// The current square artwork must cover the tallest expanded grid without distortion.
inline constexpr int backgroundCacheSide = maximumEditorHeight > maximumExpandedEditorWidth
    ? maximumEditorHeight : maximumExpandedEditorWidth;
inline constexpr int controlBlockFrameThickness = 2;
inline constexpr int controlBlockPadding = uiGap;

inline constexpr int controlInnerGap = 2;
// A 1px outer frame inset plus its edge thickness. Keep the same extra
// 1px clearance from frame to content for every populated control.
inline constexpr int controlEdgeInset = controlInnerGap + 3;

inline constexpr int controlBlockHeaderButtonInset = 4;
