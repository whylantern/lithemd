# 如何让项目规则进入前置 context（且不被摘要掉）

> 面向本项目维护者。解释 system prompt、AGENTS.md、skills 与 DeepSeek harness 的关系。

---

## 1. 事实

- **DeepSeek 侧不保存、不压缩你的项目规范**。它是推理服务；上下文由客户端组装并发送。
- 对话变长时，客户端可能做 compaction/摘要；**摘要会丢细节**。
- 直接贴在聊天里的长文是 user message，最容易在 compaction 中被概括。
- DeepSeek 的 context caching 只是缓存计算结果，不会删除或改写内容；它不能解决“规范被摘要”。

结论：**DeepSeek harness 本身不能保证规则长期保留**；要在客户端做分层。

---

## 2. OpenCode 的四层入口

| 层 | 位置 | 特点 | 适合放什么 |
|---|---|---|---|
| 项目规则 | `AGENTS.md` | 每轮自动注入 | 短、硬、必须遵守的规则 |
| 全局规则 | `~/.config/opencode/AGENTS.md` | 跨项目 | 语言偏好、提交署名、歧义时给选项 |
| 配置 | `opencode.json` 的 `instructions` | 启动时加载多个文件 | 团队规范列表 |
| Skills | `.opencode/skills/<name>/SKILL.md` | 描述常驻，正文按需加载 | 大段工作流、领域知识 |

长规范放仓库文档，AGENTS.md 只写“做 X 前必读 Y”。这样：
- system 区始终有短规则；
- 长文档不会被每轮塞满 context；
- compaction 后，AGENTS.md/文档仍在磁盘，下一轮可重新读取。

---

## 3. 本项目的落地

- `AGENTS.md`：硬约束、构建命令、歧义规则、文档索引。
- `docs/REQUIREMENTS.md` 第 3 节：当前任务编号与验收，发布后清空。
- `docs/ARCHITECTURE.md` 与 `docs/FORMATS.md`：模块边界、数据流与格式实现。
- `docs/UI-VIBE-CODING.md`：UI token/组件/验收。
- `docs/DEV-GLOSSARY.md`：术语。
- `docs/PLUGIN-API.md`、`TUTORIAL-FORMAT.md`、`OPEN-INTERFACE.md`：接口与扩展设计稿。
- 构建脚本与 `tools/check-core-boundaries.ps1`：能代码化的规则不靠 prompt。

---

## 4. 自定义 harness 的做法

如果以后自建客户端/本地代理：

1. 把规范块固定在 system 区，不参与对话 compaction。
2. 每轮重新注入，按内容哈希/版本号缓存。
3. compaction 只处理对话历史，不处理 system/instructions/skills 描述。
4. 对规则做“可执行化”：lint、测试、pre-commit、CI；模型不遵守时由工具拦截。
5. 规范文件变更时记录版本，避免“文档更新了但代理还在用旧摘要”。

---

## 5. 一句话

**短 system 规则 + 文件化长规范 + 按需 skill + 确定性检查**。
不要把长规范只贴在聊天里；也不要指望模型/harness 记住它。
