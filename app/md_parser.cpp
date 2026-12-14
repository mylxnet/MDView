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

std::vector<std::wstring> SplitLines(const std::wstring& src) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (size_t i = 0; i < src.size(); ++i) {
        wchar_t c = src[i];
        if (c == L'\r') {
            if (i + 1 < src.size() && src[i + 1] == L'\n') {
                ++i;
            }
            out.push_back(cur);
            cur.clear();
        } else if (c == L'\n') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    // 末尾换行不产生额外的空行（"a\n" 只有一行）
    if (!cur.empty() || out.empty()) {
        out.push_back(cur);
    }
    return out;
}

bool StartsWith(const std::wstring& s, const wchar_t* prefix) {
    size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

// ---------- 行内解析 ----------

struct InlineResult {
    std::wstring text;
    std::vector<InlineSpan> spans;
};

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

void ParseInlineInto(const std::wstring& s, size_t from, size_t to, int depth, InlineResult& out);

// 找到与 pos 处 n 个 marker 配对的结束位置（返回起点下标，找不到返回 npos）
size_t FindClosingRun(const std::wstring& s, size_t pos, size_t to, wchar_t marker, size_t n) {
    size_t i = pos;
    while (i < to) {
        if (s[i] == marker) {
            size_t m = 1;
            while (i + m < to && s[i + m] == marker) {
                ++m;
            }
            if (m == n) {
                return i;
            }
            i += m;
        } else {
            ++i;
        }
    }
    return kNoPos;
}

// 解析 [文字](url)，pos 指向 '['
bool TryParseLink(const std::wstring& s, size_t pos, size_t to, InlineResult& out, size_t* consumed,
                  InlineStyle style) {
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
        out.text.append(s, textFrom, rb - textFrom);   // alt 文本原样保留
    } else {
        ParseInlineInto(s, textFrom, rb, 1, out);      // 链接文字内部仍解析粗体等
    }
    AddSpan(out, begin, out.text.size(), style, url);
    *consumed = rp + 1;
    return true;
}

