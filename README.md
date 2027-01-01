# LitheMD

GitHub：<https://github.com/whylantern/lithemd>

轻量、离线、单文件的 Windows 本地文档阅读器。使用 **C++20 + Win32 + Direct2D/DirectWrite** 编写，采用 Edge 风格原生界面，不依赖 .NET Framework、Java、Electron 或浏览器运行时。

编译产物 `dist\lithemd.exe` 约 10 MB（内嵌 PDFium），在 Windows 10 1903+ / Windows 11 上直接双击即可运行。

## 界面与背景

![LitheMD 背景图片与阅读风格](assets/screenshots/background.png)

## 为什么是 C++

旧版 LitheMD 是 WPF/.NET Framework 4.8 应用。这个版本把窗口、排版、Markdown、LaTeX、Office 和 PDF 阅读全部迁移到原生 C++：

- 启动不检查、不加载 .NET Framework
- 不依赖 SDK、NuGet、Java、Node 或在线服务
- 只使用 Windows 自带组件（Direct2D / DirectWrite / WIC / GDI / Shell）和一个内嵌的 PDFium
- 所有解析、排版、渲染都在本机完成，不发起网络请求

## 系统要求

- Windows 10 1903（2019 年 5 月更新）或更高版本 / Windows 11 / Windows Server 2022
- 64 位系统
- 无需安装任何额外运行库

## 支持的格式

| 格式 | 扩展名 | 显示方式 |
| --- | --- | --- |
| Markdown | `.md` `.markdown` `.mdown` `.mkd` `.mdx` | 富文本排版、代码高亮、表格、图片、大纲、LaTeX 公式 |
| JSON | `.json` `.jsonc` `.geojson` `.webmanifest` `.json5` | 可展开/折叠的 JSON 树 |
| Jupyter Notebook | `.ipynb` | Markdown 单元、代码单元、输出、图片、附件 |
| OpenCode 对话记录 | 含 `info` + `messages` 的 `.json` | 聊天气泡、思考过程、工具调用 |
| CSV / TSV | `.csv` `.tsv` | 可拖动列宽/行高、固定表头、单元格复制 |
| Word 文档 | `.docx` | 标题、段落、列表、表格、图片、超链接、引用 |
| Word 97 文档 | `.doc` | 通过 OLE 复合文档提取正文（兼容模式） |
| Excel 工作簿 | `.xlsx` | 多工作表、共享字符串、数值、布尔值 |
| Excel 97 工作簿 | `.xls` | 通过 OLE/BIFF 解析单元格值（兼容模式） |
| PDF | `.pdf` | 内嵌 PDFium 逐页渲染、滚动缓存；支持通用分页文本查找（仅已有文本层，不做 OCR）、跳页、适合页面宽度与双页 |
| ZIP | `.zip` `.cbz` | 条目浏览、文本/图片/Office 条目预览、单条或全部解压；支持 ZipCrypto 与 AES 密码 |
| 图片 | `.png` `.jpg` `.jpeg` `.gif` `.bmp` `.tif` `.tiff` `.ico` `.webp` | 按窗口适配显示，支持缩放 |
| 纯文本 / 源代码 | `.txt` `.log` `.yml` `.yaml` `.xml` `.ini` `.toml`，以及 `.c` `.cc` `.cpp` `.h` `.hpp` `.cs` `.java` `.py` `.js` `.ts` `.rs` `.go` 等常见源码扩展名 | 等宽源码视图、行号、自动换行，长行不再误判为 Markdown |

文件类型优先按扩展名判断；无扩展名时根据内容推断 JSON / Markdown / CSV / 纯文本。

以下可执行/系统二进制类型在读取和解码前直接拒绝：

```text
.exe .dll .sys .drv .scr .com .msi .msp .cpl .ocx .efi
.bin .lnk .class .pyc .o .obj .lib
```

PDF、Office 和图片等已支持的二进制文档不受影响。

### 格式实现说明

