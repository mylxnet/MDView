// app/scrollbar.h
// 职责：自绘垂直滚动条的状态、几何计算、命中测试与绘制。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "gfx.h"

#include <windows.h>

namespace mdv {

struct Scrollbar {
    static constexpr float kWidth = 13.0f;
    static constexpr float kMinThumb = 28.0f;

    bool visible = false;
    bool hover = false;
    bool dragging = false;
    float thumbTop = 0.0f;
    float thumbHeight = 0.0f;
    float dragGrab = 0.0f;   // 按下点相对滑块顶部的偏移
};

// 按内容高度与视口高度更新滑块几何
void UpdateScrollbar(Scrollbar* bar, float viewportHeight, float contentHeight, float scrollY);

// x 是否落在滚动条区域内
bool ScrollbarHitTest(const Scrollbar& bar, float x, float clientWidth);

// 滑块可移动范围内的比例（0..1）
float ScrollbarRatio(const Scrollbar& bar);

// 由滑块顶部位置反算滚动偏移
float ScrollYFromThumb(const Scrollbar& bar, float thumbTop, float viewportHeight,
                       float contentHeight);

// 在客户区 y ∈ [top, top + height] 内绘制滚动条
void ScrollbarDraw(ID2D1HwndRenderTarget* rt, const Scrollbar& bar, Gfx& gfx, float clientWidth,
                   float top, float height);

}  // namespace mdv
