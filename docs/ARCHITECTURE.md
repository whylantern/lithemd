# LitheMD 架构与新增模块说明

> 对应 LitheMD 2.7.0.0。全局约束见 `docs/REQUIREMENTS.md`。
> 本文件只描述代码边界、数据流和扩展方式，不重复产品文案；格式细节见 `docs/FORMATS.md`。

## 1. 分层与目录

当前仍保持单个 `lithemd.exe` 和单 exe 离线约束，按 UI、Core/数据、Platform 三层组织：

```text
UI 层
  app.cpp                     主窗口、标签、分屏、命令分发、设置窗口、文件关联
  view.cpp / view_ink.cpp     文档布局、绘制、批注；view_paged.cpp 分页视图；view_selection.cpp 统一选区
  outline.cpp                 文档大纲
  overlay.cpp                 全屏桌面笔迹叠加层与工具栏
  workspace_view.cpp          工作区树绘制与交互
  archive_window.cpp          ZIP 浏览、预览、解压窗口
  dialogs.cpp / colorpicker.cpp 路径、密码、文件夹选择、调色盘
  export.cpp                  图片/PDF 导出窗口
  speech_reader.cpp           Windows SAPI 离线朗读封装
  ui/ui_tokens.h              设计 token 与四套主题调色板（蓝白/深色/暖纸/护眼）
  ui/ui_anim.*                动效调度、减少动效
  ui/ui_components.*          按钮、指示器、Modal / Popconfirm、Toast 等基础组件
  ui/ui_overlay.*             遮罩/DPI/局部消息循环公共层
  ui/flyout.*                 Flyout、安全三角、键盘导航
  ui/drawer.*                 右侧抽屉（教程列表等）
  ui/editor_pane.*            源码编辑 + 预览 + 分隔条
  ui/markdown_preview.*       文本 -> 只读 Document
  ui/tutorial_overlay.*       教程卡片 + 四块遮罩
  ui/tutorial_catalog.*       内置/外部教程目录
  ui/commands.*               稳定命令注册表、默认快捷键、目标与可用条件
  ui/command_palette.*        全局命令面板
  ui/ui_ids.*                 稳定 UI 目标矩形

Core / 数据与解析层
  core/paged_document.h       通用分页接口（页数、尺寸、文本层、渲染）
  core/text_search.*          分页文本层全文查找
  core/text_types.h           TextEncoding / DocLanguage
  core/edit_session.*         编辑状态、脏标记、编码/BOM/换行保持
  core/text_codec.*           UTF 编解码、BOM、换行；传统代码页通过回调
  core/tutorial_model.*       教程 JSON 模型
  document.* / docmodel.h     文档模型与格式加载入口
  markdown.* / latex.*        md4c 驱动 Markdown；轻量 LaTeX 排版
  office.* / legacy.* / ole.* DOCX / XLSX / DOC / XLS
  pdf.*                       PDFium 动态加载、分页渲染与文本层
  archive_reader.*            ZIP 目录、解密、解压
  workspace_model.* / workspace_scan.* 工作区模型、懒加载目录树、后台扫描器
  path_util.* / file_policy.* 用户路径解析、不支持二进制类型特判
  file_watch.*                目录变化监听
  reading_positions.*         阅读位置持久化
  session_state.*             标签页/分屏/视图预设会话持久化
  i18n.*                      中英文文案映射
  common.* / json.*           历史汇总头、配置/编码、JSON 解析

Platform 层
  platform/win32/file_atomic.*   原子保存（唯一临时文件、刷盘、覆盖开关）
  platform/win32/legacy_codec.*  传统代码页转换
  platform/win32/ink_fit.*       Windows Ink 原生贝塞尔笔迹拟合
  Direct2D/DirectWrite、WIC、BCrypt、Win32 文件系统
  vendor/miniz.c / md4c / pugixml  仅有源码静态链接，不新增运行时 DLL
```

规则：

- `src/core/` 是可移植边界：不得包含 `windows.h`、`d2d1.h`、`dwrite.h`，不得出现 `HWND`、`ID2D1*`、`CreateFileW` 等；由 `tools/check-core-boundaries.ps1` 检查。
- `common.*` 是历史汇总头/实现，新增代码不得继续堆入；通用逻辑优先新增文件或放 `src/core/`。
- UI 不重复解析 ZIP、密码或路径；统一调用数据层。新增命令/菜单项从命令注册表生成，不在多个入口复制快捷键和可用条件。
- 所有模块静态链接，不新增运行时 DLL。

