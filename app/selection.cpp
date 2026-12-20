// app/selection.cpp
// 职责：文字命中测试与选区绘制/取文本。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "selection.h"

#include <algorithm>
#include <vector>

namespace mdv {
namespace {

bool HitInsideLayout(IDWriteTextLayout* tl, float lx, float ly, size_t* offset) {
    if (!tl) {
        return false;
    }
    BOOL trailing = FALSE;
    BOOL inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    if (FAILED(tl->HitTestPoint(lx, ly, &trailing, &inside, &m))) {
        return false;
    }
    *offset = m.textPosition + (trailing ? m.length : 0);
    return true;
}

// 高亮按字形上下伸画：行高可能远大于字形高度，按行高画会让文字贴在框顶部
void FillRunRects(ID2D1HwndRenderTarget* rt, IDWriteTextLayout* tl, size_t begin, size_t end,
                  float originX, float originY, ID2D1Brush* brush, float baseline, float ascent,
                  float descent) {
    if (!tl || end <= begin) {
        return;
    }
    UINT32 count = 0;
    tl->HitTestTextRange(static_cast<UINT32>(begin), static_cast<UINT32>(end - begin), 0.0f, 0.0f,
                         nullptr, 0, &count);
    if (count == 0) {
        return;
    }
    std::vector<DWRITE_HIT_TEST_METRICS> metrics(count);
    UINT32 actual = 0;
    if (FAILED(tl->HitTestTextRange(static_cast<UINT32>(begin),
                                    static_cast<UINT32>(end - begin), 0.0f, 0.0f, metrics.data(),
                                    count, &actual))) {
        return;
    }
    for (UINT32 i = 0; i < actual; ++i) {
        const auto& m = metrics[i];
        if (m.length == 0) {
            continue;
        }
        const float lineTop = originY + m.top;
        const float top = lineTop + baseline - ascent;
        const float bottom = lineTop + baseline + descent;
        rt->FillRectangle(D2D1::RectF(originX + m.left, top, originX + m.left + m.width, bottom),
                          brush);
    }
}

// 表格：定位到行列，返回线性偏移
// px / py 是内容坐标（已加滚动量），所以行起点用 lb.y，不能再减 scrollY
bool HitTable(const LayoutBlock& lb, float baseX, float px, float py, size_t* offset) {
    float rowY = lb.y;
    for (size_t r = 0; r < lb.rowHeights.size(); ++r) {
        float rowH = lb.rowHeights[r];
        if (py < rowY || py >= rowY + rowH) {
            rowY += rowH;
            continue;
        }
        float colX = baseX;
        for (size_t j = 0; j < lb.colWidths.size(); ++j) {
            float colW = lb.colWidths[j];
            if (px >= colX && px < colX + colW) {
                size_t inCell = 0;
                if (r < lb.cells.size() && j < lb.cells[r].size()) {
                    HitInsideLayout(lb.cells[r][j].Get(), px - (colX + lb.cellPadX),
                                    py - (rowY + lb.cellPadY), &inCell);
                }
                size_t base = (r < lb.cellOffsets.size() && j < lb.cellOffsets[r].size())
                                  ? lb.cellOffsets[r][j]
                                  : 0;
                size_t len = (r < lb.cellLengths.size() && j < lb.cellLengths[r].size())
                                 ? lb.cellLengths[r][j]
                                 : 0;
                *offset = base + std::min(inCell, len);
                return true;
            }
            colX += colW;
        }
        *offset = 0;
        return true;
    }
    *offset = 0;
    return true;
}

}  // namespace

void Selection::Normalized(TextPos* from, TextPos* to) const {
    if (anchor < focus) {
        *from = anchor;
        *to = focus;
    } else {
        *from = focus;
        *to = anchor;
    }
}

bool HitTestText(const LayoutDoc& lay, float contentX, float scrollY, float px, float py,
                 TextPos* out) {
    if (!lay.valid || lay.blocks.empty()) {
        return false;
    }
    const float y = py + scrollY;

    for (size_t i = 0; i < lay.blocks.size(); ++i) {
        const LayoutBlock& lb = lay.blocks[i];
        // 分割线只占 1 DIP 高，命中带向上下各扩 8 DIP，便于点中
        const float hitTop = (lb.type == BlockType::Rule) ? lb.y - 8.0f : lb.y;
        const float hitBottom = (lb.type == BlockType::Rule) ? lb.y + lb.height + 8.0f : lb.y + lb.height;
        if (y < hitTop || y >= hitBottom) {
            continue;
        }
        const float baseX = contentX + lb.indent;
        out->block = i;
        out->offset = 0;

        if (lb.type == BlockType::Table) {
            HitTable(lb, baseX, px, y, &out->offset);
            return true;
        }
        if (lb.layout) {
            size_t off = 0;
            if (HitInsideLayout(lb.layout.Get(), px - (baseX + lb.textX),
                                y - lb.y - lb.textTop, &off)) {
                out->offset = std::min(off, lb.text.size());
            }
        }
        return true;
    }

    // 首块上方
    if (y < lay.blocks.front().y) {
        out->block = 0;
        out->offset = 0;
        return true;
    }
    // 末块下方
    if (y >= lay.blocks.back().y + lay.blocks.back().height) {
        out->block = lay.blocks.size() - 1;
        out->offset = lay.blocks.back().text.size();
        return true;
    }
    // 块间空隙：吸附到上下相邻块中更近的一端
    for (size_t i = 0; i < lay.blocks.size(); ++i) {
        const LayoutBlock& lb = lay.blocks[i];
        if (y < lb.y) {
            const LayoutBlock& prev = lay.blocks[i - 1];
            const float gapTop = prev.y + prev.height;
            if (y - gapTop <= lb.y - y) {
                out->block = i - 1;
                out->offset = prev.text.size();
            } else {
                out->block = i;
                out->offset = 0;
            }
            return true;
        }
    }
    return false;
}

void DrawSelection(ID2D1HwndRenderTarget* rt, const LayoutDoc& lay, Gfx& gfx,
                   const Selection& sel, float contentX, float scrollY) {
    if (!sel.HasText() || !gfx.bSelection) {
        return;
    }
    TextPos from;
    TextPos to;
    sel.Normalized(&from, &to);

    for (size_t i = from.block; i <= to.block && i < lay.blocks.size(); ++i) {
        const LayoutBlock& lb = lay.blocks[i];
        size_t begin = (i == from.block) ? from.offset : 0;
        size_t end = (i == to.block) ? to.offset : lb.text.size();
        end = std::min(end, lb.text.size());
        begin = std::min(begin, end);
        if (end <= begin) {
            continue;
        }
        const float x0 = contentX + lb.indent;
        const float y0 = lb.y - scrollY;

        if (lb.type == BlockType::Table) {
            float rowY = y0;
            for (size_t r = 0; r < lb.cells.size(); ++r) {
                float colX = x0;
                for (size_t j = 0; j < lb.cells[r].size(); ++j) {
                    size_t cellStart = lb.cellOffsets[r][j];
                    size_t cellLen = lb.cellLengths[r][j];
                    size_t localBegin = begin > cellStart ? begin - cellStart : 0;
                    size_t localEnd = end > cellStart ? end - cellStart : 0;
                    localBegin = std::min(localBegin, cellLen);
                    localEnd = std::min(localEnd, cellLen);
                    if (localEnd > localBegin) {
                        const float cellSize = gfx.CellSize();
                        FillRunRects(rt, lb.cells[r][j].Get(), localBegin, localEnd,
                                     colX + lb.cellPadX, rowY + lb.cellPadY,
                                     gfx.bSelection.Get(), gfx.BaselineOf(cellSize),
                                     gfx.UiAscent(cellSize), gfx.UiDescent(cellSize));
                    }
                    colX += lb.colWidths[j];
                }
                rowY += lb.rowHeights[r];
            }
            continue;
        }

        float ascent = 0.0f;
        float descent = 0.0f;
        float baseline = lb.baseline;
        if (lb.type == BlockType::CodeBlock) {
            const float codeSize = gfx.CodeSize();
            baseline = gfx.BaselineOf(codeSize);
            ascent = gfx.CodeAscent();
            descent = gfx.CodeDescent();
        } else {
            const float size = (lb.type == BlockType::Heading) ? gfx.HeadingSize(lb.level)
                                                               : gfx.BodySize();
            ascent = gfx.UiAscent(size);
            descent = gfx.UiDescent(size);
        }
        FillRunRects(rt, lb.layout.Get(), begin, end, x0 + lb.textX, y0 + lb.textTop,
                     gfx.bSelection.Get(), baseline, ascent, descent);
    }
}

std::wstring SelectedText(const LayoutDoc& lay, const Selection& sel) {
    if (!sel.HasText()) {
        return std::wstring();
    }
    TextPos from;
    TextPos to;
    sel.Normalized(&from, &to);

    std::wstring out;
    for (size_t i = from.block; i <= to.block && i < lay.blocks.size(); ++i) {
        const LayoutBlock& lb = lay.blocks[i];
        size_t begin = (i == from.block) ? from.offset : 0;
        size_t end = (i == to.block) ? to.offset : lb.text.size();
        end = std::min(end, lb.text.size());
        begin = std::min(begin, end);
        if (end > begin) {
            if (!out.empty()) {
                out += L'\n';
            }
            out += lb.text.substr(begin, end - begin);
        }
    }
    return out;
}

}  // namespace mdv
