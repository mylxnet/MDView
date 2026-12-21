// test/test_parser.cpp
// 职责：解析器单元测试。纯 C++，不依赖 Win32，可在容器内用 g++ 直接编译运行。
// 作者：by Mr lin · 最后修改：2026-12-10
// 用法：见 scripts/test.sh

#include "../app/edit_ops.h"
#include "../app/md_parser.h"

#include <cwchar>
#include <cstdio>
#include <string>

using namespace mdv;

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(bool ok, const char* name) {
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::printf("  FAIL  %s\n", name);
    }
}

std::wstring SpanText(const Block& b, const InlineSpan& sp) {
    if (sp.end <= b.text.size() && sp.begin <= sp.end) {
        return b.text.substr(sp.begin, sp.end - sp.begin);
    }
    return std::wstring();
}

const InlineSpan* FindSpan(const Block& b, InlineStyle style) {
    for (const auto& sp : b.spans) {
        if (sp.style == style) {
            return &sp;
        }
    }
    return nullptr;
}

}  // namespace

int main() {
    // P01 空文件
    {
        Document d = ParseMarkdown(L"");
        Check(d.blocks.empty(), "P01 空文件应为空模型");
    }

    // P02 只有空白
    {
        Document d = ParseMarkdown(L"   \n\n\t\n   ");
        Check(d.blocks.empty(), "P02 纯空白应为空模型");
    }

    // P03 H1–H6
    {
        Document d = ParseMarkdown(L"# a\n## b\n### c\n#### d\n##### e\n###### f\n");
        bool ok = d.blocks.size() == 6;
        for (size_t i = 0; ok && i < d.blocks.size(); ++i) {
            ok = d.blocks[i].type == BlockType::Heading &&
                 d.blocks[i].level == static_cast<int>(i + 1);
        }
        Check(ok, "P03 六个标题，级别 1..6");
    }

    // P04 # 后无空格按段落
    {
        Document d = ParseMarkdown(L"#标题\n");
        Check(d.blocks.size() == 1 && d.blocks[0].type == BlockType::Paragraph,
              "P04 #标题 应为段落");
    }

    // P05 未闭合围栏到文末
    {
        Document d = ParseMarkdown(L"```c\nint a;\n");
        Check(d.blocks.size() == 1 && d.blocks[0].type == BlockType::CodeBlock &&
                  d.blocks[0].text == L"int a;" &&
                  d.blocks[0].codeLang == L"c",
              "P05 未闭合围栏应为代码块到文末");
    }

    // P06 代码块内标记不解析
    {
        Document d = ParseMarkdown(L"```\n# 不是标题\n**不是粗体**\n```\n");
        Check(d.blocks.size() == 1 && d.blocks[0].type == BlockType::CodeBlock &&
                  d.blocks[0].spans.empty() &&
                  d.blocks[0].text == L"# 不是标题\n**不是粗体**",
              "P06 代码块内标记不解析");
    }

    // P07 列表一层嵌套
    {
        Document d = ParseMarkdown(L"- a\n  - b\n- c\n");
        bool ok = d.blocks.size() == 3;
        if (ok) {
            ok = d.blocks[0].level == 0 && d.blocks[1].level == 1 && d.blocks[2].level == 0 &&
                 d.blocks[1].text == L"b";
        }
        Check(ok, "P07 嵌套列表缩进层正确");
    }

    // P08 有序列表从 3 开始
    {
        Document d = ParseMarkdown(L"3. x\n4. y\n5. z\n");
        bool ok = d.blocks.size() == 3;
        if (ok) {
            ok = d.blocks[0].number == 3 && d.blocks[1].number == 4 && d.blocks[2].number == 5 &&
                 d.blocks[0].ordered;
        }
        Check(ok, "P08 有序列表序号 3,4,5");
    }

    // P09 任务列表
    {
        Document d = ParseMarkdown(L"- [ ] 待办\n- [x] 已完成\n");
        bool ok = d.blocks.size() == 2;
        if (ok) {
            ok = d.blocks[0].task && !d.blocks[0].taskDone && d.blocks[0].text == L"待办" &&
                 d.blocks[1].task && d.blocks[1].taskDone && d.blocks[1].text == L"已完成";
        }
        Check(ok, "P09 任务列表勾选状态正确");
    }

    // P10 引用内含列表
    {
        Document d = ParseMarkdown(L"> 引言\n>\n> - 项一\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].type == BlockType::Quote;
        if (ok) {
            ok = d.blocks[0].children.size() == 2 &&
                 d.blocks[0].children[0].type == BlockType::Paragraph &&
                 d.blocks[0].children[1].type == BlockType::ListItem &&
                 d.blocks[0].children[1].text == L"项一";
        }
        Check(ok, "P10 引用内包含段落与列表");
    }

    // P11 三列表格与对齐
    {
        Document d = ParseMarkdown(L"| a | b | c |\n|:---|:---:|---:|\n| 1 | 2 | 3 |\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].type == BlockType::Table;
        if (ok) {
            const Block& t = d.blocks[0];
            ok = t.aligns.size() == 3 && t.aligns[0] == 0 && t.aligns[1] == 1 && t.aligns[2] == 2 &&
                 t.rows.size() == 2 && t.rows[0].size() == 3 && t.rows[1][0].text == L"1";
        }
        Check(ok, "P11 表格对齐与行数正确");
    }

    // P12 表格缺列补空、多列丢弃
    {
        Document d = ParseMarkdown(L"| a | b | c |\n|---|---|---|\n| 1 |\n| 1 | 2 | 3 | 4 |\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].type == BlockType::Table;
        if (ok) {
            const Block& t = d.blocks[0];
            ok = t.rows.size() == 3 && t.rows[1].size() == 3 && t.rows[1][1].text.empty() &&
                 t.rows[2].size() == 3 && t.rows[2][2].text == L"3";
        }
        Check(ok, "P12 表格缺列补空、多列丢弃");
    }

    // P13 行内样式
    {
        Document d = ParseMarkdown(L"**粗**和*斜*和~~删~~\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].text == L"粗和斜和删";
        if (ok) {
            const Block& b = d.blocks[0];
            const InlineSpan* bold = FindSpan(b, InlineStyle::Bold);
            const InlineSpan* italic = FindSpan(b, InlineStyle::Italic);
            const InlineSpan* strike = FindSpan(b, InlineStyle::Strike);
            ok = bold && SpanText(b, *bold) == L"粗" && italic && SpanText(b, *italic) == L"斜" &&
                 strike && SpanText(b, *strike) == L"删";
        }
        Check(ok, "P13 粗体/斜体/删除线区间正确");
    }

    // P14 未闭合强调按原文
    {
        Document d = ParseMarkdown(L"**abc\n");
        Check(d.blocks.size() == 1 && d.blocks[0].text == L"**abc" && d.blocks[0].spans.empty(),
              "P14 未闭合 ** 原样显示");
    }

    // P15 行内代码
    {
        Document d = ParseMarkdown(L"a `b` c\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].text == L"a b c";
        if (ok) {
            const InlineSpan* code = FindSpan(d.blocks[0], InlineStyle::Code);
            ok = code && SpanText(d.blocks[0], *code) == L"b";
        }
        Document d2 = ParseMarkdown(L"``a`b``\n");
        ok = ok && d2.blocks.size() == 1 && d2.blocks[0].text == L"a`b";
        Check(ok, "P15 行内代码配对正确");
    }

    // P16 链接与自动链接
    {
        Document d = ParseMarkdown(L"[文字](https://e.com) <https://a.com>\n");
        bool ok = d.blocks.size() == 1;
        if (ok) {
            const Block& b = d.blocks[0];
            ok = b.spans.size() == 2 &&
                 b.spans[0].style == InlineStyle::Link && b.spans[0].url == L"https://e.com" &&
                 SpanText(b, b.spans[0]) == L"文字" &&
                 b.spans[1].style == InlineStyle::Link && b.spans[1].url == L"https://a.com";
        }
        Check(ok, "P16 链接与自动链接 URL 正确");
    }

    // P17 图片
    {
        Document d = ParseMarkdown(L"![图](x.png)\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].text == L"图";
        if (ok) {
            const InlineSpan* img = FindSpan(d.blocks[0], InlineStyle::Image);
            ok = img && img->url == L"x.png";
        }
        Check(ok, "P17 图片生成占位 span 与 url");
    }

    // P18 超长单行
    {
        std::wstring big(200000, L'字');
        Document d = ParseMarkdown(big);
        Check(d.blocks.size() == 1 && d.blocks[0].type == BlockType::Paragraph &&
                  d.blocks[0].text.size() == 200000,
              "P18 20 万字符单行不崩");
    }

    // P19 CRLF 归一
    {
        Document d = ParseMarkdown(L"a\r\nb\r\n");
        Check(d.blocks.size() == 1 && d.blocks[0].text == L"a\nb",
              "P19 CRLF 归并为单个段落");
    }

    // P20 字数统计
    {
        size_t n = CountNonSpaceChars(L"a b\nc\t\n");
        Check(n == 3, "P20 非空白字符数为 3");
    }

    // P21 分隔线三种写法
    {
        Document d = ParseMarkdown(L"---\n\n***\n\n___\n");
        bool ok = d.blocks.size() == 3;
        for (size_t i = 0; ok && i < d.blocks.size(); ++i) {
            ok = d.blocks[i].type == BlockType::Rule;
        }
        Check(ok, "P21 三种分隔线均识别");
    }

    // P22 表格转义竖线
    {
        Document d = ParseMarkdown(L"| a\\|b | c |\n|---|---|\n| 1 | 2 |\n");
        bool ok = d.blocks.size() == 1 && d.blocks[0].type == BlockType::Table;
        if (ok) {
            ok = d.blocks[0].rows[0].size() == 2 && d.blocks[0].rows[0][0].text == L"a|b";
        }
        Check(ok, "P22 单元格转义 | 正确");
    }

    // P23 缩进代码块
    {
        Document d = ParseMarkdown(L"    代码一行\n    代码二行\n");
        Check(d.blocks.size() == 1 && d.blocks[0].type == BlockType::CodeBlock &&
                  d.blocks[0].text == L"代码一行\n代码二行",
              "P23 缩进代码块保留换行");
    }

    // P24 标题结尾 # 清理
    {
        Document d = ParseMarkdown(L"## 标题 ##\n");
        Check(d.blocks.size() == 1 && d.blocks[0].text == L"标题",
              "P24 标题结尾 # 被清理");
    }

    // M01 行标签扫描
    {
        bool ok = true;
        {
            LinePrefix p = ScanLinePrefix(L"plain text", 0);
            ok = ok && p.kind == LineTagKind::None && p.tagBegin == 0 && p.tagEnd == 0;
        }
        {
            LinePrefix p = ScanLinePrefix(L"## title", 0);
            ok = ok && p.kind == LineTagKind::Heading && p.level == 2 && p.tagBegin == 0 &&
                 p.tagEnd == 3;
        }
        {
            LinePrefix p = ScanLinePrefix(L"  - item", 0);
            ok = ok && p.kind == LineTagKind::Unordered && p.indentEnd == 2 &&
                 p.tagBegin == 2 && p.tagEnd == 4;
        }
        {
            LinePrefix p = ScanLinePrefix(L"3) item", 0);
            ok = ok && p.kind == LineTagKind::Ordered && p.level == 3 && p.orderedDelim == L')' &&
                 p.tagEnd == 3;
        }
        {
            LinePrefix p = ScanLinePrefix(L"- [x] done", 0);
            ok = ok && p.kind == LineTagKind::Task && p.tagEnd == 6;
        }
        {
            LinePrefix p = ScanLinePrefix(L"> > - nested", 0);
            ok = ok && p.kind == LineTagKind::Unordered && p.quoteEnd == 4 && p.tagBegin == 4 &&
                 p.tagEnd == 6;
        }
        {
            LinePrefix p = ScanLinePrefix(L"---", 0);
            ok = ok && p.kind == LineTagKind::Rule && p.tagBegin == 0 && p.tagEnd == 3;
        }
        {
            LinePrefix p = ScanLinePrefix(L"```c", 0);
            ok = ok && p.kind == LineTagKind::Fence;
        }
        {
            LinePrefix p = ScanLinePrefix(L"    code", 0);
            ok = ok && p.kind == LineTagKind::None && p.indentEnd == 4;
        }
        {
            LinePrefix p = ScanLinePrefix(L"#nospace", 0);
            ok = ok && p.kind == LineTagKind::None;
        }
        Check(ok, "M01 行标签扫描 ScanLinePrefix");
    }

    // M02 顶层块源码范围
    {
        bool ok = true;
        SourceRange r{};
        {
            std::wstring src = L"# T\n\n```c\nint a;\n```\n\npara\n";
            ok = ok && FindSourceBlockSpan(src, src.find(L"int a"), &r) && r.begin == 5 &&
                 r.end == 20;
        }
        {
            std::wstring src = L"line1\nline2\n\nnext\n";
            ok = ok && FindSourceBlockSpan(src, 2, &r) && r.begin == 0 && r.end == 11;
            ok = ok && FindSourceBlockSpan(src, 12, &r) && r.begin == 0 && r.end == 11;
        }
        {
            std::wstring src = L"- a\n- b\n\npara\n";
            ok = ok && FindSourceBlockSpan(src, 5, &r) && r.begin == 0 && r.end == 7;
        }
        {
            std::wstring src = L"> q\n> r\n\nx\n";
            ok = ok && FindSourceBlockSpan(src, 5, &r) && r.begin == 0 && r.end == 7;
        }
        {
            std::wstring src = L"---\n\nx\n";
            ok = ok && FindSourceBlockSpan(src, 1, &r) && r.begin == 0 && r.end == 3;
        }
        {
            std::wstring src = L"| a | b |\n|---|---|\n| 1 | 2 |\n\nx\n";
            ok = ok && FindSourceBlockSpan(src, src.find(L"| 1"), &r) && r.begin == 0 &&
                 r.end == 29;
        }
        Check(ok, "M02 顶层块源码范围 FindSourceBlockSpan");
    }

    // E01 渲染视图 Backspace / Delete 块尾与块间空隙合并范围
    {
        Document d = ParseMarkdown(L"a\n\nb");
        bool ok = d.blocks.size() == 2;
        if (ok) {
            ok = ok && d.blocks[0].srcEnd == 1 && d.blocks[1].srcBegin == 3;
            // 退格：块首合并到上一块末尾
            EditRange r = ComputeBackspaceRange(d.blocks, 3);
            ok = ok && r.valid && r.from == 1 && r.to == 3;
            // 退格：块间空隙删掉光标前换行
            r = ComputeBackspaceRange(d.blocks, 2);
            ok = ok && r.valid && r.from == 1 && r.to == 2;
            // 删除：块尾合并下一块
            r = ComputeDeleteRange(d.blocks, 1);
            ok = ok && r.valid && r.from == 1 && r.to == 3;
            // 删除：块间空隙删掉光标后换行
            r = ComputeDeleteRange(d.blocks, 2);
            ok = ok && r.valid && r.from == 2 && r.to == 3;
        }
        Check(ok, "E01 块尾 / 块间空隙合并范围");
    }

    // E02 块内退格 / 删除单字符
    {
        Document d = ParseMarkdown(L"ab");
        bool ok = d.blocks.size() == 1 && d.blocks[0].srcEnd == 2;
        if (ok) {
            EditRange r = ComputeBackspaceRange(d.blocks, 2);
            ok = ok && r.valid && r.from == 1 && r.to == 2;
            r = ComputeDeleteRange(d.blocks, 0);
            ok = ok && r.valid && r.from == 0 && r.to == 1;
        }
        Check(ok, "E02 块内退格 / 删除单字符");
    }

    std::printf("\n结果：通过 %d 项，失败 %d 项\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
