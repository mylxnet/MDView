// app/doc_model.h
// 职责：文档模型。解析器输出、布局与绘制共用的数据结构。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace mdv {

enum class BlockType {
    Heading,
    Paragraph,
    ListItem,
    Quote,
    CodeBlock,
    Table,
    Rule,
};

enum class InlineStyle {
    Plain,
    Bold,
    Italic,
    BoldItalic,
    Strike,
    Code,
    Link,
    Image,
};

// 行内片段。区间为 text 的宽字符下标，半开区间 [begin, end)。
// 允许重叠（例如链接里套粗体）；绘制时取「最内层」样式，链接另按 url 处理。
struct InlineSpan {
    size_t begin = 0;
    size_t end = 0;
    InlineStyle style = InlineStyle::Plain;
    std::wstring url;
};

struct TableCell {
    std::wstring text;
    std::vector<InlineSpan> spans;
};

struct Block {
    BlockType type = BlockType::Paragraph;
    int level = 0;                  // 标题级别 1–6；列表缩进层 0–1
    bool ordered = false;           // 有序列表
    int number = 0;                 // 有序列表序号
    bool task = false;              // 任务列表
    bool taskDone = false;
    std::wstring codeLang;          // 代码块语言（仅显示用）
    std::wstring text;              // 纯文本（复制用）
    std::vector<InlineSpan> spans;
    std::vector<std::vector<TableCell>> rows;   // 表格：行 × 单元格
    std::vector<int> aligns;                    // 0 左、1 中、2 右
    std::vector<Block> children;                // 引用内的子块

    // 源码位置映射（v0.2.0）：标题、段落、列表项、围栏代码块可编辑，偏移基于规范化 LF 源码
    bool editable = false;
    size_t srcBegin = 0;                        // 可编辑内容在源码中的起点
    size_t srcEnd = 0;                          // 可编辑内容在源码中的终点（不含行尾换行）
    std::vector<size_t> plainToSrc;             // 渲染文本每个边界的源码偏移，大小 = text.size() + 1
    std::vector<size_t> plainSrcBegin;          // 渲染文本每个字符的源码起点
    std::vector<size_t> plainSrcEnd;            // 渲染文本每个字符的源码终点
};

struct Document {
    std::wstring path;
    std::vector<Block> blocks;
    size_t charCount = 0;           // 非空白字符数
    bool truncated = false;
};

}  // namespace mdv
