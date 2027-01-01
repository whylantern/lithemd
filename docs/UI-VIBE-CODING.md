# LitheMD UI Vibe Coding 规范

> 面向开发者的界面设计与实现约定。目标不是“做成网页”，而是用原生 Direct2D 做出安静、顺滑、有层次的现代桌面界面。
> 配套术语见 `docs/DEV-GLOSSARY.md`；全局约束见 `docs/REQUIREMENTS.md`。

---

## 1. 气质

LitheMD 的界面应当：

- **安静**：大面积留白，低对比边框，强调色只出现在当前项和主操作。
- **原生**：跟随 Windows 字体、DPI、深色模式、减少动效；不模拟 Web 组件。
- **精确**：所有间距、圆角、字号来自 token；不靠目测。
- **轻**：动效短、少、有因果；不做装饰性循环动画。
- **可读**：正文优先，chrome 退后；设置页不是控制面板堆叠。

明确禁止：

- 玻璃拟态大面积叠加、彩色渐变背景、发光边框。
- 每个卡片都加阴影；阴影只用于真正浮起的层。
- 随机圆角（6/7/8/9 混用）、随机字号（11/12/13 混用）。
- 用纯黑 `#000` / 纯白 `#FFF` 作为深浅色主题底色。
- 用动画掩盖布局抖动；先修布局，再加动效。

---

## 2. Design Tokens

所有 token 定义在 `src/ui/ui_tokens.h`，组件不得写死数值。

### 2.1 间距

| Token | 值 (DIP) | 用途 |
|---|---|---|
| `Space2` | 2 | 图标与文字微调 |
| `Space4` | 4 | 紧凑控件内部 |
| `Space6` | 6 | 图标按钮内边距 |
| `Space8` | 8 | 常规控件间距 |
| `Space12` | 12 | 卡片内边距 |
| `Space16` | 16 | 分组间距 |
| `Space20` | 20 | 页面区块 |
| `Space24` | 24 | 页面左右边距 |
| `Space32` | 32 | 大区块 |
| `Space40` | 40 | 欢迎页/空状态 |

### 2.2 圆角

| Token | 值 | 用途 |
|---|---|---|
| `RadiusChip` | 4 | 标签、键帽 |
| `RadiusButton` | 6 | 按钮、输入框 |
| `RadiusCard` | 8 | 卡片、设置分组 |
| `RadiusPanel` | 10 | 侧栏、浮层 |
| `RadiusModal` | 14 | Modal、Drawer |
| `RadiusFull` | 999 | 胶囊、圆点 |

### 2.3 字号与字重

| Token | 字号 | 字重 | 用途 |
|---|---|---|---|
| `FontCaption` | 10.5 | 400 | 辅助说明、状态 |
| `FontMeta` | 11.5 | 400 | 次要信息 |
| `FontBodySm` | 12.5 | 400 | 控件文字 |
| `FontBody` | 14 | 400 | 正文/设置项 |
| `FontTitle` | 15 | 600 | 卡片标题 |
| `FontPage` | 23 | 600 | 页面标题 |

字体：

- UI：`Segoe UI Variable` → `Segoe UI` → `Microsoft YaHei UI`
- 等宽：`Cascadia Code` → `Consolas`
- 图标：`Segoe MDL2 Assets`（现有）

### 2.4 控件高度

| Token | 值 | 用途 |
|---|---|---|
| `ControlCompact` | 28 | 小按钮、标签操作 |
| `ControlStandard` | 32 | 常规按钮/输入 |
| `ControlComfortable` | 36 | 设置页主按钮 |
| `ControlHeader` | 40 | 顶栏按钮 |

### 2.5 颜色角色

在现有 `Palette` 上扩展，四套主题都必须提供：

```text
bg              页面底色
surface         卡片/面板
surfaceAlt      次级面板/输入框
surfaceRaised   浮层/Modal
fg              主文字
fgSubtle        次级文字
muted           弱化文字/占位
border          常规边框
borderStrong    强调边框/分隔
accent          主强调
accentHover     悬停
accentPressed   按下
accentSoft      选中背景
hover           悬停背景
pressed         按下背景
focusRing       焦点环
danger          危险
warning         警告
success         成功
info            信息
selection       文本选择
overlayScrim    遮罩（rgba 0,0,0,.32）
```

规则：

- 强调色面积不超过当前视图的 10%。
- 危险色只用于破坏性操作和错误，不用于普通强调。
- 深色模式边框用低透明度白，不用纯灰。
- 所有颜色通过 `Palette` 获取，禁止 `HexColor(L"#...")` 散落在组件里。