## 2. 关键模块

### 2.1 PathResolver（`path_util.*`）

- 处理引号、`file://`、`%ENV%`、`~`、相对路径和尾部斜杠。
- 相对路径以当前文档所在目录或工作区根目录为基准。
- 只做路径规范化，不访问网络、不执行命令。

### 2.2 WorkspaceModel / Scanner（`workspace_model.*`、`workspace_scan.*`）

- 根目录直接子项同步显示；后台从根目录向下预加载 3 层。
- 用户展开文件夹时，加载该文件夹向下 3 层未加载目录。
- 单目录完整枚举，不使用 4000 项静默截断；重解析点不递归，防止目录环。
- 后台只写 `DirectoryCache`，UI 线程负责构建 `WorkspaceNode`，避免跨线程修改树。
- 缓存预算 200,000 条目；超过后暂停深层预加载，当前目录不受影响。
- 刷新只重新加载根目录，不恢复所有深层展开；不监听文件系统，刷新由 UI 显式触发。
- 返回扁平的 `WorkspaceRow` 列表，UI 只负责绘制。

### 2.3 背景、主页与自动滚动

- **背景图片**：设置保存 `backgroundImage`、`backgroundOpacity`、`backgroundFit`、`backgroundAnchor`；整图导入，支持 WIC 可解码格式；铺满裁剪支持 3×3 锚点；透明度 5%–60%，默认 15%；单图限制 64 MB / 6,000 万像素；绘制在正文之前，导出默认不包含背景。
- **主页**：`WelcomeMetrics` 统一计算欢迎区、最近打开、最近工作区和滚动范围；宽屏并排、窄屏纵向；卡片内滚动只影响该卡片，主页滚动不影响卡片；版本、MIT 许可和版权信息统一显示在设置底部。
- **中键自动滚动**：中键进入并释放后保持，左键/再次中键/`Esc`/滚轮/失焦退出；15 DIP 死区，速度随视口高度自适应；滚动范围在布局变化时缓存，动画帧只更新滚动条位置。

### 2.4 ArchiveReader（`archive_reader.*`）

- 解析 ZIP/ZIP64 中央目录，支持 Stored、Deflate、ZipCrypto 与 WinZip AES-128/256。
- 单条读取、全部解压、路径安全校验；所有条目（含文件夹）在解压前校验名称和目标路径，Deflate 使用带输出上限的流式回调。
- 安全边界：单条目解压后 512 MB、总解压 4 GB、条目数 100000、压缩比 20000（大于 16 MB 时检查）；拒绝绝对路径、盘符、UNC、`..`、ADS、设备名、控制字符；默认拒绝覆盖，UI 明确询问后才覆盖；解压目标使用原子写，失败不覆盖已有文件。
- 密码只保存在 `ArchiveWindow` 内存字段，不写入配置、最近记录或日志。

### 2.5 FileWatcher（`file_watch.*`）

- 使用 `ReadDirectoryChangesW` 监听当前文档所在目录，变化合并 180 ms 后通知主窗口；只监听一个目录，不递归、不建立索引。
- 每次启动监听前先停止旧线程并重建上下文；停止事件复制独立句柄给工作线程，析构/超时路径不会使用已关闭句柄。
- 自动重载时无未保存修改则重载，有未保存笔记则先标记外部变化等待用户确认；自动重载失败（文件暂时被占用、删除或不可读）时保留当前文档内容和批注并显示 Toast，不把健康视图替换成错误页；手动刷新失败仍显示错误页。

### 2.6 阅读位置、会话与持久化安全

