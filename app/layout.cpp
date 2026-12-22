// app/layout.cpp
// 职责：块级布局、行内样式应用、表格列宽与行高计算。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "layout.h"

#include <algorithm>
#include <cfloat>

namespace mdv {
namespace {

constexpr float kCodePadH = 16.0f;
constexpr float kCodePadV = 14.0f;
// 右上角复制按钮占位：文字右边界让出按钮宽度与边距，折行后不会压在图标下
constexpr float kCodeCopyReserve = 36.0f;
constexpr float kCellPadH = 12.0f;
constexpr float kCellPadV = 7.0f;
constexpr float kQuoteGap = 16.0f;
constexpr float kQuoteBarW = 3.0f;
constexpr float kListGap = 8.0f;
constexpr float kListIndent = 24.0f;
constexpr float kCheckboxSize = 13.0f;
constexpr float kMinColumn = 60.0f;
constexpr float kMaxColumn = 400.0f;

struct Ctx {
    Gfx& gfx;
    float width = 0.0f;
    float zoom = 1.0f;
    LayoutDoc* out = nullptr;
    float y = 0.0f;
};

float MeasureWidth(Gfx& g, IDWriteTextFormat* fmt, const std::wstring& text) {
    if (text.empty()) {
        return 0.0f;
    }
    ComPtr<IDWriteTextLayout> tl;
    if (FAILED(g.dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                                          1.0e6f, 1.0e6f, tl.Put())) ||
        !tl) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

// 行内样式：重叠时后应用的（更内层）覆盖先应用的
HRESULT ApplySpans(const Block& b, IDWriteTextLayout* tl, Gfx& g) {
    const UINT32 textLen = static_cast<UINT32>(b.text.size());
    for (const auto& sp : b.spans) {
        if (sp.begin >= textLen || sp.end > textLen || sp.end <= sp.begin) {
            continue;
        }
        DWRITE_TEXT_RANGE range{static_cast<UINT32>(sp.begin),
                                static_cast<UINT32>(sp.end - sp.begin)};
        switch (sp.style) {
        case InlineStyle::Bold:
            tl->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
            break;
        case InlineStyle::Italic:
            tl->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, range);
            break;
        case InlineStyle::BoldItalic:
            tl->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
            tl->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, range);
            break;
        case InlineStyle::Strike:
            tl->SetStrikethrough(TRUE, range);
            break;
        case InlineStyle::Code:
            tl->SetFontFamilyName(L"Consolas", range);
            tl->SetFontSize(g.CodeSize(), range);
            break;
        case InlineStyle::Link:
            tl->SetUnderline(TRUE, range);
            if (g.bLink) {
                tl->SetDrawingEffect(g.bLink.Get(), range);
            }
            break;
        case InlineStyle::Image:
            // 图片占位：保留 alt 文本，用次要色显示
            if (g.bDim) {
                tl->SetDrawingEffect(g.bDim.Get(), range);
            }
            break;
        case InlineStyle::Plain:
        default:
            break;
        }
    }
    return S_OK;
}

struct Spacing {
    float top;
    float bottom;
};

Spacing BlockSpacing(const Block& b) {
    switch (b.type) {
    case BlockType::Heading:
        switch (b.level) {
        case 1: return {8.0f, 18.0f};
        case 2: return {30.0f, 12.0f};
        case 3: return {24.0f, 10.0f};
        default: return {18.0f, 8.0f};
        }
    case BlockType::Paragraph: return {0.0f, 14.0f};
    case BlockType::ListItem: return {0.0f, 4.0f};
    case BlockType::CodeBlock: return {4.0f, 16.0f};
    case BlockType::Table: return {4.0f, 16.0f};
    case BlockType::Rule: return {20.0f, 20.0f};
    case BlockType::Quote: return {4.0f, 16.0f};
    }
    return {0.0f, 14.0f};
}

HRESULT LayoutBlockList(const std::vector<Block>& blocks, float indent, Ctx& c, bool inQuote);

HRESULT LayoutHeading(const Block& b, float indent, Ctx& c, LayoutBlock* lb) {
    Gfx& g = c.gfx;
    if (b.text.empty()) {
        // 空标签行（如只打了 "## "）：没有文字布局，按行高占位
        lb->height = g.HeadingSize(b.level) * 1.35f;
        return S_OK;
    }
    float avail = c.width - indent;
    if (avail < 40.0f) {
        avail = 40.0f;
    }
    HRESULT hr = g.dwrite->CreateTextLayout(b.text.c_str(), static_cast<UINT32>(b.text.size()),
                                            g.HeadingFormat(b.level), avail, FLT_MAX,
                                            lb->layout.Put());
    if (FAILED(hr)) {
        return hr;
    }
    ApplySpans(b, lb->layout.Get(), g);
    DWRITE_TEXT_METRICS m{};
    lb->layout->GetMetrics(&m);
    lb->height = m.height;
    return S_OK;
}

