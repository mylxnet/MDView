# MDView 项目状态 / 交接文档

> 最后更新：2026-12-14 · 当前版本 **v0.1.17（主题与交互已完成，可交付）**

---

## 一、当前阶段

| 项 | 状态 |
|---|---|
| 方案确认 | 已完成（形态、渲染方式、目标系统、工具链、环境、名称、输出目录、MVP 范围、界面 demo） |
| 文档 | 已完成（DESIGN / PROJECT / PROJECT_STATE / README / CHANGELOG） |
| 界面 demo | 已完成：`prototype/ui-mock.html`，待你最终确认 |
| 代码 | 步骤 5 完成：图标、状态栏、标题栏、打包均已接入 |
| 构建环境 | 已验证可用（容器 + mingw，见第二节） |
| 交付物 | `dist\MDView.exe`（v0.1.17，313 KB）+ `dist\MDView-v0.1.17-win-x64.zip`（140 KB，含 exe 与 README.txt） |

---

## 二、已确认的决策

| 决策项 | 结论 | 备注 |
|---|---|---|
| 交付形态 | 单 exe、免安装、便携 | 目标 1.5–3 MB |
| 语言/界面 | C++17 + 纯 Win32 自绘 | 不用 Qt/Electron/WebView2 |
| 渲染 | Direct2D 1.1 + DirectWrite | 系统自带，零附加依赖 |
| 目标系统 | Windows 10 / 11 x64 | 不兼容 Win7，不做 32 位 |
| 工具链 | WSL 现有 Ubuntu 里的 Docker 容器，mingw-w64 交叉编译 | Windows 本机不装任何编译器 |
| 环境隔离 | 容器（`--rm`）+ 本地镜像 `mdview-build:latest` | 用完删容器，镜像可留可删 |
| 应用名 | MDView | 标题栏只显示「MDView」，文件名与署名在状态栏 |
| 输出目录 | `E:\app\md\dist\MDView.exe` | 只放产物 |
| 版本号 | 从 v0.1.17 起 | 每次改动 +0.0.1 |

---

## 三、环境事实（实测）

| 事实 | 详情 |
|---|---|
| WSL | WSL2，默认发行版 Ubuntu 22.04.5，4 GB 内存，6 核 |
| Docker | 引擎 29.8.1，overlayfs 驱动，已配国内 registry 镜像加速 |
| 镜像 | `debian:12`（185 MB）已拉取 |
| 交叉编译器 | `g++-mingw-w64-x86-64` = GCC 12（win32 线程模型） |
| Direct2D 头 | `d2d1.h`、`d2d1_1.h`、`d2d1helper.h`、`d2d1_1helper.h` 齐全，含 `ID2D1Factory1` |
| DirectWrite 头 | `dwrite.h`、`dwrite_1.h`、`dwrite_2.h`、`dwrite_3.h` 齐全，含 `DWriteCreateFactory` |
| 库 | `libd2d1.a`、`libdwrite.a`、`libwindowscodecs.a` 齐全 |
| 网络 | 宿主到国内镜像 6–7 MB/s；容器默认桥接仅 86 kB/s，必须 `--network host` |
| 安装耗时 | 容器内装完编译器约 55 秒（host 网络） |

---

## 四、踩过的坑

### 坑 1：容器内 apt 慢到不可用

- **现象**：`docker run debian:12` 默认网络下 `apt-get install` 下载只有 85.9 kB/s，装一次工具链要 40 分钟以上；宿主 `curl` 同一镜像有 7 MB/s。
- **根因**：容器默认桥接网络的 NAT/userland 代理路径丢包与限速，与镜像源无关。
- **修复**：`docker run --network host`，同一操作 3.5 MB/s，55 秒装完。
- **教训**：以后所有构建容器都带 `--network host`；慢先分辨是镜像问题还是容器网络问题，用宿主 `curl -w %{speed_download}` 对比。

### 坑 2：apt 源没有国内镜像

- **现象**：`debian:12` 官方源在国内极慢。
- **修复**：`sed` 改 `/etc/apt/sources.list.d/debian.sources` 到 `mirrors.ustc.edu.cn`（写成镜像构建层，不每次改）。
- **教训**：镜像里的源改写要固化进 Dockerfile，不要靠命令行临时 sed。

