# LitheMD 开放接口（设计稿）

> 状态：设计稿，尚未实现。当前版本未注册 URI 协议，也未启用命令行 JSON 或命名管道 IPC。
> 原则：本地、离线、显式授权、只读优先、不执行任意命令。

---

## 1. URI 协议

规划注册 `lithemd://`：

```text
lithemd://open?path=C%3A%5Cdocs%5Ca.md
lithemd://open?path=...&line=42
lithemd://settings?section=appearance
lithemd://command?id=theme
```

规则：

- 只接受 `open/settings/command` 三个 host。
- `path` 必须经过与命令行相同的规范化与安全校验。
- 拒绝可执行/系统二进制类型（沿用 `file_policy`）。
- 未知参数忽略；未知 host 返回错误页。
- 不自动执行 `command`，除非命令在只读白名单内。

---

## 2. 命令行

现有：`lithemd.exe <file>`、`--settings`。

后续规划：

```text
lithemd.exe --open <path>
lithemd.exe --settings [--section appearance]
lithemd.exe --command <id>
lithemd.exe --json status
lithemd.exe --json tabs
```

规则：

- `--json` 输出 UTF-8、单行 JSON、无日志。
- 已运行实例：通过命名管道转发请求，不启动第二个进程。
- 退出码：0 成功，2 参数错误，3 被拒绝，4 实例通信失败。

---

## 3. 命名管道 JSON-RPC

规划管道名：

```text
\\.\pipe\lithemd-<user-sid-hash>
```

请求：

```json
{ "id": 1, "method": "status.get", "params": {} }
```

响应：

```json
{ "id": 1, "ok": true, "result": { "version": "<当前版本>", "document": "C:\\docs\\a.md" } }
```

方法（只读）：

| 方法 | 返回 |
|---|---|
| `status.get` | 版本、当前文档、编辑状态、主题 |
| `tabs.list` | 标签列表（路径、标题、dirty） |
| `settings.get` | 主题、语言、阅读宽度等摘要 |
| `commands.list` | 命令 key、标题、快捷键（来自当前命令注册表） |

方法（有限写）：

| 方法 | 行为 |
|---|---|
| `open` | 打开路径 |
| `focus` | 激活窗口/标签 |
| `command` | 仅白名单命令（open/settings/theme/zoom） |

限制：

- 仅当前用户；管道 ACL 限制。
- 请求最大 64 KB；响应最大 1 MB。
- 单连接串行；超时 2 秒。
- 不提供文件写入、删除、任意键盘/鼠标注入。
- 不记录请求内容到日志。

---

## 4. 命令注册表

当前已实现统一命令注册表（`src/ui/commands.*`）：菜单、快捷键设置和命令面板共用同一份命令元数据。命令 key 示例如下，完整列表以 `src/ui/commands.cpp` 为准：

```text
open
settings
theme
zoomin
zoomout
edit
save
commandpalette
```

- 后续 URI、IPC 接入时与现有注册表共用同一份稳定 key。
- 命令有：key、内部 CMD ID、标题、默认快捷键、启用条件、目标视图。
- 开放接口（URI/命令行 JSON/命名管道）尚未接入。

---

## 5. 安全模型

- 默认关闭 IPC；用户明确启用后才开启。
- 只允许本机当前用户。
- 路径校验、文件类型校验、大小限制与主程序一致。
- 不执行 shell、不加载 DLL、不访问网络。
- 所有错误返回结构化错误码，不泄露堆栈/完整路径。

---

## 6. 后续实现顺序

1. 复用现有 `src/ui/commands.*` 命令注册表，补充只读/写标记与白名单元数据。
2. URI 注册 + 单实例转发。
3. 命名管道只读方法。
4. 白名单写方法。
5. 文档与示例。
