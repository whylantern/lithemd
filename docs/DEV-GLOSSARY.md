# LitheMD 开发者术语表（DEV GLOSSARY）

> 目的：让开发者、评审者和 AI 代理用同一套词描述界面与架构，避免“弹窗/提示/浮层”混用。
> 使用方式：任务描述、提交说明、评审意见、UI 文档中优先使用本表的标准名。
> 原则：英文术语保留原文，中文名用于交流；一个概念只对应一个标准名。

---

## 1. 窗口与导航

| 英文名 | 中文名 | 定义 | 本项目用法 | 易混项 |
|---|---|---|---|---|
| Title Bar | 标题栏 | 窗口最顶部，显示标题、窗口控制 | 主窗口为自绘标题栏；设置/调色盘使用 DWM 深色标题 | App Bar |
| App Bar | 应用栏 | 标题栏下方的全局操作区 | 主窗口 58 DIP 头部：打开、刷新、标题、右侧操作 | Toolbar |
| Tab Strip | 标签栏 | 文档标签的水平列表 | 主页 + 已打开文档；支持滚动、关闭、滑动指示器 | Segmented Control |
| Tab | 标签 | 一个打开的文档视图 | 每个 Tab 拥有独立 `DocView` | Page |
| Rail | 图标栏 | 折叠后只剩图标的窄侧栏 | 设置侧栏折叠态 56 DIP；工作区折叠态 48 DIP | Sidebar |
| Sidebar | 侧栏 | 可展开的侧边面板，含文字/树/列表 | 工作区树、设置分区导航 | Drawer |
| Outline | 大纲 | 当前文档的标题层级导航 | 右侧大纲面板 | TOC |
| Breadcrumb | 面包屑 | 展示当前位置路径 | 后续用于工作区/设置深层分区 | Path bar |
| Status Bar | 状态栏 | 窗口底部状态信息 | 编码、行号、缩放、未保存 | Toolbar |
| Command Palette | 命令面板 | 键盘唤出的全局命令搜索 | 已实现：`Ctrl+Shift+P` | Menu |
| Floating Nav | 悬浮导航 | 浮在内容上的紧凑工具条 | 编辑模式切换/保存；全屏画笔工具栏 | Toolbar |
| Safe Triangle | 安全三角 | 触发器与浮层之间的三角命中区，斜向移动不误关 | Open 菜单、悬浮导航 | Hover intent |

### 区分

- **Rail vs Sidebar**：Rail 是折叠态，只显示图标；Sidebar 是展开态，显示文字和内容。
- **Tab Strip vs Segmented Control**：Tab Strip 管理多个文档；Segmented Control 在一组互斥选项间切换（编辑/分屏/预览）。
- **Outline vs Sidebar**：Outline 是文档结构；Sidebar 是容器，可以承载 Outline。

---

## 2. 反馈与浮层

