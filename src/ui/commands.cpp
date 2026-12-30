#include "ui/commands.h"

#include <algorithm>
#include <set>

namespace {

CommandDef MakeCommand(int cmd, const wchar_t* id, const wchar_t* label,
                       CommandTarget target, CommandGate gate,
                       bool navigation, bool shortcutEditable,
                       std::vector<ShortcutKey> defaults = {}) {
    CommandDef def;
    def.cmd = cmd;
    def.id = id;
    def.label = label;
    def.target = target;
    def.gate = gate;
    def.navigation = navigation;
    def.shortcutEditable = shortcutEditable;
    def.defaults = std::move(defaults);
    return def;
}

}  // namespace

const std::vector<CommandDef>& CommandRegistry() {
    static const std::vector<CommandDef> defs = {
        MakeCommand(CMD_OPEN, L"open", L"打开文件", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, 'O' } }),
        MakeCommand(CMD_OPEN_FOLDER, L"openfolder", L"打开文件夹", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'O' } }),
        MakeCommand(CMD_PATH, L"path", L"输入路径", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, 'L' } }),
        MakeCommand(CMD_WORKSPACE, L"workspace", L"工作区", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'E' } }),
        MakeCommand(CMD_SPLIT, L"split", L"分屏", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl, VK_OEM_5 } }),
        MakeCommand(CMD_READ_ALOUD, L"speech", L"朗读", CommandTarget::FocusedView, CommandGate::ReadAloud,
                    false, true, { { ShortcutCtrl | ShortcutAlt, 'R' } }),
        MakeCommand(CMD_PRESENT, L"present", L"演示模式", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { 0, VK_F11 } }),
        MakeCommand(CMD_RELOAD, L"reload", L"刷新", CommandTarget::FocusedView, CommandGate::FocusedPath,
                    false, true, { { 0, VK_F5 }, { ShortcutCtrl, 'R' } }),
        MakeCommand(CMD_COMMAND_PALETTE, L"commandpalette", L"命令面板", CommandTarget::Global,
                    CommandGate::Always, false, true, { { ShortcutCtrl | ShortcutShift, 'P' } }),
        MakeCommand(CMD_CLOSE_TAB, L"closetab", L"关闭标签", CommandTarget::PrimaryTab, CommandGate::PrimaryTab,
                    false, true, { { ShortcutCtrl, 'W' } }),
        MakeCommand(CMD_NEXT_TAB, L"nexttab", L"下一个标签", CommandTarget::PrimaryTab, CommandGate::Always,
                    false, true, { { ShortcutCtrl, VK_TAB }, { ShortcutCtrl, VK_NEXT } }),
        MakeCommand(CMD_PREV_TAB, L"prevtab", L"上一个标签", CommandTarget::PrimaryTab, CommandGate::Always,
                    false, true, { { ShortcutCtrl | ShortcutShift, VK_TAB }, { ShortcutCtrl, VK_PRIOR } }),
        MakeCommand(CMD_UNDO_INK, L"undo", L"撤销画笔", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl, 'Z' } }),
        MakeCommand(CMD_REDO_INK, L"redo", L"重做画笔", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl, 'Y' } }),
        MakeCommand(CMD_PREVIEW, L"preview", L"预览", CommandTarget::FocusedView, CommandGate::SourceCapable,
                    false, true, { { ShortcutCtrl, '1' } }),
        MakeCommand(CMD_SOURCE, L"source", L"源码", CommandTarget::FocusedView, CommandGate::SourceCapable,
                    false, true, { { ShortcutCtrl, '2' } }),
        MakeCommand(CMD_TOC, L"outline", L"大纲", CommandTarget::FocusedView, CommandGate::OutlineCapable,
                    false, true, { { ShortcutCtrl, 'B' } }),
        MakeCommand(CMD_INK, L"ink", L"画笔模式", CommandTarget::FocusedView, CommandGate::CanAnnotate,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'A' } }),
        MakeCommand(CMD_THEME, L"theme", L"切换主题", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'D' } }),
        MakeCommand(CMD_SETTINGS, L"settings", L"设置", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, VK_OEM_COMMA } }),
        MakeCommand(CMD_ZOOM_IN, L"zoomin", L"放大", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, VK_OEM_PLUS } }),
        MakeCommand(CMD_ZOOM_OUT, L"zoomout", L"缩小", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, VK_OEM_MINUS } }),
        MakeCommand(CMD_ZOOM_RESET, L"zoomreset", L"重置缩放", CommandTarget::Global, CommandGate::Always,
                    false, true, { { ShortcutCtrl, '0' } }),
        MakeCommand(CMD_SAVE_NOTES, L"save", L"保存", CommandTarget::FocusedView, CommandGate::Saveable,
                    false, true, { { ShortcutCtrl, 'S' } }),
        MakeCommand(CMD_EDIT, L"edit", L"编辑", CommandTarget::FocusedView, CommandGate::EditCapable,
                    false, true, { { ShortcutCtrl, 'E' } }),
        MakeCommand(CMD_PASTE_INK, L"inkpaste", L"粘贴笔迹", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl, 'V' } }),
        MakeCommand(CMD_GROUP_INK, L"inkgroup", L"组合笔迹", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl, 'G' } }),
        MakeCommand(CMD_UNGROUP_INK, L"inkungroup", L"取消组合", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'G' } }),
        MakeCommand(CMD_DELETE_INK, L"inkdelete", L"删除笔迹", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { 0, VK_DELETE } }),
        MakeCommand(CMD_HIGHLIGHT_PDF, L"highlightpdf", L"荧光笔", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    false, true, { { ShortcutCtrl | ShortcutShift, 'H' } }),
        MakeCommand(CMD_FIND, L"find", L"查找文本", CommandTarget::FocusedView, CommandGate::SearchablePaged,
                    false, true, { { ShortcutCtrl, 'F' } }),
        MakeCommand(CMD_FIND_NEXT, L"findnext", L"下一个匹配", CommandTarget::FocusedView, CommandGate::SearchablePaged,
                    false, true, { { 0, VK_F3 } }),
        MakeCommand(CMD_FIND_PREV, L"findprev", L"上一个匹配", CommandTarget::FocusedView, CommandGate::SearchablePaged,
                    false, true, { { ShortcutShift, VK_F3 } }),
        MakeCommand(CMD_GOTO_PAGE, L"gotopage", L"跳转页码", CommandTarget::FocusedView, CommandGate::Paged,
                    false, true),
        MakeCommand(CMD_FIT_WIDTH, L"fitwidth", L"适合宽度", CommandTarget::FocusedView, CommandGate::Paged,
                    false, true),
        MakeCommand(CMD_FIT_HEIGHT, L"fitheight", L"适合高度", CommandTarget::FocusedView, CommandGate::Paged,
                    false, true),
        MakeCommand(CMD_FIT_PAGE, L"fitpage", L"适合整页", CommandTarget::FocusedView, CommandGate::Paged,
                    false, true),
        MakeCommand(CMD_VIEW_MENU, L"viewmenu", L"视图预设", CommandTarget::FocusedView, CommandGate::Paged,
                    false, true),
        MakeCommand(CMD_FOCUS_TOOLBAR, L"toolbar", L"聚焦工具栏", CommandTarget::Global, CommandGate::Always,
                    false, true, { { 0, VK_F6 } }),
        MakeCommand(CMD_EXPORT, L"export", L"导出图片", CommandTarget::FocusedView, CommandGate::ExportDoc,
                    false, true),
        MakeCommand(CMD_COPY, L"copy", L"复制", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { ShortcutCtrl, 'C' } }),
        MakeCommand(CMD_SCROLL_UP, L"scrollup", L"向上滚动", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_UP } }),
        MakeCommand(CMD_SCROLL_DOWN, L"scrolldown", L"向下滚动", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_DOWN } }),
        MakeCommand(CMD_SCROLL_LEFT, L"scrollleft", L"向左滚动", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_LEFT } }),
        MakeCommand(CMD_SCROLL_RIGHT, L"scrollright", L"向右滚动", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_RIGHT } }),
        MakeCommand(CMD_PAGE_UP, L"pageup", L"上一页", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_PRIOR } }),
        MakeCommand(CMD_PAGE_DOWN, L"pagedown", L"下一页", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_NEXT } }),
        MakeCommand(CMD_SCROLL_HOME, L"home", L"回到顶部", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_HOME } }),
        MakeCommand(CMD_SCROLL_END, L"end", L"到底部", CommandTarget::FocusedView, CommandGate::FocusedDoc,
                    true, true, { { 0, VK_END } }),

        // Commands that are not user-rebindable keep the same metadata path.
        MakeCommand(CMD_OPEN_MENU, L"openmenu", L"打开", CommandTarget::Global, CommandGate::Always,
                    false, false),
        MakeCommand(CMD_REFRESH_WORKSPACE, L"refreshworkspace", L"刷新工作区", CommandTarget::Workspace,
                    CommandGate::WorkspaceOpen, false, false),
        MakeCommand(CMD_LOCATE, L"locate", L"定位当前文件", CommandTarget::Workspace,
                    CommandGate::WorkspaceAndPath, false, false),
        MakeCommand(CMD_TOGGLE_ANNOTATIONS, L"toggleannotations", L"显示或隐藏批注", CommandTarget::Global,
                    CommandGate::AnnotationsDoc, false, false),
        MakeCommand(CMD_JSON_EXPAND, L"jsonexpand", L"展开全部", CommandTarget::FocusedView, CommandGate::JsonDoc,
                    false, false),
        MakeCommand(CMD_JSON_COLLAPSE, L"jsoncollapse", L"折叠全部", CommandTarget::FocusedView, CommandGate::JsonDoc,
                    false, false),
        MakeCommand(CMD_ENCODING, L"encoding", L"编码", CommandTarget::PrimaryTab, CommandGate::PrimaryDoc,
                    false, false),
        MakeCommand(CMD_EDIT_PREVIEW, L"editpreview", L"切换预览", CommandTarget::FocusedView,
                    CommandGate::EditPreview, false, false),
        MakeCommand(CMD_TUTORIAL, L"tutorial", L"教程", CommandTarget::Global, CommandGate::Always,
                    false, false),
        MakeCommand(CMD_TUTORIAL_LIST, L"tutoriallist", L"教程列表", CommandTarget::Global, CommandGate::Always,
                    false, false),
        MakeCommand(CMD_CLEAR_ANNOTATIONS, L"clearanotations", L"清空批注", CommandTarget::FocusedView,
                    CommandGate::FocusedDoc, false, false),
        MakeCommand(CMD_TWO_PAGE, L"twopage", L"双页视图", CommandTarget::FocusedView, CommandGate::Paged,
                    false, false),
        MakeCommand(CMD_WORKSPACE_RAIL, L"workspacerail", L"折叠为图标栏", CommandTarget::Workspace,
                    CommandGate::WorkspaceOpen, false, false),
        MakeCommand(CMD_WORKSPACE_EXPAND, L"workspaceexpand", L"展开工作区", CommandTarget::Workspace,
                    CommandGate::WorkspaceOpen, false, false),
        MakeCommand(CMD_WORKSPACE_HIDE, L"workspacehide", L"隐藏工作区", CommandTarget::Workspace,
                    CommandGate::WorkspaceOpen, false, false),
        MakeCommand(CMD_SPLIT_MENU, L"splitmenu", L"分屏", CommandTarget::FocusedView, CommandGate::SplitMenu,
                    false, false),
        MakeCommand(CMD_SPLIT_CURRENT, L"splitcurrent", L"并排当前文档", CommandTarget::FocusedView,
                    CommandGate::SplitMenu, false, false),
        MakeCommand(CMD_SPLIT_CHOOSE, L"splitchoose", L"选择右侧文档…", CommandTarget::FocusedView,
                    CommandGate::FocusedDoc, false, false),
        MakeCommand(CMD_SPEECH_PAUSE, L"speechpause", L"暂停或继续朗读", CommandTarget::FocusedView,
                    CommandGate::SpeechPlaying, false, false),
        MakeCommand(CMD_SPEECH_STOP, L"speechstop", L"停止朗读", CommandTarget::FocusedView,
                    CommandGate::SpeechPlaying, false, false),
        MakeCommand(CMD_APP_OPEN_SETTINGS, L"appsettings", L"打开设置", CommandTarget::Global,
                    CommandGate::Always, false, false),
        MakeCommand(CMD_FULLSCREEN_INK, L"fullscreenink", L"全屏笔迹", CommandTarget::Global,
                    CommandGate::Always, false, false),
    };
    return defs;
}

