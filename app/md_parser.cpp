// app/md_parser.cpp
// 职责：Markdown 子集解析器实现。块级 + 行内，规则见 doc/DESIGN.md 第七节。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "md_parser.h"

#include <algorithm>
#include <cwctype>
#include <vector>

namespace mdv {
namespace {

constexpr int kMaxInlineDepth = 8;
constexpr int kMaxQuoteDepth = 2;
constexpr size_t kNoPos = std::wstring::npos;

// ---------- 文本小工具 ----------

std::wstring Trim(const std::wstring& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::iswspace(s[b])) {
        ++b;
    }
    while (e > b && std::iswspace(s[e - 1])) {
        --e;
    }
    return s.substr(b, e - b);
}

std::wstring TrimLeftSpaces(const std::wstring& s) {
    size_t i = 0;
    while (i < s.size() && s[i] == L' ') {
        ++i;
    }
    return s.substr(i);
}

int LeadingSpaces(const std::wstring& s) {
    int n = 0;
    while (n < static_cast<int>(s.size()) && s[n] == L' ') {
        ++n;
    }
    return n;
}

bool IsBlank(const std::wstring& s) {
    for (wchar_t c : s) {
        if (!std::iswspace(c)) {
            return false;
        }
    }
    return true;
}

struct SrcLine {
    std::wstring text;
    size_t start = 0;   // 该行首字符在源串中的下标
};

std::vector<SrcLine> SplitLines(const std::wstring& src) {
    std::vector<SrcLine> out;
    std::wstring cur;
    size_t curStart = 0;
    for (size_t i = 0; i < src.size(); ++i) {
        wchar_t c = src[i];
        if (c == L'\r') {
            if (i + 1 < src.size() && src[i + 1] == L'\n') {
                ++i;
            }
            out.push_back(SrcLine{cur, curStart});
            cur.clear();
            curStart = i + 1;
        } else if (c == L'\n') {
            out.push_back(SrcLine{cur, curStart});
            cur.clear();
            curStart = i + 1;
        } else {
            cur.push_back(c);
        }
    }
    // 末尾换行不产生额外的空行（"a\n" 只有一行）
    if (!cur.empty() || out.empty()) {
        out.push_back(SrcLine{cur, curStart});
    }
    return out;
}

std::vector<size_t> ContigCs(size_t base, size_t len) {
    std::vector<size_t> cs(len + 1);
    for (size_t k = 0; k <= len; ++k) {
        cs[k] = base + k;
    }
    return cs;
}

bool StartsWith(const std::wstring& s, const wchar_t* prefix) {
    size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

// ---------- 行内解析 ----------

struct InlineResult {
    std::wstring text;
    std::vector<InlineSpan> spans;
    bool track = false;                        // 是否记录源码位置
    const std::vector<size_t>* cs = nullptr;   // 输入串每个边界对应的源码偏移（大小 = 输入 + 1）
    std::vector<size_t> pos;                   // 每个输出字符的源码起点
    std::vector<size_t> posEnd;                // 每个输出字符的源码终点

    void EmitChar(wchar_t c, size_t p, size_t e) {
        text.push_back(c);
        if (track) {
            pos.push_back(p);
            posEnd.push_back(e);
        }
    }
    void EmitRange(const std::wstring& s, size_t from, size_t to) {
        for (size_t k = from; k < to; ++k) {
            if (track) {
                EmitChar(s[k], (*cs)[k], (*cs)[k + 1]);
            } else {
                text.push_back(s[k]);
            }
        }
    }
    void EmitMarkers(wchar_t c, size_t n, size_t from) {
        for (size_t k = 0; k < n; ++k) {
            if (track) {
                EmitChar(c, (*cs)[from + k], (*cs)[from + k + 1]);
            } else {
                text.push_back(c);
            }
        }
    }
};

std::vector<size_t> BuildBoundaryMap(const InlineResult& r, size_t emptyPos) {
    const size_t n = r.text.size();
    std::vector<size_t> map(n + 1);
    if (n == 0) {
        map[0] = emptyPos;
        return map;
    }
    map[0] = r.pos[0];
    for (size_t k = 1; k <= n; ++k) {
        map[k] = r.posEnd[k - 1];   // 边界取上一个字符的源码终点，在样式标记前
    }
    return map;
}

void AddSpan(InlineResult& out, size_t begin, size_t end, InlineStyle style,
             const std::wstring& url = std::wstring()) {
    if (end <= begin) {
        return;
    }
    InlineSpan sp;
    sp.begin = begin;
    sp.end = end;
    sp.style = style;
    sp.url = url;
    out.spans.push_back(sp);
}

void ParseInlineInto(const std::wstring& s, size_t from, size_t to, int depth, const struct RunIndex& idx, InlineResult& out);

// 标记串索引：把连续相同标记字符分组，按 [标记槽][长度 1..3] 记录起点，查询 O(log N)
struct RunIndex {
    std::vector<size_t> runs[4][4];   // [标记槽][长度 1..3]

    static int Slot(wchar_t c) {
        switch (c) {
        case L'*': return 0;
        case L'_': return 1;
        case L'~': return 2;
        case L'`': return 3;
        default: return -1;
        }
    }

    void Build(const std::wstring& s) {
        size_t i = 0;
        while (i < s.size()) {
            const wchar_t c = s[i];
            size_t j = i + 1;
            while (j < s.size() && s[j] == c) {
                ++j;
            }
            const int slot = Slot(c);
            const size_t len = j - i;
            if (slot >= 0 && len >= 1 && len <= 3) {
                runs[slot][len].push_back(i);
            }
            i = j;
        }
    }

    size_t Find(wchar_t marker, size_t n, size_t pos, size_t to) const {
        const int slot = Slot(marker);
        if (slot < 0 || n == 0 || n > 3) {
            return kNoPos;
        }
        const std::vector<size_t>& v = runs[slot][n];
        auto it = std::lower_bound(v.begin(), v.end(), pos);
        if (it != v.end() && *it + n <= to) {
            return *it;
        }
        return kNoPos;
    }
};

// 解析 [文字](url)，pos 指向 '['
bool TryParseLink(const std::wstring& s, size_t pos, size_t to, const RunIndex& idx, InlineResult& out,
                  size_t* consumed, InlineStyle style) {
    size_t rb = s.find(L']', pos + 1);
    if (rb == kNoPos || rb + 1 >= to || s[rb + 1] != L'(') {
        return false;
    }
    size_t rp = s.find(L')', rb + 2);
    if (rp == kNoPos || rp >= to) {
        return false;
    }
    std::wstring url = Trim(s.substr(rb + 2, rp - rb - 2));
    size_t begin = out.text.size();
    size_t textFrom = pos + 1;
    if (style == InlineStyle::Image) {
        out.EmitRange(s, textFrom, rb);               // alt 文本原样保留
    } else {
        ParseInlineInto(s, textFrom, rb, 1, idx, out);      // 链接文字内部仍解析粗体等
    }
    AddSpan(out, begin, out.text.size(), style, url);
    *consumed = rp + 1;
    return true;
}

static bool IsSpaceAt(const std::wstring& s, size_t i) {
    return i >= s.size() || std::iswspace(s[i]);
}

static bool CanOpenEmphasis(const std::wstring& s, size_t i, size_t n, wchar_t marker) {
    if (IsSpaceAt(s, i + n)) {
        return false;
    }
    if (marker == L'_') {
        const wchar_t before = i > 0 ? s[i - 1] : L' ';
        if (std::iswalnum(before)) {
            return false;
        }
    }
    return true;
}

void ParseInlineInto(const std::wstring& s, size_t from, size_t to, int depth, const RunIndex& idx,
                     InlineResult& out) {
    if (depth > kMaxInlineDepth) {
        out.EmitRange(s, from, to);
        return;
    }

    size_t i = from;
    while (i < to) {
        wchar_t c = s[i];

        // 反斜杠转义
        if (c == L'\\' && i + 1 < to && std::iswpunct(s[i + 1])) {
            if (out.track) {
                out.EmitChar(s[i + 1], (*out.cs)[i], (*out.cs)[i + 2]);
            } else {
                out.text.push_back(s[i + 1]);
            }
            i += 2;
            continue;
        }

        // 行内代码：n 个反引号配对
        if (c == L'`') {
            size_t n = 1;
            while (i + n < to && s[i + n] == L'`') {
                ++n;
            }
            size_t close = idx.Find(L'`', n, i + n, to);
            if (close != kNoPos) {
                size_t b = out.text.size();
                out.EmitRange(s, i + n, close);
                AddSpan(out, b, out.text.size(), InlineStyle::Code);
                i = close + n;
            } else {
                out.EmitMarkers(L'`', n, i);
                i += n;
            }
            continue;
        }

        // 图片
        if (c == L'!' && i + 1 < to && s[i + 1] == L'[') {
            size_t consumed = 0;
            if (TryParseLink(s, i + 1, to, idx, out, &consumed, InlineStyle::Image)) {
                i = consumed;
                continue;
            }
        }

        // 链接
        if (c == L'[') {
            size_t consumed = 0;
            if (TryParseLink(s, i, to, idx, out, &consumed, InlineStyle::Link)) {
                i = consumed;
                continue;
            }
        }

        // 自动链接 <http://...>
        if (c == L'<') {
            size_t gt = s.find(L'>', i + 1);
            if (gt != kNoPos && gt < to) {
                std::wstring url = s.substr(i + 1, gt - i - 1);
                if (StartsWith(url, L"http://") || StartsWith(url, L"https://") ||
                    StartsWith(url, L"mailto:")) {
                    size_t b = out.text.size();
                    out.EmitRange(s, i + 1, gt);
                    AddSpan(out, b, out.text.size(), InlineStyle::Link, url);
                    i = gt + 1;
                    continue;
                }
            }
        }

        // 强调：*** / ** / * / ___ / __ / _ / ~~
        if (c == L'*' || c == L'_' || c == L'~') {
            wchar_t marker = c;
            size_t n = 1;
            while (i + n < to && s[i + n] == marker && n < 3) {
                ++n;
            }
            bool usable = (marker == L'~') ? (n == 2) : true;
            if (usable && CanOpenEmphasis(s, i, n, marker)) {
                size_t close = idx.Find(marker, n, i + n, to);
                const bool closeOk = close != kNoPos && close > i + n &&
                                     !IsSpaceAt(s, close == 0 ? 0 : close - 1);
                if (closeOk) {
                    size_t b = out.text.size();
                    ParseInlineInto(s, i + n, close, depth + 1, idx, out);
                    size_t e = out.text.size();
                    if (marker == L'~') {
                        AddSpan(out, b, e, InlineStyle::Strike);
                    } else if (n == 3) {
                        AddSpan(out, b, e, InlineStyle::BoldItalic);
                    } else if (n == 2) {
                        AddSpan(out, b, e, InlineStyle::Bold);
                    } else {
                        AddSpan(out, b, e, InlineStyle::Italic);
                    }
                    i = close + n;
                    continue;
                }
            }
            out.EmitMarkers(marker, n, i);
            i += n;
            continue;
        }

        if (out.track) {
            out.EmitChar(c, (*out.cs)[i], (*out.cs)[i + 1]);
        } else {
            out.text.push_back(c);
        }
        ++i;
    }
}

InlineResult ParseInline(const std::wstring& s, const std::vector<size_t>* srcCs = nullptr,
                         bool track = false) {
    std::vector<size_t> identity;
    const std::vector<size_t>* cs = srcCs;
    if (!cs) {
        identity = ContigCs(0, s.size());
        cs = &identity;
    }
    InlineResult r;
    r.track = track;
    r.cs = cs;
    RunIndex idx;
    idx.Build(s);
    ParseInlineInto(s, 0, s.size(), 0, idx, r);
    return r;
}

// ---------- 块级识别 ----------

bool ParseFenceOpen(const std::wstring& line, wchar_t* fenceChar, std::wstring* lang) {
    std::wstring t = TrimLeftSpaces(line);
    if (t.size() < 3) {
        return false;
    }
    wchar_t c = t[0];
    if (c != L'`' && c != L'~') {
        return false;
    }
    size_t n = 1;
    while (n < t.size() && t[n] == c) {
        ++n;
    }
    if (n < 3) {
        return false;
    }
    *fenceChar = c;
    *lang = Trim(t.substr(n));
    return true;
}

bool IsFenceClose(const std::wstring& line, wchar_t fenceChar) {
    std::wstring t = TrimLeftSpaces(line);
    size_t n = 0;
    while (n < t.size() && t[n] == fenceChar) {
        ++n;
    }
    if (n < 3) {
        return false;
    }
    return IsBlank(t.substr(n));
}

int HeadingLevel(const std::wstring& line) {
    if (LeadingSpaces(line) > 3) {
        return 0;
    }
    std::wstring t = TrimLeftSpaces(line);
    size_t i = 0;
    while (i < t.size() && t[i] == L'#') {
        ++i;
    }
    if (i == 0 || i > 6) {
        return 0;
    }
    if (i < t.size() && t[i] != L' ' && t[i] != L'\t') {
        return 0;
    }
    return static_cast<int>(i);
}

void HeadingContentRange(const std::wstring& line, size_t* outBegin, size_t* outEnd) {
    size_t i = 0;
    while (i < line.size() && line[i] == L' ') {
        ++i;
    }
    while (i < line.size() && line[i] == L'#') {
        ++i;
    }
    size_t b = i;
    while (b < line.size() && std::iswspace(line[b])) {
        ++b;
    }
    size_t e = line.size();
    while (e > b && std::iswspace(line[e - 1])) {
        --e;
    }
    size_t h = e;
    while (h > b && line[h - 1] == L'#') {
        --h;
    }
    if (h != e) {
        e = h;
        while (e > b && std::iswspace(line[e - 1])) {
            --e;
        }
    }
    *outBegin = b;
    *outEnd = e;
}

bool IsRule(const std::wstring& line) {
    std::wstring t = Trim(line);
    wchar_t marker = 0;
    int count = 0;
    for (wchar_t c : t) {
        if (c == L' ' || c == L'\t') {
            continue;
        }
        if (c != L'-' && c != L'*' && c != L'_') {
            return false;
        }
        if (marker == 0) {
            marker = c;
        } else if (c != marker) {
            return false;
        }
        ++count;
    }
    return count >= 3;
}

std::vector<std::wstring> SplitCells(const std::wstring& line) {
    std::vector<std::wstring> cells;
    std::wstring t = Trim(line);
    std::wstring cur;
    for (size_t i = 0; i < t.size(); ++i) {
        wchar_t c = t[i];
        if (c == L'\\' && i + 1 < t.size() && t[i + 1] == L'|') {
            cur.push_back(L'|');
            ++i;
        } else if (c == L'|') {
            cells.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    cells.push_back(cur);
    if (!cells.empty() && Trim(cells.front()).empty()) {
        cells.erase(cells.begin());
    }
    if (!cells.empty() && Trim(cells.back()).empty()) {
        cells.pop_back();
    }
    for (auto& cell : cells) {
        cell = Trim(cell);
    }
    return cells;
}

bool IsTableDelimiterCell(const std::wstring& raw, int* align) {
    std::wstring c = Trim(raw);
    if (c.empty()) {
        return false;
    }
    bool left = c.front() == L':';
    bool right = c.back() == L':';
    if (left && c.size() >= 1) {
        c = c.substr(1);
    }
    if (right && !c.empty()) {
        c = c.substr(0, c.size() - 1);
    }
    if (c.size() < 3) {
        return false;
    }
    for (wchar_t ch : c) {
        if (ch != L'-') {
            return false;
        }
    }
    *align = left && right ? 1 : (right ? 2 : 0);
    return true;
}

bool ParseTableDelimiter(const std::wstring& line, std::vector<int>* aligns) {
    if (line.find(L'|') == kNoPos) {
        return false;
    }
    auto cells = SplitCells(line);
    if (cells.empty()) {
        return false;
    }
    std::vector<int> result;
    for (const auto& cell : cells) {
        int align = 0;
        if (!IsTableDelimiterCell(cell, &align)) {
            return false;
        }
        result.push_back(align);
    }
    *aligns = result;
    return true;
}

struct ListMark {
    bool ok = false;
    bool ordered = false;
    int number = 0;
    int indentLevel = 0;
    bool task = false;
    bool taskDone = false;
    size_t contentStart = 0;
};

ListMark ParseListMark(const std::wstring& line) {
    ListMark m;
    int spaces = LeadingSpaces(line);
    if (spaces > 3) {
        return m;   // 4 空格以上是缩进代码块
    }
    if (spaces < static_cast<int>(line.size()) && (line[spaces] == L'\t')) {
        return m;
    }
    size_t j = static_cast<size_t>(spaces);

    if (j < line.size() && (line[j] == L'-' || line[j] == L'*' || line[j] == L'+')) {
        ++j;
    } else if (j < line.size() && std::iswdigit(line[j])) {
        size_t k = j;
        while (k < line.size() && std::iswdigit(line[k])) {
            ++k;
        }
        // CommonMark：有序列表标记为 1-9 位数字；超过 9 位不是列表，按普通段落
        if (k - j > 9 || k >= line.size() || (line[k] != L'.' && line[k] != L')')) {
            return m;
        }
        int num = 0;
        for (size_t d = j; d < k; ++d) {
            num = num * 10 + static_cast<int>(line[d] - L'0');   // ≤ 9 位，最大 999,999,999，不溢出
        }
        m.ordered = true;
        m.number = num;
        j = k + 1;
    } else {
        return m;
    }

    if (j < line.size() && line[j] != L' ' && line[j] != L'\t') {
        return m;
    }
    while (j < line.size() && (line[j] == L' ' || line[j] == L'\t')) {
        ++j;
    }

    m.ok = true;
    m.indentLevel = spaces >= 2 ? 1 : 0;
    m.contentStart = j;

    if (j + 2 < line.size() && line[j] == L'[' &&
        (line[j + 1] == L' ' || line[j + 1] == L'x' || line[j + 1] == L'X') &&
        line[j + 2] == L']') {
        m.task = true;
        m.taskDone = line[j + 1] != L' ';
        m.contentStart = j + 3;
        if (m.contentStart < line.size() && line[m.contentStart] == L' ') {
            ++m.contentStart;
        }
    }
    return m;
}

bool IsQuoteLine(const std::wstring& line) {
    std::wstring t = TrimLeftSpaces(line);
    return !t.empty() && t[0] == L'>';
}

std::vector<Block> ParseBlocks(const std::vector<std::wstring>& lines,
                               const std::vector<size_t>& starts, int depth,
                               bool* truncated = nullptr);

// 一行是否开启新块（用于段落收集时提前结束）
bool StartsNewBlock(const std::vector<std::wstring>& lines, size_t i, size_t end) {
    const std::wstring& line = lines[i];
    if (IsBlank(line)) {
        return true;
    }
    wchar_t fence;
    std::wstring lang;
    if (LeadingSpaces(line) <= 3 && ParseFenceOpen(line, &fence, &lang)) {
        return true;
    }
    if (HeadingLevel(line) > 0 || (LeadingSpaces(line) <= 3 && IsRule(line)) || IsQuoteLine(line) || ParseListMark(line).ok) {
        return true;
    }
    if (LeadingSpaces(line) >= 4) {
        return true;
    }
    if (i + 1 < end && line.find(L'|') != kNoPos) {
        std::vector<int> aligns;
        if (ParseTableDelimiter(lines[i + 1], &aligns)) {
            return true;
        }
    }
    return false;
}

std::vector<Block> ParseBlocks(const std::vector<std::wstring>& lines,
                               const std::vector<size_t>& starts, int depth,
                               bool* truncated) {
    std::vector<Block> blocks;
    const size_t end = lines.size();
    size_t i = 0;

    constexpr size_t kMaxBlocks = 20000;
    while (i < end) {
        if (depth == 0 && blocks.size() >= kMaxBlocks) {
            if (truncated) {
                *truncated = true;
            }
            break;
        }
        const std::wstring& line = lines[i];

        if (IsBlank(line)) {
            ++i;
            continue;
        }

        // 围栏代码块
        wchar_t fence = 0;
        std::wstring lang;
        if (LeadingSpaces(line) <= 3 && ParseFenceOpen(line, &fence, &lang)) {
            Block b;
            b.type = BlockType::CodeBlock;
            b.codeLang = lang;
            ++i;
            const size_t codeFirst = i;
            std::wstring code;
            while (i < end && !IsFenceClose(lines[i], fence)) {
                code += lines[i];
                code += L'\n';
                ++i;
            }
            if (i < end) {
                ++i;   // 跳过结束围栏
            }
            if (!code.empty() && code.back() == L'\n') {
                code.pop_back();
            }
            b.text = code;
            // 围栏代码块可在渲染视图里直接编辑：正文在源码中连续，逐字对应源码位置
            if (depth == 0 && !code.empty() && codeFirst < starts.size()) {
                b.editable = true;
                b.srcBegin = starts[codeFirst];
                b.srcEnd = b.srcBegin + code.size();
                b.plainToSrc = ContigCs(b.srcBegin, code.size());
                b.plainSrcBegin.resize(code.size());
                b.plainSrcEnd.resize(code.size());
                for (size_t k = 0; k < code.size(); ++k) {
                    b.plainSrcBegin[k] = b.srcBegin + k;
                    b.plainSrcEnd[k] = b.srcBegin + k + 1;
                }
            }
            blocks.push_back(b);
            continue;
        }

        // 标题
        int level = HeadingLevel(line);
        if (level > 0) {
            Block b;
            b.type = BlockType::Heading;
            b.level = level;
            size_t hb = 0;
            size_t he = 0;
            HeadingContentRange(line, &hb, &he);
            std::wstring view = line.substr(hb, he - hb);
            const size_t srcB = starts[i] + hb;
            std::vector<size_t> cs = ContigCs(srcB, view.size());
            InlineResult inl = ParseInline(view, &cs, true);
            b.text = inl.text;
            b.spans = inl.spans;
            b.editable = true;
            b.srcBegin = srcB;
            b.srcEnd = starts[i] + he;
            b.plainToSrc = BuildBoundaryMap(inl, srcB);
            b.plainSrcBegin = inl.pos;
            b.plainSrcEnd = inl.posEnd;
            blocks.push_back(b);
            ++i;
            continue;
        }

        // 分隔线
        if (LeadingSpaces(line) <= 3 && IsRule(line)) {
            Block b;
            b.type = BlockType::Rule;
            b.srcBegin = starts[i];
            b.srcEnd = starts[i] + line.size();
            blocks.push_back(b);
            ++i;
            continue;
        }

        // 表格
        if (i + 1 < end && line.find(L'|') != kNoPos) {
            std::vector<int> aligns;
            if (ParseTableDelimiter(lines[i + 1], &aligns)) {
                auto header = SplitCells(line);
                if (!header.empty() && header.size() == aligns.size()) {
                    Block b;
                    b.type = BlockType::Table;
                    b.aligns = aligns;
                    std::vector<TableCell> headRow;
                    for (const auto& cell : header) {
                        TableCell tc;
                        InlineResult inl = ParseInline(cell);
                        tc.text = inl.text;
                        tc.spans = inl.spans;
                        headRow.push_back(tc);
                    }
                    b.rows.push_back(headRow);
                    i += 2;
                    while (i < end) {
                        if (IsBlank(lines[i]) || lines[i].find(L'|') == kNoPos) {
                            break;
                        }
                        auto cells = SplitCells(lines[i]);
                        if (cells.size() < aligns.size()) {
                            cells.resize(aligns.size());
                        } else if (cells.size() > aligns.size()) {
                            cells.resize(aligns.size());
                        }
                        std::vector<TableCell> row;
                        for (const auto& cell : cells) {
                            TableCell tc;
                            InlineResult inl = ParseInline(cell);
                            tc.text = inl.text;
                            tc.spans = inl.spans;
                            row.push_back(tc);
                        }
                        b.rows.push_back(row);
                        ++i;
                    }
                    blocks.push_back(b);
                    continue;
                }
            }
        }

        // 引用
        if (IsQuoteLine(line) && depth < kMaxQuoteDepth) {
            std::vector<std::wstring> inner;
            std::vector<size_t> innerStarts;
            while (i < end && IsQuoteLine(lines[i])) {
                std::wstring t = TrimLeftSpaces(lines[i]);
                const size_t lead = lines[i].size() - t.size();
                size_t consumed = lead + 1;   // 前导空格 + '>'
                t = t.substr(1);   // 去掉 '>'
                if (!t.empty() && t[0] == L' ') {
                    t = t.substr(1);
                    ++consumed;
                }
                inner.push_back(t);
                innerStarts.push_back(starts[i] + consumed);
                ++i;
            }
            Block b;
            b.type = BlockType::Quote;
            b.children = ParseBlocks(inner, innerStarts, depth + 1, nullptr);
            std::wstring joined;
            for (size_t k = 0; k < b.children.size(); ++k) {
                if (k) {
                    joined += L'\n';
                }
                joined += b.children[k].text;
            }
            b.text = joined;
            blocks.push_back(b);
            continue;
        }

        // 列表
        ListMark first = ParseListMark(line);
        if (first.ok) {
            while (i < end) {
                ListMark mark = ParseListMark(lines[i]);
                if (!mark.ok) {
                    break;
                }
                Block b;
                b.type = BlockType::ListItem;
                b.ordered = mark.ordered;
                b.number = mark.number;
                b.level = mark.indentLevel;
                b.task = mark.task;
                b.taskDone = mark.taskDone;
                // 首个行内内容 + 源码位置表（cs[k] 为第 k 个边界对应的源码偏移）
                std::wstring itemText;
                std::vector<size_t> cs;
                const size_t contentStart = starts[i] + mark.contentStart;
                for (size_t k = mark.contentStart; k < lines[i].size(); ++k) {
                    cs.push_back(starts[i] + k);
                    itemText.push_back(lines[i][k]);
                }
                cs.push_back(starts[i] + lines[i].size());
                ++i;
                // 续行：非空、且不是新块
                while (i < end && !IsBlank(lines[i]) && !StartsNewBlock(lines, i, end)) {
                    const std::wstring& ln = lines[i];
                    size_t lb = 0;
                    size_t le = ln.size();
                    while (lb < le && std::iswspace(ln[lb])) {
                        ++lb;
                    }
                    while (le > lb && std::iswspace(ln[le - 1])) {
                        --le;
                    }
                    itemText.push_back(L'\n');
                    cs.push_back(starts[i] + lb);
                    for (size_t k = lb; k < le; ++k) {
                        itemText.push_back(ln[k]);
                        cs.push_back(starts[i] + k + 1);
                    }
                    ++i;
                }
                InlineResult inl = ParseInline(itemText, &cs, true);
                b.text = inl.text;
                b.spans = inl.spans;
                b.editable = true;
                b.srcBegin = cs.empty() ? contentStart : cs.front();
                b.srcEnd = cs.empty() ? contentStart : cs.back();
                b.plainToSrc = BuildBoundaryMap(inl, b.srcBegin);
                b.plainSrcBegin = inl.pos;
                b.plainSrcEnd = inl.posEnd;
                blocks.push_back(b);
                if (i < end && !ParseListMark(lines[i]).ok) {
                    break;
                }
            }
            continue;
        }

        // 缩进代码块
        if (LeadingSpaces(line) >= 4) {
            std::wstring code;
            while (i < end && (IsBlank(lines[i]) || LeadingSpaces(lines[i]) >= 4)) {
                std::wstring t = lines[i];
                t = t.size() >= 4 ? t.substr(4) : std::wstring();
                code += t;
                code += L'\n';
                ++i;
            }
            if (!code.empty() && code.back() == L'\n') {
                code.pop_back();
            }
            Block b;
            b.type = BlockType::CodeBlock;
            b.text = code;
            blocks.push_back(b);
            continue;
        }

        // 段落
        const size_t paraBase = starts[i];
        std::wstring para = line;
        ++i;
        while (i < end && !StartsNewBlock(lines, i, end)) {
            para += L'\n';
            para += lines[i];
            ++i;
        }
        Block b;
        b.type = BlockType::Paragraph;
        std::vector<size_t> cs = ContigCs(paraBase, para.size());
        InlineResult inl = ParseInline(para, &cs, true);
        b.text = inl.text;
        b.spans = inl.spans;
        b.editable = true;
        b.srcBegin = paraBase;
        b.srcEnd = paraBase + para.size();
        b.plainToSrc = BuildBoundaryMap(inl, paraBase);
        b.plainSrcBegin = inl.pos;
        b.plainSrcEnd = inl.posEnd;
        blocks.push_back(b);
    }

    return blocks;
}

}  // namespace

LinePrefix ScanLinePrefix(const std::wstring& source, size_t lineStart) {
    LinePrefix p;
    if (lineStart > source.size()) {
        lineStart = source.size();
    }
    size_t le = lineStart;
    while (le < source.size() && source[le] != L'\n' && source[le] != L'\r') {
        ++le;
    }
    const std::wstring line = source.substr(lineStart, le - lineStart);
    p.lineStart = lineStart;

    size_t ind = 0;
    while (ind < line.size() && line[ind] == L' ') {
        ++ind;
    }
    p.indentEnd = p.quoteEnd = p.tagBegin = p.tagEnd = lineStart + ind;
    if (ind >= 4) {
        return p;   // 4 空格以上按缩进代码块
    }

    // 引用前缀：可多层 "> "
    size_t q = ind;
    bool quoted = false;
    while (q < line.size()) {
        size_t t = q;
        while (t < line.size() && line[t] == L' ') {
            ++t;
        }
        if (t < line.size() && line[t] == L'>') {
            ++t;
            if (t < line.size() && line[t] == L' ') {
                ++t;
            }
            q = t;
            quoted = true;
        } else {
            break;
        }
    }
    if (quoted) {
        p.quoteEnd = lineStart + q;
    } else {
        p.quoteEnd = lineStart + ind;
        q = ind;
    }
    size_t tagPos = q;
    if (quoted) {
        while (tagPos < line.size() && line[tagPos] == L' ') {
            ++tagPos;
        }
    }
    p.tagBegin = p.tagEnd = lineStart + tagPos;
    const std::wstring rest = line.substr(tagPos);
    if (rest.empty()) {
        return p;
    }

    const int level = HeadingLevel(rest);
    if (level > 0) {
        size_t e = 0;
        while (e < rest.size() && rest[e] == L'#') {
            ++e;
        }
        while (e < rest.size() && (rest[e] == L' ' || rest[e] == L'\t')) {
            ++e;
        }
        p.kind = LineTagKind::Heading;
        p.level = level;
        p.tagEnd = lineStart + tagPos + e;
        return p;
    }
    if (IsRule(rest)) {
        p.kind = LineTagKind::Rule;
        p.tagEnd = lineStart + line.size();
        return p;
    }
    {
        wchar_t fch = 0;
        std::wstring lang;
        if (ParseFenceOpen(rest, &fch, &lang)) {
            p.kind = LineTagKind::Fence;
            p.tagEnd = lineStart + line.size();
            return p;
        }
    }
    const ListMark mark = ParseListMark(rest);
    if (mark.ok) {
        p.kind = mark.task ? LineTagKind::Task
                           : (mark.ordered ? LineTagKind::Ordered : LineTagKind::Unordered);
        p.level = mark.ordered ? mark.number : 0;
        p.listLevel = mark.indentLevel;
        p.tagEnd = lineStart + tagPos + mark.contentStart;
        if (mark.ordered) {
            size_t k = 0;
            while (k < rest.size() && std::iswdigit(rest[k])) {
                ++k;
            }
            if (k < rest.size()) {
                p.orderedDelim = rest[k];
            }
        }
    }
    return p;
}

namespace {

bool TableStartsAt(const std::vector<std::wstring>& lines, size_t i) {
    std::vector<int> aligns;
    if (i + 1 >= lines.size() || lines[i].find(L'|') == kNoPos) {
        return false;
    }
    if (!ParseTableDelimiter(lines[i + 1], &aligns)) {
        return false;
    }
    const auto header = SplitCells(lines[i]);
    return !header.empty() && header.size() == aligns.size();
}

}  // namespace

bool FindSourceBlockSpan(const std::wstring& source, size_t pos, SourceRange* out) {
    std::vector<SrcLine> srcLines = SplitLines(source);
    if (srcLines.empty()) {
        return false;
    }
    std::vector<std::wstring> lines;
    std::vector<size_t> starts;
    lines.reserve(srcLines.size());
    starts.reserve(srcLines.size());
    for (const auto& sl : srcLines) {
        lines.push_back(sl.text);
        starts.push_back(sl.start);
    }
    const size_t end = lines.size();

    size_t target = end;
    for (size_t k = 0; k < end; ++k) {
        const size_t ls = starts[k];
        const size_t le = ls + lines[k].size();
        if (pos < ls) {
            target = k;
            break;
        }
        if (pos <= le) {
            target = k;
            break;
        }
    }
    if (target == end) {
        target = end - 1;
    }

    bool havePrev = false;
    size_t prevB = 0;
    size_t prevE = 0;
    bool haveNext = false;
    size_t nextB = 0;
    size_t nextE = 0;

    size_t i = 0;
    while (i < end) {
        if (IsBlank(lines[i])) {
            ++i;
            continue;
        }
        const size_t b = i;
        size_t e = i;
        wchar_t fence = 0;
        std::wstring lang;
        if (ParseFenceOpen(lines[i], &fence, &lang)) {
            ++i;
            while (i < end && !IsFenceClose(lines[i], fence)) {
                ++i;
            }
            if (i < end) {
                ++i;
            }
            e = i - 1;
        } else if (HeadingLevel(lines[i]) > 0) {
            ++i;
            e = i - 1;
        } else if (IsRule(lines[i])) {
            ++i;
            e = i - 1;
        } else if (TableStartsAt(lines, i)) {
            i += 2;
            while (i < end && !IsBlank(lines[i]) && lines[i].find(L'|') != kNoPos) {
                ++i;
            }
            e = i - 1;
        } else if (IsQuoteLine(lines[i])) {
            while (i < end && IsQuoteLine(lines[i])) {
                ++i;
            }
            e = i - 1;
        } else if (ParseListMark(lines[i]).ok) {
            while (i < end) {
                if (!ParseListMark(lines[i]).ok) {
                    break;
                }
                ++i;
                while (i < end && !IsBlank(lines[i]) && !StartsNewBlock(lines, i, end)) {
                    ++i;
                }
            }
            e = i - 1;
        } else if (LeadingSpaces(lines[i]) >= 4) {
            while (i < end && (IsBlank(lines[i]) || LeadingSpaces(lines[i]) >= 4)) {
                ++i;
            }
            e = i - 1;
            while (e > b && IsBlank(lines[e])) {
                --e;
            }
        } else {
            ++i;
            while (i < end && !StartsNewBlock(lines, i, end)) {
                ++i;
            }
            e = i - 1;
        }

        if (target >= b && target <= e) {
            out->begin = starts[b];
            out->end = starts[e] + lines[e].size();
            return true;
        }
        if (e < target) {
            havePrev = true;
            prevB = b;
            prevE = e;
        } else if (b > target && !haveNext) {
            haveNext = true;
            nextB = b;
            nextE = e;
        }
    }
    if (havePrev) {
        out->begin = starts[prevB];
        out->end = starts[prevE] + lines[prevE].size();
        return true;
    }
    if (haveNext) {
        out->begin = starts[nextB];
        out->end = starts[nextE] + lines[nextE].size();
        return true;
    }
    return false;
}

size_t CountNonSpaceChars(const std::wstring& source) {
    size_t n = 0;
    for (wchar_t c : source) {
        if (!std::iswspace(c)) {
            ++n;
        }
    }
    return n;
}

Document ParseMarkdown(const std::wstring& source) {
    Document doc;
    doc.charCount = CountNonSpaceChars(source);
    std::vector<SrcLine> srcLines = SplitLines(source);
    std::vector<std::wstring> lines;
    std::vector<size_t> starts;
    lines.reserve(srcLines.size());
    starts.reserve(srcLines.size());
    for (const auto& sl : srcLines) {
        lines.push_back(sl.text);
        starts.push_back(sl.start);
    }
    doc.blocks = ParseBlocks(lines, starts, 0, &doc.truncated);
    return doc;
}

}  // namespace mdv
