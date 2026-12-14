# MDView 设计方案

> 版本 v0.1.17 · by Mr lin · 2026-12-10

---

## 一、开发目的

Windows 上看 Markdown 文件，常见做法是装体积几十到上百 MB 的编辑器，或把文件丢到网页里。

MDView 解决三件事：

1. **小**：单文件 exe，目标 1.5–3 MB，不安装、不写注册表、不联网。
2. **能带走**：拷到 U 盘或任意目录双击就能用，换机器不需要装运行时。
3. **看得清**：中文排版用 DirectWrite + ClearType，表格、代码块、列表、引用都正常显示。

定位是**只读查看器**，不做编辑。

---

## 二、目标平台与交付形态

| 项目 | 决定 |
|---|---|
| 系统 | Windows 10 / 11，x64 |
| 交付物 | `MDView.exe` 单个可执行文件 |
| 依赖 | 无第三方 DLL；只用系统自带的 `d2d1.dll`、`dwrite.dll`、`windowscodecs.dll`、`msvcrt.dll` |
| 链接 | 静态链接 `libstdc++` / `libgcc` / `winpthread`，GUI 子系统（`-mwindows`） |
| 安装 | 不需要。放任意目录即可运行 |
| 输出位置 | `E:\app\md\dist\MDView.exe` |

---

## 三、技术栈

| 层 | 选型 | 说明 |
|---|---|---|
| 语言 | C++17 | 只用标准库，不引第三方库 |
| 窗口 | Win32 API | 系统标题栏，不自绘标题栏 |
| 绘制 | Direct2D 1.1 | 不透明 HwndRenderTarget，矩形/线条/圆角 |
| 文字 | DirectWrite | 微软雅黑正文，Consolas 代码，ClearType 亚像素抗锯齿 |
| 解析 | 自写 CommonMark 子集解析器 | 约 700 行，纯逻辑、无 Win32 依赖，可在 Linux 容器内单测 |
| 构建 | CMake + Ninja | 在 Debian 12 容器内用 mingw-w64 交叉编译 |
| 编码 | MSVC 兼容的 GCC 12（mingw-w64） | 已验证 `d2d1_1.h`、`dwrite.h`、`libd2d1.a`、`libdwrite.a` 齐全 |

不引入 third-party（cmark、md4c、syntect 等）的理由：许可证与体积可控，解析规则由我方完全掌握，出问题可直接改。

---

## 四、项目结构

```
E:\app\md\
├─ CMakeLists.txt            构建脚本
├─ README.md                 使用者文档
├─ CHANGELOG.md              变更记录
├─ VERSION                   版本号唯一来源（0.1.17）
├─ app\                      主代码
│   ├─ main.cpp              入口、单实例、命令行
│   ├─ win_main.cpp/.h       窗口、消息循环、拖放、快捷键
│   ├─ gfx.cpp/.h            Direct2D / DirectWrite 资源与设备丢失恢复
│   ├─ doc_model.h           文档模型（块、行内片段）
│   ├─ md_parser.cpp/.h      Markdown 块级与行内解析
│   ├─ layout.cpp/.h         布局、行宽计算、块高度缓存
│   ├─ render.cpp/.h         绘制、滚动偏移、可视区裁剪
│   ├─ selection.cpp/.h      选区、命中测试、复制
│   ├─ scrollbar.cpp/.h      自绘滚动条
│   └─ util.cpp/.h           文件读取、编码转换、路径、字数统计
├─ res\                      资源
│   ├─ app.rc                图标 + manifest + 版本信息
│   ├─ app.manifest          Per-Monitor V2 DPI、Win10/11 兼容声明
│   └─ icon.ico              应用图标
├─ scripts\                  打包素材（长期保留）
│   ├─ Dockerfile            构建镜像
│   ├─ build.sh              容器内编译 → dist\MDView.exe
│   └─ package.sh            生成 portable zip
├─ test\                     测试
│   ├─ test_parser.cpp       解析器单元测试（容器内直接跑）
│   └─ samples\              样例 md
├─ prototype\ui-mock.html    界面外观 demo（仅设计参考，不参与构建）
├─ doc\                      文档（平铺）
│   ├─ DESIGN.md             本文件
│   ├─ PROJECT.md            开发技术文档
│   ├─ PROJECT_STATE.md      状态与交接
│   └─ images\               README 用的实拍截图
└─ dist\                     唯一产物目录
```