void ParseInlineInto(const std::wstring& s, size_t from, size_t to, int depth, InlineResult& out) {
    if (depth > kMaxInlineDepth) {
        out.text.append(s, from, to - from);
        return;
    }

    size_t i = from;
    while (i < to) {
        wchar_t c = s[i];

        // 反斜杠转义
        if (c == L'\\' && i + 1 < to && std::iswpunct(s[i + 1])) {
            out.text.push_back(s[i + 1]);
            i += 2;
            continue;
        }

        // 行内代码：n 个反引号配对
        if (c == L'`') {
            size_t n = 1;
            while (i + n < to && s[i + n] == L'`') {
                ++n;
            }
            size_t close = FindClosingRun(s, i + n, to, L'`', n);
            if (close != kNoPos) {
                size_t b = out.text.size();
                out.text.append(s, i + n, close - (i + n));
                AddSpan(out, b, out.text.size(), InlineStyle::Code);
                i = close + n;
            } else {
                out.text.append(n, L'`');
                i += n;
            }
            continue;
        }

        // 图片
        if (c == L'!' && i + 1 < to && s[i + 1] == L'[') {
            size_t consumed = 0;
            if (TryParseLink(s, i + 1, to, out, &consumed, InlineStyle::Image)) {
                i = consumed;
                continue;
            }
        }

        // 链接
        if (c == L'[') {
            size_t consumed = 0;
            if (TryParseLink(s, i, to, out, &consumed, InlineStyle::Link)) {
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
                    out.text += url;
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
            if (usable) {
                size_t close = FindClosingRun(s, i + n, to, marker, n);
                if (close != kNoPos && close > i + n) {
                    size_t b = out.text.size();
                    ParseInlineInto(s, i + n, close, depth + 1, out);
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
            out.text.append(n, marker);
            i += n;
            continue;
        }

        out.text.push_back(c);
        ++i;
    }
}

InlineResult ParseInline(const std::wstring& s) {
    InlineResult r;
    ParseInlineInto(s, 0, s.size(), 0, r);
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

std::wstring HeadingText(const std::wstring& line) {
    std::wstring t = TrimLeftSpaces(line);
    size_t i = 0;
    while (i < t.size() && t[i] == L'#') {
        ++i;
    }
    std::wstring rest = Trim(t.substr(i));
    // 去掉结尾的 ### 序列
    size_t e = rest.size();
    while (e > 0 && rest[e - 1] == L'#') {
        --e;
    }
    if (e != rest.size()) {
        rest = Trim(rest.substr(0, e));
    }
    return rest;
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
        if (k < line.size() && (line[k] == L'.' || line[k] == L')')) {
            m.ordered = true;
            m.number = std::stoi(line.substr(j, k - j));
            j = k + 1;
        } else {
            return m;
        }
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

std::vector<Block> ParseBlocks(const std::vector<std::wstring>& lines, int depth);

// 一行是否开启新块（用于段落收集时提前结束）
bool StartsNewBlock(const std::vector<std::wstring>& lines, size_t i, size_t end) {
    const std::wstring& line = lines[i];
    if (IsBlank(line)) {
        return true;
    }
    wchar_t fence;
    std::wstring lang;
    if (ParseFenceOpen(line, &fence, &lang)) {
        return true;
    }
    if (HeadingLevel(line) > 0 || IsRule(line) || IsQuoteLine(line) || ParseListMark(line).ok) {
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

std::vector<Block> ParseBlocks(const std::vector<std::wstring>& lines, int depth) {
    std::vector<Block> blocks;
    const size_t end = lines.size();
    size_t i = 0;

    while (i < end) {
        const std::wstring& line = lines[i];

        if (IsBlank(line)) {
            ++i;
            continue;
        }

        // 围栏代码块
        wchar_t fence = 0;
        std::wstring lang;
        if (ParseFenceOpen(line, &fence, &lang)) {
            Block b;
            b.type = BlockType::CodeBlock;
            b.codeLang = lang;
            ++i;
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
            blocks.push_back(b);
            continue;
        }

        // 标题
        int level = HeadingLevel(line);
        if (level > 0) {
            Block b;
            b.type = BlockType::Heading;
            b.level = level;
            InlineResult inl = ParseInline(HeadingText(line));
            b.text = inl.text;
            b.spans = inl.spans;
            blocks.push_back(b);
            ++i;
            continue;
        }

        // 分隔线
        if (IsRule(line)) {
            Block b;
            b.type = BlockType::Rule;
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
            while (i < end && IsQuoteLine(lines[i])) {
                std::wstring t = TrimLeftSpaces(lines[i]);
                t = t.substr(1);   // 去掉 '>'
                if (!t.empty() && t[0] == L' ') {
                    t = t.substr(1);
                }
                inner.push_back(t);
                ++i;
            }
            Block b;
            b.type = BlockType::Quote;
            b.children = ParseBlocks(inner, depth + 1);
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
                std::wstring itemText = lines[i].substr(mark.contentStart);
                ++i;
                // 续行：非空、且不是新块
                while (i < end && !IsBlank(lines[i]) && !StartsNewBlock(lines, i, end)) {
                    itemText += L'\n';
                    itemText += Trim(lines[i]);
                    ++i;
                }
                InlineResult inl = ParseInline(itemText);
                b.text = inl.text;
                b.spans = inl.spans;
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
        std::wstring para = line;
        ++i;
        while (i < end && !StartsNewBlock(lines, i, end)) {
            para += L'\n';
            para += lines[i];
            ++i;
        }
        Block b;
        b.type = BlockType::Paragraph;
        InlineResult inl = ParseInline(para);
        b.text = inl.text;
        b.spans = inl.spans;
        blocks.push_back(b);
    }

    return blocks;
}

}  // namespace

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
    std::vector<std::wstring> lines = SplitLines(source);
    doc.blocks = ParseBlocks(lines, 0);
    return doc;
}

}  // namespace mdv