| 英文名 | 中文名 | 定义 | 本项目用法 | 易混项 |
|---|---|---|---|---|
| Tooltip | 文字提示 | 悬停后出现的一行/两行解释 | 标签完整路径、图标按钮说明 | Popover |
| Popover | 气泡浮层 | 锚定元素的富内容浮层，可含按钮/表单 | 颜色选择、粗细预置 | Tooltip, Flyout |
| Flyout | 飞出菜单 | 从触发器展开的菜单/面板 | “打开 ▾”、主题菜单 | Popover, Context Menu |
| Toast | 轻提示 | 非阻塞、自动消失的结果提示 | 保存成功、复制成功、导出完成 | Alert, Snackbar |
| Snackbar | 底部提示条 | 带一个动作的底部短提示 | 本项目统一用 Toast，不单列 Snackbar | Toast |
| Alert | 警告提示 | 页面内持久的语义提示块 | 设置页错误、文件只读说明 | Toast, Banner |
| Banner | 横幅 | 页面顶部的全局通知 | 后续更新提示预留 | Alert |
| Modal | 模态弹窗 | 阻断当前任务，必须处理的对话框 | 未保存确认、覆盖确认 | Dialog, Popconfirm |
| Dialog | 对话框 | 通用窗口式对话 | 与 Modal 同义时优先说 Modal | Modal |
| Popconfirm | 气泡确认框 | 锚定在操作旁的轻量二次确认 | 删除颜色、清空记录 | Modal |
| Drawer | 抽屉 | 从侧边滑出的临时面板 | 已实现：教程列表 | Sidebar, Sheet |
| Sheet | 底部面板 | 从底部滑出的面板 | 本项目暂不使用 | Drawer |
| Context Menu | 右键菜单 | 右键位置弹出的命令列表 | 画笔右键、标签右键 | Flyout |
| Empty State | 空状态 | 无数据时的说明与主操作 | 最近记录为空、搜索无结果 | Placeholder |
| Skeleton | 骨架屏 | 加载中的占位形状 | 后续：大文档预览预留 | Spinner |
| Progress | 进度 | 确定性进度条 | 导出、ZIP 解压 | Spinner |
| Spinner | 加载指示 | 不确定进度的旋转指示 | 短时加载 | Progress |
| Badge | 徽标 | 数量/状态的小标记 | 标签未保存点、更新提示 | Chip |
| KBD | 键帽 | 展示快捷键的样式 | 快捷键设置、命令面板 | Button |

### 重点区分

**Tooltip vs Popover vs Flyout**

- Tooltip：只解释，不交互，不抢焦点。
- Popover：可交互的富内容，锚定元素。
- Flyout：以菜单项为主，支持方向键导航和安全三角。

**Toast vs Alert vs Banner**

- Toast：短暂、非阻塞、结果反馈，自动消失。
- Alert：页面内持久、需要阅读，通常不自动消失。
- Banner：全局、跨页面，位于页面顶部。

**Modal vs Popconfirm**

- Modal：影响整个窗口/任务，必须立即处理。
- Popconfirm：只确认一个局部操作，锚定在按钮旁，点击外部可取消。

**Drawer vs Sidebar**

- Drawer：临时覆盖内容，有遮罩或滑入，完成任务后关闭。
- Sidebar：常驻布局的一部分，改变内容区宽度。

---

## 3. 输入与选择

| 英文名 | 中文名 | 定义 | 本项目用法 |
|---|---|---|---|
| Button | 按钮 | 触发命令 | 主操作/次操作 |
| Icon Button | 图标按钮 | 只有图标的按钮 | 工具栏、标签关闭 |
| Split Button | 分裂按钮 | 主操作 + 下拉菜单 | “打开 ▾” |
| Checkbox | 复选框 | 多选 | 扩展名关联 |
| Radio | 单选框 | 单选 | 编码/语言 |
| Switch | 开关 | 立即生效的二元设置 | 双指平移、深色模式 |
| Segmented Control | 分段控件 | 少量互斥选项 | 编辑/分屏/预览 |
| Slider | 滑块 | 连续数值 | 透明度、画笔粗细 |
| Stepper | 步进器 | 加减数值 | 字号、滚轮速度 |
| Combobox | 组合框 | 可输入 + 下拉 | 路径/编码搜索（后续） |
| Select | 下拉选择 | 固定选项 | 语言、填充方式 |
| Search Field | 搜索框 | 过滤列表 | 设置搜索、命令面板 |
| Tag Input | 标签输入 | 多值输入 | 后续：插件标签预留 |
| Inline Edit | 行内编辑 | 原地编辑文本 | 标签重命名（后续） |

### 区分

- **Checkbox vs Switch**：Checkbox 用于表单提交；Switch 用于立即生效的设置。
- **Segmented vs Tabs**：Segmented 是同一任务的模式切换；Tabs 是不同内容面板。
- **Slider vs Stepper**：Slider 适合快速粗略调整；Stepper 适合精确小步进。

