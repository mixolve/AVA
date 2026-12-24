#pragma once

inline constexpr int uiGap = 8;
inline constexpr int uiGapDouble = uiGap * 2;
inline constexpr int viewportControlColumns = 7;
inline constexpr int squareControlSize = 80;
inline constexpr int editorRows = 7;
// Count complete tile rows, including the fixed INSTS and DOCK rows.
// Each extra row adds exactly one tile + gap.
inline constexpr int expandedHeightForRows(int rows) noexcept
{
    return uiGap + rows * (squareControlSize + uiGap);
}
inline constexpr int backgroundArtworkWidth = 2 * uiGap + 12 * squareControlSize + 11 * uiGap;
inline constexpr int maximumEditorHeight = expandedHeightForRows(editorRows);
// Keep the existing artwork scale after reducing the top margin by one gap.
inline constexpr int backgroundCacheSide = maximumEditorHeight + uiGap > backgroundArtworkWidth
    ? maximumEditorHeight + uiGap : backgroundArtworkWidth;
inline constexpr int controlBlockPadding = uiGap;

inline constexpr int controlInnerGap = 2;
// A 1px outer frame inset plus its edge thickness. Keep the same extra
// 1px clearance from frame to content for every populated control.
inline constexpr int controlEdgeInset = controlInnerGap + 3;

// One common row for values and internal controls on a full-size tile.
// A tile cut down to one row (name) or two (name and value).
inline constexpr int tileHeightForRows(int rows) noexcept
{
    return rows * 22 + (rows - 1) * controlInnerGap + 2 * controlEdgeInset;
}

inline constexpr int controlContentRowHeight(int height) noexcept
{
    if (height == tileHeightForRows(1) || height == tileHeightForRows(2)) return 22;
    const int available = height - 2 * controlEdgeInset - 2 * controlInnerGap;
    return available > 0 ? available / 3 : 0;
}
static_assert(controlContentRowHeight(squareControlSize) == 22);

inline constexpr int controlBlockHeaderButtonInset = 4;