HRESULT LayoutParagraph(const Block& b, float indent, Ctx& c, LayoutBlock* lb) {
    Gfx& g = c.gfx;
    if (b.text.empty()) {
        lb->height = g.BodySize() * 2.2f;
        return S_OK;
    }
    float avail = c.width - indent;
    if (avail < 40.0f) {
        avail = 40.0f;
    }
    HRESULT hr = g.dwrite->CreateTextLayout(b.text.c_str(), static_cast<UINT32>(b.text.size()),
                                            g.body.Get(), avail, FLT_MAX, lb->layout.Put());
    if (FAILED(hr)) {
        return hr;
    }
    ApplySpans(b, lb->layout.Get(), g);
    DWRITE_TEXT_METRICS m{};
    lb->layout->GetMetrics(&m);
    lb->height = m.height;
    return S_OK;
}

HRESULT LayoutListItem(const Block& b, float indent, Ctx& c, LayoutBlock* lb) {
    Gfx& g = c.gfx;

    std::wstring markerText;
    if (b.task) {
        markerText.clear();               // 任务列表画勾选框，不放文字标记
        lb->checkboxSize = kCheckboxSize * c.zoom;
    } else if (b.ordered) {
        markerText = std::to_wstring(b.number) + L".";
    } else {
        markerText = L"•";
    }

    float markerWidth = 0.0f;
    if (!markerText.empty()) {
        markerWidth = MeasureWidth(g, g.body.Get(), markerText) + kListGap * c.zoom;
        HRESULT hr = g.dwrite->CreateTextLayout(markerText.c_str(),
                                                static_cast<UINT32>(markerText.size()),
                                                g.body.Get(), markerWidth, FLT_MAX,
                                                lb->marker.Put());
        if (FAILED(hr)) {
            return hr;
        }
    } else {
        markerWidth = kCheckboxSize * c.zoom + kListGap * c.zoom;
    }
    lb->markerWidth = markerWidth;
    lb->textX = markerWidth;

    if (b.text.empty()) {
        // 空列表项（如只打了 "- "）：保留标记，按行高占位
        lb->height = std::max(g.BodySize() * 2.2f, kCheckboxSize * c.zoom);
        return S_OK;
    }

    float avail = c.width - indent - markerWidth;
    if (avail < 40.0f) {
        avail = 40.0f;
    }
    HRESULT hr = g.dwrite->CreateTextLayout(b.text.c_str(), static_cast<UINT32>(b.text.size()),
                                            g.body.Get(), avail, FLT_MAX, lb->layout.Put());
    if (FAILED(hr)) {
        return hr;
    }
    ApplySpans(b, lb->layout.Get(), g);
    DWRITE_TEXT_METRICS m{};
    lb->layout->GetMetrics(&m);
    lb->height = std::max(m.height, kCheckboxSize * c.zoom);
    return S_OK;
}

HRESULT LayoutCode(const Block& b, float indent, Ctx& c, LayoutBlock* lb) {
    Gfx& g = c.gfx;
    lb->textX = kCodePadH * c.zoom;
    lb->textTop = kCodePadV * c.zoom;
    if (b.text.empty()) {
        lb->height = g.CodeSize() * 1.7f + kCodePadV * c.zoom * 2.0f;
        return S_OK;
    }
    float avail = c.width - indent - kCodePadH * c.zoom - kCodeCopyReserve * c.zoom;
    if (avail < 40.0f) {
        avail = 40.0f;
    }
    HRESULT hr = g.dwrite->CreateTextLayout(b.text.c_str(), static_cast<UINT32>(b.text.size()),
                                            g.code.Get(), avail, FLT_MAX, lb->layout.Put());
    if (FAILED(hr)) {
        return hr;
    }
    // 代码块超宽自动折行：长行不再被裁切；长 URL 等无空格片段也按字符断行
    lb->layout->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    DWRITE_TEXT_METRICS m{};
    lb->layout->GetMetrics(&m);
    lb->height = m.height + kCodePadV * c.zoom * 2.0f;
    return S_OK;
}