### 坑 3：MinGW 是否有 Direct2D 1.1 头文件（施工前风险）

- **现象**：担心 MinGW 缺 `d2d1_1.h` 与 `ID2D1Factory1`，会导致方案退回 GDI+。
- **根因**：MinGW 早期版本头文件不全。
- **验证**：容器内 `grep -l ID2D1Factory1` 命中 `d2d1_1.h`，`libd2d1.a` 存在 → 风险解除。
- **教训**：选技术路线前先验证工具链，不要写完代码才发现缺头文件。

### 坑 4：界面 demo 截图不可信

- **现象**：预览面板高度达 3767 px，full-page 截图被整体缩小；另一次直接返回空图。
- **根因**：面板视口尺寸不受 `preview resize` 控制。
- **修复**：demo 改为宽度自适应，靠用户在实际面板里看；文档里的截图留到 v0.1.17 用应用实拍。
- **教训**：界面确认以「可交互的真实页面/应用」为准，不依赖自动化截图。

---
### 坑 5：MinGW 下宽字符 printf 的 `%s` 不认宽字符串

- **现象**：底部信息栏把 `版本 v0.1.17` 打印成 `版本 0`。
- **根因**：MinGW 用 C99 语义，`swprintf` 的 `%s` 期望 `char*`，传 `wchar_t*` 会读成单字节，直到遇到 `\0` 为止。
- **修复**：改用 `std::wstring` 拼接；若必须用格式化，宽字符串一律写 `%ls`。
- **教训**：跨编译器时不要依赖 `wprintf` 家族的 `%s` 行为；能用字符串拼接就不用格式化。

---

### 坑 6：`docker build` 也要 host 网络

- **现象**：镜像构建在默认网络下装 `g++` 卡住 5 分钟以上无进展。
- **根因**：`docker build` 不受 `docker run --network host` 影响，默认仍走桥接网络。
- **修复**：`docker build --network host ...`。
- **教训**：容器相关的网络问题，`build` 与 `run` 要分别加 host 网络。

---

### 坑 7：DirectWrite 行距基线写 0，文字被裁成细条

- **现象**：窗口里每行文字只剩一条细带，大部分笔画看不见。
- **根因**：`SetLineSpacing(PROPORTIONAL, 1.6, 0)` 把基线设为 0，字形被推到版面框上方，`D2D1_DRAW_TEXT_OPTIONS_CLIP` 又按框裁剪，于是只剩一条。
- **修复**：改用 `DWRITE_LINE_SPACING_METHOD_UNIFORM`，行高 = 字号 × 系数，基线 = 字号 × 0.88。
- **教训**：DWrite 的行距三参数必须都给合理值；不要用 0 占位。

---

### 坑 8：自动化验证时按键与滚轮时序不对

- **现象**：脚本先发 Ctrl 按下，紧接着发滚轮消息，日志里 `GetKeyState(VK_CONTROL)` 仍为 0；复制时选区为空。
- **根因**：`PostMessage` 直接进窗口队列，而 `keybd_event` 注入的按键要经过系统输入队列，两者先后顺序不保证；`GetKeyState` 反映的是线程已处理到的按键状态。
- **修复**：验证脚本里按键后加 300–400 ms 等待再发滚轮；点击坐标必须落在客户区内（窗口 1200 宽时客户区只有 1184）。
- **教训**：自动化测 GUI 时，输入注入与消息投递要分开、留时间差；坐标要用 `GetClientRect` 算，不要用窗口尺寸。

---

### 坑 9：exe 正在运行时构建，拷贝 `dist/MDView.exe` 失败

- **现象**：构建日志显示链接成功，但 `dist/MDView.exe` 时间戳不变，版本号也对不上；日志尾部有 `cp: cannot create regular file 'dist/MDView.exe': Permission denied`。
- **根因**：正在运行的 exe 被 Windows 锁定，容器内 `cp` 无法覆盖。
- **修复**：构建前先 `Get-Process MDView | Stop-Process -Force`；构建后核对 `dist/MDView.exe` 的 `FileVersion`。
- **教训**：只看“链接成功”不够，要核对产物时间戳和版本号。

---

## 五、测试用例清单（解析器部分已执行）

### 解析器

