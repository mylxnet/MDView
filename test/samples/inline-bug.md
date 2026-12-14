# 行内代码错位复现

本文档用来复现行内代码标签与文字错位的问题，行内代码分别出现在句中、行尾和跨行位置。

版本（`v1.1.0` → `v1.1.1` → `v1.1.2`），不要攒着不动。

查看版本号（如 .NET 的 `version` / `AssemblyVersion` / `FileVersion`）、界面文案里的 `版本号`，以及三处必须同号：`VERSION`、`app.rc`、`app.manifest`。

4. 发版用语义化 tag：形如 `v1.1.2`。

5. 列表里的行内代码 `AssemblyVersion` 与 `app.rc` 也要对齐。

- 无序列表里的 `version` 与 `FileVersion`
  - 嵌套一层的 `行内代码`

单个 `代码` 与两个 `a` `b` 紧邻，末尾是 `行尾代码`。

英文混排里 inline `code` 夹在单词之间，宽度计算要准。