HRESULT LayoutTable(const Block& b, float indent, Ctx& c, LayoutBlock* lb) {
    Gfx& g = c.gfx;
    const size_t cols = b.aligns.size();
    if (cols == 0 || b.rows.empty()) {
        return S_OK;
    }

    float avail = c.width - indent;
    if (avail < 120.0f) {
        avail = 120.0f;
    }
    // 列数很多时按栏宽均分，最低列宽不把表格撑出正文栏
    const float minCol = std::min(kMinColumn * c.zoom, avail / static_cast<float>(cols));

    lb->aligns = b.aligns;
    lb->colWidths.assign(cols, minCol);

    // 按内容估算列宽
    std::vector<float> natural(cols, minCol);
    for (const auto& row : b.rows) {
        for (size_t j = 0; j < cols && j < row.size(); ++j) {
            float w = MeasureWidth(g, g.cell.Get(), row[j].text) + kCellPadH * c.zoom * 2.0f;
            natural[j] = std::max(natural[j], std::min(w, kMaxColumn * c.zoom));
        }
    }

    float total = 0.0f;
    for (float w : natural) {
        total += w;
    }
    // 总宽超栏宽：二分缩放系数，每列不低于 minCol，压缩后总宽一定不超过栏宽
    float scale = 1.0f;
    if (total > avail) {
        float lo = 0.0f;
        float hi = 1.0f;
        for (int it = 0; it < 24; ++it) {
            const float mid = (lo + hi) * 0.5f;
            float sum = 0.0f;
            for (float w : natural) {
                sum += std::max(w * mid, minCol);
            }
            if (sum > avail) {
                hi = mid;
            } else {
                lo = mid;
            }
        }
        scale = lo;
    }
    total = 0.0f;
    for (size_t j = 0; j < cols; ++j) {
        const float w = std::max(natural[j] * scale, minCol);
        lb->colWidths[j] = w;
        total += w;
    }
    lb->tableWidth = total;

    // 单元格布局
    lb->cells.resize(b.rows.size());
    lb->rowHeights.assign(b.rows.size(), 0.0f);
    for (size_t r = 0; r < b.rows.size(); ++r) {
        lb->cells[r].resize(cols);
        for (size_t j = 0; j < cols; ++j) {
            std::wstring text = (j < b.rows[r].size()) ? b.rows[r][j].text : std::wstring();
            float w = lb->colWidths[j] - kCellPadH * c.zoom * 2.0f;
            if (w < 10.0f) {
                w = 10.0f;
            }
            HRESULT hr = g.dwrite->CreateTextLayout(text.c_str(),
                                                    static_cast<UINT32>(text.size()),
                                                    g.cell.Get(), w, FLT_MAX,
                                                    lb->cells[r][j].Put());
            if (FAILED(hr)) {
                return hr;
            }
            // 单元格自动折行：长单词、URL、行内代码超过列宽时也按字符断行，不压到相邻列
            lb->cells[r][j]->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
            if (j < b.rows[r].size()) {
                Block tmp;
                tmp.text = text;
                tmp.spans = b.rows[r][j].spans;
                ApplySpans(tmp, lb->cells[r][j].Get(), g);
            }
            // 列对齐
            DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING;
            if (j < lb->aligns.size() && lb->aligns[j] == 1) {
                align = DWRITE_TEXT_ALIGNMENT_CENTER;
            } else if (j < lb->aligns.size() && lb->aligns[j] == 2) {
                align = DWRITE_TEXT_ALIGNMENT_TRAILING;
            }
            lb->cells[r][j]->SetTextAlignment(align);
            // 表头加粗
            if (r == 0 && !text.empty()) {
                DWRITE_TEXT_RANGE range{0, static_cast<UINT32>(text.size())};
                lb->cells[r][j]->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
            }
            DWRITE_TEXT_METRICS m{};
            lb->cells[r][j]->GetMetrics(&m);
            lb->rowHeights[r] = std::max(lb->rowHeights[r], m.height);
        }
        lb->rowHeights[r] += kCellPadV * c.zoom * 2.0f;
    }

    lb->cellPadX = kCellPadH * c.zoom;
    lb->cellPadY = kCellPadV * c.zoom;

    // 线性文本：行内单元格用 \t 分隔，行之间用 \n，供选中与复制使用
    lb->text.clear();
    lb->cellOffsets.assign(b.rows.size(), std::vector<size_t>(cols, 0));
    lb->cellLengths.assign(b.rows.size(), std::vector<size_t>(cols, 0));
    lb->cellCodeSpans.assign(b.rows.size(),
                             std::vector<std::vector<InlineSpan>>(cols));
    for (size_t r = 0; r < b.rows.size(); ++r) {
        for (size_t j = 0; j < b.rows[r].size() && j < cols; ++j) {
            for (const auto& sp : b.rows[r][j].spans) {
                if (sp.style == InlineStyle::Code) {
                    lb->cellCodeSpans[r][j].push_back(sp);
                }
            }
        }
    }
    for (size_t r = 0; r < b.rows.size(); ++r) {
        for (size_t j = 0; j < cols; ++j) {
            lb->cellOffsets[r][j] = lb->text.size();
            if (j < b.rows[r].size()) {
                lb->text += b.rows[r][j].text;
                lb->cellLengths[r][j] = b.rows[r][j].text.size();
            }
            if (j + 1 < cols) {
                lb->text += L'\t';
            }
        }
        if (r + 1 < b.rows.size()) {
            lb->text += L'\n';
        }
    }

    // 表格单元格内的链接：把单元格内偏移换算成整块线性偏移
    for (size_t r = 0; r < b.rows.size(); ++r) {
        for (size_t j = 0; j < b.rows[r].size() && j < cols; ++j) {
            const size_t base = lb->cellOffsets[r][j];
            for (const auto& sp : b.rows[r][j].spans) {
                if (sp.style == InlineStyle::Link && !sp.url.empty()) {
                    InlineSpan ls;
                    ls.begin = base + sp.begin;
                    ls.end = base + sp.end;
                    ls.style = sp.style;
                    ls.url = sp.url;
                    lb->links.push_back(ls);
                }
            }
        }
    }

    float h = 0.0f;
    for (float rh : lb->rowHeights) {
        h += rh;
    }
    lb->height = h;
    return S_OK;
}