---

## 4. 内容与容器

| 英文名 | 中文名 | 定义 | 本项目用法 |
|---|---|---|---|
| Card | 卡片 | 分组内容容器 | 设置分组、主页最近记录 |
| Accordion | 手风琴 | 可展开/收起的分组 | 设置页二级分组 |
| Collapse | 折叠 | 通用展开收起行为 | Accordion 的底层行为 |
| Details | 详情展开 | 原生 disclosure | 不单独作为组件名 |
| Tabs | 标签页 | 多面板切换 | 设置分区、侧栏文件/大纲 |
| Table | 表格 | 行列数据 | CSV/XLSX 预览 |
| Tree | 树 | 层级数据 | 工作区目录 |
| List | 列表 | 线性条目 | 最近记录、快捷键 |
| Divider | 分隔线 | 内容分隔 | 设置分组之间 |
| Chip | 标签片 | 简短属性/筛选 | 文档类型、编码 |
| Toolbar | 工具栏 | 一组操作按钮 | 主窗口、画笔、全屏 |
| Panel | 面板 | 通用容器 | 侧栏、预览 |

### 区分

- **Accordion vs Collapse**：Accordion 是组件/模式；Collapse 是行为。不要把所有折叠都叫 Accordion。
- **Tabs vs Segmented**：见上。

---

## 5. 文档与编辑器

| 英文名 | 中文名 | 定义 | 本项目用法 |
|---|---|---|---|
| Source Mode | 源码模式 | 只显示原始文本 | 现有只读源码视图 |
| Edit Mode | 编辑模式 | 可修改文本 | 已实现（原生 EDIT + 实时预览） |
| Split Mode | 分屏模式 | 左编辑 + 右预览 | 已实现；主窗口另支持异文档分屏 |
| Preview | 预览 | 渲染后的只读视图 | 复用 DocView |
| WYSIWYG | 所见即所得 | 编辑时即渲染样式 | 不做 |
| Dirty State | 脏状态 | 有未保存修改 | 标题 `*`、状态栏 |
| Undo Stack | 撤销栈 | 可撤销操作序列 | EDIT 自带；画笔独立 |
| IME | 输入法 | 中文/日文等组合输入 | 不拦截 `WM_IME_*` |
| Soft Wrap | 自动换行 | 按窗口宽度折行 | EDIT 需显式关闭水平滚动或软换行 |
| Gutter | 行号槽 | 编辑器左侧行号区 | 不做 |
| Line Numbers | 行号 | 显示行号 | 状态栏显示当前行 |
| Minimap | 缩略图 | 代码缩略导航 | 不做 |
| Outline | 大纲 | 文档标题树 | 现有 |
| Syntax Highlighting | 语法高亮 | 代码着色 | 现有只读渲染 |
| Live Preview | 实时预览 | 输入后自动刷新 | 防抖 220ms |
| Autosave | 自动保存 | 自动写盘 | 不做，只显式保存 |
| Atomic Save | 原子保存 | 唯一临时文件 + 刷盘 + 替换 | 所有保存/草稿/配置统一原子写 |
| Encoding | 编码 | 字节到字符的映射 | UTF/GBK 等 |
| BOM | 字节顺序标记 | UTF 文件头标记 | 保存时保持 |
| EOL | 换行符 | CRLF/LF/CR | 保存时保持 |

### 区分

- **Source Mode vs Edit Mode**：Source 是只读查看；Edit 可修改。
- **Preview vs WYSIWYG**：Preview 是独立只读渲染；WYSIWYG 是编辑区本身渲染。
- **Dirty vs Unsaved Notes**：文档脏状态与画笔笔记未保存是两套状态，关闭时合并确认。

---

## 6. 架构