- **DOCX / XLSX**：使用 `vendor/miniz.c` 解包 OOXML，再由 `vendor/pugixml`（1.16）解析 XML 后映射到现有 XML 模型，不依赖 Office 或 Open XML SDK。
- **DOC / XLS**：直接读取 OLE Compound File、Word FIB/片段表和 Excel BIFF8 记录；只提取文本或单元格值，不保留原始分页和样式。
- **PDF**：内嵌 [PDFium](https://pdfium.googlesource.com/pdfium/)（BSD 许可）作为 RCDATA 资源，首次打开 PDF 时解压到 `%LOCALAPPDATA%\lithemd\`；支持逐页渲染、滚动缓存和基于已有文本层的查找，不做 OCR，也不依赖 Adobe、Edge 或 .NET。
- **Markdown / LaTeX**：块级与行内解析由 [md4c](https://github.com/mity/md4c)（0.6.0）驱动，再经由 LitheMD 文档模型完成代码高亮、表格、脚注、告警、emoji、上下标、高亮和 LaTeX 数学片段映射；轻量 LaTeX 排版器支持分式、根式、上下标、矩阵、cases、绝对值、取整括号、`\mid`、`\bmod`，并使用 DirectWrite 实际排版。

## 快速开始

> 仓库不再提交编译产物 `dist\lithemd.exe`。可用版本请到 [Releases](https://github.com/whylantern/lithemd/releases) 下载，自行构建见下文“编译”。
>
> 仓库也不附带 `samples/` 示例文件；本地示例目录已被 `.gitignore` 忽略，请使用自己的文档测试。

```powershell
# 打开阅读器
.\dist\lithemd.exe

# 打开指定文件（替换为你的文件路径）
.\dist\lithemd.exe 你的文档.md
.\dist\lithemd.exe 你的文档.docx
.\dist\lithemd.exe 你的表格.xlsx
.\dist\lithemd.exe 你的文档.pdf

# 直接打开设置
.\dist\lithemd.exe --settings
```

把文件拖进窗口，或按 `Ctrl+O` 选择文件。

## 主要特性

- **统一打开菜单**：工具栏和欢迎页只保留一个“打开 ▾”按钮，可选择打开文件或文件夹；`Ctrl+O` / `Ctrl+Shift+O` 仍可直接执行
- **工作区操作**：同一个“打开 ▾”菜单在已有工作区时追加显示/隐藏、刷新和定位当前文件，不再保留单独的右上角入口
- **工作区三态**：完整侧栏 / 48 DIP 图标栏 / 隐藏；图标栏点击文件夹展开，状态持久化到 `config.json`
- **自绘 Flyout**：“打开 ▾”使用 Direct2D 菜单，支持键盘导航；鼠标从按钮斜向移入菜单走安全三角，不会误关
- **自适应主页**：欢迎区 + 最近打开/最近工作区卡片；宽屏并排、窄屏纵向；卡片内滚动列表，卡片外滚动整页；过长的目录自动换行；版本与 MIT 许可信息统一放在设置底部
- **Edge 风格界面**：蓝白、深色、暖纸、护眼四套主题；统一标签栏、工具栏、菜单、设置页和画笔工具栏的间距、圆角、悬停与按压反馈；单一调色板来源，覆盖正文、代码、表格、JSON 树、PDF 页框、图片、滚动条和所有子窗口
- **命令注册表与命令面板**：工具栏、菜单和快捷键共用稳定命令注册表；`Ctrl+Shift+P` 打开命令面板，可按中文标题、英文 key 和快捷键搜索并执行；菜单自动显示快捷键与禁用原因；快捷键设置支持 `Ctrl+F` 搜索和冲突检测
- **多文件标签页**：同时打开多个标签页，支持关闭、切换与「上一个/下一个标签」；关闭当前文件回到主页
- **背景图片**：支持 PNG / JPEG / BMP / GIF / TIFF / WEBP / ICO；透明度 5%–60%（默认 15%）；铺满裁剪、完整显示、拉伸、平铺；铺满时可选择 3×3 裁剪位置；选择后自动复制到配置目录并生成 ID，原图移动或删除不影响背景
- 图片查看、未知格式按文本打开
- **中键自动滚动**：单击中键出现方向指示，移动光标即可持续滚动；15 DIP 死区，速度随距离和视口自适应；左键、再次中键、`Esc`、滚轮或失去焦点时退出
- 60% – 250% 缩放，`Ctrl+滚轮` / `Ctrl+=` / `Ctrl+-` / `Ctrl+0`
- 滚轮速度 1–10 档可调，持久化到外部 `config.json`
- 预览 / 源码一键切换（Markdown、JSON、Notebook、对话、CSV、纯文本）
- **源码编辑 + 实时预览**：Markdown/Text 按 `Ctrl+E` 进入编辑，左侧原生编辑器、右侧实时预览；`Ctrl+S` 保存；保持原编码、BOM 和 CRLF/LF；超过 8 MiB 或只读文件不显示编辑入口
- **原子保存**：同目录唯一临时文件 + 写入后刷盘 + `ReplaceFileW`/`MoveFileEx` 替换，失败不截断原文件；覆盖开关支持 no-overwrite 写入，异常退出不会覆盖其他同名临时文件
- **教程 v1**：内置 4 步上手 + 外部 `tutorials/*.json`（优先读取 `config.json` 同目录）；四块遮罩聚光、目标边框、卡片滑入、拦截点击、跟随主题与主窗口位置；设置「教程」抽屉可重播，每教程完成状态与当前步骤独立保存
- **设置搜索/卡片**：设置页支持关键词过滤侧栏；分区使用卡片背景；侧栏收起后悬停展开二级菜单，展开/收起仍由专用按钮控制
- **现代确认卡片**：未保存修改、清空本地数据使用自绘 Direct2D Modal/Popconfirm，支持键盘与危险操作样式
- 代码块和表格单元格悬停显示复制按钮，点击写入剪贴板
- **画笔注释**：以文档为画布，在正文、表格、源码、PDF 和图片上直接书写；支持画笔/橡皮、文字、直线、箭头、矩形、椭圆、颜色、粗细、撤销、重做和清空；笔迹平滑通过 Windows Ink 原生贝塞尔拟合完成；按住 `Shift` 可画直线、把线/箭头吸附到 8 方向、把矩形变正方形、把椭圆变正圆
- **全屏桌面笔迹**：可进入覆盖虚拟桌面的透明批注层，鼠标工具点击穿透；工具栏可拖动、收缩到屏幕边缘，右键画笔/橡皮弹出大小预置条；批注与主窗口解耦，最小化主窗口不会隐藏批注
- **选择、组合与评论**：以一条笔迹/一个图形/一段文字或高亮对象为单位选择，支持移动、缩放、旋转、复制、粘贴、组合、取消组合和删除；高亮与评论可作为对象管理并随笔记保存
- **统一文本选择与复制**：富文本/分页文档、源码视图、JSON 树和 CSV/Excel 单元格范围共用一套选区模型；拖动选择后显示复制条，`Ctrl+A` 全选、`Ctrl+C` 复制选区
- **笔记保存**：每个文档一个 JSON，保存在 `config.json` 同目录的 `lithemd-notes/`；打开时自动加载，`Ctrl+S` 或顶部“保存”按钮手动保存，不自动保存；可一键隐藏/显示全部批注
- **PDF 文字荧光笔**：拖动框选文字后高亮；扫描版 PDF 自动退化为矩形荧光笔
- **分页阅读**：通过通用 `PagedDocument` 分页接口接入（不对单一格式写特例）：`Ctrl+F` 查找已有文本层（不做 OCR）、上一/下一匹配与高亮、工具栏页码跳转、适合宽度/适合高度/整页视图预设、双页视图；适高或整页时 `PageUp/PageDown` 按页翻页；每个分页文档的批注按页独立保存并随页面等比缩放；Markdown 等非分页格式不显示这些入口且快捷键不触发
- **键盘导航与可访问性**：`F6` 聚焦工具栏，方向键或 `Tab` 移动焦点，`Enter`/`Space` 激活按钮，`Esc` 返回正文；`Ctrl+Tab` / `Ctrl+Shift+Tab` 切换标签页；工具栏提供可见焦点环
- **触屏手势**：单指平移带惯性滚动，双指捏合以手势焦点为中心缩放；支持触摸屏与精确式触控板；支持分页与重排视图焦点保持
- Markdown 与 Notebook 标题大纲（`Ctrl+B`），滚动正文时自动高亮当前章节
- **路径输入**：`Ctrl+L` 粘贴文件、文件夹或 ZIP 路径，支持 `%USERPROFILE%`、`~` 和相对路径
- **文件夹工作区**：`Ctrl+Shift+O` 打开文件夹，左侧分层目录树；根目录先显示，后台预加载向下 3 层，展开文件夹再加载向下 3 层，当前目录不截断
- **最近打开**：主页内嵌滚动列表，按 8 条分批加载，最多保留 500 条历史；单条删除、清空和删除黑名单
- **最近工作区**：主页卡片内可滚动查看完整文件夹历史，可直接切换或清空；最近打开和工作区两个卡片各自滚动，互不影响
- **阅读版式**：字号 85%–135%、正文宽度 680–1400，设置持久化
- **文件监听**：外部保存后自动重载；有未保存笔记时先提示
- **阅读位置记忆**：按文档记住滚动位置，下次打开同一文件时恢复
- **阅读会话恢复**：关闭时保存标签页、活动标签、分屏与视图预设，重新启动自动恢复；可在设置中关闭
- **批注草稿保护**：批注修改延时写入草稿，异常退出后重新打开自动恢复并提示未保存；正式保存、放弃或清空批注时清理草稿
- **ZIP**：浏览条目、预览、解压选中或全部；`ArchiveReader` 防止 Zip Slip、绝对路径和压缩炸弹
- **朗读**：调用 Windows 自带离线语音合成（SAPI），朗读当前选区或当前文档；工具栏支持暂停/继续/停止，`Ctrl+Alt+R` 快速开始
- **分屏与演示**：分屏菜单支持并排当前文档、选择右侧文档或在右侧打开其他标签页；左右视图可独立保留不同文档与阅读位置，切标签不会覆盖固定右侧文档；`F11` 进入无边框演示，`Esc` 退出
- **稳定性**：配置损坏或超限时自动备份并恢复默认设置；配置文件、会话、阅读位置、笔记与草稿采用原子写入；JSON 与笔记/会话数据加载有有限值、深度和数量上限；文件监视器句柄生命周期加固；自动重载失败时保留当前内容并显示提示
- **富 Markdown**：脚注、GitHub Alerts、emoji、`==高亮==`、`^上标^`、`~下标~`
- UTF-8 默认优先；支持 UTF-8 BOM、UTF-16/32、GB18030/GBK、Big5、Shift-JIS、EUC-KR、Windows-125x、Latin-1、ANSI 手动切换与自动识别
- 文档语言选项（自动/简中/繁中/日/韩/西文）和常见乱码自动修复，可在顶部“编码”菜单调整
- CSV / Excel 单元格选择与 `Ctrl+C` 复制，可拖动列宽和行高
- PDF 逐页渲染、滚动缓存、缩放
- 所有解析与渲染离线完成

## 快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Ctrl+O` | 打开文件 |
| `Ctrl+Shift+O` | 打开文件夹 |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | 下一个 / 上一个标签页 |
| `F6` | 聚焦工具栏或返回正文 |
| `Ctrl+L` | 输入文件 / 文件夹 / ZIP 路径 |
| `Ctrl+Shift+E` | 显示或隐藏工作区 |
| `Ctrl+\` | 分屏 / 关闭分屏 |
| `Ctrl+Shift+P` | 打开命令面板 |
| `Ctrl+Alt+R` | 开始朗读当前选区或文档 |
| `F11` | 演示模式；`Esc` 退出 |
| `Ctrl+W` | 关闭当前文件标签 |
| `F5` / `Ctrl+R` | 重新加载 |
| `Ctrl+1` | 预览模式 |
| `Ctrl+2` | 源码模式 |
| `Ctrl+E` | 进入/退出 Markdown 或纯文本源码编辑 |
| `Ctrl+Shift+A` | 打开/关闭画笔注释 |
| `Ctrl+Z` | 画笔模式下撤销 |
| `Ctrl+Y` | 画笔模式下重做 |
| `Ctrl+S` | 保存当前文档笔记 |
| `Ctrl+V` | 粘贴选中的笔迹 |
| `Ctrl+G` / `Ctrl+Shift+G` | 组合 / 取消组合 |
| `Delete` | 删除选中的笔迹/图形/文字 |
| `Ctrl+Shift+H` | 打开 PDF 文字荧光笔 |
| `Ctrl+F` | 在分页文档中查找文本（仅已有文本层，不做 OCR） |
| `F3` / `Shift+F3` | 下一个 / 上一个查找匹配 |
| `Esc` | 退出画笔模式 |
| `Ctrl+B` | 显示/隐藏大纲 |
| `Ctrl+Shift+D` | 切换浅色/深色 |
| `Ctrl+,` | 设置 |
| `Ctrl+滚轮` | 缩放 |
| `Ctrl+=` / `Ctrl+-` | 放大 / 缩小 |
| `Ctrl+0` | 缩放复位 |
| 鼠标滚轮 | 按设置的滚动速度滚动 |
| 中键单击后移动 | 自动滚动，释放中键后保持；左键 / 再次中键 / `Esc` 退出 |

> 设置 → 快捷键可录制并保存到 `config.json` 的 `shortcuts`；快捷键窗口支持 `Ctrl+F` 搜索、冲突检测、单项恢复默认与全部恢复默认。应用命令和文档导航键均可自定义；重复绑定先到先得并提示。`Ctrl+Shift+Z` 和小键盘缩放不是默认键，需要时可自行录制。
> 笔记文件位于 `config.json` 同目录的 `lithemd-notes/<路径哈希>.json`，只保存当前文档，不写入原文件。

## 配置文件

优先级：

1. `lithemd.exe` 同目录的 `config.json`（便携模式）
2. `%LOCALAPPDATA%\lithemd\config.json`

```json
{
  "theme": "light",
  "themeId": "blue",
  "zoom": 1.00,
  "fontScale": 1.00,
  "contentWidth": 1040,
  "workspaceHistory": [],
  "workspaceRoot": "",
  "workspaceVisible": false,
  "workspaceRail": false,
  "wheelStep": 3,
  "showAnnotations": true,
  "restoreSession": true,
  "uiLanguage": "zh-CN",
  "inkToolsVisible": 127,
  "recent": [],
  "recentBlocked": []
}
```

`themeId` 支持 `blue`（蓝白）、`dark`（深色）、`warm`（暖纸）、`green`（护眼）；`theme` 保留旧版 `light`/`dark` 兼容字段。`restoreSession` 控制启动时恢复标签页与分屏会话，`showAnnotations` 控制批注汇总显隐；快捷键、调色盘、背景图、教程状态和全屏笔迹设置也保存在同一 `config.json` 中。

`inkToolsVisible` 是画笔工具按钮的位掩码，默认 `127`（全部工具显示）；可按位隐藏不常用的工具：

| 位 | 工具 |
| --- | --- |
| 0 | 笔 |
| 1 | 擦 |
| 2 | 线 |
| 3 | 箭 |
| 4 | 框 |
| 5 | 圆 |
| 6 | 字 |

默认全部显示；可在设置窗口勾选调整每个工具的主栏/隐藏栏位置，并支持“复制配置”把完整 JSON 写入剪贴板。

首次启动会把旧版 `%LOCALAPPDATA%\openmd` 中的配置、最近记录和笔记迁移到 `%LOCALAPPDATA%\lithemd`。设置窗口可以直接打开、复制路径、复制配置内容或定位配置文件。

阅读位置保存在同目录的 `reading-positions.json`，最多保留 500 个文档；阅读会话保存在 `session.json`；未保存批注草稿保存在 `lithemd-notes/<hash>.json.draft`。删除文档不会删除原文件，清空本地数据会同时移除这些记录。

## “打开方式”和默认应用

设置窗口提供：

- **加入打开方式**：写入当前用户 `HKCU\Software\Classes`、`RegisteredApplications` 和 `App Paths`，让 Windows 的“打开方式 → 更多应用”和“默认应用”识别 LitheMD，无需管理员权限。
- **格式复选列表**：勾选要注册的扩展名；顶部“全选”勾选框可一键全选或全不选，所有格式都勾选时会自动勾选。
- **申请默认应用**：单选格式时调用系统 `SHOpenWithDialog`；多选时调用 Windows 的默认应用权限界面。Windows 8 以后不允许应用静默把自己设为默认，必须由用户在系统界面确认。
- **取消默认关联**：移除 LitheMD 的注册并打开 Windows 默认应用设置；最终切换由用户确认。
- **Windows 默认应用**：打开 `ms-settings:defaultapps` 页面手动调整。

也可以运行 `tools\install-association.ps1` 安装“用 LitheMD 打开”的右键菜单（只写 HKCU，可卸载）。

## 编译

仓库已经内置精简版 **w64devkit 2.11.0 / GCC 16.2.0**（`tools\w64devkit`），不需要安装 MinGW、.NET SDK、Visual Studio、CMake，也不需要联网。

`build.ps1` 是唯一的实际构建脚本。`build.bat` 只是资源管理器双击包装器：它会调用 `build.ps1`，结束后暂停窗口以便查看错误。

推荐：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

也可以直接双击 `build.bat`，适合不熟悉 PowerShell 的用户。

脚本优先使用 `tools\w64devkit\bin` 里的 `g++ / gcc / windres`；也可以传 `-Cxx` 指定外部编译器。输出：

```text
dist\lithemd.exe
```

脚本会编译 `src` 下的全部 `*.cpp`、`vendor\miniz.c`、`vendor\md4c\md4c.c` 和 `vendor\pugixml\pugixml.cpp`，用 `windres` 编译图标、manifest 和内嵌 PDFium。`vendor\pdfium\pdfium.dll`、`vendor\md4c`、`vendor\pugixml` 和 `tools\w64devkit` 必须保留在源码树中。

每次构建前，旧的 `dist` 会以时间戳重命名并归档到 `.old\dist-YYYYMMDD-HHmmss`；`.old/` 已加入 `.gitignore`，不会污染版本库。

## 目录结构

```text
lithemd/
├─ build.ps1 / build.bat      构建脚本 / 双击包装器
├─ app.manifest               DPI / 系统兼容性清单
├─ README.md / LICENSE        说明与许可证
├─ docs/                      需求、架构、格式、背景图、设计规范与版本记录
│  ├─ ARCHITECTURE.md         分层、模块边界、数据流与已知边界
│  ├─ FORMATS.md              各文档格式的解析/渲染实现说明
│  ├─ REQUIREMENTS.md         全局约束与任务执行规则
│  ├─ DEV-GLOSSARY.md         开发者术语表
│  ├─ UI-VIBE-CODING.md       UI 规范与组件配方
│  ├─ PLUGIN-API.md           扩展/插件接口设计
│  ├─ TUTORIAL-FORMAT.md      教程格式设计
│  ├─ OPEN-INTERFACE.md       开放接口设计
│  ├─ PROMPTING.md            规则注入与上下文说明
│  └─ versionrenew.txt        版本更新记录
├─ assets/lithemd.ico          程序图标
├─ tutorials/                  教程 JSON 示例（复制到 config 同目录使用）
├─ src/                       C++ 源码
│  ├─ main.cpp                入口
│  ├─ app.cpp                 主窗口、标签、命令分发、设置窗口、文件关联
│  ├─ view*.cpp / outline.cpp 文档视图、分页视图、选择、笔迹与大纲
│  ├─ overlay.cpp             全屏桌面笔迹叠加层
│  ├─ workspace_model/view   工作区模型、分层预加载与左侧树
│  ├─ workspace_scan.cpp      后台目录缓存与扫描器
│  ├─ archive_reader/window   ZIP 目录、解密、解压与浏览窗口
│  ├─ session_state.cpp       阅读会话保存与恢复
│  ├─ speech_reader.cpp       Windows SAPI 离线朗读
│  ├─ path_util / file_watch  路径解析、目录监听
│  ├─ dialogs.cpp             路径、密码、文件夹选择器
│  ├─ export.cpp              图片/PDF 导出
│  ├─ file_policy.cpp         不支持二进制类型特判
│  ├─ render.cpp              Direct2D / DirectWrite / WIC 渲染
│  ├─ markdown.cpp            md4c 驱动的 Markdown 解析与代码高亮
│  ├─ latex.cpp               LaTeX → DirectWrite 数学排版
│  ├─ office.cpp / legacy.cpp / ole.cpp  DOCX / XLSX / DOC / XLS
│  ├─ pdf.cpp                 PDFium 动态加载与分页文本层
│  ├─ zip.cpp / xml.cpp       OOXML 所需的 ZIP / pugixml XML
│  ├─ core/                   可移植核心：分页接口、文本搜索、编辑会话、编码、教程模型
│  ├─ platform/win32/         Win32 封装：原子保存、代码页转换、Windows Ink 拟合
│  ├─ ui/                     命令注册表、命令面板、设计 token、动效、控件/浮层/抽屉/教程
│  └─ common.cpp / json.cpp   编码、配置、JSON
├─ tools/w64devkit/           内置 GCC 16.2.0（仅构建时使用）
├─ vendor/
│  ├─ miniz.c / miniz.h       ZIP/DEFLATE（公共领域）
│  ├─ md4c/                   Markdown/GFM 解析（MIT）
│  ├─ pugixml/                OOXML XML 解析（MIT）
│  └─ pdfium/                 PDFium DLL、头文件、许可证
└─ dist/lithemd.exe            编译产物（不纳入版本库）
```

## 说明与边界

- 不修改被打开的文件，默认不接管系统文件关联。
- 设置中的“清空本地数据”会删除配置、最近记录和本地缓存，不删除用户打开的文件。
- 远程图片不会自动下载，只显示本地相对路径、`data:` 图片或 Notebook 附件。
- 超大 Markdown / Notebook / 对话记录会自动进入源码模式，避免界面卡顿。
- `.doc` / `.xls` 是兼容读取模式，不保证与 Word / Excel 的排版一致。
- PDF 受密码保护时会提示；当前版本不支持输入密码。
- 2.7.0.0：Edge 风格界面重构与四套主题、命令注册表/命令面板/快捷键搜索、通用分页阅读与文本查找、离线朗读、异文档分屏、阅读会话恢复、批注草稿保护、全屏桌面笔迹、Windows Ink 笔迹平滑以及稳定性/健壮性加固；完整记录见 [docs/versionrenew.txt](docs/versionrenew.txt)。

## 第三方组件

- [PDFium](https://pdfium.googlesource.com/pdfium/)：BSD 3-Clause，用于 PDF 渲染与文本层提取。
- [miniz](https://github.com/richgel999/miniz)：MIT / public domain，用于 OOXML ZIP。
- [md4c](https://github.com/mity/md4c)：MIT，用于 Markdown/GFM 解析。
- [pugixml](https://github.com/zeux/pugixml)：MIT，用于 DOCX / XLSX 的 XML 解析。

## 贡献者

- Bright_lantern（GitHub [@whylantern](https://github.com/whylantern)）
- Shenyun-Z（GitHub [@Shenyun-Z](https://github.com/Shenyun-Z)）

## 许可证

LitheMD 的原始源代码采用 **MIT License**，见 [LICENSE](LICENSE)。

第三方组件和内置编译器仍遵循各自的许可证，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。MIT 许可证不改变这些第三方条款。