### 2.6 动效

| Token | 时长 | 用途 |
|---|---|---|
| `MotionPress` | 90ms | 按下反馈 |
| `MotionHover` | 120ms | 悬停/淡入 |
| `MotionIndicator` | 180ms | 滑动指示器 |
| `MotionPanel` | 220ms | 抽屉/浮层 |
| `MotionView` | 260ms | 页面切换 |

缓动：

- `EaseStandard`：`cubic-bezier(0.2, 0, 0, 1)`
- `EaseEnter`：`cubic-bezier(0, 0, 0.2, 1)`
- `EaseExit`：`cubic-bezier(0.4, 0, 1, 1)`

规则：

- 90–220ms 是主区间；超过 260ms 只在页面级切换。
- 动画必须按 `dt` 积分，不假设 60fps。
- 窗口不可见/最小化时暂停。
- `SPI_GETCLIENTAREAANIMATION` 为 false 时，全部即时切换。
- 不用动画改变滚动范围；手风琴用淡入而不是高度动画。

---

## 3. 布局

- 8pt 基线：主要间距是 8 的倍数，4/6 只用于微调。
- 页面左右边距 24；卡片内边距 16；卡片间距 12。
- 设置内容最大宽度 760 DIP；超宽窗口居中，不拉满。
- 正文阅读宽度继续由现有 `contentWidth` 控制，不被设置页风格影响。
- 窄窗口（< 900 DIP）：侧栏自动折叠为 Rail；工具栏低优先级按钮隐藏。
- 任何布局必须有单一计算函数，绘制和命中测试共用。

---

## 4. 组件规范

每个组件必须提供：`Measure / Layout / Paint / HitTest / KeyDown` 五个入口。禁止把绘制、命中、键盘逻辑散落在调用方。

### 4.1 Tooltip

- **用途**：解释图标、截断文本、快捷键。
- **不要用于**：承载按钮、表单、复杂内容。
- **尺寸**：最大宽 320 DIP；单行高度 24，多行最多 2 行。
- **状态**：延迟 500ms 出现；移动/点击立即消失。
- **视觉**：`surfaceRaised` + `border` + 6 圆角 + 10.5 字号；无箭头。
- **键盘**：不抢焦点；Esc 关闭。
- **实现**：优先复用现有原生 tooltip；需要自绘时用独立 topmost 小窗。

### 4.2 Toast

- **用途**：保存成功、复制成功、导出完成等非阻塞结果。
- **不要用于**：需要用户决策、错误详情、长文本。
- **位置**：主窗口底部居中，状态栏上方 12 DIP。
- **尺寸**：最大宽 420；高度 36–44；8 圆角。
- **时长**：3s 自动消失；悬停暂停；最多 3 条，超出排队。
- **语义**：success / info / warning / danger；左侧 3px 色条或 16px 图标。
- **动效**：120ms 淡入 + 8px 上移；退出 120ms 淡出。
- **实现**：主窗口内自绘队列，不创建子窗口；不抢焦点。

### 4.3 Alert

- **用途**：页面内持久提示，例如“文件只读”“编码可能不正确”。
- **不要用于**：一次性成功反馈。
- **尺寸**：宽 100%，内边距 12/16；6 圆角；左侧图标。
- **语义**：info / success / warning / danger。
- **关闭**：可关闭的 Alert 右上角有关闭按钮；不可关闭的不显示。
- **实现**：设置页/编辑器内绘制，参与布局高度。

### 4.4 Modal

- **用途**：必须立即处理的确认/表单。
- **触发**：未保存关闭、覆盖文件、清空数据。
- **结构**：标题（15/600）、正文（12.5）、底部右对齐按钮。
- **尺寸**：默认 420 宽；最大 560；内容自适应。
- **按钮**：主操作在右；危险操作使用 danger；Esc = 取消；Enter = 默认按钮。
- **焦点**：打开时聚焦默认按钮；Tab 循环；关闭后焦点回到触发器。
- **动效**：遮罩 120ms 淡入；面板 180ms 淡入 + 4px 上移。
- **实现**：独立自绘窗口或主窗口内遮罩层；必须处理 DPI/多显示器。

### 4.5 Popconfirm