| 英文名 | 中文名 | 定义 | 本项目用法 |
|---|---|---|---|
| Layer | 层 | UI / Core / Platform | 见 ARCHITECTURE.md |
| Module | 模块 | 职责单一的代码单元 | `edit_session`、`text_codec` |
| Boundary | 边界 | 层之间允许的依赖规则 | Core 不得含 Win32 |
| Adapter | 适配器 | 把平台能力注入 Core | 传统代码页回调 |
| Registry | 注册表 | 按 ID 注册命令/分区/教程 | `src/ui/commands.*` 命令注册表 |
| Command | 命令 | 可被快捷键/菜单/API 调用的动作 | `CMD_*` |
| Capability | 能力 | 功能开关/权限声明 | 插件可用 API 白名单（规划） |
| Manifest | 清单 | 扩展包的元数据 | `manifest.json` |
| ABI | 二进制接口 | DLL 导出契约 | 尚未涉及，原生 DLL 阶段再讨论 |
| IPC | 进程间通信 | 命名管道/消息 | 设计稿，尚未实现 |
| Sandbox | 沙箱 | 限制脚本/插件权限 | 后续 Lua 阶段才需要 |
| Feature Flag | 功能开关 | 未完成功能的隐藏开关 | 预留，当前未使用 |
| Migration | 迁移 | 配置/格式升级 | 兼容读取旧配置，损坏配置备份后重建 |
| Portability | 可移植性 | Core 不依赖平台 | 边界脚本检查 |

### 区分

- **Module vs Component**：Module 是代码职责；Component 是 UI 元素。
- **Command vs Action**：Command 是稳定 ID + 可绑定；Action 是教程/自动化里的具体步骤。

---

## 7. 动效与无障碍

| 英文名 | 中文名 | 定义 | 本项目用法 |
|---|---|---|---|
| Duration | 时长 | 动画持续时间 | 90/120/180/220/260ms |
| Easing | 缓动 | 速度曲线 | standard/enter/exit |
| Stagger | 交错 | 多元素依次出现 | 列表入场（少用） |
| Reduced Motion | 减少动效 | 系统/用户偏好 | 动画退化为即时 |
| Hover Intent | 悬停意图 | 延迟判断是否真的想打开 | 浮层 120ms |
| Focus Ring | 焦点环 | 键盘焦点可视化 | 2px accent |
| Focus Trap | 焦点陷阱 | Modal 内循环焦点 | Modal 必须 |
| Roving Tabindex | 游走焦点 | 一组控件只一个 Tab 停点 | TabStrip/Rail |
| Contrast | 对比度 | 文本/背景可读性 | 深色模式重点检查 |

---

## 8. 本项目命名冻结表

以下名字一旦用于代码/文档，不再随意替换：

| 标准名 | 不使用 |
|---|---|
| Toast | 轻提示、通知条、snackbar |
| Alert | 警告框、提示块 |
| Modal | 弹窗、对话框（泛指时不用） |
| Popconfirm | 确认气泡、二次确认框 |
| Drawer | 侧滑面板、抽屉层 |
| Flyout | 下拉层、浮出菜单 |
| CommandPalette | 命令面板、快捷面板 |
| Rail | 图标侧栏、窄侧栏 |
| TabStrip | 标签条、页签栏 |
| SettingsSection | 设置分区、设置板块 |
| SettingsGroup | 设置分组、设置卡片 |
| SafeTriangle | 三角区、悬停三角 |

---

## 9. 反例

- 不要把 `MessageBoxW` 的所有调用都叫“弹窗”；按语义分为 Modal / Popconfirm / Alert。
- 不要把 Toast 当错误日志；错误需要阅读时用 Alert 或 Modal。
- 不要把 Sidebar 和 Drawer 混用；前者改变布局，后者覆盖内容。
- 不要把 Accordion 当成所有折叠行为的名字；底层行为是 Collapse。
- 不要用“优化一下”“顺滑一点”作为验收；必须落到 token、时长、状态和截图。
