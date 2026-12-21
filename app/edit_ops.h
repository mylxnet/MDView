// app/edit_ops.h
// 职责：渲染视图 Backspace / Delete 的源码编辑范围计算（纯逻辑，可单测）。
// 作者：by Mr lin

#pragma once

#include "doc_model.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace mdv {

struct EditRange {
    bool valid = false;
    size_t from = 0;
    size_t to = 0;
};

// 退格 / 删除在源码中的替换范围 [from, to)。无效时返回 valid=false。
template <class BlockT>
EditRange ComputeBackspaceRange(const std::vector<BlockT>& blocks, size_t caret) {
    EditRange out;
    const size_t kNoIdx = static_cast<size_t>(-1);
    size_t prevIdx = kNoIdx;
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        const BlockT& lb = blocks[bi];
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (caret >= lb.srcBegin && caret <= lb.srcEnd) {
            if (!lb.plainSrcBegin.empty()) {
                const size_t cnt = lb.plainToSrc.size() - 1;
                int hit = -1;
                for (size_t k = 0; k < cnt; ++k) {
                    if (lb.plainSrcEnd[k] <= caret) {
                        hit = static_cast<int>(k);
                    }
                }
                if (hit >= 0) {
                    out.valid = true;
                    out.from = lb.plainSrcBegin[static_cast<size_t>(hit)];
                    out.to = caret;
                    return out;
                }
                if (lb.type == BlockType::CodeBlock) {
                    return out;
                }
                // 块首：删掉与上一块之间的分隔，合并到上一块末尾
                if (bi > 0) {
                    const BlockT& pb = blocks[bi - 1];
                    if (pb.editable && !pb.plainToSrc.empty() &&
                        pb.type != BlockType::CodeBlock &&
                        lb.type != BlockType::CodeBlock &&
                        pb.srcEnd <= lb.srcBegin) {
                        out.valid = true;
                        out.from = pb.srcEnd;
                        out.to = lb.srcBegin;
                        return out;
                    }
                }
                return out;
            }
            // 空标签块（如 "- "、"## " 的空行）：删掉这一行的换行和标签
            break;
        }
        if (lb.srcEnd < caret) {
            prevIdx = bi;
        }
    }
    // 光标在块间空隙（新空行占位块）或空标签块里：删掉光标前的换行与标签
    if (prevIdx != kNoIdx) {
        const BlockT& pb = blocks[prevIdx];
        if (pb.srcEnd < caret) {
            out.valid = true;
            out.from = pb.srcEnd;
            out.to = caret;
        }
    }
    return out;
}

template <class BlockT>
EditRange ComputeDeleteRange(const std::vector<BlockT>& blocks, size_t caret) {
    EditRange out;
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        const BlockT& lb = blocks[bi];
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (caret >= lb.srcBegin && caret <= lb.srcEnd) {
            const size_t cnt = lb.plainToSrc.size() - 1;
            int hit = -1;
            for (size_t k = 0; k < cnt; ++k) {
                if (lb.plainSrcBegin[k] >= caret) {
                    hit = static_cast<int>(k);
                    break;
                }
            }
            if (hit >= 0) {
                out.valid = true;
                out.from = caret;
                out.to = lb.plainSrcEnd[static_cast<size_t>(hit)];
                return out;
            }
            // 块尾：删掉与下一块之间的分隔，把下一块合并过来
            if (lb.type == BlockType::CodeBlock) {
                return out;
            }
            for (size_t j = bi + 1; j < blocks.size(); ++j) {
                const BlockT& nb = blocks[j];
                if (!nb.editable || nb.plainToSrc.empty()) {
                    continue;
                }
                if (nb.type != BlockType::CodeBlock && lb.srcEnd <= nb.srcBegin) {
                    out.valid = true;
                    out.from = std::max(caret, lb.srcEnd);
                    out.to = nb.srcBegin;
                }
                return out;
            }
            return out;
        }
    }
    // 光标在块间空隙：删掉光标后的换行与下一块标签
    for (const auto& nb : blocks) {
        if (!nb.editable || nb.plainToSrc.empty()) {
            continue;
        }
        if (nb.srcBegin >= caret) {
            if (nb.type == BlockType::CodeBlock) {
                return out;
            }
            out.valid = true;
            out.from = caret;
            out.to = nb.srcBegin;
            return out;
        }
    }
    return out;
}

}  // namespace mdv