- **用途**：局部破坏性操作的轻量确认，例如删除颜色、清空记录。
- **结构**：一行问题 + 取消/确认；宽度 220–280。
- **位置**：锚定触发器，优先下方；空间不足翻转上方。
- **交互**：点击外部/Esc 取消；Enter 确认；确认按钮 danger。
- **动效**：120ms 淡入；不做位移过大。
- **实现**：复用 Flyout 宿主 + 安全三角。

### 4.6 Drawer

- **用途**：侧边临时面板，例如教程目录、插件详情。
- **尺寸**：320–420 宽；全高；从右滑入。
- **遮罩**：可选；设置类 Drawer 可无遮罩。
- **动效**：220ms ease-out；关闭 180ms。
- **键盘**：Esc 关闭；焦点陷阱；关闭后焦点回归。
- **状态**：已实现，教程列表等场景使用。

### 4.7 Flyout

- **用途**：下拉菜单、主题选择、打开菜单。
- **结构**：菜单项高度 32；图标 16；快捷键右对齐。
- **安全三角**：触发器与浮层之间的三角区域保持打开。
- **延迟**：打开 120ms；关闭 180ms；点击外部/Esc 立即关闭。
- **键盘**：上下移动、Enter 执行、Esc 关闭、Home/End。
- **实现**：独立 topmost 小窗或主窗口内浮层；必须在多显示器/DPI 下定位正确。

### 4.8 Accordion

- **用途**：设置页二级分组。
- **头部**：高度 44；图标 16；标题 12.5/600；摘要 10.5 muted；chevron 12。
- **行为**：点击整行切换；支持多开；状态持久化。
- **动效**：内容 120ms 淡入 + 6px 上移；chevron 180ms 旋转；**不做高度动画**。
- **键盘**：Tab 聚焦；Enter/Space 切换；焦点保持。
- **实现**：内容参与布局；展开时重新计算滚动范围，但保持视口锚点。

### 4.9 Segmented Control

- **用途**：编辑/分屏/预览等互斥模式。
- **结构**：容器高度 30；每段最小 64；选中项 `accentSoft` + `accent` 文字。
- **指示器**：滑动 pill，180ms；命中用目标段。
- **键盘**：左右方向键切换；Home/End。
- **实现**：`ui_components` 提供通用绘制/命中。

### 4.10 Rail / Sidebar

- **Rail**：48–56 宽；图标 18；选中项左侧 3px accent 条 + soft 背景。
- **Sidebar**：220–248 宽；标题 12.5/600；条目 32 高。
- **折叠**：160ms 宽度动画；动画期间内容裁剪；结束后一次布局。
- **状态**：完整/图标/隐藏三态；持久化到 `config.json`。
- **键盘**：Tab 进入；上下移动；Enter 打开；Left/Right 折叠/展开。

### 4.11 Floating Nav + Safe Triangle

- **用途**：编辑模式切换/保存；全屏画笔工具栏。
- **位置**：底部居中，距状态栏 12；可拖动（全屏画笔）。
- **安全三角**：触发器和浮层之间形成三角命中区；鼠标斜向移动不关闭。
- **打开延迟** 120ms；关闭延迟 180ms；点击外部/Esc 立即关闭。
- **视觉**：`surfaceRaised` + border + 10 圆角 + 轻阴影；高度 40。
- **实现**：复用 Flyout 的宿主和命中逻辑；不要为每个入口复制一份。

### 4.12 Command Palette

- **用途**：全局命令搜索。
- **唤起**：`Ctrl+Shift+P`。
- **结构**：顶部搜索框 40；结果列表 32/项；底部快捷键提示。
- **行为**：支持中文标题、英文命令 key、快捷键匹配；上下选择，Enter 执行，Esc 关闭。
- **实现**：Modal 变体；命令来自 `src/ui/commands.*` 统一命令注册表；禁用命令显示原因。

---

## 5. 状态与交互

每个可交互元素必须有：

| 状态 | 视觉 |
|---|---|
| Default | 透明/常规边框 |
| Hover | `hover` 背景，120ms |
| Pressed | `pressed` 背景，90ms |
| Focus | 2px `focusRing`，偏移 2 |
| Selected | `accentSoft` + `accent` 文字/3px 条 |
| Disabled | 45% 透明，不响应 |
| Loading | 左侧 spinner，文字保持 |
| Error | `danger` 边框/文字 + Alert |

规则：

- 悬停和焦点可以同时存在；焦点优先可见。
- 禁用态不能只靠颜色，必须有 `enabled=false` 的命中拦截。
- 危险按钮 hover 使用 danger 背景的 10%，不要整块大红。
- 点击区域至少 28×28；图标按钮 32×32。