- `reading_positions.*`：按文档绝对路径保存 0–1 滚动比例，`reading-positions.json` 最多保留 500 条，按更新时间淘汰；文件读取上限 4 MB；滚动到顶部/无可滚动内容时删除记录。
- `session_state.*`：保存标签页路径、活动标签、分屏视图、各视图滚动位置与分页预设到 `session.json`；启动时按设置 `restoreSession` 恢复，失效文件自动跳过；读取上限 4 MB，数值做有限值与范围校验。
- 原子写：`SaveFileAtomic(path, bytes, error, overwrite)` 使用同目录唯一临时文件 `path.lmd<pid>-<seq>`（`CREATE_NEW` 重试），写完 `FlushFileBuffers`；默认 `ReplaceFileW`，目标不存在时回退 `MoveFileEx`；`overwrite=false` 使用不带覆盖标志的 `MoveFileEx`；失败只删除自己创建的临时文件。`WriteTextFile` 与 `WriteFileBytesAtomic` 统一走该路径。
- 配置：`Settings::ResolveConfigPath` 在便携 `config.json` 与 `%LOCALAPPDATA%\lithemd\config.json` 同时存在时，若本地副本更新时间更晚则使用本地副本；`Settings::Load` 将超过 16 MB 或 JSON 解析失败的文件备份为 `config.json.corrupt[.N]` 后恢复默认并设置启动提示；数值、列表数量、快捷键条目与字符串长度均有限制。
- JSON 解析：拒绝非法小数/指数、非有限值和过长节点数；限制嵌套深度。

### 2.7 通用分页、查找与视图预设（`view_paged.cpp`、`core/*`）

- 通用 `PagedDocument` 接口只暴露页数、页尺寸、文本层提取和指定宽度渲染；PDF 等格式实现该接口，UI 不写格式特例。
- `TextSearchIndex` 对已有文本层字形做大小写折叠、忽略空白匹配，支持跨行、跨列、跨页，返回命中页与字形范围；无文本层页面返回空结果，不引入 OCR。
- `ComputePagedGeometry` 统一绘制、滚动条、选区/批注、查找定位的页面几何；支持适合宽度、适合高度、整页、双页与适高/整页翻页。
- 分页批注按页独立保存并随页面缩放映射；页边界与页脚缓存避免上一页残影。

### 2.8 文本选择、批注与全屏笔迹

- `view_selection.cpp` 为富文本、分页文档、源码、JSON、CSV/Excel 提供统一选区模型；`Ctrl+A`、拖动选择、`Ctrl+C` 与复制条共享同一范围。
- `view_ink.cpp` 管理文档批注、按文档保存的笔记 JSON、草稿 `.draft`、高亮对象、评论、组合/选择/移动/缩放/旋转/复制/粘贴与撤销重做；保存与草稿写入均使用原子写。
- `platform/win32/ink_fit.cpp` 惰性调用 Windows Ink 原生贝塞尔拟合平滑自由笔迹，不修改原始采样点。
- `overlay.cpp` 提供覆盖虚拟桌面的透明全屏批注层；工具按钮鼠标穿透，批注窗口与主窗口解耦，支持工具栏拖动、边缘收缩、右键大小预置条与主题同步。

### 2.9 命令注册表、命令面板与 UI 组件

- `ui/commands.*` 集中定义稳定命令 ID、标题、目标视图/Tab、可用条件、默认快捷键与可编辑快捷键子集；启动时自检重复 ID/key、空标题、非法或重复默认快捷键。
- 工具栏、打开/分屏菜单、标签页右键菜单、快捷键设置窗口、命令面板从注册表生成标题、快捷键与禁用原因；`Ctrl+Shift+P` 打开命令面板，支持中文标题、英文 key、快捷键搜索、键盘/鼠标导航，以及最大 160 字符的剪贴板粘贴。
- `Settings` 快捷键支持 `Ctrl+F` 搜索、冲突检测、单项和全部恢复默认；设置搜索与快捷键搜索粘贴限制 80 字符并去掉换行。
- `ui/ui_tokens.h` 定义四套主题与设计 token；`ui/flyout.*`、`ui/drawer.*`、`ui/ui_components.*` 提供自绘 Flyout 安全三角、Drawer、Modal/Popconfirm、Toast；教程使用 `ui/tutorial_overlay.*` 与 `ui/tutorial_catalog.*`。

### 2.10 离线朗读与导出

- `speech_reader.cpp` 只调用 Windows 自带 SAPI `ISpVoice`：朗读当前选区或当前文档，支持暂停/继续/停止，朗读结束自动复位；不引入在线服务或额外 DLL。
- `export.cpp` 支持图片/PDF 导出（含分页）；输出走原子写，失败显示“无法写入文件”，不静默覆盖用户已有文件。

