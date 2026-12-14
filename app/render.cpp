// app/render.cpp
// 职责：块绘制、代码块底色、表格网格、引用竖线、任务勾选框、空态提示。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "render.h"

#include <algorithm>
#include <cwchar>
#include <vector>

namespace mdv {
namespace {

constexpr float kCodePadH = 16.0f;
constexpr float kCodePadV = 14.0f;
const wchar_t* kSignatureText = L"by Mr lin";

// 用 12 px 雅黑量一段状态栏文字的宽度
float MeasureStatusText(Gfx& gfx, const wchar_t* text) {
    if (!gfx.dwrite || !text) {
        return 0.0f;
    }
    ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(gfx.dwrite->CreateTextFormat(L"Microsoft YaHei", nullptr,
                                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                            DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"zh-CN",
                                            fmt.Put()))) {
        return 0.0f;
    }
    ComPtr<IDWriteTextLayout> layout;
    const UINT32 len = static_cast<UINT32>(wcslen(text));
    if (FAILED(gfx.dwrite->CreateTextLayout(text, len, fmt.Get(), 2000.0f, 40.0f,
                                            layout.Put()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

constexpr float kCopyBtnSize = 24.0f;    // 复制按钮边长（96 DPI 基准）
constexpr float kCopyBtnInset = 8.0f;    // 距代码块右上角的距离
constexpr float kCellPadH = 12.0f;
constexpr float kCellPadV = 7.0f;

// 行内代码：按行画圆角浅灰底 + 细边框，再画文字
void DrawCodeRuns(ID2D1HwndRenderTarget* rt, IDWriteTextLayout* tl,
                  const std::vector<InlineSpan>& spans, float originX, float originY, float baseline,
                  Gfx& g) {
    ID2D1Brush* chipBg = g.bCodeChipBg ? g.bCodeChipBg.Get() : g.bCodeBg.Get();
    if (!tl || spans.empty() || !chipBg) {
        return;
    }
    const float padX = 2.0f * g.zoom;
    const float padY = 1.0f * g.zoom;
    const float radius = 3.0f * g.zoom;

    for (const auto& sp : spans) {
        if (sp.end <= sp.begin) {
            continue;
        }
        UINT32 count = 0;
        tl->HitTestTextRange(static_cast<UINT32>(sp.begin),
                             static_cast<UINT32>(sp.end - sp.begin), 0.0f, 0.0f, nullptr, 0,
                             &count);
        if (count == 0) {
            continue;
        }
        std::vector<DWRITE_HIT_TEST_METRICS> metrics(count);
        UINT32 actual = 0;
        if (FAILED(tl->HitTestTextRange(static_cast<UINT32>(sp.begin),
                                        static_cast<UINT32>(sp.end - sp.begin), 0.0f, 0.0f,
                                        metrics.data(), count, &actual))) {
            continue;
        }
        for (UINT32 i = 0; i < actual; ++i) {
            const auto& m = metrics[i];
            if (m.length == 0) {
                continue;
            }
            // 垂直方向用字形上伸/下伸，不用行高：行高会把底色拉得比文字高很多
            const float lineTop = originY + m.top;
            const float top = lineTop + baseline - g.CodeAscent() - padY;
            const float bottom = lineTop + baseline + g.CodeDescent() + padY;
            D2D1_RECT_F rect = D2D1::RectF(originX + m.left - padX, top,
                                           originX + m.left + m.width + padX, bottom);
            rt->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), chipBg);
            // 边框用表格边框色，比代码块边框深一点，正文里更容易分辨
            ID2D1Brush* border = g.bTableBorder ? g.bTableBorder.Get() : g.bCodeBorder.Get();
            if (border) {
                rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), border, 1.0f);
            }
        }
    }
}

void DrawTextLayout(ID2D1HwndRenderTarget* rt, IDWriteTextLayout* tl, float x, float y,
                    ID2D1Brush* brush) {
    if (!tl || !brush) {
        return;
    }
    rt->DrawTextLayout(D2D1::Point2F(x, y), tl, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// 复制图标：两张叠起来的纸；复制成功后改成对勾
void DrawCopyIcon(ID2D1HwndRenderTarget* rt, const D2D1_RECT_F& r, Gfx& g, bool hover,
                  bool copied) {
    const float z = g.zoom;
    if (hover && g.bCodeChipBg) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, 4.0f * z, 4.0f * z), g.bCodeChipBg.Get());
    }
    ID2D1Brush* color = nullptr;
    if (copied && g.bCheck) {
        color = g.bCheck.Get();
    } else if (g.bDim) {
        color = g.bDim.Get();
    }
    if (!color) {
        return;
    }
    const float cx = (r.left + r.right) * 0.5f;
    const float cy = (r.top + r.bottom) * 0.5f;
    if (copied) {
        rt->DrawLine(D2D1::Point2F(cx - 5.0f * z, cy + 0.2f * z),
                     D2D1::Point2F(cx - 1.4f * z, cy + 3.8f * z), color, 1.7f * z);
        rt->DrawLine(D2D1::Point2F(cx - 1.4f * z, cy + 3.8f * z),
                     D2D1::Point2F(cx + 5.0f * z, cy - 3.8f * z), color, 1.7f * z);
    } else {
        D2D1_ROUNDED_RECT back = D2D1::RoundedRect(
            D2D1::RectF(cx - 1.0f * z, cy - 6.5f * z, cx + 5.5f * z, cy + 3.5f * z), 1.5f * z,
            1.5f * z);
        D2D1_ROUNDED_RECT front = D2D1::RoundedRect(
            D2D1::RectF(cx - 5.5f * z, cy - 3.5f * z, cx + 1.0f * z, cy + 6.5f * z), 1.5f * z,
            1.5f * z);
        rt->DrawRoundedRectangle(back, color, 1.2f * z);
        if (g.bCodeBg) {
            rt->FillRoundedRectangle(front, g.bCodeBg.Get());
        }
        rt->DrawRoundedRectangle(front, color, 1.2f * z);
    }
}

