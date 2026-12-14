#pragma once

inline constexpr int uiGap = 8;
inline constexpr int uiGapDouble = uiGap * 2;
inline constexpr int viewportControlColumns = 6;
inline constexpr int maximumEditorHeight = 2000;

inline constexpr int controlBlockHeaderHeight = 22;
inline constexpr int controlBlockFrameThickness = 2;
inline constexpr int controlBlockPadding = uiGap;

inline constexpr int controlInnerGap = 2;
// A 1px outer frame inset plus its edge thickness. Keep the same extra
// 1px clearance from frame to content for every populated control.
inline constexpr int controlEdgeInset = controlInnerGap + 3;

inline constexpr int controlBlockHeaderButtonInset = 4;