const CommandDef* FindCommandDef(int cmd) {
    for (const auto& def : CommandRegistry()) {
        if (def.cmd == cmd) return &def;
    }
    return nullptr;
}

const std::vector<ShortcutCommandDef>& ShortcutCommands() {
    static const std::vector<ShortcutCommandDef> defs = [] {
        std::vector<ShortcutCommandDef> out;
        for (const auto& def : CommandRegistry()) {
            if (def.shortcutEditable) out.push_back(def);
        }
        return out;
    }();
    return defs;
}

std::vector<ShortcutKey> EffectiveShortcuts(const Settings& settings, const CommandDef& def) {
    auto it = settings.shortcuts.find(def.id);
    if (it != settings.shortcuts.end()) return it->second;
    return def.defaults;
}

std::wstring EffectiveShortcutsText(const Settings& settings, const CommandDef& def,
                                    const wchar_t* separator, size_t maxCount) {
    auto keys = EffectiveShortcuts(settings, def);
    std::wstring text;
    size_t count = 0;
    for (const auto& key : keys) {
        if (!key.Valid()) continue;
        if (count >= maxCount) break;
        if (!text.empty()) text += separator;
        text += ShortcutToString(key);
        ++count;
    }
    return text;
}

CommandState EvaluateCommand(const CommandDef& def, const CommandContext& ctx) {
    CommandState st;
    auto fail = [&](bool applicable, const wchar_t* reason) {
        st.applicable = applicable;
        st.enabled = false;
        st.disabledReason = reason;
    };
    switch (def.gate) {
    case CommandGate::Always:
        break;
    case CommandGate::FocusedDoc:
        st.applicable = ctx.hasFocusedDoc;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"打开文档后可用");
        break;
    case CommandGate::FocusedPath:
        st.applicable = ctx.hasFocusedPath;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"没有可刷新的文档");
        break;
    case CommandGate::PrimaryDoc:
    case CommandGate::PrimaryTab:
        st.applicable = ctx.hasPrimaryTab;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"没有活动标签");
        break;
    case CommandGate::SourceCapable:
        st.applicable = ctx.sourceCapable;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"当前文档不支持源码切换");
        break;
    case CommandGate::EditCapable:
        st.applicable = ctx.editCapable;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"当前文档不支持编辑");
        break;
    case CommandGate::EditPreview:
        st.applicable = ctx.editPreview;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"仅 Markdown 编辑时支持预览切换");
        break;
    case CommandGate::SplitMenu:
        st.applicable = ctx.splitMenu;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"打开文档后可用");
        break;
    case CommandGate::SpeechPlaying:
        st.applicable = ctx.speechPlaying;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"当前没有正在朗读的内容");
        break;
    case CommandGate::ReadAloud:
        st.applicable = ctx.readAloud;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, ctx.speechPlaying ? L"正在朗读中" : L"当前文档没有可朗读的文本");
        break;
    case CommandGate::Paged:
        st.applicable = ctx.paged;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"当前文档不支持分页视图");
        break;
    case CommandGate::SearchablePaged:
        st.applicable = ctx.paged;
        st.enabled = ctx.searchablePaged;
        if (!st.enabled) fail(st.applicable, st.applicable ? L"当前文档不支持文本查找"
                                                           : L"当前文档不支持分页视图");
        break;
    case CommandGate::JsonDoc:
        st.applicable = ctx.jsonDoc;
        st.enabled = st.applicable;
        if (!st.enabled) fail(false, L"当前文档不是 JSON 视图");
        break;
    case CommandGate::CanAnnotate:
        st.enabled = ctx.canAnnotate;
        if (!st.enabled) fail(true, L"打开文档后可进入画笔模式");
        break;
    case CommandGate::AnnotationsDoc:
        st.enabled = ctx.annotationsDoc;
        if (!st.enabled) fail(true, L"打开文档后可显示批注");
        break;
    case CommandGate::OutlineCapable:
        st.enabled = ctx.outlineCapable;
        if (!st.enabled) fail(true, L"当前文档没有大纲");
        break;
    case CommandGate::Saveable:
        st.enabled = ctx.saveable;
        if (!st.enabled) fail(true, L"没有需要保存的更改");
        break;
    case CommandGate::ExportDoc:
        st.enabled = ctx.exportDoc;
        if (!st.enabled) fail(true, L"打开文档后可导出");
        break;
    case CommandGate::WorkspaceOpen:
        st.enabled = ctx.workspaceOpen;
        if (!st.enabled) fail(true, L"尚未打开工作区");
        break;
    case CommandGate::WorkspaceAndPath:
        st.enabled = ctx.workspaceAndPath;
        if (!st.enabled) fail(true, ctx.workspaceOpen ? L"当前没有可定位的文档"
                                                       : L"尚未打开工作区");
        break;
    }
    return st;
}