void DrawCodeBlock(ID2D1HwndRenderTarget* rt, const LayoutBlock& lb, Gfx& g, float x, float top,
                   float width, bool hover, bool copied) {
    D2D1_RECT_F rect = D2D1::RectF(x, top, x + width, top + lb.height);
    if (g.bCodeBg) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 4.0f, 4.0f), g.bCodeBg.Get());
    }
    if (g.bCodeBorder) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, 4.0f, 4.0f), g.bCodeBorder.Get(), 1.0f);
    }
    DrawTextLayout(rt, lb.layout.Get(), x + kCodePadH * g.zoom,
                   top + kCodePadV * g.zoom, g.bText.Get());
    DrawCopyIcon(rt, CodeCopyRect(x, top, width, g.zoom), g, hover, copied);
}

void DrawTable(ID2D1HwndRenderTarget* rt, const LayoutBlock& lb, Gfx& g, float x, float top) {
    float y = top;
    for (size_t r = 0; r < lb.cells.size(); ++r) {
        float rowH = lb.rowHeights[r];
        if (r == 0 && g.bTableHead) {
            rt->FillRectangle(D2D1::RectF(x, y, x + lb.tableWidth, y + rowH), g.bTableHead.Get());
        }
        float cx = x;
        for (size_t j = 0; j < lb.cells[r].size(); ++j) {
            float cw = lb.colWidths[j];
            if (r < lb.cellCodeSpans.size() && j < lb.cellCodeSpans[r].size()) {
                DrawCodeRuns(rt, lb.cells[r][j].Get(), lb.cellCodeSpans[r][j],
                             cx + kCellPadH * g.zoom, y + kCellPadV * g.zoom,
                             g.BaselineOf(g.CellSize()), g);
            }
            DrawTextLayout(rt, lb.cells[r][j].Get(), cx + kCellPadH * g.zoom,
                           y + kCellPadV * g.zoom, g.bText.Get());
            if (g.bTableBorder) {
                rt->DrawLine(D2D1::Point2F(cx, y), D2D1::Point2F(cx, y + rowH),
                             g.bTableBorder.Get(), 1.0f);
            }
            cx += cw;
        }
        if (g.bTableBorder) {
            rt->DrawLine(D2D1::Point2F(cx, y), D2D1::Point2F(cx, y + rowH), g.bTableBorder.Get(),
                         1.0f);
            rt->DrawLine(D2D1::Point2F(x, y + rowH), D2D1::Point2F(cx, y + rowH),
                         g.bTableBorder.Get(), 1.0f);
        }
        y += rowH;
    }
    if (g.bTableBorder && !lb.cells.empty()) {
        rt->DrawLine(D2D1::Point2F(x, top), D2D1::Point2F(x + lb.tableWidth, top),
                     g.bTableBorder.Get(), 1.0f);
    }
}

