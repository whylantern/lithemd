# LitheMD 项目代理规则

> 本文件由 OpenCode 自动读取并注入。长规范放 `docs/`，这里只保留必须每轮遵守的短规则。

## 先读

1. `docs/REQUIREMENTS.md`：全局约束、分层、性能、发布规则；第 3 节登记当前任务编号与验收。
2. `docs/ARCHITECTURE.md`：模块边界、分层与数据流。
3. UI 任务先读 `docs/UI-VIBE-CODING.md` 与 `docs/DEV-GLOSSARY.md`。
4. 文档格式/解析任务先读 `docs/FORMATS.md`。
5. 当前任务表与最新发布历史见 `docs/REQUIREMENTS.md` 第 3 节和 `docs/versionrenew.txt`。

## 硬约束

- 单 exe、离线；不引入 WebView/Electron/Node/Python 运行时；不新增运行时 DLL。
- 新增编辑/编码/预览逻辑放 `src/core/`、`src/platform/win32/`、`src/ui/`；不得继续堆入 `app.cpp`/`view.cpp`/`common.cpp`。
- `src/core/` 不得包含 `windows.h`、`d2d1.h`、`dwrite.h`，不得出现 `HWND`/`ID2D1*`/`CreateFileW`。构建前运行 `tools/check-core-boundaries.ps1`。
- 本仓库是 MIT；参考的 GPL 项目只能借鉴概念，不复制代码/样式/资源。
- 不静默覆盖用户文件；保存必须原子写入；密码不落盘。
- 用户确认后才提交 GitHub、打 tag、上传 Release；不上传未确认构建。

## 交互规则

- 需求存在歧义时，先给 2–4 个选项（标注推荐项），不要自行假设。
- UI 任务必须引用 token/组件标准名；不发明未登记组件。
- 编辑/技术任务必须引用任务编号与验收条件；UI 任务遵循 UI 规范。
- 用户说“先规划/不 build”时，只讨论与改文档，不编译、不发布。
- 提交署名使用提交者本人身份，不使用协作者账号。

## 构建与验证

```powershell
.\build.ps1
powershell -File .\tools\tests\run-core-tests.ps1
powershell -File .\tools\check-core-boundaries.ps1
```

- 版本号在 `src/common.h` 与 `res/lithemd.rc` 同步。
- 测试使用临时目录/临时配置；不污染真实最近记录。
- 每个任务单独验证；未验证不得标记完成。

## 长规范位置

| 内容 | 文件 |
|---|---|
| 全局要求 | `docs/REQUIREMENTS.md` |
| 当前任务 | `docs/REQUIREMENTS.md` 第 3 节 |
| 架构 | `docs/ARCHITECTURE.md` |
| 格式实现 | `docs/FORMATS.md` |
| UI 规范 | `docs/UI-VIBE-CODING.md` |
| 术语 | `docs/DEV-GLOSSARY.md` |
| 插件接口 | `docs/PLUGIN-API.md` |
| 教程格式 | `docs/TUTORIAL-FORMAT.md` |
| 开放接口 | `docs/OPEN-INTERFACE.md` |
| 规则注入 | `docs/PROMPTING.md` |