---

## 五、功能清单

### v0.1.17（MVP，纯阅读）

| 分类 | 内容 |
|---|---|
| 打开 | Ctrl+O 文件对话框、拖放文件到窗口、命令行参数 `MDView.exe 文件.md`、启动空态提示 |
| 块级渲染 | H1–H6、段落、无序列表、有序列表、引用、围栏代码块、缩进代码块、GFM 表格、分隔线、任务列表 |
| 行内渲染 | 粗体、斜体、粗斜体、删除线、行内代码、链接、自动链接、图片占位（显示 alt 文本） |
| 交互 | 滚轮滚动、自绘滚动条拖动、拖动选中文字、Ctrl+C 复制、Ctrl+A 全选、右键菜单（打开… / 复制 / 全选）、代码块复制按钮、PageUp/PageDown/Home/End |
| 主题 | 启动读注册表 `AppsUseLightTheme` 跟随系统；右键菜单一键切换；只改本程序 |
| 右键菜单 | 自绘弹出窗口（`app/menu.cpp`）：圆角 8、内距 6/14、项高 28、分隔线 1 px，颜色取当前主题 |
| 代码块复制按钮 | 代码块右上角，24×24，距右边与上边 8；图标两张纸，悬停加浅色底，复制后变对勾 1.2 秒 |
| 缩放 | Ctrl+滚轮、50%–300%，Ctrl+0 还原 100% |
| 外观 | 浅色主题、正文栏宽 860 px 居中、可调整窗口大小、启动尺寸 1200×790 |
| 状态栏 | 文件路径 · 字符数 · 缩放比例 · `v0.1.17 · by Mr lin` |
| 系统 | 单实例（重复启动唤醒已有窗口并载入新文件）、Per-Monitor V2 DPI |

### 不做（留到后续版本）

语法高亮、大纲侧栏、查找、深色主题、图片真实显示、导出 PDF/打印、编辑保存、文件关联注册。

### v0.2.0 计划

代码块语法高亮（内置轻量词法着色）、大纲侧栏、Ctrl+F 查找、深色主题。

---

## 六、界面设计

外观 demo：`prototype\ui-mock.html`（浏览器打开可看真实比例）。

| 元素 | 规格 |
|---|---|
| 窗口 | 启动 1200×790，最小 640×480，系统标题栏显示「文件名 — MDView」 |
| 正文栏 | 宽度 860 px，水平居中；窗口变窄时自动收窄，左右留白 24 px |
| 正文字体 | 微软雅黑 16 px，行距 2.2（= 35.2 px），字色 `#1F2328` |
| 标题 | H1 30/700，H2 24/700 带下边框，H3 19/700，H4–H6 16/700 |
| 代码块 | Consolas 13.5 px，底色 `#F6F8FA`，边框 `#EAEEF2`，内边距 14/16 |
| 行内代码 | Consolas 13.5 px，底色 `#E6EBF1`（比代码块深一档），边框 `#D0D7DE`，圆角 3，内边距 2/1 |
| 状态栏 | 高 26 px，底色 `#F6F8FA`，上边框 `#EAEEF2`，12 px 灰字：路径 / 字数 / 缩放 · 版本 · by Mr lin（署名可点，悬停变链接色并加下划线） |
| 标题栏 | 固定显示「MDView」，图标取 `res/icon.ico` |
| 链接 | `#0969DA`，鼠标悬停变手型并加下划线 |
| 引用 | 左侧 3 px 竖线 `#D0D7DE`，字色 `#57606A` |
| 表格 | 单元格边框 `#D0D7DE`，表头底色 `#F3F5F7`，单元格内边距 7/12 |
| 分隔线 | 1 px `#D0D7DE`，上下外边距 26 px |
| 选中色 | `#B6DCFF`（不透明，覆盖文字背景）；高亮高度 = 字体上伸 + 下伸，不用行高 |
| 滚动条 | 宽 13 px，轨道 `#F7F7F7`，滑块 `#C4C4C4` 圆角 4 px，悬停 `#A8A8A8` |
| 状态栏 | 高 26 px，底色 `#F6F8FA`，上边框 1 px `#D0D7DE`，字号 12 |
| 空态 | 居中两行灰字：「把 .md 文件拖进窗口」「或按 Ctrl+O 选择文件」