void DrawTaskBox(ID2D1HwndRenderTarget* rt, const LayoutBlock& lb, Gfx& g, float x, float y) {
    float s = lb.checkboxSize;
    D2D1_RECT_F rect = D2D1::RectF(x, y + 3.0f * g.zoom, x + s, y + 3.0f * g.zoom + s);
    if (lb.taskDone && g.bCheck) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 3.0f, 3.0f), g.bCheck.Get());
        if (g.bText) {
            float midY = (rect.top + rect.bottom) * 0.5f;
            rt->DrawLine(D2D1::Point2F(rect.left + s * 0.22f, midY),
                         D2D1::Point2F(rect.left + s * 0.42f, midY + s * 0.22f),
                         g.bText.Get(), 1.8f * g.zoom);
            rt->DrawLine(D2D1::Point2F(rect.left + s * 0.42f, midY + s * 0.22f),
                         D2D1::Point2F(rect.left + s * 0.78f, midY - s * 0.24f),
                         g.bText.Get(), 1.8f * g.zoom);
        }
    } else if (g.bTableBorder) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, 3.0f, 3.0f), g.bTableBorder.Get(),
                                 1.0f * g.zoom);
    }
}

}  // namespace

D2D1_RECT_F CodeCopyRect(float blockX, float blockTop, float blockWidth, float zoom) {
    const float s = kCopyBtnSize * zoom;
    const float inset = kCopyBtnInset * zoom;
    const float right = blockX + blockWidth - inset;
    return D2D1::RectF(right - s, blockTop + inset, right, blockTop + inset + s);
}

float ContentOriginX(const LayoutDoc& lay, const Scrollbar& bar, float clientWidth) {
    float viewportW = clientWidth - (bar.visible ? Scrollbar::kWidth : 0.0f);
    return std::max(24.0f, (viewportW - lay.contentWidth) * 0.5f);
}