| 编号 | 用例 | 期望 |
|---|---|---|
| P01 | 空文件 | 空模型，显示空态，不崩 |
| P02 | 只有换行与空格 | 空模型 |
| P03 | H1–H6 各一行 | 6 个 Heading，级别正确 |
| P04 | `#标题`（无空格） | 按段落处理 |
| P05 | 围栏代码块，未闭合 | 至文末为代码块 |
| P06 | 代码块内含 `#` 与 `**` | 不解析标记 |
| P07 | 嵌套列表一层 | 缩进正确，序号正确 |
| P08 | 有序列表从 3 开始 | 显示 3、4、5 |
| P09 | 任务列表 `[x]` | 勾选框为选中样式 |
| P10 | 引用内含列表 | 缩进正确 |
| P11 | 表格三列，含 `:--:` | 对齐正确 |
| P12 | 表格缺列 / 多列 | 补空 / 丢弃，不崩 |
| P13 | 行内 `**粗**`、`*斜*`、`~~删~~` | 三种样式 |
| P14 | 未闭合 `**` | 原样显示 |
| P15 | 行内代码含反引号 | 正确配对 |
| P16 | 链接与自动链接 | 可点击，URL 正确 |
| P17 | 图片 `![alt](x.png)` | 占位框显示 alt |
| P18 | 超长单行 1 MB | 不崩，可滚动 |
| P19 | 非法 UTF-8 | 替换字符显示，不崩 |
| P20 | GBK 文件 | 中文正常 |

### 渲染与交互

| 编号 | 用例 | 期望 |
|---|---|---|
| R01 | 1200×790 打开样例 | 排版与 demo 一致 |
| R02 | 缩放到 200% | 文字清晰，滚动范围正确 |
| R03 | 窗口拖到 150% DPI 显示器 | 不糊、不错位 |
| R04 | 选中跨块文字复制 | 剪贴板内容正确 |
| R05 | 拖放 md 文件 | 立即显示 |
| R06 | 已开窗口再双击文件 | 唤醒原窗口并切换文件 |
| R07 | 打开不存在的文件 | 状态栏错误，不崩 |
| R08 | 打开 40 MB 文件 | 拒绝加载并提示 |

---

## 六、已知限制

1. 不支持数学公式、内嵌 HTML 渲染（按要求当纯文本）。
2. 只为 Windows 10/11 x64 编译，不提供 32 位与 Win7 版本。
3. 不注册 .md 文件关联（需要写注册表，与「便携」冲突；可在系统里手动「打开方式」）。
4. 大文件只渲染前 20000 块。
5. 表格不做横向滚动，超宽按比例压缩。
6. 容器编译产物依赖系统 `msvcrt.dll`（系统自带，非第三方）。

---

## 七、待办清单

- [x] 步骤 1：探针 exe（窗口 + D2D + DWrite 中文文字 + 静态单 exe），待你双击确认
- [x] 步骤 2：解析器 + 24 条用例全部通过（`scripts/test.sh`）
- [x] 步骤 3：布局与绘制（含表格）
- [x] 步骤 4：交互（滚动条、缩放、选中复制、拖放、Ctrl+O、单实例）
- [x] 步骤 5：图标、状态栏、README 实拍截图、v0.1.17、打包
- [ ] 你确认 `prototype/ui-mock.html` 外观

---

## 八、常用命令

```bash
# 构建镜像（首次或改 Dockerfile 后）
wsl -e sh -c 'docker build -t mdview-build:latest -f /mnt/e/app/md/scripts/Dockerfile /mnt/e/app/md/scripts'

# 编译
wsl -e sh -c 'sh /mnt/e/app/md/scripts/build.sh'

# 解析器单元测试
wsl -e sh -c 'docker run --rm -v /mnt/e/app/md:/src -w /src mdview-build:latest \
  sh -c "g++ -std=c++17 -O1 -o /tmp/t test/test_parser.cpp app/md_parser.cpp && /tmp/t"'

# 打包
wsl -e sh -c 'sh /mnt/e/app/md/scripts/package.sh'

# 清理容器与构建中间产物（保留镜像）
wsl -e sh -c 'docker ps -aq --filter ancestor=mdview-build:latest | xargs -r docker rm -f'
wsl -e sh -c 'rm -rf /mnt/e/app/md/build'
```