### 深色主题色值

| 用途 | 浅色 | 深色 |
|---|---|---|
| 页面底色 | `#FFFFFF` | `#0D1117` |
| 正文 | `#1F2328` | `#E6EDF3` |
| 次要文字 | `#6E7781` | `#8B949E` |
| 链接 | `#0969DA` | `#2F81F7` |
| 代码块底 / 表头 | `#F6F8FA` / `#F3F5F7` | `#161B22` |
| 行内代码底 | `#E6EBF1` | `#21262D` |
| 边框 / 分隔线 | `#D0D7DE` | `#30363D` |
| 选中色 | `#B6DCFF` | `#1F4B7A` |
| 状态栏底 | `#F6F8FA` | `#161B22` |
| 滚动条滑块 | `#C4C4C4` / `#A8A8A8` | `#3D444D` / `#545D68` |
| 右键菜单底 / 边框 | `#FFFFFF` / `#D0D7DE` | `#161B22` / `#30363D` |
| 菜单文字 / 禁用 / 悬停 | `#1F2328` / `#8C959F` / `#E6EBF1` | `#E6EDF3` / `#6E7681` / `#21262D` |

---

## 七、解析器设计

目标：覆盖日常文档用法，规则明确，不含歧义回溯。

### 7.1 块级规则（按优先级）

| 顺序 | 规则 | 判定 |
|---|---|---|
| 1 | 围栏代码块 | 行首 0–3 空格 + 三个及以上 ` 或 ~ |
| 2 | ATX 标题 | 1–6 个 `#` + 空格 |
| 3 | 分隔线 | `---`、`***`、`___`（3 个以上，允许空格分隔） |
| 4 | 引用 | 行首 `>`，可嵌套一层 |
| 5 | 列表 | `-`/`*`/`+` 或 `1.`/`1)`，支持一层嵌套；任务列表 `[ ]` / `[x]` |
| 6 | 表格 | 当前行含 `|`，下一行是 `---` / `:--:` 对齐行 |
| 7 | 缩进代码块 | 4 空格或 1 个 Tab 起 |
| 8 | HTML 块 | 整块跳过，按纯文本显示（不做解析） |
| 9 | 段落 | 其余连续非空行合并 |

### 7.2 行内规则

`**粗**`、`*斜*`、`***粗斜***`、`~~删除~~`、`` `代码` ``、`[文字](url)`、`<http://...>`、`![alt](src)`。

实现方式：单遍扫描 + 分隔符栈，不做完整 CommonMark 的「强调优先权」算法。已知差异：`**a*b**` 这类嵌套歧义按最内层优先处理，结果可预测。

### 7.3 输出模型

```cpp
enum class BlockType { Heading, Paragraph, ListItem, Quote, CodeBlock, Table, Rule };

struct InlineSpan {
    size_t begin, end;          // 在所属文本中的字符区间（WCHAR 下标）
    InlineStyle style;          // Bold / Italic / Strike / Code / Link
    std::wstring url;           // 仅 Link 有效
};

struct Block {
    BlockType type;
    int level;                  // 标题级别 / 列表缩进层
    bool ordered;               // 有序列表
    int number;                 // 有序列表序号
    bool task, taskDone;        // 任务列表
    std::wstring text;          // 纯文本（复制用）
    std::vector<InlineSpan> spans;
    std::vector<std::vector<std::wstring>> rows;   // 表格：行 × 单元格
    std::vector<int> aligns;                       // 0 左 1 中 2 右
};
```

---

## 八、布局与绘制