void RenderDocument(ID2D1HwndRenderTarget* rt, const LayoutDoc& lay, Gfx& gfx,
                    const Selection& sel, const Scrollbar& bar, float scrollY,
                    float clientWidth, float clientHeight, int hoverCode, int copiedCode) {
    const float viewportH = clientHeight - metrics::kStatusHeight;

    if (!lay.valid) {
        ScrollbarDraw(rt, bar, gfx, clientWidth, viewportH);
        return;
    }

    const float contentX = ContentOriginX(lay, bar, clientWidth);
    const float viewportW = clientWidth - (bar.visible ? Scrollbar::kWidth : 0.0f);

    D2D1_RECT_F clip = D2D1::RectF(0.0f, 0.0f, viewportW, viewportH);
    rt->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);

    // 引用竖线
    if (gfx.bQuoteBar) {
        for (const auto& bar : lay.bars) {
            float y = contentX * 0.0f + bar.y - scrollY;
            if (y + bar.height < 0.0f || y > clientHeight) {
                continue;
            }
            rt->FillRectangle(D2D1::RectF(contentX + bar.x, y, contentX + bar.x + 3.0f,
                                          y + bar.height),
                              gfx.bQuoteBar.Get());
        }
    }

    DrawSelection(rt, lay, gfx, sel, contentX, scrollY);

    for (size_t bi = 0; bi < lay.blocks.size(); ++bi) {
        const LayoutBlock& lb = lay.blocks[bi];
        float top = lb.y - scrollY;
        if (top + lb.height < -8.0f || top > clientHeight + 8.0f) {
            continue;
        }
        float x = contentX + lb.indent;

        ID2D1Brush* textBrush = lb.dim ? gfx.bDim.Get() : gfx.bText.Get();

        switch (lb.type) {
        case BlockType::Heading:
        case BlockType::Paragraph:
            DrawCodeRuns(rt, lb.layout.Get(), lb.codeSpans, x + lb.textX, top + lb.textTop,
                         lb.baseline, gfx);
            DrawTextLayout(rt, lb.layout.Get(), x, top, textBrush);
            break;

        case BlockType::ListItem: {
            if (lb.task) {
                DrawTaskBox(rt, lb, gfx, x, top);
                if (lb.taskDone && gfx.bDim) {
                    DrawTextLayout(rt, lb.layout.Get(), x + lb.markerWidth, top,
                                   gfx.bText.Get());
                } else {
                    DrawTextLayout(rt, lb.layout.Get(), x + lb.markerWidth, top,
                                   gfx.bText.Get());
                }
            } else {
                DrawTextLayout(rt, lb.marker.Get(), x, top, textBrush);
                // 列表项：textX 已包含标记宽度，不能再加 markerWidth
                DrawCodeRuns(rt, lb.layout.Get(), lb.codeSpans, x + lb.textX, top + lb.textTop,
                             lb.baseline, gfx);
                DrawTextLayout(rt, lb.layout.Get(), x + lb.markerWidth, top, textBrush);
            }
            break;
        }

        case BlockType::CodeBlock:
            DrawCodeBlock(rt, lb, gfx, x, top, lay.contentWidth - lb.indent,
                          hoverCode == static_cast<int>(bi), copiedCode == static_cast<int>(bi));
            break;

        case BlockType::Table:
            DrawTable(rt, lb, gfx, x, top);
            break;

        case BlockType::Rule:
            if (gfx.bRule) {
                rt->FillRectangle(D2D1::RectF(x, top, x + lay.contentWidth - lb.indent, top + 1.0f),
                                  gfx.bRule.Get());
            }
            break;

        case BlockType::Quote:
            break;
        }
    }

    rt->PopAxisAlignedClip();

    ScrollbarDraw(rt, bar, gfx, clientWidth, viewportH);
}

bool StatusSignatureHit(Gfx& gfx, float clientWidth, float clientHeight, float x, float y) {
    const float top = clientHeight - metrics::kStatusHeight;
    if (y < top || y > clientHeight) {
        return false;
    }
    const float sigW = MeasureStatusText(gfx, kSignatureText) + 2.0f;
    const float left = clientWidth - 10.0f - sigW;
    return x >= left - 2.0f && x <= clientWidth;
}