HRESULT LayoutBlockList(const std::vector<Block>& blocks, float indent, Ctx& c, bool inQuote) {
    for (const Block& b : blocks) {
        Spacing sp = BlockSpacing(b);
        c.y += sp.top * c.zoom;

        LayoutBlock lb;
        lb.type = b.type;
        lb.level = b.level;
        lb.ordered = b.ordered;
        lb.task = b.task;
        lb.taskDone = b.taskDone;
        // 嵌套列表整体右移一档
        float blockIndent = indent;
        if (b.type == BlockType::ListItem && b.level > 0) {
            blockIndent += kListIndent * c.zoom;
        }
        lb.indent = blockIndent;
        lb.dim = inQuote;
        lb.text = b.text;
        lb.editable = b.editable;
        lb.srcBegin = b.srcBegin;
        lb.srcEnd = b.srcEnd;
        lb.plainToSrc = b.plainToSrc;
        lb.plainSrcBegin = b.plainSrcBegin;
        lb.plainSrcEnd = b.plainSrcEnd;
        for (const auto& sp : b.spans) {
            if (sp.style == InlineStyle::Link && !sp.url.empty()) {
                lb.links.push_back(sp);
            } else if (sp.style == InlineStyle::Code) {
                lb.codeSpans.push_back(sp);
            }
        }
        lb.y = c.y;

        HRESULT hr = S_OK;
        if (b.type == BlockType::Quote) {
            float start = c.y;
            hr = LayoutBlockList(b.children, indent + kQuoteGap * c.zoom, c, true);
            QuoteBar bar;
            bar.x = indent + 1.0f;
            bar.y = start;
            bar.height = c.y - start;
            if (bar.height > 0.0f) {
                c.out->bars.push_back(bar);
            }
            c.y += sp.bottom * c.zoom;
            continue;
        }

        switch (b.type) {
        case BlockType::Heading:
            hr = LayoutHeading(b, blockIndent, c, &lb);
            break;
        case BlockType::Paragraph:
            hr = LayoutParagraph(b, blockIndent, c, &lb);
            break;
        case BlockType::ListItem:
            hr = LayoutListItem(b, blockIndent, c, &lb);
            break;
        case BlockType::CodeBlock:
            hr = LayoutCode(b, blockIndent, c, &lb);
            break;
        case BlockType::Table:
            hr = LayoutTable(b, blockIndent, c, &lb);
            break;
        case BlockType::Rule:
            lb.height = 1.0f;
            break;
        case BlockType::Quote:
            break;   // 上面已处理
        }
        if (FAILED(hr)) {
            return hr;
        }

        // 行基线：行内代码底色以它为基准上下展开
        if (lb.type == BlockType::Table) {
            lb.baseline = c.gfx.BaselineOf(c.gfx.CellSize());
        } else if (lb.type == BlockType::Heading) {
            lb.baseline = c.gfx.BaselineOf(c.gfx.HeadingSize(b.level));
        } else {
            lb.baseline = c.gfx.BaselineOf(c.gfx.BodySize());
        }

        c.out->blocks.push_back(std::move(lb));
        c.y += c.out->blocks.back().height + sp.bottom * c.zoom;
    }
    return S_OK;
}

}  // namespace

HRESULT BuildLayout(const Document& doc, Gfx& gfx, float columnWidth, LayoutDoc* out) {
    out->blocks.clear();
    out->bars.clear();
    out->valid = false;
    out->contentWidth = columnWidth;
    out->totalHeight = 0.0f;

    Ctx c{gfx, columnWidth, gfx.zoom, out, metrics::kPageTop * gfx.zoom + metrics::kMenuBarHeight};

    HRESULT hr = LayoutBlockList(doc.blocks, 0.0f, c, false);
    if (FAILED(hr)) {
        return hr;
    }
    out->totalHeight = c.y + metrics::kPageBottom * gfx.zoom;
    out->valid = true;
    return S_OK;
}

}  // namespace mdv
