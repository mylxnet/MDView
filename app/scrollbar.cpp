// app/scrollbar.cpp
// 职责：滚动条几何与绘制。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "scrollbar.h"

#include <algorithm>

namespace mdv {

void UpdateScrollbar(Scrollbar* bar, float viewportHeight, float contentHeight, float scrollY) {
    bar->visible = contentHeight > viewportHeight + 0.5f;
    if (!bar->visible || viewportHeight <= 0.0f) {
        bar->thumbTop = 0.0f;
        bar->thumbHeight = 0.0f;
        return;
    }
    float ratio = viewportHeight / contentHeight;
    bar->thumbHeight = std::max(Scrollbar::kMinThumb, viewportHeight * ratio);
    float travel = std::max(0.0f, viewportHeight - bar->thumbHeight);
    float maxScroll = std::max(0.0f, contentHeight - viewportHeight);
    float t = maxScroll > 0.0f ? scrollY / maxScroll : 0.0f;
    bar->thumbTop = travel * std::min(1.0f, std::max(0.0f, t));
}

bool ScrollbarHitTest(const Scrollbar& bar, float x, float clientWidth) {
    if (!bar.visible) {
        return false;
    }
    return x >= clientWidth - Scrollbar::kWidth;
}

float ScrollbarRatio(const Scrollbar& bar) {
    return bar.thumbHeight > 0.0f ? bar.thumbTop : 0.0f;
}

float ScrollYFromThumb(const Scrollbar& bar, float thumbTop, float viewportHeight,
                       float contentHeight) {
    float travel = std::max(0.0f, viewportHeight - bar.thumbHeight);
    if (travel <= 0.0f) {
        return 0.0f;
    }
    float t = std::min(1.0f, std::max(0.0f, thumbTop / travel));
    return t * std::max(0.0f, contentHeight - viewportHeight);
}

void ScrollbarDraw(ID2D1HwndRenderTarget* rt, const Scrollbar& bar, Gfx& gfx, float clientWidth,
                   float top, float height) {
    if (!bar.visible) {
        return;
    }
    const float left = clientWidth - Scrollbar::kWidth;

    if (gfx.bScrollTrack) {
        rt->FillRectangle(D2D1::RectF(left, top, clientWidth, top + height),
                          gfx.bScrollTrack.Get());
    }
    if (gfx.bScrollThumbHot && gfx.bRule) {
        rt->FillRectangle(D2D1::RectF(left, top, left + 1.0f, top + height), gfx.bRule.Get());
    }

    ID2D1Brush* thumb = (bar.hover || bar.dragging) && gfx.bScrollThumbHot
                            ? gfx.bScrollThumbHot.Get()
                            : gfx.bScrollThumb.Get();
    if (!thumb) {
        return;
    }
    const float inset = 3.0f;
    D2D1_RECT_F rect = D2D1::RectF(left + inset, top + bar.thumbTop + inset, clientWidth - inset,
                                   top + bar.thumbTop + bar.thumbHeight - inset);
    if (rect.bottom > rect.top) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 3.5f, 3.5f), thumb);
    }
}

}  // namespace mdv