std::vector<std::wstring> ValidateCommandRegistry() {
    std::vector<std::wstring> issues;
    std::set<int> cmds;
    std::set<std::wstring> ids;
    std::vector<std::pair<ShortcutKey, std::wstring>> defaults;
    for (const auto& def : CommandRegistry()) {
        if (def.cmd <= 0) issues.push_back(L"命令 ID 无效");
        if (!cmds.insert(def.cmd).second)
            issues.push_back(std::wstring(L"重复命令 ID：") + std::to_wstring(def.cmd));
        std::wstring id = ToLower(def.id ? def.id : L"");
        if (id.empty()) issues.push_back(L"命令缺少稳定 key：" + std::to_wstring(def.cmd));
        else if (!ids.insert(id).second) issues.push_back(L"重复命令 key：" + id);
        if (!def.label || !def.label[0])
            issues.push_back(L"命令缺少标题：" + (id.empty() ? std::to_wstring(def.cmd) : id));
        for (const auto& key : def.defaults) {
            if (!IsShortcutAllowed(key)) {
                issues.push_back(std::wstring(L"默认快捷键不可用：") + (def.label ? def.label : L"") +
                                 L" (" + ShortcutToString(key) + L")");
                continue;
            }
            for (const auto& used : defaults) {
                if (used.first == key) {
                    issues.push_back(std::wstring(L"重复默认快捷键：") + ShortcutToString(key) +
                                     L"（" + used.second + L" / " + (def.label ? def.label : L"") + L"）");
                }
            }
            defaults.push_back({ key, def.label ? def.label : L"" });
        }
    }
    return issues;
}

bool IsPaletteCommand(int cmd) {
    // Menu-only wrappers and redundant aliases stay out of the palette.
    switch (cmd) {
    case CMD_OPEN_MENU:
    case CMD_COMMAND_PALETTE:
    case CMD_SPLIT_MENU:
    case CMD_VIEW_MENU:
    case CMD_ENCODING:
    case CMD_APP_OPEN_SETTINGS:
        return false;
    default:
        return true;
    }
}
