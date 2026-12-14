# LitheMD 教程格式与交互（设计稿）

> 状态：2.6.0.0 实现 v1（外部 JSON 目录、教程列表/进度、四块遮罩聚光、目标边框、卡片滑入动画、主窗口跟随）；目标点击拦截为 2.6.1。
> 参考 ClassIsland 的教程模型：分组/段落/句子、目标选择器、高亮/模态、聚光遮罩、左右按钮动作；LitheMD 不引入 Lua 脚本。

---

## 1. 目标

- 首次启动提供 3–5 步上手教程。
- 教程内容用 JSON，放 `assets/tutorials/*.json`，不写死。
- 教程能指向真实控件（`UiIds`），而不是固定坐标。
- 可跳过、可重播、进度持久化。
- 不阻塞阅读/编辑核心流程。

---

## 2. 数据格式

```json
{
  "id": "lithemd.getStarted",
  "version": 1,
  "title": "快速上手",
  "description": "打开文档、编辑与保存。",
  "steps": [
    {
      "id": "open",
      "title": "打开文档",
      "content": "点击“打开”，或把文件拖进窗口。",
      "target": "main.open",
      "placement": "bottom",
      "highlight": true,
      "modal": false,
      "actions": [
        { "kind": "next", "label": "下一步" },
        { "kind": "skip", "label": "跳过" }
      ]
    }
  ]
}
```

字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 教程唯一 ID |
| `version` | int | 格式版本 |
| `title` | string | 教程标题 |
| `description` | string | 一句话说明 |
| `steps[].id` | string | 步骤 ID |
| `title` / `content` | string | 步骤文案 |
| `target` | string | `UiIds` 稳定 ID；空表示居中 |
| `placement` | string | `top/bottom/left/right/center` |
| `highlight` | bool | 是否挖空高亮 |
| `modal` | bool | 是否只允许操作目标（v1 不实现点击目标，仅遮罩） |
| `actions` | array | 按钮动作；默认上一步/下一步 |

---

## 3. 动作

| `kind` | 参数 | 行为 |
|---|---|---|
| `next` | 无 | 下一步 |
| `prev` | 无 | 上一步 |
| `skip` | 无 | 结束教程，记录已跳过 |
| `openSettings` | `section` | 打开设置并定位分区 |
| `openUrl` | `url` | 外部浏览器打开（白名单 http/https） |
| `command` | `id` | 调用 `command_registry` 的稳定命令 ID |

2.6.0.0 只实现 `next/prev/skip/openSettings/openUrl`；`command` 预留。

---

## 4. UiIds

教程目标必须使用稳定 ID：

```text
main.open           主窗口“打开”
main.settings       主窗口“设置”
main.tabs           标签栏
main.workspace      工作区侧栏
settings.nav        设置侧栏
settings.appearance 外观分区
editor.pane         编辑窗格
editor.preview      预览窗格
editor.save         保存按钮
```

规则：

- ID 一旦发布不重命名；需要改名时保留别名。
- 每个绘制函数在布局时登记目标矩形（`UiIds::SetRect(id, rect)`）。
- 找不到目标：教程卡片居中，显示“目标未找到”，仍可继续/跳过。
- 目标矩形使用 DIP；跨 DPI 时重新计算。

---

## 5. 聚光遮罩

视觉：

- 全窗口半透明遮罩 `rgba(0,0,0,0.45)`。
- 目标区域挖空（四块遮罩或分层窗口清空）。
- 目标边框 2px accent，圆角 8。
- 提示卡片：`surfaceRaised` + border + 14 圆角；最大宽 360；标题 15/600，正文 12.5；底部按钮右对齐。
- 卡片位置按 `placement` 自动翻转，避免超出窗口。

实现（2.6）：

- 遮罩与卡片是主窗口的 owned popup（不是 topmost），只覆盖主窗口**客户区**；主窗口移动/缩放/DPI 变化时同步重算。
- 鼠标/绘制统一按 DPI 换算，卡片按钮在 125%–200% 缩放下可点击。
- 只覆盖主窗口，不覆盖多显示器。
- 遮罩窗口拦截鼠标，未留白区域不可点击；提示卡片按钮可点。
- Esc = 跳过；Enter = 下一步；左右方向键切换。
- 遮罩使用当前主题派生的暗色，不再固定黑色。
- 主窗口拖动/缩放期间临时隐藏遮罩，结束后恢复，避免拖动白条。
- 开始教程时若设置窗口可见则临时隐藏，结束后恢复，避免设置窗口未被遮罩。
- 减少动效：无淡入，直接显示。

---

## 6. 教程目录、进度与入口

### 6.1 教程目录

加载顺序：

1. 内置 `lithemd.getStarted`
2. `<config.json 所在目录>\tutorials\*.json`

规则：

- `config.json` 在 `%LOCALAPPDATA%\lithemd` 时，教程目录就是 `%LOCALAPPDATA%\lithemd\tutorials`。
- 单独拷贝 exe 运行时，只会在 `%LOCALAPPDATA%\lithemd` 下创建 `tutorials`，不会在 exe 旁创建任何目录。
- 使用便携配置（`exe\config.json`）时，教程目录才是 `exe\tutorials`（因为 config 本身在那里）。
- 目录不存在时自动创建；单文件 ≤ 1 MB，最多 64 个；非法 JSON / 缺步骤会跳过。
- 重复 `id` 保留先加载的（内置优先）。
- 不递归子目录。
- 工程内示例：`tutorials/editing.json`；复制到 config 同目录的 `tutorials` 后生效。

### 6.2 每教程进度

`config.json`：

```json
{
  "tutorials": {
    "lithemd.getStarted": 1,
    "lithemd.editing": 0
  },
  "tutorialProgress": {
    "lithemd.editing": 2
  }
}
```

规则：

- 字段缺失按 `0` 处理；没有 config 也是 `0`。
- 完成、跳过或关闭某个教程后，该教程设为 `1`，并清除该教程的 `tutorialProgress`。
- 未完成教程每次上一步/下一步都保存当前步骤；下次启动从该步骤继续。
- 已完成的教程从列表重播时从第 0 步开始。
- 自动启动只看 `lithemd.getStarted == 0`；其它教程默认手动启动。
- 旧字段 `tutorialCompleted` / `tutorialSeen` 会迁移到 `lithemd.getStarted`。

### 6.3 入口

- 首次/未完成时自动显示 `lithemd.getStarted`。
- 设置页「教程」打开教程列表，显示已完成 ✓，可任意重播。
- 命令面板（2.6.1）提供“显示教程列表”。
- 不自动重复弹出；用户可关闭。

---

## 7. 可访问性

- 提示卡片可键盘操作，焦点可见。
- 正文对比度 ≥ 4.5:1。
- 遮罩不影响屏幕阅读器读取目标标题（v1 至少提供文本说明）。
- 动画遵循系统减少动效。

---

## 8. 2.6.0.0 实现任务

| 编号 | 任务 | 验收 |
|---|---|---|
| 2641 | `tutorial_model` JSON 解析 | 坏数据不崩溃；缺字段有默认 |
| 2642 | 聚光遮罩窗口 | 四块遮罩、目标定位、窗口跟随；Esc 跳过 |
| 2643 | 内置教程 + 重播 | 4 步可完成/跳过；每教程状态保存 |
| 2644 | 教程目录/列表 | exe/本地 tutorials、设置列表、per-id 0/1 |

2.6.0.0 不实现教程编辑器、Lua 条件、目标点击拦截。