---

## 6. 原生 Direct2D 实现约束

1. **单一布局源**：一个函数计算所有矩形；绘制和命中测试都读它。
2. **不重复绘制逻辑**：同一组件只在一个 `PaintXxx` 中画。
3. **不每帧分配**：动画帧不创建 `Canvas`、不重新解码图片、不重建文本布局。
4. **DPI**：所有尺寸用 DIP，绘制前由 Canvas 统一缩放；命中测试先转 DIP。
5. **裁剪**：折叠/滚动用 `PushClip/PopClip`，不要靠移动窗口。
6. **焦点**：自绘控件必须处理 `WM_SETFOCUS`/`WM_KILLFOCUS` 和 Tab 顺序。
7. **IME**：编辑相关只使用原生 EDIT；不要自绘光标和组合文本。
8. **无障碍**：按钮/输入提供可读名称；不要只画图标无 tooltip。
9. **减少动效**：统一从 `UiAnim::ReducedMotion()` 读取。
10. **窗口生命周期**：渲染目标长期复用；resize 失败才重建（见 REQUIREMENTS 2.8）。

---

## 7. Do / Don't

### Do

```cpp
const float pad = UiTokens::Space16;
const float gap = UiTokens::Space12;
c.FillRound(x, y, w, h, UiTokens::RadiusCard, p.surface);
c.StrokeRound(x, y, w, h, UiTokens::RadiusCard, p.border);
```

```cpp
UiAnim::Lerp(indicator.current, indicator.target, dt,
             UiTokens::MotionIndicator, UiTokens::EaseStandard);
```

### Don't

```cpp
// 不要写死颜色/圆角/字号
c.FillRound(x, y, w, h, 7, HexColor(L"#F5F7FA"));
```

```cpp
// 不要在 WM_PAINT 里重建资源
Canvas c;
c.Begin(hwnd_, palette);
```

```cpp
// 不要为每个浮层复制一套命中/关闭逻辑
if (hoverOpen && !mouseInTriangle) close();
```

---

## 8. Vibe Coding 工作流

1. **先命名**：在 `DEV-GLOSSARY.md` 找到标准组件名；没有就补文档，不临时造词。
2. **先 token**：确认间距/圆角/字号/动效来自 `ui_tokens`；缺 token 先加 token。
3. **先布局**：写 `Layout`，让绘制和命中测试共用；不要先画再补命中。
4. **先状态**：列出 default/hover/pressed/focus/selected/disabled/loading/error。
5. **再动效**：只加解释因果的动画；减少动效必须可用。
6. **后视觉**：最后调颜色/阴影/细节，不靠阴影掩盖层级问题。
7. **验收**：附截图、DPI、主题、键盘路径；没有验收不算完成。

### 需求模糊时

必须先在对话中给出 2–4 个选项，标注推荐项，再执行。例如：

> “侧栏折叠”可能指：
> A. 设置页侧栏折叠为图标（推荐）
> B. 主窗口工作区折叠
> C. 两者都做
> D. 只隐藏，不保留图标栏

不要自行假设“折叠”等于隐藏，或“悬浮导航”等于底部工具条。

### 提交说明

UI 任务提交必须写：

- 使用的 token/组件名；
- 影响的页面；
- 验收的 DPI/主题/键盘路径；
- 是否受减少动效影响。

---

## 9. 验收清单

每个 UI 任务至少检查：

- [ ] 100% / 150% / 200% DPI 无截断、无模糊、命中正确
- [ ] 蓝白 / 深色 / 暖纸 / 护眼四主题可读
- [ ] 键盘 Tab 顺序完整，焦点环可见
- [ ] 减少动效开启时无动画残留
- [ ] 最小窗口 900×600 / 宽而矮窗口布局正常
- [ ] 连续拖动窗口 30 次无黑块（REQUIREMENTS 2.8.5）
- [ ] 动画期间不重建 Canvas、不重复布局
- [ ] 文案中英同步，走 `TranslateUi`
- [ ] 组件名与 `DEV-GLOSSARY.md` 一致

---

## 10. 参考来源（只借鉴概念）

- ClassIsland：设置分区、欢迎向导、教程聚光、Fluent 风格 token 思路
- OpenMD：分区式设置、侧栏 Tab、浮动滚动条、300ms 入场动效
- MarkText：source/split/WYSIWYG 模式划分、专注模式

以上项目均为 GPL-3.0 或不同技术栈；本项目只借鉴信息架构与交互模式，不复制代码、样式或资源。