1. **布局一次算全**：文档读入后按当前栏宽算出每个块的位置与高度，存 `LayoutBlock{ y, height }`。
2. **滚动**：维护 `scrollY`，二分查找首个可见块，只绘制可视区上下各一屏。
3. **文本块**：每块一个 `IDWriteTextLayout`，宽度 = 栏宽 − 缩进；高度取布局高度。
4. **表格**：先按内容估列宽（最短 60 px，基准为每列最长单元格文本宽度），总宽超过栏宽则按比例压缩；每个单元格一个 `IDWriteTextLayout` 负责换行；行高 = 该行最高单元格。
5. **代码块**：整块一个 `IDWriteTextLayout`（保留换行、不折行），超宽时裁切并显示横向渐隐，不横向滚动。
6. **缓存**：`IDWriteTextLayout` 随块缓存，缩放或改宽时释放重建。
7. **重绘**：`WM_PAINT` → BeginDraw → 清屏 `#FFFFFF` → 绘制块 → EndDraw；`D2DERR_RECREATE_TARGET` 时释放设备资源重建。

---

## 九、代码审计要点

| 项 | 要求 |
|---|---|
| 资源泄漏 | 所有 COM 接口用 RAII 包装（`ComPtr` 风格的轻量模板），无裸 `Release` |
| 边界 | 解析器对任意输入不越界：空文件、只有 `\r`、超长单行（>1 MB）、非法 UTF-8 |
| 溢出 | 行宽/高度用 `float`，字符位置用 `size_t`；宽度小于 0 时钳到 1 |
| 空指针 | 文件读取失败、D2D 创建失败、字体缺失，都要显示可读错误，不崩 |
| 编码 | 只用宽字符 API，禁止 `-A` 版本 API |
| 安全 | 链接只允许 `http:`、`https:`、`mailto:`；其它协议不打开 |
| 大文件 | 读取上限 32 MB，超过则提示并拒绝加载；块数超过 20000 时只渲染前 20000 块并提示 |
| 单实例 | 用命名互斥体 + `WM_COPYDATA` 传递文件路径，长度按 `sizeof` 校验 |

---

## 十、打包分发

1. `scripts\build.sh` 在容器内编译，产物直接落到 `dist\MDView.exe`。
2. `scripts\package.sh` 生成 `MDView-v{版本}-win-x64.zip`（内含 exe 与使用说明），用于 Release 附件。
3. 附件名只用 ASCII。
4. 二进制不进 git 仓库；发版挂 GitHub Release 并上传 zip。

---

## 十一、容错与限制

| 情况 | 行为 |
|---|---|
| 文件不存在 / 无权限 | 状态栏与空态显示具体错误，标题栏显示上次状态，不清空已显示内容 |
| 非文本文件（含 NUL） | 提示「不是文本文件」并拒绝加载 |
| GBK 编码文件 | 先试 UTF-8（含 BOM 与 UTF-16），失败回退系统 ANSI 代码页 |
| 超大文件 | >32 MB 拒绝；>2 MB 只渲染前 20000 块并在状态栏提示 |
| HTML 内嵌 | 当纯文本显示，不执行、不渲染 |
| 数学公式 | 不支持，原样显示 `$...$` |

---

## 十二、使用方法

1. 双击 `MDView.exe`，把 .md 文件拖进窗口。
2. 或右键「打开方式」选择 MDView，或在命令行运行 `MDView.exe 文件.md`。
3. 滚轮滚动；Ctrl+滚轮缩放；Ctrl+0 还原；选中文字后 Ctrl+C 复制。

---

## 十三、开发计划与变更记录

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1 | 探针：Win32 + Direct2D + DirectWrite 窗口，静态单 exe | 已完成（v0.1.17） |
| 2 | 解析器 + 单元测试 | 已完成（v0.1.17） |
| 3 | 布局与绘制 | 已完成（v0.1.17） |
| 4 | 交互（滚动、缩放、选中、拖放、单实例） | 已完成（v0.1.17） |
| 5 | 收尾（图标、状态栏、文档、v0.1.17、打包） | 已完成（v0.1.17） |

变更记录见 [CHANGELOG.md](../CHANGELOG.md)。