## 3. 数据流

### 打开普通文件

```text
命令/拖放/最近记录
  -> MainWindow::OpenFile
  -> LoadDocument（数据层）
  -> DocView::SetDocument
  -> 记录最近文件 + 启动 FileWatcher
```

### 编辑 / 预览 / 保存

```text
Ctrl+E / 工具栏“编辑”
  -> DocView::BeginEdit
  -> core::EditSession::Start
  -> ui::EditorPane（原生 EDIT + 预览 DocView）

EDIT EN_CHANGE
  -> EditSession::SetText（脏标记）
  -> 220ms 防抖
  -> ui::BuildMarkdownPreview
  -> 预览 DocView::SetDocument(preserveScroll)

Ctrl+S / 保存按钮
  -> EditSession::Encode（原编码/BOM/换行）
  -> platform::SaveFileAtomic
  -> DocView 更新 Document + 重建 Markdown 块
  -> MainWindow 更新 fileTime / 标题 / 状态栏
```

### 分页查找与批注

```text
打开分页文档 -> PagedDocument 实现
  -> 提取已有文本层 -> core::TextSearchIndex
  -> Ctrl+F 查询 -> 命中列表（页 + 字形范围）
  -> ComputePagedGeometry 定位并绘制高亮
  -> 分页笔迹按页索引写入文档笔记 JSON
```

### 分屏与会话

```text
分屏菜单 / Ctrl+\
  -> 主视图与右侧视图共享命令/焦点模型，但保留各自文档、位置、预设和批注
  -> 切换主标签不覆盖固定右侧文档
退出/定时保存 -> session_state.json
启动 -> 按 restoreSession 恢复标签/分屏/位置/预设，失效项跳过
```

### 设置

```text
SettingsWindow（左侧 Rail + 右侧长页）
  -> 分区导航滚动到固定锚点/搜索过滤
  -> 控件写 Settings；config.json 通过原子写落盘
```

### 打开 ZIP

```text
OpenFile(.zip)
  -> MainWindow::OpenArchive
  -> ArchiveWindow::Create
  -> ArchiveReader::Open（只读目录，不展开数据）
  -> 预览：密码 -> Read -> 临时文件 -> 主窗口标签
  -> 解压：后台线程 -> ExtractAll -> 进度消息 -> 原子写入目标
```

预览临时目录：

```text
%LOCALAPPDATA%\lithemd\preview\<archive-hash>\<index>-<safe-name>
```

启动时清空整个 `preview` 目录。相同归档条目重复预览会复用同一临时路径，避免重复标签。

### 工作区

```text
OpenWorkspace
  -> WorkspaceModel::SetRoot（只枚举第一层）
  -> WorkspaceView 绘制
  -> 点击目录：Toggle -> LoadChildren
  -> 点击文件：OpenFile
```

## 4. 变更约束

1. 新增解析、解压、目录枚举、路径处理：必须放数据层/`src/core/`；禁止在 `src/core/` 引入 Win32。
2. 新增窗口或 Canvas 绘制：放独立 UI 文件，通过回调通知主窗口；所有自绘窗口复用 Canvas/render target。
3. 阻塞操作：解压、PDF 渲染/文本提取、Office/大文件解析不得卡住 UI 线程，并设置大小/数量上限。
4. 所有新增用户文案：中文 + 英文映射；Canvas 文本通过 `TranslateUi`。
5. 涉及文件系统时使用临时目录测试，不污染真实最近记录和笔记；用户文件不静默覆盖。
6. 版本发布后按 `REQUIREMENTS.md` 清空旧任务表。

## 5. 已知边界与后续

- 分屏支持异文档对照，Diff 尚未实现。
- 密码 ZIP 已支持 ZipCrypto 与 AES；不支持分卷 ZIP 和超大 ZIP64 文件。
- 工作区不递归监听，不提供文件操作（重命名/删除）。
- PDF 支持已有文本层查找与渲染，不做 OCR；受密码保护的 PDF 暂不支持输入密码。
- 不引入 Mermaid/图表、WYSIWYG、多光标、协作、云同步、插件运行时或 WebView。