void RenderStatusBar(ID2D1HwndRenderTarget* rt, Gfx& gfx, const std::wstring& path,
                     size_t charCount, bool hasDoc, int zoomPercent, const std::wstring& version,
                     float clientWidth, float clientHeight, bool signatureHover) {
    const float top = clientHeight - metrics::kStatusHeight;
    if (gfx.bStatusBg) {
        rt->FillRectangle(D2D1::RectF(0.0f, top, clientWidth, clientHeight), gfx.bStatusBg.Get());
    }
    if (gfx.bRule) {
        rt->FillRectangle(D2D1::RectF(0.0f, top, clientWidth, top + 1.0f), gfx.bRule.Get());
    }

    ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(gfx.dwrite->CreateTextFormat(L"Microsoft YaHei", nullptr,
                                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                            DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"zh-CN",
                                            fmt.Put()))) {
        return;
    }

    const float textTop = top + 5.0f;
    const float textBottom = clientHeight - 3.0f;

    // 左：文件路径
    std::wstring left = hasDoc ? path : L"未打开文件";
    if (gfx.bDim) {
        rt->DrawTextW(left.c_str(), static_cast<UINT32>(left.size()), fmt.Get(),
                      D2D1::RectF(10.0f, textTop, clientWidth * 0.55f, textBottom),
                      gfx.bDim.Get());
    }

    // 中：字数
    if (hasDoc && gfx.bDim) {
        std::wstring count = std::to_wstring(charCount) + L" 字";
        rt->DrawTextW(count.c_str(), static_cast<UINT32>(count.size()), fmt.Get(),
                      D2D1::RectF(clientWidth * 0.55f, textTop, clientWidth * 0.72f, textBottom),
                      gfx.bDim.Get());
    }

    // 右：缩放 · 版本 · 署名（署名可点，打开仓库）
    if (gfx.bDim) {
        const float sigW = MeasureStatusText(gfx, kSignatureText) + 2.0f;
        const float rightEdge = clientWidth - 10.0f;
        const float sigLeft = rightEdge - sigW;
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);

        std::wstring prefix = std::to_wstring(zoomPercent) + L"% · v" + version + L" · ";
        rt->DrawTextW(prefix.c_str(), static_cast<UINT32>(prefix.size()), fmt.Get(),
                      D2D1::RectF(clientWidth * 0.6f, textTop, sigLeft - 2.0f, textBottom),
                      gfx.bDim.Get());

        ID2D1Brush* sigBrush = (signatureHover && gfx.bLink) ? gfx.bLink.Get() : gfx.bDim.Get();
        rt->DrawTextW(kSignatureText, static_cast<UINT32>(wcslen(kSignatureText)), fmt.Get(),
                      D2D1::RectF(sigLeft, textTop, rightEdge, textBottom), sigBrush);
        if (signatureHover && gfx.bLink) {
            rt->DrawLine(D2D1::Point2F(sigLeft + 1.0f, textBottom - 1.0f),
                         D2D1::Point2F(rightEdge, textBottom - 1.0f), gfx.bLink.Get(), 1.0f);
        }
    }
}

void RenderEmptyState(ID2D1HwndRenderTarget* rt, Gfx& gfx, const std::wstring& line1,
                      const std::wstring& line2, const std::wstring& error) {
    D2D1_SIZE_F size = rt->GetSize();
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(gfx.dwrite->CreateTextFormat(L"Microsoft YaHei", nullptr,
                                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                            DWRITE_FONT_STRETCH_NORMAL, 15.0f, L"zh-CN",
                                            format.Put()))) {
        return;
    }
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

    float y = size.height * 0.4f;
    if (gfx.bDim) {
        rt->DrawTextW(line1.c_str(), static_cast<UINT32>(line1.size()), format.Get(),
                      D2D1::RectF(0.0f, y, size.width, y + 26.0f), gfx.bDim.Get());
        rt->DrawTextW(line2.c_str(), static_cast<UINT32>(line2.size()), format.Get(),
                      D2D1::RectF(0.0f, y + 30.0f, size.width, y + 56.0f), gfx.bDim.Get());
    }
    if (!error.empty() && gfx.bText) {
        rt->DrawTextW(error.c_str(), static_cast<UINT32>(error.size()), format.Get(),
                      D2D1::RectF(0.0f, y + 76.0f, size.width, y + 102.0f), gfx.bText.Get());
    }
}

}  // namespace mdv
