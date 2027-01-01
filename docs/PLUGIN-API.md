# LitheMD 扩展与插件接口（设计稿）

> 状态：设计稿，当前版本不加载任何第三方代码，扩展目录和清单尚未接入。
> 目标：在保持单 exe、离线、轻量的前提下，为后续主题/教程/片段扩展留出稳定入口。
> 参考：ClassIsland 的插件清单（YAML + `ApiVersion` + 依赖 + 平台）与插件市场索引；不复制其实现。

---

## 1. 三种模型

| 模型 | 能力 | 代码执行 | 合规性 | 计划 |
|---|---|---|---|---|
| A 声明式扩展包 | 主题、教程、代码片段、快捷键预设 | 无 | 完全符合单 exe | 后续 |
| B 内嵌脚本（Lua） | 动态教程条件、命令、简单自动化 | 有，沙箱 | 静态链接，无运行时 DLL | 待评估 |
| C 原生 DLL 插件 | 完整 UI/解析扩展 | 有，原生 | 违反“不新增运行时 DLL” | 需用户修改约束 |

当前仅完成设计约定；A 类扩展包尚未实现扫描和加载，B/C 均不实现。

---

## 2. 扩展包格式

目录：

```text
extensions/
  example.theme/
    manifest.json
    theme.json
    preview.png
```

清单：

```json
{
  "id": "example.theme",
  "name": "Example Theme",
  "version": "1.0.0",
  "apiVersion": "2.7",
  "type": "theme",
  "author": "Example",
  "description": "A quiet blue theme.",
  "homepage": "https://example.com",
  "files": ["theme.json"],
  "hash": "sha256:..."
}
```

字段规则：

- `id`：反向域名式，唯一，稳定；不允许空格/路径分隔符。
- `apiVersion`：宿主主版本.次版本；不兼容时拒绝加载并提示。
- `type`：`theme` / `tutorial` / `snippets`。
- `files`：相对路径白名单；禁止 `..`、绝对路径、盘符、UNC。
- `hash`：可选；有值时校验所有文件。
- 未知字段忽略，不因新字段破坏旧宿主。

---

## 3. 主题包（A）

`theme.json`：

```json
{
  "name": "Example",
  "dark": false,
  "colors": {
    "bg": "#FFFFFF",
    "surface": "#F6F8FA",
    "fg": "#1F2328",
    "muted": "#59636E",
    "border": "#D8DEE4",
    "accent": "#0969DA",
    "accentSoft": "#DDF4FF"
  }
}
```

- 只允许覆盖已登记的 token；未知 token 忽略。
- 颜色必须通过对比度检查（正文 ≥ 4.5:1）。
- 不加载图片/字体/脚本；预览图只读。

---

## 4. 教程包（A）

见 `docs/TUTORIAL-FORMAT.md`。

- 教程只使用 `UiIds` 与声明式动作。
- 不执行脚本；需要动态条件时用受限表达式（`equals`/`visible`/`exists`）。
- 找不到目标时居中显示，不阻塞主流程。

---

## 5. 片段包（A）

```json
{
  "type": "snippets",
  "snippets": [
    { "name": "Markdown table", "prefix": "table", "body": "| A | B |\n|---|---|\n|  |  |" }
  ]
}
```

- 仅用于编辑器的插入片段，不执行命令。
- 首版不自动加载，需用户在设置中启用。

---

## 6. 版本与兼容

- `apiVersion` 采用 `major.minor`；同主版本且次版本不高于宿主的扩展包可加载，更高次版本或不同主版本拒绝加载。
- 不兼容时：不加载、不崩溃、在扩展页显示原因。
- 扩展包不得修改 `config.json` 之外的宿主文件。
- 所有扩展数据放在 `%LOCALAPPDATA%\lithemd\extensions`，与程序目录分离。

---

## 7. 安全边界

- 不自动下载、不自动更新、不执行网络内容。
- 路径校验与 ZIP 相同：拒绝绝对路径、盘符、UNC、`..`、ADS、设备名。
- 文件大小/数量上限：单文件 2 MB，总 20 MB，文件数 200。
- 清单解析失败只影响该扩展。
- 主题/教程内容按不可信文本处理；不解析 HTML，不执行脚本。

---

## 8. 未来（B/C）决策点

### B 内嵌 Lua

- 静态链接 Lua 5.4；增加约 300–500 KB。
- 需要：API 白名单、指令预算、无文件/网络默认权限、错误隔离。
- 适合动态教程与轻量自动化，不适合复杂 UI。

### C 原生 DLL

需要先修改全局约束：

- 允许用户显式安装的 DLL；
- ABI 版本、导出表、签名/哈希信任；
- 崩溃隔离（独立进程）或接受风险；
- 插件权限模型。

在用户明确同意前，不实现 C。

---

## 9. 后续实现顺序

1. 清单解析 + 目录扫描 + 设置页“扩展”分区。
2. 主题包加载/预览/启用。
3. 教程包加载。
4. 片段包。
5. 失败隔离与日志（仅本地）。
