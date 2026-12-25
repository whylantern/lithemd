#include "app.h"
#include "view.h"
#include "workspace_view.h"
#include "archive_window.h"
#include "render.h"
#include "document.h"
#include "export.h"
#include "colorpicker.h"
#include "overlay.h"
#include "i18n.h"
#include "dialogs.h"
#include "path_util.h"
#include "file_watch.h"
#include "file_policy.h"
#include "reading_positions.h"
#include "session_state.h"
#include "speech_reader.h"
#include "ui/drawer.h"
#include "ui/editor_pane.h"
#include "ui/flyout.h"
#include "ui/tutorial_overlay.h"
#include "ui/tutorial_catalog.h"
#include "ui/ui_anim.h"
#include "ui/ui_components.h"
#include "ui/ui_ids.h"
#include "ui/ui_tokens.h"
#include <commdlg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <memory>
#include <set>

namespace {

enum : int {
    CMD_OPEN = 1001,
    CMD_OPEN_MENU,
    CMD_REFRESH_WORKSPACE,
    CMD_LOCATE,
    CMD_RELOAD,
    CMD_PREVIEW,
    CMD_SOURCE,
    CMD_TOC,
    CMD_TOGGLE_ANNOTATIONS,
    CMD_THEME,
    CMD_SETTINGS,
    CMD_ZOOM_IN,
    CMD_ZOOM_OUT,
    CMD_ZOOM_RESET,
    CMD_JSON_EXPAND,
    CMD_JSON_COLLAPSE,
    CMD_CLOSE_TAB,
    CMD_INK,
    CMD_UNDO_INK,
    CMD_ENCODING,
    CMD_REDO_INK,
    CMD_COPY,
    CMD_SCROLL_UP,
    CMD_SCROLL_DOWN,
    CMD_SCROLL_LEFT,
    CMD_SCROLL_RIGHT,
    CMD_PAGE_UP,
    CMD_PAGE_DOWN,
    CMD_SCROLL_HOME,
    CMD_SCROLL_END,
    CMD_SAVE_NOTES,
    CMD_EDIT,
    CMD_EDIT_PREVIEW,
    CMD_TUTORIAL,
    CMD_TUTORIAL_LIST,
    CMD_CLEAR_ANNOTATIONS,
    CMD_PASTE_INK,
    CMD_DELETE_INK,
    CMD_GROUP_INK,
    CMD_UNGROUP_INK,
    CMD_HIGHLIGHT_PDF,
    CMD_FIND,
    CMD_FIND_NEXT,
    CMD_FIND_PREV,
    CMD_GOTO_PAGE,
    CMD_FIT_WIDTH,
    CMD_FIT_HEIGHT,
    CMD_FIT_PAGE,
    CMD_VIEW_MENU,
    CMD_TWO_PAGE,
    CMD_NEXT_TAB,
    CMD_PREV_TAB,
    CMD_FOCUS_TOOLBAR,
    CMD_EXPORT,
    CMD_OPEN_FOLDER,
    CMD_PATH,
    CMD_WORKSPACE,
    CMD_WORKSPACE_RAIL,
    CMD_WORKSPACE_EXPAND,
    CMD_WORKSPACE_HIDE,
    CMD_SPLIT,
    CMD_SPLIT_MENU,
    CMD_SPLIT_CURRENT,
    CMD_SPLIT_CHOOSE,
    CMD_READ_ALOUD,
    CMD_SPEECH_PAUSE,
    CMD_SPEECH_STOP,
    CMD_PRESENT,
    CMD_SPLIT_TAB_BASE = 1500,
    CMD_ENC_AUTO = 1200,
    CMD_ENC_UTF8,
    CMD_ENC_UTF16LE,
    CMD_ENC_UTF16BE,
    CMD_ENC_UTF32LE,
    CMD_ENC_UTF32BE,
    CMD_ENC_GB18030,
    CMD_ENC_GBK,
    CMD_ENC_BIG5,
    CMD_ENC_SHIFTJIS,
    CMD_ENC_EUCKR,
    CMD_ENC_WIN1252,
    CMD_ENC_WIN1251,
    CMD_ENC_WIN1250,
    CMD_ENC_LATIN1,
    CMD_ENC_ANSI,
    CMD_ENC_REDETECT,
    CMD_ENC_REPAIR,
    CMD_LANG_AUTO = 1300,
    CMD_LANG_ZH_CN,
    CMD_LANG_ZH_TW,
    CMD_LANG_JA,
    CMD_LANG_KO,
    CMD_LANG_WESTERN,
    CMD_APP_OPEN_SETTINGS = 1100,
    CMD_FULLSCREEN_INK
};

constexpr int kTabStripH = 38;   // Edge-like top tab strip
constexpr int kToolbarH = 48;    // Reader toolbar below the tab strip
constexpr int kChromeH = kTabStripH + kToolbarH;
constexpr int kStatusH = 28;
constexpr int kOutlineW = 256;
constexpr UINT kFileChangedMsg = WM_APP + 31;

float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool IsTextInputFocus(HWND hwnd) {
    if (!hwnd) return false;
    wchar_t cls[64]{};
    if (!GetClassNameW(hwnd, cls, 64)) return false;
    return _wcsicmp(cls, L"Edit") == 0 || _wcsicmp(cls, L"RichEdit20W") == 0 ||
           _wcsicmp(cls, L"RichEdit50W") == 0;
}

enum class CommandTarget {
    Global,       // Application-wide setting or action
    FocusedView,  // The document view that currently owns keyboard focus
    PrimaryTab,   // The document tab in the left/primary tab strip
    Workspace     // Folder workspace state
};

enum class CommandGate {
    Always,
    FocusedDoc,
    FocusedPath,
    PrimaryDoc,
    PrimaryTab,
    SourceCapable,
    EditCapable,
    EditPreview,
    SplitMenu,
    SpeechPlaying,
    ReadAloud,
    Paged,
    SearchablePaged,
    JsonDoc,
    CanAnnotate,
    AnnotationsDoc,
    OutlineCapable,
    Saveable,
    ExportDoc,
    WorkspaceOpen,
    WorkspaceAndPath
};

struct CommandDef {
    int cmd = 0;
    const wchar_t* id = L"";
    const wchar_t* label = L"";
    CommandTarget target = CommandTarget::Global;
    CommandGate gate = CommandGate::Always;
    bool navigation = false;
    bool shortcutEditable = false;
    std::vector<ShortcutKey> defaults;
};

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

// Single source of truth for command identity, display label, default shortcut,
// target view and availability. Toolbar, menus, shortcut editor and future
// command-palette/quick-pick surfaces must read from this table instead of
// keeping parallel command metadata.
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
                    false, true, { { ShortcutCtrl | ShortcutShift, 'E' } }),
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

using ShortcutCommandDef = CommandDef;

struct CommandState {
    bool applicable = true;
    bool enabled = true;
    std::wstring disabledReason;
};

// The keybinding editor keeps its historical, user-rebindable command subset
// and ordering; the data itself comes from CommandRegistry().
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

struct HeaderBtn {
    int cmd = 0;
    DRect rect;
    std::wstring text;
    std::wstring glyph;
    bool iconTop = false;
    bool active = false;
    bool enabled = true;
    bool dropdown = false;
    int priority = 50; // lower number = keep longer when the window is narrow
    std::wstring disabledReason;
};

std::wstring FitText(Canvas& c, const std::wstring& text, float size, bool bold, float maxWidth) {
    if (maxWidth <= 8) return L"";
    if (c.MeasureText(text, size, bold, false, 100000.0f, false) <= maxWidth) return text;
    std::wstring t = text;
    while (!t.empty()) {
        t.pop_back();
        std::wstring cand = t + L"…";
        if (c.MeasureText(cand, size, bold, false, 100000.0f, false) <= maxWidth) return cand;
    }
    return L"…";
}

HICON CreateGearIcon(int size) {
    if (size < 8 || size > 64) return nullptr;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HDC dc = CreateCompatibleDC(screen);
    if (screen) ReleaseDC(nullptr, screen);
    if (!color || !dc || !pixels) {
        if (color) DeleteObject(color);
        if (dc) DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, color);
    RECT rc{ 0, 0, size, size };
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &rc, black);
    DeleteObject(black);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT font = CreateFontW(-MulDiv(size, 82, 100), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe MDL2 Assets");
    HGDIOBJ oldFont = SelectObject(dc, font);
    DrawTextW(dc, L"\uE713", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBitmap);
    DeleteDC(dc);

    uint8_t* p = (uint8_t*)pixels;
    for (int i = 0; i < size * size; i++) {
        uint8_t alpha = std::max({ p[i * 4], p[i * 4 + 1], p[i * 4 + 2] });
        p[i * 4] = 0xED;
        p[i * 4 + 1] = 0x6F;
        p[i * 4 + 2] = 0x2F;
        p[i * 4 + 3] = alpha;
    }
    std::vector<uint8_t> maskBits((size_t)(((size + 15) / 16) * 2) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());
    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON icon = CreateIconIndirect(&info);
    if (mask) DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

HICON SettingsWindowIcon(bool small) {
    static HICON largeIcon = nullptr;
    static HICON smallIcon = nullptr;
    HICON& icon = small ? smallIcon : largeIcon;
    if (icon) return icon;
    icon = CreateGearIcon(small ? 16 : 32);
    if (!icon) {
        SHSTOCKICONINFO info{};
        info.cbSize = sizeof(info);
        UINT flags = SHGSI_ICON | (small ? SHGSI_SMALLICON : SHGSI_LARGEICON);
        if (SUCCEEDED(SHGetStockIconInfo(SIID_SETTINGS, flags, &info))) icon = info.hIcon;
    }
    if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
    return icon;
}

std::wstring BackgroundConfigDirectory(const Settings& settings) {
    std::wstring cfg = settings.configPath.empty() ? Settings::ResolveConfigPath() : settings.configPath;
    return PathDir(cfg);
}

std::wstring NewBackgroundId() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    uint64_t stamp = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    static uint64_t sequence = 0;
    sequence++;
    uint64_t value = stamp ^ ((uint64_t)GetCurrentProcessId() << 32) ^
                     (sequence * 0x9E3779B97F4A7C15ull);
    wchar_t text[32];
    swprintf(text, 32, L"%016llX", (unsigned long long)value);
    return text;
}

std::wstring BackgroundFileNameStem(const std::wstring& path) {
    std::wstring name = PathName(path);
    size_t dot = name.find_last_of(L'.');
    std::wstring stem = dot == std::wstring::npos ? name : name.substr(0, dot);
    for (auto& c : stem) {
        if (c < 32 || c == L'<' || c == L'>' || c == L':' || c == L'"' ||
            c == L'/' || c == L'\\' || c == L'|' || c == L'?' || c == L'*')
            c = L'_';
    }
    while (!stem.empty() && (stem.back() == L' ' || stem.back() == L'.')) stem.pop_back();
    if (stem.size() > 48) stem.resize(48);
    while (!stem.empty() && (stem.back() == L' ' || stem.back() == L'.')) stem.pop_back();
    if (stem.empty()) stem = L"background";
    return stem;
}

std::wstring BackgroundFileExtension(const std::wstring& path) {
    std::wstring ext = PathExt(path);
    bool valid = ext.size() >= 2 && ext.size() <= 12;
    for (size_t i = 1; valid && i < ext.size(); i++)
        if (!((ext[i] >= L'a' && ext[i] <= L'z') || (ext[i] >= L'0' && ext[i] <= L'9')))
            valid = false;
    return valid ? ext : L".img";
}

bool IsManagedBackground(const Settings& settings, const std::wstring& path, const std::wstring& id) {
    if (path.empty() || id.empty()) return false;
    std::wstring dir = ToLower(BackgroundConfigDirectory(settings));
    if (dir.empty() || ToLower(PathDir(path)) != dir) return false;
    return ToLower(PathName(path)).find(ToLower(id)) != std::wstring::npos;
}

void DeleteManagedBackground(const Settings& settings, const std::wstring& path, const std::wstring& id) {
    if (IsManagedBackground(settings, path, id)) DeleteFileW(path.c_str());
}

bool IsManagedBackgroundName(const std::wstring& name) {
    std::wstring lower = ToLower(name);
    std::wstring ext = PathExt(lower);
    if (ext != L".png" && ext != L".jpg" && ext != L".jpeg" && ext != L".jpe" &&
        ext != L".jfif" && ext != L".bmp" && ext != L".gif" && ext != L".tif" &&
        ext != L".tiff" && ext != L".webp" && ext != L".ico" && ext != L".img")
        return false;
    size_t dot = lower.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    size_t dash = lower.rfind(L'-', dot);
    if (dash == std::wstring::npos || dot - dash - 1 != 16) return false;
    for (size_t i = dash + 1; i < dot; i++) {
        wchar_t c = lower[i];
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return false;
    }
    return true;
}

void DeleteBackgroundCopiesInDir(const std::wstring& dir) {
    if (dir.empty() || !DirExists(dir)) return;
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW((PathJoin(dir, L"*")).c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (IsManagedBackgroundName(name)) {
            std::wstring full = PathJoin(dir, name);
            SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(full.c_str());
        }
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

bool CopyBackgroundToConfig(Settings& settings, const std::wstring& source, std::wstring& error) {
    error.clear();
    if (!FileExists(source)) {
        error = L"背景图片文件不存在。";
        return false;
    }
    if (!settings.backgroundImage.empty() && !settings.backgroundImageId.empty() &&
        _wcsicmp(source.c_str(), settings.backgroundImage.c_str()) == 0)
        return true;
    std::wstring dir = BackgroundConfigDirectory(settings);
    if (dir.empty() || !EnsureDir(dir)) {
        error = L"无法创建背景图片目录。";
        return false;
    }
    std::wstring stem = BackgroundFileNameStem(source);
    std::wstring ext = BackgroundFileExtension(source);
    for (int attempt = 0; attempt < 8; attempt++) {
        std::wstring id = NewBackgroundId();
        std::wstring target = PathJoin(dir, stem + L"-" + id + ext);
        if (FileExists(target)) continue;
        std::wstring part = target + L".part";
        DeleteFileW(part.c_str());
        if (!CopyFileW(source.c_str(), part.c_str(), FALSE)) {
            error = L"无法复制背景图片到配置目录。请检查配置目录写入权限。";
            return false;
        }
        if (!MoveFileExW(part.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(part.c_str());
            error = L"无法保存背景图片副本。";
            return false;
        }
        settings.backgroundImage = target;
        settings.backgroundImageId = id;
        return true;
    }
    error = L"无法生成唯一的背景图片 ID。";
    return false;
}

void SetDarkTitle(HWND hwnd, bool dark) {
    BOOL value = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &value, sizeof(value));
    DwmSetWindowAttribute(hwnd, 19, &value, sizeof(value));
    ApplyDarkWindowTheme(hwnd, dark);
}

std::wstring SourceTextForError(const std::wstring& path) {
    if (IsBlockedBinaryFile(path)) return L"";
    DocKind k = DetectKind(path, L"");
    if (IsBinaryKind(k)) return L"";
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) return L"";
    std::wstring enc;
    return NormalizeNewlines(DecodeBytes(bytes, enc));
}

bool SetRegString(HKEY root, const std::wstring& sub, const std::wstring& name, const std::wstring& value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(key, name.empty() ? nullptr : name.c_str(), 0, REG_SZ,
                            (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

bool SetRegEmpty(HKEY root, const std::wstring& sub, const std::wstring& name) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExW(key, name.c_str(), 0, REG_NONE, nullptr, 0);
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

std::vector<std::wstring> AssociationExtensions() {
    return { L".md", L".markdown", L".mdown", L".mkd", L".mdx", L".json", L".jsonc", L".ipynb",
             L".csv", L".tsv", L".txt", L".log", L".yml", L".yaml", L".xml", L".ini", L".toml",
             L".docx", L".doc", L".xlsx", L".xls", L".pdf", L".zip" };
}

bool DeleteRegValue(const std::wstring& sub, const std::wstring& name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;
    LONG r = RegDeleteValueW(key, name.empty() ? nullptr : name.c_str());
    RegCloseKey(key);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}

bool RegisterAssociations(const std::wstring& exe, const std::vector<std::wstring>& exts) {
    const std::wstring progId = L"LitheMD.Document";
    const std::wstring appKey = L"Software\\Classes\\Applications\\lithemd.exe";
    std::wstring quoted = L"\"" + exe + L"\" \"%1\"";
    bool ok = true;
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + progId, L"", L"LitheMD 文档");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + progId, L"FriendlyTypeName", L"LitheMD 文档");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + progId + L"\\DefaultIcon", L"", exe + L",0");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + progId + L"\\shell\\open\\command", L"", quoted);
    // Keep existing file associations working after the rename: the old
    // ProgID now launches lithemd.exe too.
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\openmd.Document", L"FriendlyTypeName", L"LitheMD 文档");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\openmd.Document\\DefaultIcon", L"", exe + L",0");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Classes\\openmd.Document\\shell\\open\\command", L"", quoted);
    DeleteRegValue(L"Software\\RegisteredApplications", L"openmd");
    ok &= SetRegString(HKEY_CURRENT_USER, appKey, L"FriendlyAppName", L"LitheMD");
    ok &= SetRegString(HKEY_CURRENT_USER, appKey + L"\\DefaultIcon", L"", exe + L",0");
    ok &= SetRegString(HKEY_CURRENT_USER, appKey + L"\\shell\\open\\command", L"", quoted);
    // Registering the executable itself makes Windows list LitheMD under
    // "Open with" even before any file-type selection is made.
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\lithemd.exe",
                       L"", exe);
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\lithemd.exe",
                       L"Path", PathDir(exe));
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\LitheMD\\Capabilities", L"ApplicationName", L"LitheMD");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\LitheMD\\Capabilities", L"ApplicationDescription",
                       L"轻量本地文档阅读器（Markdown / JSON / Office / PDF / 图片）");
    ok &= SetRegString(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"LitheMD",
                       L"Software\\LitheMD\\Capabilities");
    for (auto& ext : exts) {
        SetRegEmpty(HKEY_CURRENT_USER, L"Software\\Classes\\" + ext + L"\\OpenWithProgids", progId);
        SetRegEmpty(HKEY_CURRENT_USER, appKey + L"\\SupportedTypes", ext);
        HKEY cap = nullptr;
        std::wstring capKey = L"Software\\LitheMD\\Capabilities\\FileAssociations";
        if (RegCreateKeyExW(HKEY_CURRENT_USER, capKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &cap, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(cap, ext.c_str(), 0, REG_SZ, (const BYTE*)progId.c_str(),
                           (DWORD)((progId.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(cap);
        }
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

bool UnregisterAssociations(const std::vector<std::wstring>& exts) {
    const std::wstring progId = L"LitheMD.Document";
    const std::wstring appKey = L"Software\\Classes\\Applications\\lithemd.exe";
    const std::wstring oldProgId = L"openmd.Document";
    const std::wstring oldAppKey = L"Software\\Classes\\Applications\\openmd.exe";
    for (auto& ext : exts) {
        DeleteRegValue(L"Software\\Classes\\" + ext + L"\\OpenWithProgids", progId);
        DeleteRegValue(L"Software\\Classes\\" + ext + L"\\OpenWithProgids", oldProgId);
        DeleteRegValue(appKey + L"\\SupportedTypes", ext);
        DeleteRegValue(oldAppKey + L"\\SupportedTypes", ext);
        DeleteRegValue(L"Software\\LitheMD\\Capabilities\\FileAssociations", ext);
        DeleteRegValue(L"Software\\openmd\\Capabilities\\FileAssociations", ext);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

bool AssociationIsDefault(const std::wstring& ext) {
    std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" + ext + L"\\UserChoice";
    auto matches = [](const wchar_t* value) {
        return _wcsicmp(value, L"LitheMD.Document") == 0 || _wcsicmp(value, L"openmd.Document") == 0;
    };
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &h) == ERROR_SUCCESS) {
        wchar_t buf[512]{};
        DWORD type = 0, cb = sizeof(buf);
        LONG r = RegQueryValueExW(h, L"ProgId", nullptr, &type, (BYTE*)buf, &cb);
        RegCloseKey(h);
        if (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && matches(buf))
            return true;
    }
    key = L"Software\\Classes\\" + ext;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &h) == ERROR_SUCCESS) {
        wchar_t buf[512]{};
        DWORD type = 0, cb = sizeof(buf);
        LONG r = RegQueryValueExW(h, nullptr, nullptr, &type, (BYTE*)buf, &cb);
        RegCloseKey(h);
        if (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && matches(buf))
            return true;
    }
    return false;
}

std::wstring AssociationProbeFile(const std::wstring& ext) {
    std::wstring name = L"lithemd-association" + ext;
    std::wstring path = TempPath(name);
    if (!FileExists(path)) {
        std::string empty;
        std::vector<uint8_t> data;
        WriteFileBytes(path, data, nullptr);
    }
    return path;
}

bool LaunchAssociationUI() {
    IApplicationAssociationRegistrationUI* ui = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ApplicationAssociationRegistrationUI, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_IApplicationAssociationRegistrationUI,
                                  reinterpret_cast<void**>(&ui));
    if (FAILED(hr) || !ui) return false;
    hr = ui->LaunchAdvancedAssociationUI(L"LitheMD");
    ui->Release();
    return SUCCEEDED(hr);
}

std::vector<std::wstring> SelectedExtensions(const std::set<std::wstring>& selected) {
    std::vector<std::wstring> out;
    for (auto& ext : AssociationExtensions())
        if (selected.count(ext)) out.push_back(ext);
    return out;
}

// ================================================================ Shortcuts
class ShortcutWindow {
public:
    ShortcutWindow(Settings* settings, std::function<void()> changed, std::function<void()> closed)
        : settings_(settings), changed_(std::move(changed)), closed_(std::move(closed)) {}

    bool Create(HWND owner) {
        owner_ = owner;
        HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"LitheMdShortcuts";
        RegisterClassExW(&wc);
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        UINT dpi = GetDpiForWindow(owner);
        if (!dpi) dpi = 96;
        float sc = dpi / 96.0f;
        RECT rc{ 0, 0, (LONG)std::lround(700 * sc), (LONG)std::lround(680 * sc) };
        AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
        RECT orc{};
        GetWindowRect(owner, &orc);
        int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
        int ox = orc.left + ((orc.right - orc.left) - ww) / 2;
        int oy = orc.top + ((orc.bottom - orc.top) - wh) / 2;
        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            if (ox < work.left + 8) ox = work.left + 8;
            if (oy < work.top + 8) oy = work.top + 8;
            if (ox + ww > work.right - 8) ox = work.right - ww - 8;
            if (oy + wh > work.bottom - 8) oy = work.bottom - wh - 8;
        }
        hwnd_ = CreateWindowExW(0, L"LitheMdShortcuts", TranslateUi(L"快捷键").c_str(), style, ox, oy, ww, wh,
                                owner, nullptr, inst, this);
        if (!hwnd_) return false;
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd_);
        SetFocus(hwnd_);
        SetDarkTitle(hwnd_, settings_->dark);
        UpdateWindow(hwnd_);
        return true;
    }

    HWND hwnd() const { return hwnd_; }
    void Activate() {
        if (hwnd_) { ShowWindow(hwnd_, SW_RESTORE); SetForegroundWindow(hwnd_); SetFocus(hwnd_); }
    }
    void ApplyTheme() {
        if (hwnd_) { SetDarkTitle(hwnd_, settings_->dark); InvalidateRect(hwnd_, nullptr, FALSE); }
    }

private:
    struct Hit {
        int index = -1;
        DRect key;
        DRect reset;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        ShortcutWindow* self = (ShortcutWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (ShortcutWindow*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            self->hwnd_ = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return self->Handle(msg, wp, lp);
    }

    const ShortcutCommandDef* CommandAt(int index) const {
        auto& defs = ShortcutCommands();
        if (index < 0 || index >= (int)defs.size()) return nullptr;
        return &defs[(size_t)index];
    }

    std::wstring BindingText(const ShortcutCommandDef& def) const {
        auto keys = EffectiveShortcuts(*settings_, def);
        std::wstring text;
        for (auto& key : keys) {
            if (!text.empty()) text += L", ";
            text += ShortcutToString(key);
        }
        return text.empty() ? L"未绑定" : text;
    }

    bool IsCustom(const ShortcutCommandDef& def) const {
        return settings_->shortcuts.find(def.id) != settings_->shortcuts.end();
    }

    std::wstring ConflictText() const {
        std::vector<std::pair<ShortcutKey, std::wstring>> all;
        for (auto& def : ShortcutCommands()) {
            for (auto& key : EffectiveShortcuts(*settings_, def)) {
                for (auto& existing : all) {
                    if (existing.first == key) {
                        return L"重复绑定：" + existing.second + L" / " + def.label + L"（先到先得）";
                    }
                }
                all.push_back({ key, def.label });
            }
        }
        return L"";
    }

    void Paint() {
        Canvas c;
        if (!c.Begin(hwnd_, Palette::Get(settings_->theme))) return;
        c.SetTranslateUi(true);
        auto& p = c.palette();
        float w = c.widthDip(), h = c.heightDip();
        c.FillRect(0, 0, w, h, p.bg);
        hits_.clear();
        c.DrawText(L"快捷键", 24, 16, 300, 34, 23, p.fg, true);
        c.DrawText(L"点击按键框后直接按组合键录制；Esc 取消，Backspace 清除；重复绑定会被忽略。",
                   24, 48, w - 48, 20, 11.5f, p.muted);
        c.FillRect(24, 78, w - 48, 1, p.border);

        float colW = (w - 72) / 2;
        float xs[2] = { 24, 24 + colW + 24 };
        const wchar_t* titles[2] = { L"应用命令", L"文档导航" };
        for (int col = 0; col < 2; col++) {
            float baseY = 94;
            c.DrawText(titles[col], xs[col], baseY, colW, 22, 13, p.fg, true);
            float rowY = baseY + 26;
            auto& defs = ShortcutCommands();
            for (size_t ci = 0; ci < defs.size(); ci++) {
                auto& def = defs[ci];
                if ((col == 1) != def.navigation) continue;
                int index = (int)ci;
                float keyW = 138, resetW = 22;
                DRect label{ xs[col], rowY, colW - keyW - resetW - 16, 20 };
                DRect key{ xs[col] + colW - keyW - resetW - 4, rowY, keyW, 20 };
                DRect reset{ xs[col] + colW - resetW, rowY, resetW, 20 };
                hits_.push_back({ index, key, reset });
                bool custom = IsCustom(def);
                Color lc = custom ? p.accent : p.fg;
                c.DrawText(def.label, label.x, label.y, label.w, 20, 11.0f, lc, false, false,
                           DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                c.FillRound(key.x, key.y, key.w, key.h, 5, p.surface);
                c.StrokeRound(key.x, key.y, key.w, key.h, 5,
                              recording_ == index ? p.accent : p.border);
                std::wstring text = recording_ == index ? L"按组合键…" : BindingText(def);
                c.DrawText(FitText(c, text, 10.0f, false, key.w - 12), key.x + 6, key.y, key.w - 12,
                           20, 10.0f, recording_ == index ? p.accent : p.muted, false, false,
                           DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                c.DrawText(L"↺", reset.x, reset.y, reset.w, 20, 12, p.muted, false, false,
                           DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                rowY += 22;
            }
        }

        std::wstring notice = notice_;
        if (notice.empty()) notice = ConflictText();
        if (!notice.empty())
            c.DrawText(FitText(c, notice, 11.0f, false, w - 48), 24, h - 84, w - 48, 26, 11.0f,
                       settings_->dark ? HexColor(L"#D29922") : HexColor(L"#9A6700"), false, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        resetAll_ = { 24, h - 46, 132, 32 };
        close_ = { w - 118, h - 46, 94, 32 };
        c.StrokeRound(resetAll_.x, resetAll_.y, resetAll_.w, resetAll_.h, 7, p.border);
        c.DrawText(L"恢复全部默认", resetAll_.x, resetAll_.y, resetAll_.w, resetAll_.h, 11.5f, p.fg,
                   false, false, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        c.FillRound(close_.x, close_.y, close_.w, close_.h, 7, p.accent);
        c.DrawText(L"关闭", close_.x, close_.y, close_.w, close_.h, 12.0f, HexColor(L"#FFFFFF"), true,
                   false, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        c.End();
    }

    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            Paint();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            int hover = -1;
            for (auto& hit : hits_) {
                if (hit.key.Contains(x, y) || hit.reset.Contains(x, y)) { hover = hit.index; break; }
            }
            if (hover != hover_) {
                hover_ = hover;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            if (close_.Contains(x, y)) { DestroyWindow(hwnd_); return 0; }
            if (resetAll_.Contains(x, y)) {
                settings_->shortcuts.clear();
                settings_->Save();
                if (changed_) changed_();
                recording_ = -1;
                notice_ = L"已恢复全部默认快捷键。";
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            for (auto& hit : hits_) {
                if (hit.key.Contains(x, y)) {
                    recording_ = hit.index;
                    notice_.clear();
                    SetFocus(hwnd_);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return 0;
                }
                if (hit.reset.Contains(x, y)) {
                    auto* def = CommandAt(hit.index);
                    if (def) {
                        settings_->shortcuts.erase(def->id);
                        settings_->Save();
                        if (changed_) changed_();
                        notice_ = std::wstring(L"已恢复：") + def->label;
                        recording_ = -1;
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                    return 0;
                }
            }
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (recording_ < 0) return DefWindowProcW(hwnd_, msg, wp, lp);
            auto* def = CommandAt(recording_);
            if (!def) return 0;
            UINT vk = (UINT)wp;
            if (vk == VK_ESCAPE) {
                recording_ = -1;
                notice_.clear();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
                vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
                vk == VK_LWIN || vk == VK_RWIN || vk == VK_PROCESSKEY) {
                return 0;
            }
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= ShortcutCtrl;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= ShortcutAlt;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= ShortcutShift;
            if ((vk == VK_BACK || vk == VK_DELETE) && mods == 0) {
                settings_->shortcuts[def->id] = {};
                settings_->Save();
                if (changed_) changed_();
                recording_ = -1;
                notice_ = std::wstring(L"已清除：") + def->label;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            ShortcutKey key{ mods, vk };
            if (!IsShortcutAllowed(key)) {
                notice_ = L"该组合键不可用，请换一个。";
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            for (auto& other : ShortcutCommands()) {
                if (_wcsicmp(other.id, def->id) == 0) continue;
                for (auto& bound : EffectiveShortcuts(*settings_, other)) {
                    if (bound == key) {
                        notice_ = std::wstring(L"已被“") + other.label + L"”使用，请换一个。";
                        InvalidateRect(hwnd_, nullptr, FALSE);
                        return 0;
                    }
                }
            }
            settings_->shortcuts[def->id] = { key };
            settings_->Save();
            if (changed_) changed_();
            recording_ = -1;
            notice_ = std::wstring(L"已绑定：") + ShortcutToString(key);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd_);
            return 0;
        case WM_NCDESTROY:
            if (closed_) closed_();
            break;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    Settings* settings_ = nullptr;
    std::function<void()> changed_;
    std::function<void()> closed_;
    std::vector<Hit> hits_;
    DRect resetAll_;
    DRect close_;
    int recording_ = -1;
    int hover_ = -1;
    std::wstring notice_;
};

// ================================================================ Settings
class SettingsWindow {
public:
    SettingsWindow(Settings* settings, std::wstring currentFile, std::function<void()> changed,
                   std::function<void()> closed,
                   std::function<void(int)> command,
                   std::function<std::wstring()> encodingSummary,
                   std::function<bool()> encodingEnabled)
        : settings_(settings), currentFile_(std::move(currentFile)), changed_(std::move(changed)),
          closed_(std::move(closed)), command_(std::move(command)),
          encodingSummary_(std::move(encodingSummary)),
          encodingEnabled_(std::move(encodingEnabled)) {
        for (auto& ext : AssociationExtensions()) selectedExts_.insert(ext);
    }

    bool Create(HWND owner) {
        owner_ = owner;
        HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.hIcon = SettingsWindowIcon(false);
        wc.hIconSm = SettingsWindowIcon(true);
        wc.lpszClassName = L"LitheMdSettings";
        RegisterClassExW(&wc);
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME |
                      WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VSCROLL;
        UINT dpi = GetDpiForWindow(owner);
        if (!dpi) dpi = 96;
        float sc = dpi / 96.0f;
        RECT rc{ 0, 0, (LONG)std::lround(820 * sc), (LONG)std::lround(870 * sc) };
        AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
        int ww = rc.right - rc.left;
        int wh = rc.bottom - rc.top;
        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            ww = std::min(ww, (int)(work.right - work.left - 24));
            wh = std::min(wh, (int)(work.bottom - work.top - 24));
        }
        RECT orc{};
        GetWindowRect(owner, &orc);
        int ox = orc.left + ((orc.right - orc.left) - ww) / 2;
        int oy = orc.top + ((orc.bottom - orc.top) - wh) / 2;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            if (ox < work.left + 8) ox = work.left + 8;
            if (oy < work.top + 8) oy = work.top + 8;
            if (ox + ww > work.right - 8) ox = work.right - ww - 8;
            if (oy + wh > work.bottom - 8) oy = work.bottom - wh - 8;
        }
        hwnd_ = CreateWindowExW(0, L"LitheMdSettings", TranslateUi(L"设置").c_str(), style, ox, oy, ww, wh,
                                owner, nullptr, inst, this);
        if (!hwnd_) return false;
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, (LPARAM)SettingsWindowIcon(false));
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, (LPARAM)SettingsWindowIcon(true));
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            int maxH = (work.bottom - work.top) - 24;
            int maxW = (work.right - work.left) - 24;
            int newW = std::min((int)(wr.right - wr.left), maxW);
            int newH = std::min((int)(wr.bottom - wr.top), maxH);
            int newX = std::max((int)work.left + 8, std::min((int)wr.left, (int)work.right - newW - 8));
            int newY = std::max((int)work.top + 8, std::min((int)wr.top, (int)work.bottom - newH - 8));
            if (newW != wr.right - wr.left || newH != wr.bottom - wr.top ||
                newX != wr.left || newY != wr.top) {
                SetWindowPos(hwnd_, nullptr, newX, newY, newW, newH,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd_);
        SetDarkTitle(hwnd_, settings_->dark);
        UpdateWindow(hwnd_);
        return true;
    }

    HWND hwnd() const { return hwnd_; }
    void Activate() {
        if (hwnd_) { ShowWindow(hwnd_, SW_RESTORE); SetForegroundWindow(hwnd_); }
    }
    void SetTopmost(bool on) {
        if (hwnd_)
            SetWindowPos(hwnd_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    // Settings from the full-screen toolbar should land directly on the
    // full-screen section instead of the top of the long settings page.
    void FocusFullscreenSection() {
        scrollY_ = 1908.0f;
        if (hwnd_) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdateWindow(hwnd_);
        }
    }
    void ApplyTheme() {
        if (hwnd_) { SetDarkTitle(hwnd_, settings_->dark); InvalidateRect(hwnd_, nullptr, FALSE); }
        if (shortcutsWin_) shortcutsWin_->ApplyTheme();
    }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        SettingsWindow* self = (SettingsWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (SettingsWindow*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            self->hwnd_ = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return self->Handle(msg, wp, lp);
    }

    void AddBtn(int id, float x, float y, float w, float h, std::wstring text,
                bool primary = false, bool enabled = true) {
        Rect r{ x, y, w, h, id, std::move(text), primary, enabled };
        rects_.push_back(std::move(r));
    }

    bool HoverIsOn(int key) const {
        if (key >= 200000) return navHover_ == key - 200000;
        return hover_ == key - 100000;
    }
    float HoverLevel(int key) const {
        if (lithemd::ui::anim::ReducedMotion()) return HoverIsOn(key) ? 1.0f : 0.0f;
        auto it = hoverFades_.find(key);
        return it == hoverFades_.end() ? 0.0f : it->second;
    }
    void SyncHoverAnim() {
        if (!hwnd_) return;
        if (lithemd::ui::anim::ReducedMotion()) {
            hoverFades_.clear();
            if (hoverTimer_) { KillTimer(hwnd_, 1); hoverTimer_ = 0; }
            return;
        }
        if (hover_) hoverFades_.try_emplace(100000 + hover_, 0.0f);
        if (navHover_) hoverFades_.try_emplace(200000 + navHover_, 0.0f);
        if (!hoverFades_.empty() && !hoverTimer_) {
            hoverLast_ = GetTickCount64();
            hoverTimer_ = SetTimer(hwnd_, 1, 15, nullptr);
        }
    }
    void AdvanceHoverAnim() {
        if (!hoverTimer_ || !hwnd_) return;
        ULONGLONG now = GetTickCount64();
        float dt = std::min(0.05f, (now - hoverLast_) / 1000.0f);
        hoverLast_ = now;
        bool busy = false;
        for (auto it = hoverFades_.begin(); it != hoverFades_.end();) {
            float target = HoverIsOn(it->first) ? 1.0f : 0.0f;
            it->second = lithemd::ui::anim::Approach(
                it->second, target, dt, lithemd::ui::tokens::MotionHoverMs);
            if (std::abs(it->second - target) < 0.01f) {
                it->second = target;
                if (target <= 0.0f) { it = hoverFades_.erase(it); continue; }
            } else {
                busy = true;
            }
            ++it;
        }
        if (!busy) { KillTimer(hwnd_, 1); hoverTimer_ = 0; }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void Paint();
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void Click(int id);
    void BeginOpacityEdit();
    void CommitOpacityEdit(bool cancel);
    DRect OpacityValueRect() const;
    bool AllExtensionsSelected() const {
        for (auto& ext : AssociationExtensions())
            if (!selectedExts_.count(ext)) return false;
        return true;
    }

    struct Rect {
        float x, y, w, h;
        int id;
        std::wstring text;
        bool primary;
        bool enabled = true;
        bool Contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    };
    struct Check {
        std::wstring ext;
        DRect rect;
        int toolIndex = -1;
    };

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    std::unique_ptr<Canvas> canvas_;
    Settings* settings_ = nullptr;
    ShortcutWindow* shortcutsWin_ = nullptr;
    std::wstring currentFile_;
    std::function<void()> changed_;
    std::function<void()> closed_;
    std::function<void(int)> command_;
    std::function<std::wstring()> encodingSummary_;
    std::function<bool()> encodingEnabled_;
    std::vector<Rect> rects_;
    std::vector<Check> checks_;
    std::vector<Check> toolChecks_;
    std::set<std::wstring> selectedExts_;
    int hover_ = 0;
    std::map<int, float> hoverFades_;
    UINT_PTR hoverTimer_ = 0;
    ULONGLONG hoverLast_ = 0;
    float scrollY_ = 0.0f;
    bool navCollapsed_ = false;
    bool navHoverOpen_ = false;
    std::wstring settingsSearch_;
    bool searchFocused_ = false;
    DRect searchRect_;
    int navHover_ = 0;
    struct NavRow {
        int id = 0;       // anchor y for items, -1-group for headers, -100 collapse
        int group = -1;
        bool header = false;
        float y = 0;
        float h = 0;
        std::wstring label;
        std::wstring glyph;
    };
    std::vector<NavRow> navRows_;
    bool navExpanded_[4] = { true, true, true, true };
    float NavWidth() const { return navCollapsed_ ? 56.0f : 200.0f; }
    void BuildNavRows(float height);
    void PaintNav(Canvas& c, float width, float height);
    void DrawSettingsCards(Canvas& c, float width);
    void DrawSearch(Canvas& c, float width);
    bool HandleNavClick(float x, float y);
    float contentHeight_ = 2010.0f;
    std::wstring notice_;
    std::wstring pendingBackgroundDeletePath_;
    std::wstring pendingBackgroundDeleteId_;
    bool opacityEditing_ = false;
    bool opacityReplace_ = true;
    std::wstring opacityInput_;
    std::wstring opacityError_;
    bool aboutExpanded_ = false;
    DRect contributorLinkRect_;
    DRect contributorLinkRect2_;
};

void SettingsWindow::DrawSettingsCards(Canvas& c, float w) {
    if (w < 220.0f) return;
    static const float ranges[][2] = {
        { 84, 188 }, { 184, 592 }, { 588, 696 }, { 692, 868 },
        { 864, 1048 }, { 1042, 1570 }, { 1566, 1668 }, { 1662, 1920 },
        { 1916, 2336 }
    };
    auto& p = c.palette();
    for (auto& r : ranges) {
        float height = r[1] - r[0];
        if (height <= 0) continue;
        c.FillRound(12, r[0], w - 24, height, 8, p.surface);
        c.StrokeRound(12, r[0], w - 24, height, 8, p.border);
    }
}

void SettingsWindow::DrawSearch(Canvas& c, float w) {
    float bw = std::min(240.0f, std::max(160.0f, w - 48.0f));
    searchRect_ = { w - 24 - bw, 12, bw, 32 };
    auto& p = c.palette();
    c.FillRound(searchRect_.x, searchRect_.y, searchRect_.w, searchRect_.h,
                lithemd::ui::tokens::RadiusButton, p.bg);
    c.StrokeRound(searchRect_.x, searchRect_.y, searchRect_.w, searchRect_.h,
                  lithemd::ui::tokens::RadiusButton,
                  searchFocused_ ? p.accent : p.border);
    c.DrawIcon(L"\uE721", searchRect_.x + 8, searchRect_.y, 20, searchRect_.h, 11, p.muted);
    std::wstring text = settingsSearch_.empty() ? L"搜索设置" : settingsSearch_;
    if (searchFocused_) text += L"|";
    c.DrawText(text, searchRect_.x + 32, searchRect_.y, searchRect_.w - 40, searchRect_.h,
               11.5f, settingsSearch_.empty() ? p.muted : p.fg, false, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
}

void SettingsWindow::BuildNavRows(float height) {
    struct Item {
        int anchor;
        const wchar_t* label;
        const wchar_t* glyph;
    };
    struct Group {
        const wchar_t* label;
        const wchar_t* glyph;
        Item items[5];
        int count;
    };
    static const Group groups[4] = {
        { L"界面", L"\uE790", {
            { 94, L"外观", L"\uE790" },
            { 1576, L"阅读版式", L"\uE8A5" },
            { 1672, L"背景图片", L"\uE91B" },
        }, 3 },
        { L"编辑", L"\uE70F", {
            { 1052, L"文本与编码", L"\uE943" },
            { 768, L"快捷键", L"\uE765" },
            { 702, L"配置文件", L"\uE8B7" },
        }, 3 },
        { L"工具", L"\uE90F", {
            { 194, L"文件关联", L"\uE8B7" },
            { 598, L"画笔工具", L"\uE70F" },
            { 874, L"新建画布", L"\uE7C3" },
            { 1926, L"全屏笔迹", L"\uE740" },
        }, 4 },
        { L"关于", L"\uE946", {
            { 2340, L"许可与贡献", L"\uE946" },
            { -200, L"教程", L"\uE897" },
        }, 2 },
    };

    navRows_.clear();
    float y = 64.0f;
    bool searching = !settingsSearch_.empty();
    auto itemMatches = [&](const wchar_t* label) {
        if (ContainsI(label, settingsSearch_)) return true;
        static const struct { const wchar_t* label; const wchar_t* words; } aliases[] = {
            { L"外观", L"主题 深色 浅色 字号 滚轮 缩放" },
            { L"阅读版式", L"字体 字号 宽度 行距 缩放" },
            { L"背景图片", L"背景 图片 透明度 填充 裁剪" },
            { L"文本与编码", L"编码 文本 语言 乱码" },
            { L"快捷键", L"快捷键 键盘 绑定" },
            { L"配置文件", L"配置 路径 文件夹" },
            { L"文件关联", L"关联 默认应用 扩展名" },
            { L"画笔工具", L"画笔 荧光笔 工具" },
            { L"新建画布", L"画布 尺寸 背景色" },
            { L"全屏笔迹", L"全屏 批注 工具栏 橡皮" },
            { L"许可与贡献", L"许可 许可证 贡献者 License" },
            { L"教程", L"教程 上手 引导" },
        };
        for (auto& alias : aliases) {
            if (_wcsicmp(label, alias.label) == 0)
                return ContainsI(alias.words, settingsSearch_);
        }
        return false;
    };
    for (int g = 0; g < 4; ++g) {
        bool groupMatches = searching && ContainsI(groups[g].label, settingsSearch_);
        std::vector<int> matches;
        for (int i = 0; i < groups[g].count; ++i) {
            if (!searching || groupMatches || itemMatches(groups[g].items[i].label))
                matches.push_back(i);
        }
        if (searching && matches.empty()) continue;

        NavRow header;
        header.id = -1 - g;
        header.group = g;
        header.header = true;
        header.y = y;
        header.h = 34.0f;
        header.label = groups[g].label;
        header.glyph = groups[g].glyph;
        navRows_.push_back(header);
        y += 34.0f;
        bool expanded = !searching ? navExpanded_[g] : true;
        if (expanded && (!navCollapsed_ || navHoverOpen_)) {
            for (int i : matches) {
                NavRow item;
                item.id = groups[g].items[i].anchor;
                item.group = g;
                item.header = false;
                item.y = y;
                item.h = 30.0f;
                item.label = groups[g].items[i].label;
                item.glyph = groups[g].items[i].glyph;
                navRows_.push_back(item);
                y += 30.0f;
            }
        }
        y += 6.0f;
    }
    {
        NavRow collapse;
        collapse.id = -100;
        collapse.group = -1;
        collapse.header = true;
        collapse.y = std::max(y + 8.0f, height - 44.0f);
        collapse.h = 32.0f;
        collapse.label = navCollapsed_ ? L"" : L"收起侧栏";
        collapse.glyph = navCollapsed_ ? L"\uE76C" : L"\uE76B";
        navRows_.push_back(collapse);
    }
}

void SettingsWindow::PaintNav(Canvas& c, float width, float height) {
    auto& p = c.palette();
    bool rail = width <= 56.5f;
    c.FillRect(0, 0, width, height, p.surface);
    c.FillRect(width - 1, 0, 1, height, p.border);
    if (!rail) {
        c.DrawText(L"LitheMD", 16, 16, width - 32, 22, 13, p.muted, true);
        c.DrawText(L"设置", 16, 36, width - 32, 24, 15, p.fg, true);
    } else {
        c.DrawText(L"md", 0, 16, width, 28, 12, p.accent, true, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    BuildNavRows(height);
    int activeAnchor = 0;
    int firstItem = 0;
    for (auto& row : navRows_) {
        if (!row.header && row.id > 0) {
            if (firstItem == 0) firstItem = row.id;
            if (row.id <= (int)std::lround(scrollY_) + 40 && row.id > activeAnchor) {
                activeAnchor = row.id;
            }
        }
    }
    if (activeAnchor == 0) activeAnchor = firstItem;

    for (auto& row : navRows_) {
        float hv = HoverLevel(200000 + row.id);
        bool active = !row.header && row.id == activeAnchor;
        float rx = 8.0f;
        float rw = width - 16.0f;
        if (active) c.FillRound(rx, row.y + 2, rw, row.h - 4, 6, p.accentSoft);
        else if (hv > 0.01f) {
            Color bg = p.hover;
            bg.a *= hv;
            c.FillRound(rx, row.y + 2, rw, row.h - 4, 6, bg);
        }
        if (active) c.FillRound(4, row.y + 7, 3, row.h - 14, 1.5f, p.accent);

        float iconX = rail ? (width - 18.0f) * 0.5f : 18.0f;
        c.DrawIcon(row.glyph, iconX, row.y + (row.h - 16.0f) * 0.5f, 16, 16, 12,
                   active ? p.accent : (row.header ? p.fg : p.muted));
        if (!rail) {
            c.DrawText(row.label, 42, row.y, width - 66, row.h,
                       lithemd::ui::tokens::FontBodySm,
                       active ? p.accent : (row.header ? p.fg : p.muted), row.header,
                       false, DWRITE_TEXT_ALIGNMENT_LEADING,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            if (row.header && row.id != -100) {
                c.DrawText(navExpanded_[row.group] ? L"▾" : L"▸", width - 28, row.y,
                           16, row.h, 10, p.muted, false, false,
                           DWRITE_TEXT_ALIGNMENT_CENTER,
                           DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
        }
    }
    if (!settingsSearch_.empty() && !rail) {
        bool hasResult = false;
        for (auto& row : navRows_)
            if (!row.header && (row.id > 0 || row.id == -200)) { hasResult = true; break; }
        if (!hasResult) {
            c.DrawText(L"无匹配设置", 16, 64, width - 32, 28, 11.5f, p.muted);
        }
    }
}

bool SettingsWindow::HandleNavClick(float x, float y) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = GetDpiForWindow(hwnd_) / 96.0f;
    BuildNavRows(rc.bottom / scale);
    for (auto& row : navRows_) {
        if (y < row.y || y >= row.y + row.h) continue;
        if (row.id == -100) {
            navCollapsed_ = !navCollapsed_;
        } else if (row.header) {
            if (navCollapsed_) {
                navCollapsed_ = false;
                navExpanded_[row.group] = true;
            } else {
                navExpanded_[row.group] = !navExpanded_[row.group];
            }
        } else if (row.id == -200) {
            if (command_) command_(CMD_TUTORIAL_LIST);
        } else if (row.id > 0) {
            scrollY_ = std::max(0.0f, (float)row.id - 24.0f);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    return false;
}

void SettingsWindow::Paint() {
    if (!canvas_) canvas_ = std::make_unique<Canvas>();
    const float aboutY = 2340.0f;
    float footerY = aboutY + 48.0f;
    if (aboutExpanded_) footerY += 400.0f + 12.0f + 146.0f + 12.0f;
    contentHeight_ = footerY + 36.0f + 900.0f;
    UINT dpi = GetDpiForWindow(hwnd_);
    if (!dpi) dpi = 96;
    float sc = dpi / 96.0f;
    RECT client{};
    GetClientRect(hwnd_, &client);
    float clientH = (client.bottom - client.top) / sc;
    float maxScroll = std::max(0.0f, contentHeight_ - clientH);
    scrollY_ = Clampf(scrollY_, 0.0f, maxScroll);
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = (int)std::lround(contentHeight_ * sc);
    si.nPage = (int)std::lround(clientH * sc);
    si.nPos = (int)std::lround(scrollY_ * sc);
    // Scrollbar visibility changes client geometry. Finish that before the
    // render target begins drawing; doing it mid-frame can invalidate the
    // target between BeginDraw and EndDraw.
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
    ShowScrollBar(hwnd_, SB_VERT, maxScroll > 0.5f);

    Canvas& c = *canvas_;
    if (!c.Begin(hwnd_, Palette::Get(settings_->theme))) return;
    c.SetTranslateUi(true);
    auto& p = c.palette();
    float fullW = c.widthDip();
    float navW = NavWidth();
    float w = std::max(320.0f, fullW - navW);
    float h = c.heightDip();
    c.SetTransform(navW, -scrollY_);
    rects_.clear();
    checks_.clear();
    DrawSettingsCards(c, w);
    c.DrawText(L"设置", 24, 16, 300, 34, 23, p.fg, true);
    c.FillRect(24, 78, w - 48, 1, p.border);
    DrawSearch(c, w);

    c.DrawText(L"外观", 24, 94, 120, 22, 13, p.fg, true);
    AddBtn(40, 24, 122, 84, 36, L"蓝白", settings_->theme == L"blue");
    AddBtn(41, 116, 122, 84, 36, L"深色", settings_->theme == L"dark");
    AddBtn(42, 208, 122, 84, 36, L"暖纸", settings_->theme == L"warm");
    AddBtn(43, 300, 122, 84, 36, L"护眼", settings_->theme == L"green");

    c.DrawText(L"滚轮速度", 410, 94, 160, 22, 13, p.fg, true);
    AddBtn(3, 410, 122, 38, 36, L"−");
    c.StrokeRound(452, 122, 80, 36, 6, p.border);
    c.DrawText(std::to_wstring(settings_->wheelStep), 452, 122, 80, 36, 14, p.fg, true, false,
               DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    AddBtn(4, 540, 122, 38, 36, L"+");
    c.DrawText(L"每格滚动 " + std::to_wstring(settings_->wheelStep) + L" 行", 410, 164, 170, 16, 10.5f, p.muted);

    c.FillRect(24, 180, w - 48, 1, p.border);
    c.DrawText(L"文件关联与默认应用", 24, 194, 300, 22, 13, p.fg, true);

    bool allSelected = AllExtensionsSelected();
    DRect allRect{ w - 100, 190, 82, 24 };
    checks_.push_back({ L"*", allRect });
    c.FillRound(allRect.x + 1, allRect.y + 4, 14, 14, 3, allSelected ? p.accent : p.bg);
    c.StrokeRound(allRect.x + 1, allRect.y + 4, 14, 14, 3, allSelected ? p.accent : p.border);
    if (allSelected)
        c.DrawText(L"✓", allRect.x + 1, allRect.y + 3, 14, 14, 10.5f, HexColor(L"#FFFFFF"), true, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    c.DrawText(L"全选", allRect.x + 22, allRect.y, 56, 24, 11.5f,
               allSelected ? p.fg : p.muted, false, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    std::vector<std::wstring> exts = AssociationExtensions();
    for (size_t i = 0; i < exts.size(); i++) {
        float cx = 24 + (float)(i % 3) * 190.0f;
        float cy = 268 + (float)(i / 3) * 23.0f;
        DRect r{ cx, cy, 180, 22 };
        checks_.push_back({ exts[i], r });
        bool selected = selectedExts_.count(exts[i]) != 0;
        bool isDefault = AssociationIsDefault(exts[i]);
        Color border = selected ? p.accent : p.border;
        c.FillRound(cx + 1, cy + 4, 14, 14, 3, selected ? p.accent : p.bg);
        c.StrokeRound(cx + 1, cy + 4, 14, 14, 3, border);
        if (selected)
            c.DrawText(L"✓", cx + 1, cy + 3, 14, 14, 10.5f, HexColor(L"#FFFFFF"), true, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        c.DrawText(exts[i], cx + 22, cy, 116, 22, 11.5f, selected ? p.fg : p.muted, false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        if (isDefault)
            c.DrawText(L"默认", cx + 136, cy, 40, 22, 9.5f, p.accent, false, false,
                       DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }

    AddBtn(5, 24, 466, 124, 34, L"加入打开方式");
    AddBtn(6, 156, 466, 112, 34, L"取消注册");
    AddBtn(7, 276, 466, 122, 34, L"申请默认应用");
    AddBtn(8, 406, 466, 140, 34, L"Windows 默认应用");
    AddBtn(9, 24, 508, 244, 34, L"取消选中格式的默认应用");
    if (!notice_.empty())
        c.DrawText(notice_, 24, 548, w - 48, 34, 11,
                   settings_->dark ? HexColor(L"#3FB950") : HexColor(L"#1A7F37"), false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);

    c.FillRect(24, 588, w - 48, 1, p.border);
    c.DrawText(L"画笔工具按钮", 24, 598, 220, 22, 13, p.fg, true);
    const wchar_t* toolLabels[] = { L"笔", L"擦", L"线", L"箭", L"框", L"圆", L"字" };
    const int toolOrder[] = { 0, 2, 3, 4, 5, 6 }; // select and eraser are pinned
    toolChecks_.clear();
    for (int k = 0; k < 6; k++) {
        int i = toolOrder[k];
        float cx = 24 + k * 80.0f;
        DRect r{ cx, 650, 74, 24 };
        toolChecks_.push_back({ L"", r, i });
        bool selected = (settings_->inkToolsVisible & (1 << i)) != 0;
        c.FillRound(cx + 1, 654, 14, 14, 3, selected ? p.accent : p.bg);
        c.StrokeRound(cx + 1, 654, 14, 14, 3, selected ? p.accent : p.border);
        if (selected)
            c.DrawText(L"✓", cx + 1, 653, 14, 14, 10.5f, HexColor(L"#FFFFFF"), true, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        c.DrawText(toolLabels[i], cx + 22, 646, 48, 24, 11.5f, selected ? p.fg : p.muted, false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }

    c.FillRect(24, 690, w - 48, 1, p.border);
    c.DrawText(L"配置文件", 24, 702, 160, 22, 13, p.fg, true);
    std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath;
    c.FillRound(24, 726, w - 48, 34, 6, p.surface);
    c.StrokeRound(24, 726, w - 48, 34, 6, p.border);
    c.DrawText(FitText(c, cfg, 11.0f, false, w - 76), 34, 726, w - 76, 34, 11.0f, p.fg, false, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    AddBtn(10, 24, 768, 86, 32, L"打开");
    AddBtn(11, 118, 768, 86, 32, L"复制路径");
    AddBtn(12, 212, 768, 86, 32, L"定位");
    AddBtn(16, 306, 768, 96, 32, L"复制配置");
    AddBtn(17, 410, 768, 96, 32, L"快捷键");

    c.FillRect(24, 862, w - 48, 1, p.border);
    c.DrawText(L"新建画布", 24, 874, 220, 22, 13, p.fg, true);
    c.DrawText(L"默认 " + std::to_wstring(settings_->canvasWidth) + L" × " +
               std::to_wstring(settings_->canvasHeight),
               24, 898, w - 48, 20, 11.5f, p.muted);
    AddBtn(20, 24, 924, 94, 34, L"1024 × 1024");
    AddBtn(21, 126, 924, 94, 34, L"2048 × 2048");
    AddBtn(22, 228, 924, 94, 34, L"4096 × 4096");
    AddBtn(23, 340, 924, 88, 34, L"白色背景");
    AddBtn(24, 436, 924, 88, 34, L"黑色背景");

    c.FillRect(24, 1040, w - 48, 1, p.border);
    c.DrawText(L"文本与编码", 24, 1052, 220, 22, 13, p.fg, true);
    bool encOk = !encodingEnabled_ || encodingEnabled_();
    std::wstring encSummary = encodingSummary_ ? encodingSummary_() : L"当前没有活动文档";
    c.DrawText(encSummary, 24, 1076, w - 48, 38, 11.5f, p.muted, false, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
    AddBtn(30, 24, 1120, 96, 32, L"自动检测", false, encOk);
    AddBtn(31, 128, 1120, 96, 32, L"重新检测", false, encOk);
    AddBtn(32, 232, 1120, 96, 32, L"修复乱码", false, encOk);

    const wchar_t* encLabels[] = {
        L"UTF-8", L"UTF-16 LE", L"UTF-16 BE", L"UTF-32 LE", L"UTF-32 BE",
        L"GB18030", L"GBK", L"Big5", L"Shift-JIS", L"EUC-KR",
        L"Windows-1252", L"Windows-1251", L"Windows-1250", L"Latin-1", L"ANSI"
    };
    for (int i = 0; i < 15; i++) {
        float x = 24 + (i % 4) * 144.0f;
        float y = 1168 + (i / 4) * 36.0f;
        AddBtn(100 + i, x, y, 132, 32, encLabels[i], false, encOk);
    }

    c.DrawText(L"文档语言", 24, 1328, 160, 20, 11.5f, p.fg, true);
    const wchar_t* langLabels[] = { L"自动", L"简体中文", L"繁体中文", L"日文", L"韩文", L"西文" };
    for (int i = 0; i < 6; i++)
        AddBtn(200 + i, 24 + i * 94.0f, 1352, 86, 32, langLabels[i], false, encOk);

    c.DrawText(L"界面语言", 24, 1404, 160, 20, 11.5f, p.fg, true);
    const auto& uiLangs = UiLanguages();
    for (size_t i = 0; i < uiLangs.size() && i < 10; i++) {
        bool selected = _wcsicmp(uiLangs[i].code.c_str(), settings_->uiLanguage.c_str()) == 0;
        float x = 24 + (float)(i % 5) * 112.0f;
        float y = 1428 + (float)(i / 5) * 40.0f;
        AddBtn(300 + (int)i, x, y, 104, 32, uiLangs[i].name, selected);
    }
    AddBtn(33, 24, 1512, 116, 32, L"翻译文件夹");
    AddBtn(34, 148, 1512, 116, 32, L"重新扫描");

    c.FillRect(24, 1564, w - 48, 1, p.border);
    c.DrawText(L"阅读版式", 24, 1576, 220, 22, 13, p.fg, true);
    AddBtn(57, std::max(24.0f, w - 244.0f), 1570, 214, 30,
           settings_->restoreSession ? L"启动恢复上次会话：开" : L"启动恢复上次会话：关",
           settings_->restoreSession);
    c.DrawText(L"字号", 24, 1606, 60, 20, 11.5f, p.muted);
    AddBtn(50, 64, 1600, 34, 32, L"A−");
    c.StrokeRound(104, 1600, 78, 32, 6, p.border);
    c.DrawText(std::to_wstring((int)std::lround(settings_->fontScale * 100)) + L"%",
               104, 1600, 78, 32, 11.5f, p.fg, true, false,
               DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    AddBtn(52, 188, 1600, 34, 32, L"A+");
    c.DrawText(L"正文宽度", 238, 1606, 76, 20, 11.5f, p.muted);
    AddBtn(53, 318, 1600, 60, 32, L"窄", false, settings_->contentWidth <= 760);
    AddBtn(54, 384, 1600, 70, 32, L"适中", false,
           settings_->contentWidth > 760 && settings_->contentWidth <= 940);
    AddBtn(55, 460, 1600, 60, 32, L"宽", false,
           settings_->contentWidth > 940 && settings_->contentWidth <= 1120);
    AddBtn(56, 526, 1600, 70, 32, L"超宽", false, settings_->contentWidth > 1120);

    c.FillRect(24, 1660, w - 48, 1, p.border);
    c.DrawText(L"背景图片", 24, 1672, 300, 22, 13, p.fg, true);
    std::wstring background = settings_->backgroundImage;
    if (background.empty()) background = L"未设置背景图片";
    else if (!FileExists(background)) background += L"（文件不存在）";
    background = FitText(c, background, 10.5f, false, w - 76);
    c.FillRound(24, 1698, w - 48, 30, 6, p.surface);
    c.StrokeRound(24, 1698, w - 48, 30, 6, p.border);
    c.DrawText(background, 34, 1698, w - 76, 30, 10.5f, p.fg, false, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    AddBtn(60, 24, 1738, 132, 34, L"选择图片");
    AddBtn(61, 164, 1738, 104, 34, L"清除");
    c.DrawText(L"背景不透明度", 300, 1744, 120, 20, 11.5f, p.fg, true);
    int opacity = std::clamp(settings_->backgroundOpacity,
                            Settings::MinBackgroundOpacity, Settings::MaxBackgroundOpacity);
    AddBtn(62, 424, 1738, 34, 34, L"−", false, opacity > Settings::MinBackgroundOpacity);
    AddBtn(68, 462, 1738, 70, 34, L"");
    AddBtn(63, 536, 1738, 34, 34, L"+", false, opacity < Settings::MaxBackgroundOpacity);
    int fit = std::clamp(settings_->backgroundFit,
                         Settings::MinBackgroundFit, Settings::MaxBackgroundFit);
    c.DrawText(L"填充方式", 24, 1786, 80, 20, 11.5f, p.fg, true);
    AddBtn(64, 104, 1780, 96, 32, L"铺满裁剪", fit == 0);
    AddBtn(65, 208, 1780, 96, 32, L"完整显示", fit == 1);
    AddBtn(66, 312, 1780, 80, 32, L"拉伸", fit == 2);
    AddBtn(67, 400, 1780, 80, 32, L"平铺", fit == 3);
    int anchor = std::clamp(settings_->backgroundAnchor,
                            Settings::MinBackgroundAnchor, Settings::MaxBackgroundAnchor);
    c.DrawText(L"裁剪位置", 24, 1828, 80, 20, 11.5f, p.fg, true);
    const wchar_t* anchorLabels[] = { L"左上", L"上", L"右上", L"左", L"中", L"右", L"左下", L"下", L"右下" };
    for (int i = 0; i < 9; i++)
        AddBtn(70 + i, 104 + i * 52.0f, 1822, 46, 32, anchorLabels[i], anchor == i);
    if (!opacityError_.empty())
        c.DrawText(opacityError_, 24, 1866, w - 48, 18, 10.5f, p.danger);
    else
        c.DrawText(L"5% – 60%，默认 15%；位置仅在铺满裁剪时生效", 24, 1866, w - 48, 18, 10.5f, p.muted);
    c.DrawText(L"选择后复制到配置目录并生成 ID，原图移动或删除不影响背景", 24, 1884, w - 48, 18, 10.5f, p.muted);
    c.FillRect(24, 1914, w - 48, 1, p.border);
    c.DrawText(L"全屏笔迹", 24, 1926, 220, 22, 13, p.fg, true);
    c.DrawText(L"桌面最上层临时批注，不修改文件；返回或 Esc 退出并清理笔迹。", 24, 1950, w - 48, 18, 11, p.muted);
    c.DrawText(L"工具栏位置", 24, 1986, 80, 24, 11.5f, p.fg, true);
    AddBtn(90, 110, 1980, 76, 32, L"底部", !settings_->fullscreenToolbarTop);
    AddBtn(91, 194, 1980, 76, 32, L"顶部", settings_->fullscreenToolbarTop);
    c.DrawText(L"颜色槽", 24, 2026, 80, 20, 11.5f, p.fg, true);
    c.DrawText(L"点击箭头切换共享调色盘中的颜色", 110, 2026, w - 140, 20, 10.5f, p.muted);
    if (settings_->inkPresets.empty()) settings_->inkPresets = DefaultInkPresets();
    settings_->NormalizeInkPresets();
    for (int slot = 0; slot < 3; slot++) {
        float y = 2048 + slot * 32.0f;
        c.DrawText(L"槽 " + std::to_wstring(slot + 1), 24, y, 44, 26, 11.5f, p.fg, false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        int idx = slot < (int)settings_->fullscreenInkPresets.size()
                      ? settings_->fullscreenInkPresets[(size_t)slot] : 0;
        idx = std::clamp(idx, 0, (int)settings_->inkPresets.size() - 1);
        Color col = settings_->inkPresets[(size_t)idx];
        c.FillCircle(88, y + 13, 9, col);
        c.DrawEllipse(88, y + 13, 9, 9, p.border, 1.0f);
        AddBtn(92 + slot * 2, 110, y, 26, 26, L"‹");
        AddBtn(93 + slot * 2, 142, y, 26, 26, L"›");
        c.DrawText(ColorToHex(col), 180, y, 120, 26, 10.5f, p.muted, false, true,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
    c.DrawText(L"画笔大小", 24, 2158, 80, 24, 11.5f, p.fg, true);
    AddBtn(98, 110, 2152, 30, 30, L"−", false,
           settings_->fullscreenPenWidth > Settings::MinFullscreenPenWidth);
    c.StrokeRound(146, 2152, 50, 30, 6, p.border);
    c.DrawText(std::to_wstring(settings_->fullscreenPenWidth), 146, 2152, 50, 30, 12, p.fg, true,
               false, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    AddBtn(99, 202, 2152, 30, 30, L"+", false,
           settings_->fullscreenPenWidth < Settings::MaxFullscreenPenWidth);
    c.DrawText(L"橡皮大小", 24, 2198, 80, 24, 11.5f, p.fg, true);
    AddBtn(400, 110, 2192, 30, 30, L"−", false,
           settings_->fullscreenEraserSize > Settings::MinFullscreenEraserSize);
    c.StrokeRound(146, 2192, 50, 30, 6, p.border);
    c.DrawText(std::to_wstring(settings_->fullscreenEraserSize), 146, 2192, 50, 30, 12, p.fg, true,
               false, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    AddBtn(401, 202, 2192, 30, 30, L"+", false,
           settings_->fullscreenEraserSize < Settings::MaxFullscreenEraserSize);
    AddBtn(402, 24, 2236, 230, 32,
           settings_->fullscreenTwoFingerPan ? L"双指平移：开启" : L"双指平移：关闭",
           settings_->fullscreenTwoFingerPan);
    c.DrawText(L"仅影响滚轮/触控板手势，不会画出笔迹", 266, 2242, w - 300, 20, 10.5f, p.muted);
    c.FillRect(24, 2284, w - 48, 1, p.border);
    AddBtn(13, 24, 2298, 120, 34, L"恢复默认");
    AddBtn(14, 152, 2298, 132, 34, L"清空本地数据");
    AddBtn(15, w - 118, 2298, 94, 34, L"关闭", true);

    AddBtn(80, 24, aboutY, w - 48, 34, L"许可与贡献者");
    if (aboutExpanded_) {
        float cardX = 24, cardW = w - 48;
        float licenseY = aboutY + 48.0f;
        c.FillRound(cardX, licenseY, cardW, 400, 10, p.surface);
        c.StrokeRound(cardX, licenseY, cardW, 400, 10, p.border);
        c.DrawText(L"License", cardX + 16, licenseY + 14, 200, 22, 13, p.fg, true);
        static const wchar_t* licenseText = LR"LIC(MIT License

Copyright (c) 2026 LitheMD contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.)LIC";
        c.DrawText(licenseText, cardX + 16, licenseY + 42, cardW - 32, 342, 10.5f,
                   p.muted, false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
        float contributorY = licenseY + 412.0f;
        c.FillRound(cardX, contributorY, cardW, 146, 10, p.surface);
        c.StrokeRound(cardX, contributorY, cardW, 146, 10, p.border);
        c.DrawText(L"Contributor", cardX + 16, contributorY + 14, 220, 22, 13, p.fg, true);
        c.DrawText(L"Bright_lantern", cardX + 16, contributorY + 42, 260, 22, 13,
                   p.fg, true, false);
        contributorLinkRect_ = { cardX + 16, contributorY + 64, 280, 22 };
        c.DrawText(L"GitHub  @whylantern", contributorLinkRect_.x, contributorLinkRect_.y,
                   contributorLinkRect_.w, contributorLinkRect_.h, 11.5f, p.accent,
                   false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        c.DrawText(L"Shenyun-Z", cardX + 16, contributorY + 90, 260, 22, 13,
                   p.fg, true, false);
        contributorLinkRect2_ = { cardX + 16, contributorY + 112, 280, 22 };
        c.DrawText(L"GitHub  @Shenyun-Z", contributorLinkRect2_.x, contributorLinkRect2_.y,
                   contributorLinkRect2_.w, contributorLinkRect2_.h, 11.5f, p.accent,
                   false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    } else {
        contributorLinkRect_ = DRect{};
        contributorLinkRect2_ = DRect{};
    }
    std::wstring footer = std::wstring(L"LitheMD ") + kAppVersion +
                          L"  ·  MIT License  ·  © 2026 LitheMD";
    c.DrawText(footer, 24, footerY, w - 48, 18, 10, p.muted, false, false,
               DWRITE_TEXT_ALIGNMENT_CENTER);

    for (auto& r : rects_) {
        if (r.enabled) {
            float hv = HoverLevel(100000 + r.id);
            if (hv > 0.01f) {
                Color bg = p.hover;
                bg.a *= hv;
                c.FillRound(r.x, r.y, r.w, r.h, 7, bg);
            }
        }
        if (r.id == 68) {
            c.StrokeRound(r.x, r.y, r.w, r.h, 7, p.border);
            std::wstring shown = opacityEditing_
                ? opacityInput_ + L"|"
                : std::to_wstring(opacity) + L"%";
            c.DrawText(shown, r.x, r.y, r.w, r.h, 12, p.fg, true, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            continue;
        }
        if (!r.enabled) {
            Color border = p.border;
            border.a *= 0.55f;
            Color fg = p.muted;
            fg.a *= 0.55f;
            c.StrokeRound(r.x, r.y, r.w, r.h, 7, border);
            c.DrawText(r.text, r.x, r.y, r.w, r.h, 12, fg, false, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (r.primary) {
            c.FillRound(r.x, r.y, r.w, r.h, 7, p.accent);
            c.DrawText(r.text, r.x, r.y, r.w, r.h, 12.5f, HexColor(L"#FFFFFF"), true, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            c.StrokeRound(r.x, r.y, r.w, r.h, 7, p.border);
            c.DrawText(r.text, r.x, r.y, r.w, r.h, 12, p.fg, false, false,
                       DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }
    c.ResetTransform();
    PaintNav(c, navHoverOpen_ ? 200.0f : navW, h);
    c.End();
}

DRect SettingsWindow::OpacityValueRect() const {
    for (auto& r : rects_)
        if (r.id == 68) return { r.x, r.y, r.w, r.h };
    return DRect{};
}

void SettingsWindow::BeginOpacityEdit() {
    if (opacityEditing_) return;
    opacityEditing_ = true;
    opacityReplace_ = true;
    int value = std::clamp(settings_->backgroundOpacity,
                           Settings::MinBackgroundOpacity, Settings::MaxBackgroundOpacity);
    opacityInput_ = std::to_wstring(value);
    opacityError_.clear();
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}

void SettingsWindow::CommitOpacityEdit(bool cancel) {
    if (!opacityEditing_) return;
    opacityEditing_ = false;
    bool valid = !opacityInput_.empty();
    int value = 0;
    for (wchar_t ch : opacityInput_) {
        if (ch < L'0' || ch > L'9') { valid = false; break; }
        value = value * 10 + (ch - L'0');
        if (value > 10000) { valid = false; break; }
    }
    if (!cancel) {
        if (valid && value >= Settings::MinBackgroundOpacity &&
            value <= Settings::MaxBackgroundOpacity) {
            opacityError_.clear();
            if (settings_->backgroundOpacity != value) {
                settings_->backgroundOpacity = value;
                settings_->Save();
                if (changed_) changed_();
            }
        } else {
            opacityError_ = L"请输入 5–60 之间的整数";
        }
    }
    opacityInput_.clear();
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        UpdateWindow(hwnd_);
    }
}

void SettingsWindow::Click(int id) {
    bool persist = true;
    if (id == 68) {
        BeginOpacityEdit();
        return;
    }
    if (id == 80) {
        aboutExpanded_ = !aboutExpanded_;
        contributorLinkRect_ = DRect{};
        contributorLinkRect2_ = DRect{};
        if (hwnd_) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdateWindow(hwnd_);
        }
        return;
    }
    opacityError_.clear();
    if (id >= 100 && id < 115) {
        if (command_) command_(CMD_ENC_UTF8 + (id - 100));
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id >= 200 && id < 206) {
        if (command_) command_(CMD_LANG_AUTO + (id - 200));
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (id >= 300 && id < 300 + (int)UiLanguages().size()) {
        settings_->uiLanguage = UiLanguages()[(size_t)(id - 300)].code;
        SetUiLanguage(settings_->uiLanguage);
        settings_->Save();
        if (hwnd_) {
            SetWindowTextW(hwnd_, TranslateUi(L"设置").c_str());
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        if (changed_) changed_();
        return;
    }
    switch (id) {
    case 40: settings_->theme = L"blue"; break;
    case 41: settings_->theme = L"dark"; break;
    case 42: settings_->theme = L"warm"; break;
    case 43: settings_->theme = L"green"; break;
    case 50: settings_->fontScale = std::max(Settings::MinFontScale, settings_->fontScale - 0.05); break;
    case 52: settings_->fontScale = std::min(Settings::MaxFontScale, settings_->fontScale + 0.05); break;
    case 53: settings_->contentWidth = 720; break;
    case 54: settings_->contentWidth = 860; break;
    case 55: settings_->contentWidth = 1040; break;
    case 56: settings_->contentWidth = 1200; break;
    case 57:
        settings_->restoreSession = !settings_->restoreSession;
        if (!settings_->restoreSession) {
            std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath()
                                                             : settings_->configPath;
            std::wstring sessionFile = PathJoin(PathDir(cfg), L"session.json");
            if (FileExists(sessionFile)) DeleteFileW(sessionFile.c_str());
        }
        break;
    case 60: {
        wchar_t file[32768] = L"";
        std::wstring filter = TranslateUi(L"图片") + L'\0' +
            L"*.png;*.jpg;*.jpeg;*.jpe;*.jfif;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.ico\0" +
            TranslateUi(L"所有文件") + L'\0' + L"*.*\0" + L'\0';
        std::wstring title = TranslateUi(L"选择背景图片");
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        ofn.lpstrFilter = filter.c_str();
        ofn.lpstrFile = file;
        ofn.nMaxFile = 32768;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
        ofn.lpstrTitle = title.c_str();
        if (!GetOpenFileNameW(&ofn)) return;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(file, GetFileExInfoStandard, &fad)) {
            uint64_t size = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
            if (size > 64ull * 1024 * 1024) {
                MessageBoxW(hwnd_, TranslateUi(L"图片文件不能超过 64 MB。").c_str(), L"LitheMD",
                            MB_OK | MB_ICONWARNING);
                return;
            }
        }
        ImageRef probe;
        probe.path = file;
        probe.cacheKey = L"probe:" + std::wstring(file) + L":" +
                         std::to_wstring(FileWriteTimeUtc(file));
        float imageW = 0, imageH = 0;
        if (!ImagePixelSize(probe, imageW, imageH)) {
            MessageBoxW(hwnd_, TranslateUi(L"无法读取这个图片格式，请选择 PNG、JPEG、BMP、GIF、TIFF、WEBP 或 ICO 文件。").c_str(),
                        L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        if ((uint64_t)imageW * (uint64_t)imageH > 64ull * 1000 * 1000) {
            MessageBoxW(hwnd_, TranslateUi(L"图片尺寸过大，请选择不超过 6000 万像素的图片。").c_str(),
                        L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        std::wstring oldPath = settings_->backgroundImage;
        std::wstring oldId = settings_->backgroundImageId;
        pendingBackgroundDeletePath_ = oldPath;
        pendingBackgroundDeleteId_ = oldId;
        std::wstring copyError;
        if (!CopyBackgroundToConfig(*settings_, file, copyError)) {
            pendingBackgroundDeletePath_.clear();
            pendingBackgroundDeleteId_.clear();
            MessageBoxW(hwnd_, TranslateUi(copyError).c_str(), L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        if (_wcsicmp(oldPath.c_str(), settings_->backgroundImage.c_str()) == 0)
            pendingBackgroundDeletePath_.clear();
        notice_ = L"背景图片已复制到配置目录。";
        break;
    }
    case 61:
        pendingBackgroundDeletePath_ = settings_->backgroundImage;
        pendingBackgroundDeleteId_ = settings_->backgroundImageId;
        settings_->backgroundImage.clear();
        settings_->backgroundImageId.clear();
        notice_ = L"已清除背景图片。";
        break;
    case 62:
        settings_->backgroundOpacity = std::max(Settings::MinBackgroundOpacity,
                                                settings_->backgroundOpacity - 5);
        break;
    case 63:
        settings_->backgroundOpacity = std::min(Settings::MaxBackgroundOpacity,
                                                settings_->backgroundOpacity + 5);
        break;
    case 64:
    case 65:
    case 66:
    case 67:
        settings_->backgroundFit = id - 64;
        break;
    case 70:
    case 71:
    case 72:
    case 73:
    case 74:
    case 75:
    case 76:
    case 77:
    case 78:
        settings_->backgroundAnchor = id - 70;
        break;
    case 3: settings_->wheelStep = std::max(1, settings_->wheelStep - 1); break;
    case 4: settings_->wheelStep = std::min(10, settings_->wheelStep + 1); break;
    case 90: settings_->fullscreenToolbarTop = false; break;
    case 91: settings_->fullscreenToolbarTop = true; break;
    case 92: case 93: case 94: case 95: case 96: case 97: {
        int slot = (id - 92) / 2;
        int dir = ((id - 92) % 2 == 0) ? -1 : 1;
        if (settings_->inkPresets.empty()) settings_->inkPresets = DefaultInkPresets();
        settings_->NormalizeInkPresets();
        int count = (int)settings_->inkPresets.size();
        if (slot < (int)settings_->fullscreenInkPresets.size() && count > 0) {
            auto& slots = settings_->fullscreenInkPresets;
            int current = slots[(size_t)slot];
            int target = (current + dir) % count;
            if (target < 0) target += count;
            int other = -1;
            for (int i = 0; i < (int)slots.size(); i++) {
                if (i != slot && slots[(size_t)i] == target) {
                    other = i;
                    break;
                }
            }
            if (other >= 0) std::swap(slots[(size_t)slot], slots[(size_t)other]);
            else slots[(size_t)slot] = target;
            settings_->NormalizeInkPresets();
        }
        break;
    }
    case 98:
        settings_->fullscreenPenWidth = std::max(Settings::MinFullscreenPenWidth,
                                                 settings_->fullscreenPenWidth - 1);
        break;
    case 99:
        settings_->fullscreenPenWidth = std::min(Settings::MaxFullscreenPenWidth,
                                                 settings_->fullscreenPenWidth + 1);
        break;
    case 400:
        settings_->fullscreenEraserSize = std::max(Settings::MinFullscreenEraserSize,
                                                   settings_->fullscreenEraserSize - 2);
        break;
    case 401:
        settings_->fullscreenEraserSize = std::min(Settings::MaxFullscreenEraserSize,
                                                   settings_->fullscreenEraserSize + 2);
        break;
    case 402:
        settings_->fullscreenTwoFingerPan = !settings_->fullscreenTwoFingerPan;
        break;
    case 5: {
        auto sel = SelectedExtensions(selectedExts_);
        bool ok = RegisterAssociations(ExePath(), sel);
        if (!ok) {
            notice_ = L"注册未完全成功，请检查当前用户权限。";
        } else if (sel.empty()) {
            notice_ = L"已将 LitheMD 加入“打开方式”。勾选文件格式后可同时注册对应的扩展名。";
        } else {
            notice_ = L"已将 LitheMD 加入“打开方式”，并注册了选中的 " +
                      std::to_wstring(sel.size()) + L" 种文件格式。";
        }
        break;
    }
    case 6: {
        auto sel = SelectedExtensions(selectedExts_);
        if (sel.empty()) { notice_ = L"请先勾选要取消注册的文件格式。"; break; }
        UnregisterAssociations(sel);
        notice_ = L"已取消选中格式的“打开方式”注册。若某个格式当前仍由 LitheMD 打开，请在系统默认应用中改选其他应用。";
        break;
    }
    case 7: {
        auto sel = SelectedExtensions(selectedExts_);
        if (sel.empty()) { notice_ = L"请先勾选要设为默认的文件格式。"; break; }
        RegisterAssociations(ExePath(), sel);
        if (sel.size() == 1) {
            std::wstring file = AssociationProbeFile(sel[0]);
            OPENASINFO info{};
            info.pcszFile = file.c_str();
            info.oaifInFlags = OAIF_ALLOW_REGISTRATION | OAIF_REGISTER_EXT;
            HRESULT hr = SHOpenWithDialog(owner_, &info);
            notice_ = SUCCEEDED(hr) ? L"已在系统弹窗中完成选择。勾选“始终使用”即可设为默认。"
                                    : L"系统选择窗口未能完成。也可以在“Windows 默认应用”中调整。";
        } else {
            bool ok = LaunchAssociationUI();
            if (!ok) ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
            notice_ = ok ? L"已打开系统的默认应用权限设置，请勾选需要关联的格式。"
                         : L"已打开 Windows 默认应用设置，请在系统界面中完成权限确认。";
        }
        break;
    }
    case 8:
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case 9: {
        auto sel = SelectedExtensions(selectedExts_);
        if (sel.empty()) { notice_ = L"请先勾选要取消默认关联的文件格式。"; break; }
        UnregisterAssociations(sel);
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
        notice_ = L"已取消选中格式的注册。Windows 不允许程序直接清除默认应用，请在系统设置中为这些格式选择其他应用。";
        break;
    }
    case 10: {
        if (settings_->configPath.empty()) settings_->Save();
        OpenExternal(settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath);
        break;
    }
    case 11: {
        std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath;
        SetClipboardText(hwnd_, cfg);
        notice_ = L"配置路径已复制到剪贴板。";
        break;
    }
    case 12: {
        std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath;
        std::wstring args = L"/select,\"" + cfg + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        break;
    }
    case 13:
        settings_->theme = L"blue";
        settings_->dark = false;
        settings_->wheelStep = 3;
        settings_->zoom = 1.0;
        settings_->fontScale = 1.0;
        settings_->contentWidth = 1040;
        settings_->inkToolsVisible = Settings::DefaultInkTools;
        settings_->inkPresets = DefaultInkPresets();
        settings_->inkToolbarPresets = DefaultInkToolbarSlots();
        settings_->fullscreenInkPresets = DefaultFullscreenInkSlots();
        settings_->fullscreenToolbarTop = false;
        settings_->fullscreenPenWidth = 3;
        settings_->fullscreenEraserSize = 18;
        settings_->fullscreenTwoFingerPan = true;
        settings_->documentLanguage = DocLanguage::Auto;
        settings_->canvasWidth = 2048;
        settings_->canvasHeight = 2048;
        settings_->canvasDark = false;
        pendingBackgroundDeletePath_ = settings_->backgroundImage;
        pendingBackgroundDeleteId_ = settings_->backgroundImageId;
        settings_->backgroundImage.clear();
        settings_->backgroundImageId.clear();
        settings_->backgroundOpacity = Settings::DefaultBackgroundOpacity;
        settings_->backgroundFit = 0;
        settings_->backgroundAnchor = Settings::DefaultBackgroundAnchor;
        settings_->shortcuts.clear();
        notice_ = L"已恢复默认（主题、滚轮速度、缩放、画笔工具按钮、背景图片、快捷键）。";
        break;
    case 17: {
        if (!shortcutsWin_) {
            shortcutsWin_ = new ShortcutWindow(settings_,
                [this] { if (changed_) changed_(); },
                [this] { shortcutsWin_ = nullptr; });
        }
        if (shortcutsWin_->hwnd()) {
            shortcutsWin_->Activate();
        } else if (!shortcutsWin_->Create(hwnd_)) {
            delete shortcutsWin_;
            shortcutsWin_ = nullptr;
            notice_ = L"无法打开快捷键设置窗口。";
        }
        break;
    }
    case 16: {
        settings_->Save();
        std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath;
        std::vector<uint8_t> bytes;
        std::wstring enc, text;
        if (ReadFileBytes(cfg, bytes)) text = DecodeBytes(bytes, enc);
        if (!text.empty()) {
            SetClipboardText(hwnd_, text);
            notice_ = L"配置内容已复制到剪贴板。";
        } else {
            notice_ = L"无法读取配置文件。";
        }
        break;
    }
    case 14: {
        RECT anchor{};
        bool hasAnchor = false;
        for (auto& r : rects_) {
            if (r.id != 14) continue;
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            POINT origin{ 0, 0 };
            ClientToScreen(hwnd_, &origin);
            float nav = NavWidth();
            anchor.left = origin.x + (LONG)std::lround((nav + r.x) * scale);
            anchor.top = origin.y + (LONG)std::lround((r.y - scrollY_) * scale);
            anchor.right = origin.x + (LONG)std::lround((nav + r.x + r.w) * scale);
            anchor.bottom = origin.y + (LONG)std::lround((r.y - scrollY_ + r.h) * scale);
            hasAnchor = true;
            break;
        }
        int choice = lithemd::ui::ShowModal(
            hwnd_, settings_->theme, L"清空本地数据",
            L"将删除本地配置、最近记录、背景图片副本和笔迹注释。已打开的文件不会被删除。",
            { { L"取消", false, false }, { L"清空", false, true } }, 0, 0,
            hasAnchor ? &anchor : nullptr);
        if (choice != 1) return;
        std::wstring cfgPath = settings_->configPath.empty()
            ? Settings::ResolveConfigPath() : settings_->configPath;
        std::wstring cfgDir = PathDir(cfgPath);
        std::wstring localDir = LocalDataDir();
        DeleteManagedBackground(*settings_, settings_->backgroundImage,
                                settings_->backgroundImageId);
        DeleteBackgroundCopiesInDir(cfgDir);
        if (_wcsicmp(cfgDir.c_str(), localDir.c_str()) != 0)
            DeleteBackgroundCopiesInDir(localDir);
        RemoveTree(PathJoin(cfgDir, L"lithemd-notes"));
        RemoveTree(PathJoin(cfgDir, L"openmd-notes"));
        if (_wcsicmp(cfgDir.c_str(), localDir.c_str()) != 0) {
            RemoveTree(PathJoin(localDir, L"lithemd-notes"));
            RemoveTree(PathJoin(localDir, L"openmd-notes"));
        }
        RemoveTree(PathJoin(localDir, L"preview"));
        std::vector<std::wstring> paths = {
            PathJoin(localDir, L"config.json"),
            PathJoin(localDir, L"state.ini"),
            PathJoin(localDir, L"reading-positions.json"),
            PathJoin(cfgDir, L"reading-positions.json"),
            PathJoin(cfgDir, L"session.json"),
            cfgPath
        };
        for (auto& path : paths) {
            if (FileExists(path)) DeleteFileW(path.c_str());
        }
        if (command_) command_(CMD_CLEAR_ANNOTATIONS);
        RemoveDirectoryW(localDir.c_str());
        settings_->theme = L"blue";
        settings_->dark = false;
        settings_->zoom = 1.0;
        settings_->wheelStep = 3;
        settings_->restoreSession = true;
        settings_->inkToolsVisible = Settings::DefaultInkTools;
        settings_->inkPresets = DefaultInkPresets();
        settings_->inkToolbarPresets = DefaultInkToolbarSlots();
        settings_->fullscreenInkPresets = DefaultFullscreenInkSlots();
        settings_->fullscreenToolbarTop = false;
        settings_->fullscreenPenWidth = 3;
        settings_->fullscreenEraserSize = 18;
        settings_->fullscreenTwoFingerPan = true;
        settings_->documentLanguage = DocLanguage::Auto;
        settings_->canvasWidth = 2048;
        settings_->canvasHeight = 2048;
        settings_->canvasDark = false;
        settings_->backgroundImage.clear();
        settings_->backgroundImageId.clear();
        settings_->backgroundOpacity = Settings::DefaultBackgroundOpacity;
        settings_->backgroundFit = 0;
        settings_->backgroundAnchor = Settings::DefaultBackgroundAnchor;
        settings_->shortcuts.clear();
        settings_->recent.clear();
        settings_->recentBlocked.clear();
        settings_->workspaceHistory.clear();
        settings_->workspaceRoot.clear();
        settings_->workspaceVisible = false;
        settings_->configPath = Settings::ResolveConfigPath();
        selectedExts_.clear();
        notice_ = L"本地配置和历史记录已清空。";
        persist = false;
        break;
    }
    case 20:
    case 21:
    case 22: {
        int size = id == 20 ? 1024 : (id == 21 ? 2048 : 4096);
        settings_->canvasWidth = size;
        settings_->canvasHeight = size;
        notice_ = L"新建画布默认尺寸已设为 " + std::to_wstring(size) + L" × " + std::to_wstring(size) + L"。";
        break;
    }
    case 23:
        settings_->canvasDark = false;
        notice_ = L"新建画布默认使用白色背景。";
        break;
    case 24:
        settings_->canvasDark = true;
        notice_ = L"新建画布默认使用黑色背景。";
        break;
    case 30: if (command_) command_(CMD_ENC_AUTO); break;
    case 31: if (command_) command_(CMD_ENC_REDETECT); break;
    case 32: if (command_) command_(CMD_ENC_REPAIR); break;
    case 33: {
        std::wstring cfg = settings_->configPath.empty() ? Settings::ResolveConfigPath() : settings_->configPath;
        std::wstring dir = PathJoin(PathDir(cfg), L"translations");
        EnsureDir(dir);
        ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    case 34:
        ReloadUiLanguages();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    case 15:
        if (opacityEditing_) CommitOpacityEdit(false);
        DestroyWindow(hwnd_);
        return;
    default:
        return;
    }
    if (persist) {
        bool saved = settings_->Save();
        if (saved && !pendingBackgroundDeletePath_.empty()) {
            DeleteManagedBackground(*settings_, pendingBackgroundDeletePath_,
                                    pendingBackgroundDeleteId_);
            pendingBackgroundDeletePath_.clear();
            pendingBackgroundDeleteId_.clear();
        }
    }
    if (changed_) changed_();
    if (hwnd_) {
        SetDarkTitle(hwnd_, settings_->dark);
        InvalidateRect(hwnd_, nullptr, FALSE);
        UpdateWindow(hwnd_);
    }
}

LRESULT SettingsWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd_, &ps);
        Paint();
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {
            AdvanceHoverAnim();
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        float rawX = GET_X_LPARAM(lp) / scale, rawY = GET_Y_LPARAM(lp) / scale;
        RECT crc{};
        GetClientRect(hwnd_, &crc);
        float clientH = crc.bottom / scale;
        bool changedHover = false;
        if (navCollapsed_) {
            if (rawX < 56.0f && !navHoverOpen_) { navHoverOpen_ = true; changedHover = true; }
            else if (navHoverOpen_ && rawX >= 200.0f) { navHoverOpen_ = false; changedHover = true; }
        }
        if (changedHover) InvalidateRect(hwnd_, nullptr, FALSE);
        float navHit = navHoverOpen_ ? 200.0f : NavWidth();
        if (rawX < navHit) {
            BuildNavRows(clientH);
            int navHover = 0;
            for (auto& row : navRows_) {
                if (rawY >= row.y && rawY < row.y + row.h) { navHover = row.id; break; }
            }
            bool hoverChanged = false;
            if (navHover != navHover_) { navHover_ = navHover; hoverChanged = true; }
            if (hover_ != 0) { hover_ = 0; hoverChanged = true; }
            if (hoverChanged) {
                SyncHoverAnim();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, navHover ? IDC_HAND : IDC_ARROW));
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        float x = rawX - NavWidth(), y = rawY + scrollY_;
        int hover = 0;
        for (auto& r : rects_) if (r.enabled && r.Contains(x, y)) { hover = r.id; break; }
        bool overCheck = false;
        for (auto& ch : checks_) if (ch.rect.Contains(x, y)) { overCheck = true; break; }
        for (auto& ch : toolChecks_) if (ch.rect.Contains(x, y)) { overCheck = true; break; }
        bool overLink = aboutExpanded_ &&
                        (contributorLinkRect_.Contains(x, y) || contributorLinkRect2_.Contains(x, y));
        bool hoverChanged = false;
        if (navHover_ != 0) { navHover_ = 0; hoverChanged = true; }
        if (hover != hover_) { hover_ = hover; hoverChanged = true; }
        if (hoverChanged) {
            SyncHoverAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        SetCursor(LoadCursorW(nullptr, (hover || overCheck || overLink) ? IDC_HAND : IDC_ARROW));
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        hover_ = 0;
        navHover_ = 0;
        navHoverOpen_ = false;
        SyncHoverAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        float rawX = GET_X_LPARAM(lp) / scale, rawY = GET_Y_LPARAM(lp) / scale;
        if (navCollapsed_ && rawX < 56.0f) navHoverOpen_ = true;
        float navHit = navHoverOpen_ ? 200.0f : NavWidth();
        if (rawX < navHit) {
            HandleNavClick(rawX, rawY);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        float x = rawX - NavWidth(), y = rawY + scrollY_;
        if (searchRect_.Contains(x, y)) {
            searchFocused_ = true;
            SetFocus(hwnd_);
            return 0;
        }
        if (searchFocused_) searchFocused_ = false;
        if (opacityEditing_ && !OpacityValueRect().Contains(x, y))
            CommitOpacityEdit(false);
        if (aboutExpanded_ && contributorLinkRect_.Contains(x, y)) {
            ShellExecuteW(nullptr, L"open", L"https://github.com/whylantern", nullptr, nullptr,
                          SW_SHOWNORMAL);
            return 0;
        }
        if (aboutExpanded_ && contributorLinkRect2_.Contains(x, y)) {
            ShellExecuteW(nullptr, L"open", L"https://github.com/Shenyun-Z", nullptr, nullptr,
                          SW_SHOWNORMAL);
            return 0;
        }
        for (auto& ch : toolChecks_) {
            if (ch.rect.Contains(x, y)) {
                if (ch.toolIndex >= 0) {
                    settings_->inkToolsVisible ^= (1 << ch.toolIndex);
                    settings_->Save();
                    if (changed_) changed_();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }
        }
        for (auto& ch : checks_) {
            if (ch.rect.Contains(x, y)) {
                if (ch.ext == L"*") {
                    if (AllExtensionsSelected()) {
                        selectedExts_.clear();
                    } else {
                        for (auto& ext : AssociationExtensions()) selectedExts_.insert(ext);
                    }
                } else if (selectedExts_.count(ch.ext)) {
                    selectedExts_.erase(ch.ext);
                } else {
                    selectedExts_.insert(ch.ext);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
        }
        for (auto& r : rects_) if (r.Contains(x, y)) { if (r.enabled) Click(r.id); break; }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = (MINMAXINFO*)lp;
        UINT dpi = GetDpiForWindow(hwnd_);
        if (!dpi) dpi = 96;
        float scale = dpi / 96.0f;
        mmi->ptMinTrackSize.x = (LONG)std::lround(620 * scale);
        mmi->ptMinTrackSize.y = (LONG)std::lround(500 * scale);
        return 0;
    }
    case WM_SIZE:
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_MOUSEWHEEL: {
        if (opacityEditing_) CommitOpacityEdit(false);
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float h = rc.bottom / scale;
        float maxScroll = std::max(0.0f, contentHeight_ - h);
        float line = 34.0f * std::clamp(settings_->wheelStep, 1, 10);
        scrollY_ = Clampf(scrollY_ - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * line,
                          0.0f, maxScroll);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_VSCROLL: {
        if (opacityEditing_) CommitOpacityEdit(false);
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float h = rc.bottom / scale;
        float maxScroll = std::max(0.0f, contentHeight_ - h);
        float step = 44.0f;
        switch (LOWORD(wp)) {
        case SB_LINEUP: scrollY_ -= step; break;
        case SB_LINEDOWN: scrollY_ += step; break;
        case SB_PAGEUP: scrollY_ -= h * 0.85f; break;
        case SB_PAGEDOWN: scrollY_ += h * 0.85f; break;
        case SB_TOP: scrollY_ = 0; break;
        case SB_BOTTOM: scrollY_ = maxScroll; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
            SCROLLINFO si{};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(hwnd_, SB_VERT, &si)) scrollY_ = si.nTrackPos / scale;
            break;
        }
        default: break;
        }
        scrollY_ = Clampf(scrollY_, 0.0f, maxScroll);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_CHAR:
        if (searchFocused_) {
            wchar_t ch = (wchar_t)wp;
            if (ch == L'\r') {
                searchFocused_ = false;
                RECT rc{};
                GetClientRect(hwnd_, &rc);
                BuildNavRows(rc.bottom / (GetDpiForWindow(hwnd_) / 96.0f));
                for (auto& row : navRows_) {
                    if (!row.header && row.id > 0) {
                        scrollY_ = std::max(0.0f, (float)row.id - 24.0f);
                        break;
                    }
                }
            } else if (ch == 8) {
                if (!settingsSearch_.empty()) settingsSearch_.pop_back();
            } else if (ch >= 32) {
                settingsSearch_.push_back(ch);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        if (opacityEditing_) {
            wchar_t ch = (wchar_t)wp;
            if (ch == L'\r') {
                CommitOpacityEdit(false);
            } else if (ch == 27) {
                CommitOpacityEdit(true);
            } else if (ch == 8) {
                if (opacityReplace_) {
                    opacityInput_.clear();
                    opacityReplace_ = false;
                } else if (!opacityInput_.empty()) {
                    opacityInput_.pop_back();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (ch >= L'0' && ch <= L'9') {
                if (opacityReplace_) {
                    opacityInput_.clear();
                    opacityReplace_ = false;
                }
                if (opacityInput_.size() < 3) opacityInput_.push_back(ch);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (searchFocused_ && wp == VK_ESCAPE) {
            searchFocused_ = false;
            settingsSearch_.clear();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        if (opacityEditing_) {
            if (wp == VK_ESCAPE) CommitOpacityEdit(true);
            return 0;
        }
        if (wp == VK_ESCAPE) DestroyWindow(hwnd_);
        return 0;
    case WM_KILLFOCUS:
        if (opacityEditing_) CommitOpacityEdit(false);
        return 0;
    case WM_NCACTIVATE:
        SetDarkTitle(hwnd_, settings_->dark);
        break;
    case WM_CLOSE:
        if (opacityEditing_) CommitOpacityEdit(false);
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        if (closed_) closed_();
        return 0;
    case WM_NCDESTROY:
        if (hoverTimer_) { KillTimer(hwnd_, 1); hoverTimer_ = 0; }
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        delete this;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ================================================================ MainWindow
class MainWindow {
public:
    MainWindow(Settings settings, std::vector<std::wstring> initialFiles, bool openSettings)
        : settings_(std::move(settings)), initialFiles_(std::move(initialFiles)), openSettings_(openSettings) {}
    ~MainWindow() { watcher_.Stop(); }

    bool Create(HINSTANCE inst) {
        inst_ = inst;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"LitheMdMain";
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = wc.hIcon;
        RegisterClassExW(&wc);

        hwnd_ = CreateWindowExW(0, L"LitheMdMain", L"LitheMD",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                1180, 820, nullptr, nullptr, inst, this);
        if (!hwnd_) return false;
        {
            UINT dpi = GetDpiForWindow(hwnd_);
            if (!dpi) dpi = 96;
            float sc = dpi / 96.0f;
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi)) {
                int mw = mi.rcWork.right - mi.rcWork.left;
                int mh = mi.rcWork.bottom - mi.rcWork.top;
                int ww = std::min((int)std::lround(1180 * sc), mw - 40);
                int wh = std::min((int)std::lround(820 * sc), mh - 40);
                int wx = mi.rcWork.left + (mw - ww) / 2;
                int wy = mi.rcWork.top + (mh - wh) / 2;
                SetWindowPos(hwnd_, nullptr, wx, wy, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        SetDarkTitle(hwnd_, settings_.dark);
        DragAcceptFiles(hwnd_, TRUE);
        std::wstring cfgDir = PathDir(settings_.configPath.empty() ? Settings::ResolveConfigPath()
                                                                   : settings_.configPath);
        positionsPath_ = PathJoin(cfgDir, L"reading-positions.json");
        positions_ = ReadingPositions::Load(positionsPath_);
        sessionPath_ = PathJoin(cfgDir, L"session.json");
        tooltip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                   WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                   CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                   hwnd_, nullptr, inst, nullptr);
        if (tooltip_) {
            TOOLINFOW ti{};
            ti.cbSize = sizeof(ti);
            ti.uFlags = TTF_SUBCLASS;
            ti.hwnd = hwnd_;
            ti.uId = 1;
            ti.lpszText = const_cast<wchar_t*>(L"");
            SendMessageW(tooltip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
            SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, 900);
        }

        DocView::Register(inst);
        OutlineView::Register(inst);
        lithemd::ui::EditorPane::Register(inst);
        lithemd::ui::TutorialOverlay::Register(inst);
        WorkspaceView::Register(inst);

        home_ = std::make_unique<DocView>();
        home_->SetSettings(&settings_);
        if (!home_->Create(hwnd_, 100)) return false;
        WireView(home_.get(), true);
        home_->ApplyTheme(settings_.theme);
        home_->SetWheelStep(settings_.wheelStep);
        home_->SetZoom(settings_.zoom);
        home_->SetFontScale(settings_.fontScale);
        home_->SetContentWidth(settings_.contentWidth);
        home_->SetRecent(settings_.recent);
        home_->SetWorkspaceHistory(settings_.workspaceHistory);

        outline_.Create(hwnd_, 101);
        outline_.ApplyTheme(settings_.theme);
        outline_.SetCallback([this](int block) {
            if (DocView* v = CommandView()) v->ScrollToBlock(block);
            outline_.SetActive(block);
        });

        workspace_.Create(hwnd_, 102);
        workspace_.ApplyTheme(settings_.theme);
        workspace_.SetCallbacks([this](const std::wstring& path) {
            OpenFile(path, true, true);
        }, [this] {
            settings_.workspaceVisible = false;
            settings_.Save();
            LayoutChildren();
            InvalidateChrome();
        });
        if (!settings_.workspaceRoot.empty() && DirExists(settings_.workspaceRoot)) {
            std::wstring wsError;
            if (!workspace_.OpenRoot(settings_.workspaceRoot, &wsError))
                settings_.workspaceVisible = false;
        } else {
            settings_.workspaceVisible = false;
        }

        LayoutChildren();
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        bool restored = false;
        if (initialFiles_.empty() && !openSettings_ && settings_.restoreSession)
            restored = RestoreSession();
        if (!restored) {
            for (size_t i = 0; i < initialFiles_.size(); i++)
                OpenFile(initialFiles_[i], true, i + 1 == initialFiles_.size());
        }
        UpdateTitle();
        InvalidateChrome();
        if (openSettings_) PostMessageW(hwnd_, WM_COMMAND, CMD_APP_OPEN_SETTINGS, 0);
        if (!openSettings_ && !settings_.IsTutorialDone(L"lithemd.getStarted"))
            PostMessageW(hwnd_, WM_COMMAND, CMD_TUTORIAL, 0);
        return true;
    }

    int Run() {
        RebuildShortcuts();
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (presentation_ && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                TogglePresentation();
                continue;
            }
            if (HandleShortcutMessage(msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return (int)msg.wParam;
    }

private:
    struct Tab {
        std::unique_ptr<DocView> view;
        std::wstring path;
        std::wstring title;
        uint64_t fileTime = 0;
        TextEncoding encoding = TextEncoding::Auto;
        DocLanguage language = DocLanguage::Auto;
        bool error = false;
        bool externalChange = false;
        bool draftNoticeShown = false;
    };

    struct TabHit {
        int index = -1;          // -1 = home
        int token = -1;          // stable hover/tooltip key: tab index, -1 home, 5000 split tab
        bool home = false;
        bool split = false;
        bool close = false;
        DRect rect;
        DRect closeRect;
    };

    struct ActiveShortcut {
        ShortcutKey key;
        int cmd = 0;
        bool navigation = false;
    };

    struct PendingOpen {
        std::wstring path;
        bool addRecent = true;
        bool activate = true;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        MainWindow* self = (MainWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (MainWindow*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            self->hwnd_ = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return self->Handle(msg, wp, lp);
    }

    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lp;
            UINT dpi = GetDpiForWindow(hwnd_);
            if (!dpi) dpi = 96;
            float sc = dpi / 96.0f;
            mmi->ptMinTrackSize.x = (LONG)std::lround(640 * sc);
            mmi->ptMinTrackSize.y = (LONG)std::lround(500 * sc);
            return 0;
        }
        case WM_SIZE:
            LayoutChildren();
            InvalidateChrome();
            SyncTutorialToOwner();
            // Paint chrome and the visible child synchronously. Otherwise the
            // newly exposed strips can stay black until the next idle paint
            // while the user is dragging the window edge.
            RedrawWindow(hwnd_, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
            if (resizeTimer_) KillTimer(hwnd_, resizeTimer_);
            resizeTimer_ = SetTimer(hwnd_, 1, 16, nullptr);
            return 0;
        case WM_MOVE:
            SyncTutorialToOwner();
            return 0;
        case WM_ENTERSIZEMOVE:
            if (tutorial_) tutorial_->SetVisible(false);
            return 0;
        case WM_EXITSIZEMOVE:
            LayoutChildren();
            InvalidateChrome();
            SyncTutorialToOwner();
            if (tutorial_) tutorial_->SetVisible(true);
            UpdateWindow(hwnd_);
            if (resizeTimer_) {
                KillTimer(hwnd_, resizeTimer_);
                resizeTimer_ = 0;
            }
            RedrawWindow(hwnd_, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
            return 0;
        case WM_TIMER:
            if (wp == 1) {
                KillTimer(hwnd_, 1);
                resizeTimer_ = 0;
                RedrawWindow(hwnd_, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
                return 0;
            }
            if (wp == 2) {
                AnimateTabIndicator();
                return 0;
            }
            if (wp == 3) {
                ULONGLONG now = GetTickCount64();
                if (now >= toastUntil_) {
                    toastText_.clear();
                    KillTimer(hwnd_, 3);
                    toastTimer_ = 0;
                    InvalidateChrome();
                    return 0;
                }
                if (!lithemd::ui::anim::ReducedMotion()) {
                    constexpr ULONGLONG kFade = 120;
                    bool entering = now < toastStart_ + kFade;
                    bool exiting = now + kFade > toastUntil_;
                    if (entering || exiting) {
                        toastTimer_ = SetTimer(hwnd_, 3, 15, nullptr);
                        InvalidateChrome();
                    } else {
                        ULONGLONG wait = toastUntil_ - kFade - now;
                        UINT interval = (UINT)std::clamp<ULONGLONG>(wait, 15, 500);
                        toastTimer_ = SetTimer(hwnd_, 3, interval, nullptr);
                        InvalidateChrome();
                    }
                } else {
                    UINT interval = (UINT)std::clamp<ULONGLONG>(toastUntil_ - now, 15, 500);
                    toastTimer_ = SetTimer(hwnd_, 3, interval, nullptr);
                }
                return 0;
            }
            if (wp == 4) {
                AdvanceHoverAnim();
                return 0;
            }
            if (wp == 5) {
                bool wasPaused = speech_.Paused();
                speech_.Poll();
                if (!speech_.Speaking()) {
                    KillTimer(hwnd_, 5);
                    speechTimer_ = 0;
                    InvalidateChrome();
                } else if (speech_.Paused() != wasPaused) {
                    InvalidateChrome();
                }
                return 0;
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            PaintChrome();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_COMMAND:
            if (HIWORD(wp) == 0) {
                Command(LOWORD(wp));
                return 0;
            }
            break;
        case WM_MOUSEMOVE: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            if (y >= 0 && y < (float)kTabStripH) {
                int hover = -2;
                bool close = false;
                for (auto& h : tabHits_) {
                    if (h.closeRect.Contains(x, y)) { hover = h.token; close = true; break; }
                    if (h.rect.Contains(x, y)) { hover = h.token; break; }
                }
                bool changed = false;
                if (hover != hoverTab_ || close != hoverTabClose_) {
                    hoverTab_ = hover;
                    hoverTabClose_ = close;
                    hoverTipCmd_ = 0;
                    UpdateTabTooltip(hover, close);
                    changed = true;
                }
                if (hoverCmd_ != 0) {
                    hoverCmd_ = 0;
                    changed = true;
                }
                if (changed) {
                    SyncHoverAnim();
                    InvalidateChrome();
                }
                SetCursor(LoadCursorW(nullptr, (hover != -2) ? IDC_HAND : IDC_ARROW));
            } else {
                bool changed = false;
                if (hoverTab_ != -2) {
                    hoverTab_ = -2;
                    hoverTabClose_ = false;
                    hoverTipCmd_ = 0;
                    UpdateTooltipArea(DRect{}, L"");
                    changed = true;
                }
                int hover = 0;
                int tipCmd = 0;
                for (auto& b : buttons_) {
                    if (!b.rect.Contains(x, y)) continue;
                    tipCmd = b.cmd;
                    if (b.enabled) hover = b.cmd;
                    break;
                }
                if (hover != hoverCmd_) {
                    hoverCmd_ = hover;
                    changed = true;
                }
                if (tipCmd != hoverTipCmd_) {
                    hoverTipCmd_ = tipCmd;
                    UpdateToolbarTooltip(tipCmd);
                }
                if (changed) {
                    SyncHoverAnim();
                    InvalidateChrome();
                }
                SetCursor(LoadCursorW(nullptr, hover ? IDC_HAND : IDC_ARROW));
            }
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            hoverCmd_ = 0;
            hoverTab_ = -2;
            hoverTabClose_ = false;
            hoverTipCmd_ = 0;
            UpdateTooltipArea(DRect{}, L"");
            SyncHoverAnim();
            InvalidateChrome();
            return 0;
        case WM_LBUTTONDOWN: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            if (!presentation_ && settings_.workspaceVisible && settings_.workspaceRail &&
                workspace_.HasRoot() && x < 48.0f) {
                RECT rc{};
                GetClientRect(hwnd_, &rc);
                float h = rc.bottom / scale;
                float bodyY = (float)kChromeH;
                float bh = std::max(0.0f, h - kStatusH - bodyY);
                if (y >= bodyY && y < h - kStatusH) {
                    if (y > bodyY + bh - 60) {
                        settings_.workspaceVisible = false;
                        settings_.workspaceRail = false;
                    } else if (y > bodyY + bh - 96 || y < bodyY + 56) {
                        settings_.workspaceRail = false;
                    }
                    settings_.Save();
                    LayoutChildren();
                    InvalidateChrome();
                    return 0;
                }
            }
            if (y >= 0 && y < (float)kTabStripH) {
                for (auto& h : tabHits_) {
                    if (h.closeRect.Contains(x, y)) {
                        if (h.split) ToggleSplit();
                        else if (!h.home) CloseTab(h.index);
                        return 0;
                    }
                    if (h.rect.Contains(x, y)) {
                        if (h.split) {
                            if (splitView_) splitView_->FocusView();
                        } else {
                            SwitchTab(h.home ? -1 : h.index);
                        }
                        return 0;
                    }
                }
                return 0;
            }
            for (auto& b : buttons_) {
                if (!b.rect.Contains(x, y)) continue;
                if (b.enabled) {
                    Command(b.cmd);
                } else {
                    std::wstring reason = b.disabledReason.empty() ? TranslateUi(L"当前不可用")
                                                                    : TranslateUi(b.disabledReason);
                    ShowToast(reason);
                }
                return 0;
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            if (y >= 0 && y < (float)kTabStripH) {
                for (auto& h : tabHits_) {
                    if (h.rect.Contains(x, y)) {
                        if (h.split) ToggleSplit();
                        else if (!h.home) CloseTab(h.index);
                        return 0;
                    }
                }
                return 0;
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
            for (auto& b : buttons_) {
                if (b.cmd == CMD_INK && b.enabled && b.rect.Contains(x, y)) {
                    ShowFullscreenInkMenu();
                    return 0;
                }
            }
            break;
        }
        case WM_MOUSEWHEEL: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd_, &pt);
            float scale = GetDpiForWindow(hwnd_) / 96.0f;
            float y = pt.y / scale;
            if (y >= 0 && y < (float)kTabStripH) {
                scrollTabs(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -90.0f : 90.0f);
                return 0;
            }
            break;
        }
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wp;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            UINT count = std::min<UINT>(n, 32);
            for (UINT i = 0; i < count; i++) {
                wchar_t path[32768];
                if (DragQueryFileW(drop, i, path, 32768) > 0) OpenFile(path, true, i + 1 == count);
            }
            DragFinish(drop);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                hoverCmd_ = 0;
                hoverTipCmd_ = 0;
                UpdateTooltipArea(DRect{}, L"");
                return 0;
            }
            if (active_ >= 0 && !loading_) {
                Tab& t = tabs_[(size_t)active_];
                uint64_t now = FileWriteTimeUtc(t.path);
                if (now && t.fileTime && now != t.fileTime) {
                    if (t.view->HasUnsavedNotes()) {
                        t.externalChange = true;
                        InvalidateChrome();
                    } else {
                        Reload(true);
                    }
                }
            }
            return 0;
        case kFileChangedMsg:
            OnFilesChanged();
            return 0;
        case WM_DPICHANGED: {
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            SetDarkTitle(hwnd_, settings_.dark);
            ForEachView([](DocView* v) { v->RefreshLayout(); });
            LayoutChildren();
            InvalidateChrome();
            SyncTutorialToOwner();
            return 0;
        }
        case WM_CLOSE:
            if (!ConfirmCloseAll()) return 0;
            RememberAllReadingPositions();
            SaveSession();
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            overlay_.reset();
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }

    // Primary/left tab view. Layout, tab strip and tab metadata (encoding,
    // language, close/switch) use this. Document commands must use CommandView().
    DocView* ActiveView() const {
        if (active_ >= 0 && active_ < (int)tabs_.size()) return tabs_[(size_t)active_].view.get();
        return home_.get();
    }
    bool SplitViewVisible() const {
        return split_ && splitView_ && splitView_->hwnd() && IsWindowVisible(splitView_->hwnd());
    }
    bool FocusInView(DocView* view) const {
        if (!view || !view->hwnd()) return false;
        HWND focus = GetFocus();
        return focus && (focus == view->hwnd() || IsChild(view->hwnd(), focus));
    }
    // Focused document view: the single execution target for all view-scoped
    // commands, status/outline/caret updates and accessibility content target.
    DocView* CommandView() const {
        DocView* active = ActiveView();
        if (!SplitViewVisible()) return active;
        // Resolve from the real Win32 focus first; focusedPane_ is the fallback
        // while focus is on toolbar/menus/settings rather than a document view.
        if (FocusInView(active)) return active;
        if (FocusInView(splitView_.get())) return splitView_.get();
        return focusedPane_ == 1 ? splitView_.get() : active;
    }
    DocView* CommandTargetView(int cmd) const {
        const CommandDef* def = FindCommandDef(cmd);
        if (def && def->target == CommandTarget::PrimaryTab) return ActiveView();
        return CommandView();
    }
    std::wstring FocusedPath() const {
        DocView* view = CommandView();
        if (splitView_ && view == splitView_.get()) return splitPath_;
        return ActivePath();
    }
    std::wstring FocusedTitle() const {
        DocView* view = CommandView();
        if (splitView_ && view == splitView_.get()) {
            std::wstring title = PathName(splitPath_);
            if (splitView_->EditDirty()) title += L"*";
            return title;
        }
        return ActiveTitle();
    }
    CommandState QueryCommandState(int cmd) const {
        CommandState st;
        const CommandDef* def = FindCommandDef(cmd);
        CommandGate gate = def ? def->gate : CommandGate::Always;
        DocView* view = CommandTargetView(cmd);
        Document* doc = view ? view->Doc() : nullptr;
        auto setDisabled = [&](const wchar_t* reason) {
            st.enabled = false;
            st.disabledReason = reason;
        };
        switch (gate) {
        case CommandGate::Always:
            break;
        case CommandGate::FocusedDoc:
            st.applicable = view && doc;
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"打开文档后可用");
            break;
        case CommandGate::FocusedPath:
            st.applicable = !FocusedPath().empty();
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"没有可刷新的文档");
            break;
        case CommandGate::PrimaryDoc:
        case CommandGate::PrimaryTab:
            st.applicable = active_ >= 0 && active_ < (int)tabs_.size();
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"没有活动标签");
            break;
        case CommandGate::SourceCapable:
            st.applicable = view && doc && view->CanSource() &&
                            doc->kind != DocKind::Text && !view->IsEditing();
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"当前文档不支持源码切换");
            break;
        case CommandGate::EditCapable:
            st.applicable = view && (view->CanEdit() || view->IsEditing());
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"当前文档不支持编辑");
            break;
        case CommandGate::EditPreview:
            st.applicable = view && view->IsEditing() && doc && doc->kind == DocKind::Markdown;
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"仅 Markdown 编辑时支持预览切换");
            break;
        case CommandGate::SplitMenu:
            st.applicable = active_ >= 0 && view && doc;
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"打开文档后可用");
            break;
        case CommandGate::SpeechPlaying:
            st.applicable = speech_.Speaking();
            st.enabled = st.applicable;
            break;
        case CommandGate::ReadAloud:
            st.applicable = view && doc && view->CanReadText() && !view->IsEditing() &&
                            !speech_.Speaking();
            st.enabled = st.applicable;
            break;
        case CommandGate::Paged:
            st.applicable = view && doc && view->SupportsPagedReading() && !view->IsEditing();
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"当前文档不支持分页视图");
            break;
        case CommandGate::SearchablePaged:
            st.applicable = view && doc && view->SupportsPagedReading() && !view->IsEditing();
            st.enabled = st.applicable && view->CanSearchText();
            if (!st.enabled) setDisabled(st.applicable ? L"当前文档不支持文本查找"
                                                        : L"当前文档不支持分页视图");
            break;
        case CommandGate::JsonDoc:
            st.applicable = view && doc && doc->kind == DocKind::Json && !view->IsSource();
            st.enabled = st.applicable;
            if (!st.enabled) setDisabled(L"当前文档不是 JSON 视图");
            break;
        case CommandGate::CanAnnotate:
            st.enabled = active_ < 0 || (view && (view->CanAnnotate() || !doc));
            if (!st.enabled) setDisabled(L"打开文档后可进入画笔模式");
            break;
        case CommandGate::AnnotationsDoc:
            st.enabled = active_ >= 0 && view && doc;
            if (!st.enabled) setDisabled(L"打开文档后可显示批注");
            break;
        case CommandGate::OutlineCapable:
            st.enabled = active_ >= 0 && view && view->CanOutline();
            if (!st.enabled) setDisabled(L"当前文档没有大纲");
            break;
        case CommandGate::Saveable:
            st.enabled = view && ((view->IsEditing() && view->EditDirty()) ||
                                  (view->CanSaveNotes() && view->HasUnsavedNotes()));
            if (!st.enabled) setDisabled(L"没有需要保存的更改");
            break;
        case CommandGate::ExportDoc:
            st.enabled = active_ >= 0 && view && doc;
            if (!st.enabled) setDisabled(L"打开文档后可导出");
            break;
        case CommandGate::WorkspaceOpen:
            st.enabled = workspace_.HasRoot();
            if (!st.enabled) setDisabled(L"尚未打开工作区");
            break;
        case CommandGate::WorkspaceAndPath:
            st.enabled = workspace_.HasRoot() && !FocusedPath().empty();
            if (!st.enabled) setDisabled(workspace_.HasRoot() ? L"当前没有可定位的文档"
                                                             : L"尚未打开工作区");
            break;
        }
        return st;
    }
    Tab* ActiveTab() {
        if (active_ >= 0 && active_ < (int)tabs_.size()) return &tabs_[(size_t)active_];
        return nullptr;
    }
    std::wstring ActivePath() const {
        if (active_ >= 0 && active_ < (int)tabs_.size()) return tabs_[(size_t)active_].path;
        return L"";
    }
    std::wstring TabTitle(const Tab& tab) const {
        std::wstring title = tab.title.empty() ? PathName(tab.path) : tab.title;
        if (tab.view && tab.view->EditDirty()) title += L"*";
        return title;
    }
    std::wstring ActiveTitle() const {
        if (active_ >= 0 && active_ < (int)tabs_.size()) return TabTitle(tabs_[(size_t)active_]);
        return L"主页";
    }

    template <class Fn>
    void ForEachView(Fn fn) {
        if (home_) fn(home_.get());
        for (auto& t : tabs_) if (t.view) fn(t.view.get());
        if (splitView_) fn(splitView_.get());
    }

    void WireView(DocView* view, bool home) {
        DocViewEvents ev;
        ev.openFile = [this] { OpenFileDialog(); };
        ev.openMenu = [this] { ShowOpenMenu(); };
        ev.openFolder = [this] { OpenFolderDialog(); };
        ev.openPath = [this](const std::wstring& p) { OpenFile(p, true, true); };
        ev.openWorkspace = [this](const std::wstring& p) {
            if (DirExists(p)) OpenWorkspace(p, true);
            else MessageBoxW(hwnd_, TranslateUi(L"该工作区不存在或无法访问。").c_str(),
                             L"LitheMD", MB_OK | MB_ICONWARNING);
        };
        ev.clearWorkspaces = [this] {
            if (settings_.workspaceHistory.empty()) return;
            if (MessageBoxW(hwnd_, TranslateUi(L"清空全部最近工作区？").c_str(), L"LitheMD",
                            MB_YESNO | MB_ICONQUESTION) != IDYES) return;
            settings_.ClearWorkspaces();
            if (home_) home_->SetWorkspaceHistory(settings_.workspaceHistory);
            InvalidateChrome();
        };
        ev.removeRecent = [this](const std::wstring& p) {
            settings_.RemoveRecent(p);
            if (home_) home_->SetRecent(settings_.recent);
            InvalidateChrome();
        };
        ev.clearRecent = [this] {
            if (settings_.recent.empty()) return;
            if (MessageBoxW(hwnd_, TranslateUi(L"清空全部最近记录？").c_str(), L"LitheMD",
                            MB_YESNO | MB_ICONQUESTION) != IDYES) return;
            settings_.ClearRecent();
            if (home_) home_->SetRecent(settings_.recent);
            InvalidateChrome();
        };
        ev.reload = [this, view, home] {
            if (home || view != CommandView()) return;
            if (splitView_ && view == splitView_.get()) ReloadSplitView(false, false);
            else Reload(false);
        };
        ev.statusChanged = [this, view] {
            if (view == CommandView()) {
                if (outline_.hwnd() && view->Doc()) outline_.SetActive(view->VisibleHeadingBlock());
                InvalidateChrome();
            }
        };
        ev.outlineChanged = [this, view] {
            if (view == CommandView()) { UpdateOutline(); LayoutChildren(); InvalidateChrome(); }
        };
        ev.sourceModeChanged = [this, view] {
            if (view == CommandView()) { UpdateOutline(); InvalidateChrome(); }
        };
        ev.openColorPicker = [this, view](int preset) { OpenColorPicker(view, preset); };
        ev.requestFullscreenInk = [this] { ShowFullscreenInkMenu(); };
        ev.requestZoom = [this](int dir) {
            if (dir == 0) SetZoom(1.0);
            else SetZoom(settings_.zoom + (dir > 0 ? 0.1 : -0.1));
        };
        ev.editToggleRequested = [this] { PostMessageW(hwnd_, WM_COMMAND, CMD_EDIT, 0); };
        ev.editSaveRequested = [this] { Command(CMD_SAVE_NOTES); };
        ev.documentSaved = [this, view](uint64_t writeTime) {
            for (auto& tab : tabs_) {
                if (tab.view.get() == view) {
                    tab.fileTime = writeTime;
                    tab.externalChange = false;
                    break;
                }
            }
            UpdateTitle();
            InvalidateChrome();
        };
        ev.editStateChanged = [this, view] {
            if (view == CommandView()) {
                LayoutChildren();
                UpdateTitle();
                InvalidateChrome();
            }
        };
        ev.editCaretChanged = [this, view](int line, int column) {
            if (view == CommandView()) {
                editLine_ = line;
                editColumn_ = column;
                InvalidateChrome();
            }
        };
        auto syncPaneFocus = [this, view, home] {
            int pane = focusedPane_;
            if (home) pane = 0;
            else if (splitView_ && view == splitView_.get()) pane = 1;
            else if (view == ActiveView()) pane = 0;
            if (pane != focusedPane_) {
                focusedPane_ = pane;
                UpdateTitle();
                UpdateOutline();
                InvalidateChrome();
            }
        };
        ev.focused = syncPaneFocus;
        ev.activated = syncPaneFocus;
        view->SetEvents(std::move(ev));
    }

    void RebuildShortcuts() {
        shortcuts_.clear();
        for (auto& def : ShortcutCommands()) {
            for (auto& key : EffectiveShortcuts(settings_, def)) {
                if (!key.Valid() || !IsShortcutAllowed(key)) continue;
                bool duplicate = false;
                for (auto& existing : shortcuts_) {
                    if (existing.key == key) { duplicate = true; break; }
                }
                if (!duplicate) shortcuts_.push_back({ key, def.cmd, def.navigation });
            }
        }
    }

    void MoveToolbarFocus(int dir, bool absolute = false, bool toEnd = false) {
        if (buttons_.empty()) {
            UINT dpi = GetDpiForWindow(hwnd_);
            float scale = dpi ? dpi / 96.0f : 1.0f;
            RECT client{};
            GetClientRect(hwnd_, &client);
            BuildButtons(client.right / scale);
        }
        std::vector<int> order;
        for (auto& b : buttons_) {
            if (b.enabled) order.push_back(b.cmd);
        }
        if (order.empty()) { toolbarFocusCmd_ = 0; return; }
        if (absolute) {
            toolbarFocusCmd_ = toEnd ? order.back() : order.front();
            InvalidateChrome();
            return;
        }
        int current = -1;
        for (int i = 0; i < (int)order.size(); i++) {
            if (order[(size_t)i] == toolbarFocusCmd_) { current = i; break; }
        }
        if (current < 0) current = dir > 0 ? 0 : (int)order.size() - 1;
        else current = (current + dir + (int)order.size()) % (int)order.size();
        toolbarFocusCmd_ = order[(size_t)current];
        InvalidateChrome();
    }

    void EnterToolbarFocus() {
        UINT dpi = GetDpiForWindow(hwnd_);
        float scale = dpi ? dpi / 96.0f : 1.0f;
        RECT client{};
        GetClientRect(hwnd_, &client);
        BuildButtons(client.right / scale);
        toolbarFocusActive_ = true;
        toolbarFocusCmd_ = 0;
        MoveToolbarFocus(1);
        SetFocus(hwnd_);
        InvalidateChrome();
    }

    void ExitToolbarFocus() {
        if (!toolbarFocusActive_) return;
        toolbarFocusActive_ = false;
        toolbarFocusCmd_ = 0;
        InvalidateChrome();
        if (DocView* v = CommandView()) v->FocusView();
        else if (home_) home_->FocusView();
    }

    void ToggleToolbarFocus() {
        if (toolbarFocusActive_) ExitToolbarFocus();
        else EnterToolbarFocus();
    }

    bool HandleToolbarFocusKey(UINT vk, UINT mods) {
        if (!toolbarFocusActive_) return false;
        if (vk == VK_ESCAPE || vk == VK_F6) {
            ExitToolbarFocus();
            return true;
        }
        if (mods == 0) {
            if (vk == VK_LEFT || vk == VK_UP) { MoveToolbarFocus(-1); return true; }
            if (vk == VK_RIGHT || vk == VK_DOWN) { MoveToolbarFocus(1); return true; }
            if (vk == VK_TAB) { MoveToolbarFocus(1); return true; }
            if (vk == VK_HOME) { MoveToolbarFocus(1, true, false); return true; }
            if (vk == VK_END) { MoveToolbarFocus(1, true, true); return true; }
            if (vk == VK_RETURN || vk == VK_SPACE) {
                int cmd = toolbarFocusCmd_;
                if (cmd > 0) {
                    Command(cmd);
                    if (toolbarFocusActive_) {
                        SetFocus(hwnd_);
                        MoveToolbarFocus(0);
                    }
                }
                return true;
            }
        } else if (mods == ShortcutShift && vk == VK_TAB) {
            MoveToolbarFocus(-1);
            return true;
        }
        return false;
    }

    bool HandleShortcutMessage(const MSG& msg) {
        if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
        if (msg.hwnd != hwnd_ && !IsChild(hwnd_, msg.hwnd)) return false;
        if (IsTextInputFocus(GetFocus())) return false;
        UINT vk = (UINT)msg.wParam;
        if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
            vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
            vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
            vk == VK_LWIN || vk == VK_RWIN || vk == VK_PROCESSKEY) return false;
        UINT mods = 0;
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= ShortcutCtrl;
        if (GetKeyState(VK_MENU) & 0x8000) mods |= ShortcutAlt;
        if (GetKeyState(VK_SHIFT) & 0x8000) mods |= ShortcutShift;
        HWND focus = GetFocus();
        if (outline_.hwnd() && focus == outline_.hwnd() && mods == 0 &&
            (vk == VK_UP || vk == VK_DOWN || vk == VK_HOME || vk == VK_END ||
             vk == VK_PRIOR || vk == VK_NEXT || vk == VK_RETURN || vk == VK_SPACE))
            return false;
        if (toolbarFocusActive_ && msg.hwnd == hwnd_ && HandleToolbarFocusKey(vk, mods)) return true;
        for (auto& binding : shortcuts_) {
            if (binding.key.mods != mods || binding.key.vk != vk) continue;
            if (msg.lParam & 0x40000000) {
                // Auto-repeat is useful for scrolling, but not for toggles.
                if (!binding.navigation) return true;
            }
            DispatchShortcut(binding.cmd);
            return true;
        }
        return false;
    }

    void DispatchShortcut(int cmd) {
        DocView* view = CommandView();
        switch (cmd) {
        case CMD_COPY:
            if (view) view->CopySelection();
            return;
        case CMD_SCROLL_UP:
            if (view) view->ScrollBy(0, -40 * (float)settings_.zoom);
            return;
        case CMD_SCROLL_DOWN:
            if (view) view->ScrollBy(0, 40 * (float)settings_.zoom);
            return;
        case CMD_SCROLL_LEFT:
            if (view) view->ScrollBy(-40 * (float)settings_.zoom, 0);
            return;
        case CMD_SCROLL_RIGHT:
            if (view) view->ScrollBy(40 * (float)settings_.zoom, 0);
            return;
        case CMD_PAGE_UP:
            if (view) view->ScrollPage(-1);
            return;
        case CMD_PAGE_DOWN:
            if (view) view->ScrollPage(1);
            return;
        case CMD_SCROLL_HOME:
            if (view) view->ScrollHome();
            return;
        case CMD_SCROLL_END:
            if (view) view->ScrollEnd();
            return;
        default:
            Command(cmd);
            return;
        }
    }

    void StopSpeech() {
        speech_.Stop();
        if (hwnd_ && speechTimer_) {
            KillTimer(hwnd_, 5);
            speechTimer_ = 0;
        }
        InvalidateChrome();
    }

    void StartSpeech() {
        DocView* view = CommandView();
        if (!view || !view->CanReadText()) return;
        std::wstring text = view->SpeechText();
        std::wstring error;
        if (!speech_.Speak(text, &error)) {
            if (!error.empty())
                MessageBoxW(hwnd_, TranslateUi(error).c_str(), L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        if (hwnd_ && !speechTimer_) speechTimer_ = SetTimer(hwnd_, 5, 180, nullptr);
        InvalidateChrome();
    }

    void ToggleSpeechPause() {
        if (!speech_.Speaking()) return;
        if (speech_.Paused()) speech_.Resume();
        else speech_.Pause();
        InvalidateChrome();
    }

    void Command(int id) {
        if (id >= CMD_SPLIT_TAB_BASE && id < CMD_SPLIT_TAB_BASE + 500) {
            int index = id - CMD_SPLIT_TAB_BASE;
            if (index >= 0 && index < (int)tabs_.size() && index != active_) {
                if (!ConfirmSaveNotes(tabs_[(size_t)index].view.get())) return;
                SetSplitPath(tabs_[(size_t)index].path);
            }
            return;
        }
        if ((id >= CMD_ENC_AUTO && id <= CMD_ENC_REPAIR) ||
            (id >= CMD_LANG_AUTO && id <= CMD_LANG_WESTERN)) {
            if (!EncodingApplies()) return;
        }
        DocView* targetView = CommandTargetView(id);
        switch (id) {
        case CMD_OPEN: OpenFileDialog(); break;
        case CMD_OPEN_MENU: ShowOpenMenu(); break;
        case CMD_OPEN_FOLDER: OpenFolderDialog(); break;
        case CMD_PATH: ShowPathDialog(); break;
        case CMD_WORKSPACE: ToggleWorkspace(); break;
        case CMD_WORKSPACE_RAIL:
            if (workspace_.HasRoot()) {
                settings_.workspaceVisible = true;
                settings_.workspaceRail = true;
                settings_.Save();
                LayoutChildren();
                InvalidateChrome();
            }
            break;
        case CMD_WORKSPACE_EXPAND:
            if (workspace_.HasRoot()) {
                settings_.workspaceVisible = true;
                settings_.workspaceRail = false;
                settings_.Save();
                workspace_.SetActivePath(FocusedPath(), false);
                LayoutChildren();
                InvalidateChrome();
            }
            break;
        case CMD_WORKSPACE_HIDE:
            settings_.workspaceVisible = false;
            settings_.workspaceRail = false;
            settings_.Save();
            LayoutChildren();
            InvalidateChrome();
            break;
        case CMD_REFRESH_WORKSPACE:
            if (workspace_.HasRoot()) {
                workspace_.Refresh();
                workspace_.SetActivePath(ActivePath(), false);
                LayoutChildren();
                InvalidateChrome();
            }
            break;
        case CMD_LOCATE: {
            std::wstring path = FocusedPath();
            if (!path.empty() && workspace_.HasRoot()) {
                if (workspace_.Model().Locate(path)) {
                    workspace_.SetActivePath(path, false);
                    InvalidateChrome();
                }
            }
            break;
        }
        case CMD_SPLIT: ToggleSplit(); break;
        case CMD_SPLIT_MENU: ShowSplitMenu(); break;
        case CMD_SPLIT_CURRENT:
            if (!split_) {
                if (active_ >= 0 && targetView && targetView->Doc()) ToggleSplit();
            } else if (splitPinned_) {
                splitPinned_ = false;
                splitTargetPath_.clear();
                splitPath_.clear();
                UpdateSplitContent();
                LayoutChildren();
                ApplyPendingSplitView();
                InvalidateChrome();
            }
            break;
        case CMD_SPLIT_CHOOSE: OpenSplitFileDialog(); break;
        case CMD_READ_ALOUD: StartSpeech(); break;
        case CMD_SPEECH_PAUSE: ToggleSpeechPause(); break;
        case CMD_SPEECH_STOP: StopSpeech(); break;
        case CMD_PRESENT:
            if (active_ >= 0 && targetView && targetView->Doc()) TogglePresentation();
            break;
        case CMD_RELOAD:
            if (!FocusedPath().empty()) {
                if (targetView && splitView_ && targetView == splitView_.get()) ReloadSplitView(false, false);
                else Reload(false);
            }
            break;
        case CMD_CLOSE_TAB: CloseCurrentTab(); break;
        case CMD_PREVIEW:
            if (DocView* v = targetView) {
                if (v->IsEditing() && !ConfirmEndEdit(v)) break;
                v->SetSource(false);
            }
            break;
        case CMD_SOURCE:
            if (DocView* v = targetView) {
                if (v->IsEditing() && !ConfirmEndEdit(v)) break;
                v->SetSource(true);
            }
            break;
        case CMD_INK:
            if (active_ < 0 || !(targetView && targetView->Doc())) {
                NewCanvas();
            } else if (DocView* v = targetView) {
                v->SetInkMode(!v->InkMode());
                InvalidateChrome();
            }
            break;
        case CMD_UNDO_INK:
            if (DocView* v = targetView) v->UndoInk();
            break;
        case CMD_REDO_INK:
            if (DocView* v = targetView) v->RedoInk();
            break;
        case CMD_CLEAR_ANNOTATIONS:
            ForEachView([](DocView* v) { v->ClearAnnotations(); });
            InvalidateChrome();
            break;
        case CMD_EDIT: {
            DocView* v = targetView;
            if (!v || !v->Doc()) break;
            if (v->IsEditing()) {
                ConfirmEndEdit(v);
            } else {
                std::wstring error;
                if (!v->BeginEdit(&error) && !error.empty()) {
                    MessageBoxW(hwnd_, TranslateUi(error).c_str(), L"LitheMD",
                                MB_OK | MB_ICONWARNING);
                }
            }
            InvalidateChrome();
            break;
        }
        case CMD_EDIT_PREVIEW:
            if (DocView* v = targetView; v && v->IsEditing()) {
                v->ToggleEditPreview();
                InvalidateChrome();
            }
            break;
        case CMD_TUTORIAL:
            ShowTutorial();
            break;
        case CMD_TUTORIAL_LIST:
            ShowTutorialList();
            break;
        case CMD_SAVE_NOTES:
            if (DocView* v = targetView; v && v->IsEditing()) {
                std::wstring docError;
                if (!v->SaveEdit(&docError)) {
                    std::wstring msg = docError.empty() ? L"保存文档失败" : docError;
                    MessageBoxW(hwnd_, TranslateUi(msg).c_str(),
                                L"LitheMD", MB_OK | MB_ICONWARNING);
                } else {
                    ShowToast(TranslateUi(L"文档已保存"));
                    InvalidateChrome();
                }
            } else if (DocView* v = targetView; v && v->CanSaveNotes() && v->HasUnsavedNotes()) {
                std::wstring noteError;
                if (!v->SaveNotes(&noteError)) {
                    std::wstring msg = noteError.empty() ? L"保存笔记失败" : noteError;
                    MessageBoxW(hwnd_, TranslateUi(msg).c_str(),
                                L"LitheMD", MB_OK | MB_ICONWARNING);
                } else {
                    ShowToast(TranslateUi(L"笔记已保存"));
                    InvalidateChrome();
                }
            } else {
                ShowToast(TranslateUi(L"没有需要保存的更改"));
            }
            break;
        case CMD_PASTE_INK:
            if (DocView* v = targetView) v->PasteInkSelection();
            break;
        case CMD_DELETE_INK:
            if (DocView* v = targetView) v->DeleteInkSelection();
            break;
        case CMD_GROUP_INK:
            if (DocView* v = targetView) v->GroupInkSelection(true);
            break;
        case CMD_UNGROUP_INK:
            if (DocView* v = targetView) v->GroupInkSelection(false);
            break;
        case CMD_HIGHLIGHT_PDF:
            if (DocView* v = targetView) v->SetPageHighlighter();
            break;
        case CMD_FIND: {
            DocView* v = targetView;
            if (v && v->CanSearchText()) {
                v->OpenFindBar();
                InvalidateChrome();
            } else {
                ShowToast(TranslateUi(L"当前格式不支持分页文本查找"));
            }
            break;
        }
        case CMD_FIND_NEXT:
            if (DocView* v = targetView; v && v->CanSearchText()) v->FindNext(1);
            break;
        case CMD_FIND_PREV:
            if (DocView* v = targetView; v && v->CanSearchText()) v->FindNext(-1);
            break;
        case CMD_GOTO_PAGE:
            if (DocView* v = targetView; v && v->SupportsPagedReading()) {
                int total = v->PageCount();
                int current = v->CurrentPageNumber();
                if (current < 1) current = 1;
                bool ok = false;
                std::wstring prompt = TranslateUi(L"输入页码") + L" (1 - " +
                                      std::to_wstring(total) + L")";
                std::wstring input = ShowTextInput(hwnd_, TranslateUi(L"跳转页码"), prompt,
                                                   std::to_wstring(current), false, settings_.dark, &ok);
                if (ok) {
                    wchar_t* end = nullptr;
                    long page = wcstol(input.c_str(), &end, 10);
                    while (end && (*end == L' ' || *end == L'\t')) end++;
                    bool valid = end && end != input.c_str() && *end == L'\0' &&
                                 page >= 1 && page <= total;
                    if (valid) {
                        v->ScrollToPage((int)page - 1);
                        InvalidateChrome();
                    } else {
                        ShowToast(TranslateUi(L"页码超出范围"));
                    }
                }
            }
            break;
        case CMD_FIT_WIDTH:
            if (DocView* v = targetView; v && v->SupportsPagedReading()) {
                v->SetPageFit(v->PageFitWidth() ? DocView::PageFitMode::Free : DocView::PageFitMode::Width);
                InvalidateChrome();
            }
            break;
        case CMD_FIT_HEIGHT:
            if (DocView* v = targetView; v && v->SupportsPagedReading()) {
                v->SetPageFit(v->PageFitHeight() ? DocView::PageFitMode::Free : DocView::PageFitMode::Height);
                InvalidateChrome();
            }
            break;
        case CMD_FIT_PAGE:
            if (DocView* v = targetView; v && v->SupportsPagedReading()) {
                v->SetPageFit(v->PageFitWholePage() ? DocView::PageFitMode::Free : DocView::PageFitMode::Page);
                InvalidateChrome();
            }
            break;
        case CMD_VIEW_MENU:
            ShowViewPresetMenu();
            break;
        case CMD_TWO_PAGE:
            if (DocView* v = targetView; v && v->SupportsPagedReading()) {
                v->SetTwoPage(!v->TwoPage());
                InvalidateChrome();
            }
            break;
        case CMD_NEXT_TAB:
            NextTab(1);
            break;
        case CMD_PREV_TAB:
            NextTab(-1);
            break;
        case CMD_FOCUS_TOOLBAR:
            ToggleToolbarFocus();
            break;
        case CMD_EXPORT: {
            DocView* v = targetView;
            if (v && v->Doc()) {
                auto* win = new ExportWindow(v, &settings_);
                if (!win->Create(hwnd_)) delete win;
            }
            break;
        }
        case CMD_ENC_AUTO:
        case CMD_ENC_REDETECT:
            if (Tab* tab = ActiveTab()) {
                tab->encoding = TextEncoding::Auto;
                Reload(false);
            }
            break;
        case CMD_ENC_REPAIR:
            Reload(false, true);
            break;
        case CMD_TOC: ToggleOutline(); break;
        case CMD_TOGGLE_ANNOTATIONS:
            settings_.showAnnotations = !settings_.showAnnotations;
            settings_.Save();
            ForEachView([this](DocView* v) { v->SetSettings(&settings_); });
            InvalidateChrome();
            break;
        case CMD_THEME: ToggleTheme(); break;
        case CMD_SETTINGS:
        case CMD_APP_OPEN_SETTINGS: OpenSettings(); break;
        case CMD_FULLSCREEN_INK: EnterFullscreenInk(); break;
        case CMD_ZOOM_IN: SetZoom(settings_.zoom + 0.1); break;
        case CMD_ZOOM_OUT: SetZoom(settings_.zoom - 0.1); break;
        case CMD_ZOOM_RESET: SetZoom(1.0); break;
        case CMD_JSON_EXPAND: if (DocView* v = targetView) v->ExpandJson(true); break;
        case CMD_JSON_COLLAPSE: if (DocView* v = targetView) v->ExpandJson(false); break;
        }
        if (id >= CMD_ENC_UTF8 && id <= CMD_ENC_ANSI) {
            static const TextEncoding map[] = {
                TextEncoding::Utf8, TextEncoding::Utf16LE, TextEncoding::Utf16BE,
                TextEncoding::Utf32LE, TextEncoding::Utf32BE, TextEncoding::Gb18030,
                TextEncoding::Gbk, TextEncoding::Big5, TextEncoding::ShiftJis,
                TextEncoding::EucKr, TextEncoding::Windows1252, TextEncoding::Windows1251,
                TextEncoding::Windows1250, TextEncoding::Latin1, TextEncoding::Ansi
            };
            if (Tab* tab = ActiveTab()) {
                tab->encoding = map[id - CMD_ENC_UTF8];
                Reload(false);
            }
            return;
        }
        if (id >= CMD_LANG_AUTO && id <= CMD_LANG_WESTERN) {
            static const DocLanguage map[] = {
                DocLanguage::Auto, DocLanguage::SimplifiedChinese, DocLanguage::TraditionalChinese,
                DocLanguage::Japanese, DocLanguage::Korean, DocLanguage::Western
            };
            if (Tab* tab = ActiveTab()) {
                tab->language = map[id - CMD_LANG_AUTO];
                settings_.documentLanguage = tab->language;
                settings_.Save();
                Reload(false);
            }
            return;
        }
    }

    void EnsureActiveTabVisible() {
        if (!hwnd_) return;
        if (active_ < 0) return;
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float w = rc.right / scale;
        bool splitShown = split_ && !presentation_ && active_ >= 0 && ActiveView() && ActiveView()->Doc() &&
                          !splitPath_.empty();
        float rightEdge = splitShown ? std::floor(w * 0.5f) - 8.0f : w - 8.0f;
        for (auto& h : tabHits_) {
            if (h.home || h.split) continue;
            if (h.index == active_) {
                if (h.rect.x < 8) tabScroll_ += h.rect.x - 8;
                float right = h.rect.x + h.rect.w;
                if (right > rightEdge) tabScroll_ += right - rightEdge;
                if (tabScroll_ < 0) tabScroll_ = 0;
                break;
            }
        }
    }

    static std::wstring SessionKey(const std::wstring& path) {
        return ToLower(AbsolutePath(path));
    }

    SessionViewState CaptureViewState(DocView* view) const {
        SessionViewState state;
        if (!view) return state;
        double fraction = view->ScrollFraction();
        if (fraction >= 0) state.scroll = std::clamp(fraction, 0.0, 1.0);
        state.fit = (int)view->PageFit();
        state.twoPage = view->TwoPage();
        state.source = view->IsSource();
        return state;
    }

    void ApplyViewState(DocView* view, const SessionViewState& state) {
        if (!view || !view->Doc()) return;
        if (state.source && view->CanSource() && !view->IsSource()) view->SetSource(true);
        if (view->SupportsPagedReading()) {
            view->SetTwoPage(state.twoPage);
            view->SetPageFit((DocView::PageFitMode)std::clamp(state.fit, 0, 3));
        }
        view->RestoreScrollFraction(std::clamp(state.scroll, 0.0, 1.0));
    }

    void SaveSession() {
        if (restoringSession_ || sessionPath_.empty()) return;
        if (!settings_.restoreSession) {
            if (FileExists(sessionPath_)) DeleteFileW(sessionPath_.c_str());
            return;
        }
        SessionState state;
        state.valid = true;
        for (size_t i = 0; i < tabs_.size(); i++) {
            if (tabs_[i].path.empty()) continue;
            if ((int)i == active_) state.active = (int)state.tabs.size();
            SessionTabState tab;
            tab.path = tabs_[i].path;
            std::wstring key = SessionKey(tab.path);
            auto pv = pendingTabViews_.find(key);
            if (pv != pendingTabViews_.end()) {
                tab.view = pv->second;
            } else {
                tab.view = CaptureViewState(tabs_[i].view.get());
                auto pr = pendingReadingPositions_.find(key);
                if (pr != pendingReadingPositions_.end())
                    tab.view.scroll = std::clamp(pr->second, 0.0, 1.0);
            }
            state.tabs.push_back(std::move(tab));
        }
        state.split = split_ && splitView_ && splitView_->Doc() && !splitPath_.empty();
        if (state.split) {
            state.splitPinned = splitPinned_;
            state.splitPath = splitPinned_ && !splitTargetPath_.empty() ? splitTargetPath_ : splitPath_;
            if (hasPendingSplitView_ && !pendingSplitKey_.empty() &&
                SessionKey(state.splitPath) == pendingSplitKey_)
                state.splitView = pendingSplitView_;
            else {
                state.splitView = CaptureViewState(splitView_.get());
                if (pendingSplitScroll_ >= 0)
                    state.splitView.scroll = std::clamp(pendingSplitScroll_, 0.0, 1.0);
            }
        }
        state.Save(sessionPath_);
    }

    bool RestoreSession() {
        if (sessionPath_.empty() || !FileExists(sessionPath_)) return false;
        SessionState state = SessionState::Load(sessionPath_);
        if (!state.valid || state.tabs.empty()) return false;
        restoringSession_ = true;
        pendingTabViews_.clear();
        pendingReadingPositions_.clear();
        hasPendingSplitView_ = false;
        pendingSplitKey_.clear();
        std::wstring activeSavedPath;
        SessionViewState activeSavedView;
        bool hasActiveSavedView = false;
        if (state.active >= 0 && state.active < (int)state.tabs.size()) {
            activeSavedPath = SessionKey(state.tabs[(size_t)state.active].path);
            activeSavedView = state.tabs[(size_t)state.active].view;
            hasActiveSavedView = true;
        }
        for (const auto& saved : state.tabs) {
            std::wstring path = AbsolutePath(saved.path);
            if (path.empty() || !FileExists(path)) continue;
            pendingTabViews_[SessionKey(path)] = saved.view;
            OpenFile(path, false, false);
        }
        bool anyDoc = false;
        for (auto& tab : tabs_) if (tab.view && tab.view->Doc()) { anyDoc = true; break; }
        if (!anyDoc) {
            for (auto& tab : tabs_) if (tab.view) DestroyWindow(tab.view->hwnd());
            tabs_.clear();
            active_ = -1;
            restoringSession_ = false;
            pendingTabViews_.clear();
            pendingReadingPositions_.clear();
            hasPendingSplitView_ = false;
            pendingSplitKey_.clear();
            return false;
        }
        if (state.split && !state.splitPath.empty()) {
            std::wstring splitPath = AbsolutePath(state.splitPath);
            if (FileExists(splitPath)) {
                hasPendingSplitView_ = true;
                pendingSplitKey_ = SessionKey(splitPath);
                pendingSplitView_ = state.splitView;
            }
        }
        active_ = -1;
        int target = -1;
        if (!activeSavedPath.empty()) {
            for (size_t i = 0; i < tabs_.size(); i++) {
                if (SessionKey(tabs_[i].path) == activeSavedPath) {
                    target = (int)i;
                    break;
                }
            }
        }
        if (target < 0 && !activeSavedPath.empty() && !tabs_.empty()) target = 0;
        if (target >= 0) SwitchTab(target);
        if (state.split && active_ >= 0) {
            if (state.splitPinned && hasPendingSplitView_) SetSplitPath(state.splitPath);
            else if (!state.splitPinned) ToggleSplit();
            // The split layout already resized the left view, so a scroll
            // fraction restored before it was applied to the wider single-pane
            // layout. Re-apply after the split layout settles.
            if (hasActiveSavedView && !activeSavedPath.empty() &&
                SessionKey(ActivePath()) == activeSavedPath &&
                active_ < (int)tabs_.size() && tabs_[(size_t)active_].view)
                ApplyViewState(tabs_[(size_t)active_].view.get(), activeSavedView);
        }
        restoringSession_ = false;
        pendingTabViews_.erase(SessionKey(activeSavedPath));
        hasPendingSplitView_ = false;
        pendingSplitKey_.clear();
        return true;
    }

    void MaybeNotifyDraftRestored(Tab& tab) {
        if (!tab.view || !tab.view->NotesDraftRestored() || tab.draftNoticeShown) return;
        tab.draftNoticeShown = true;
        ShowToast(TranslateUi(L"已恢复上次未保存的批注草稿，可保存后继续编辑"), 3800);
    }

    void RememberReadingPosition(DocView* view, const std::wstring& path) {
        if (!view || path.empty()) return;
        double fraction = view->ScrollFraction();
        if (fraction < 0) return;
        positions_.Set(path, fraction);
        positions_.Save(positionsPath_);
    }

    void RememberTabPosition(int index) {
        if (index < 0 || index >= (int)tabs_.size()) return;
        const std::wstring& path = tabs_[(size_t)index].path;
        std::wstring key = SessionKey(path);
        auto pv = pendingTabViews_.find(key);
        if (pv != pendingTabViews_.end()) {
            positions_.Set(path, std::clamp(pv->second.scroll, 0.0, 1.0));
            positions_.Save(positionsPath_);
            return;
        }
        auto pr = pendingReadingPositions_.find(key);
        if (pr != pendingReadingPositions_.end()) {
            positions_.Set(path, std::clamp(pr->second, 0.0, 1.0));
            positions_.Save(positionsPath_);
            return;
        }
        RememberReadingPosition(tabs_[(size_t)index].view.get(), path);
    }

    void RememberAllReadingPositions() {
        bool any = false;
        for (size_t i = 0; i < tabs_.size(); i++) {
            const std::wstring& path = tabs_[i].path;
            if (path.empty()) continue;
            std::wstring key = SessionKey(path);
            double fraction = -1.0;
            auto pv = pendingTabViews_.find(key);
            if (pv != pendingTabViews_.end()) {
                fraction = std::clamp(pv->second.scroll, 0.0, 1.0);
            } else {
                auto pr = pendingReadingPositions_.find(key);
                if (pr != pendingReadingPositions_.end())
                    fraction = std::clamp(pr->second, 0.0, 1.0);
                else if (tabs_[i].view)
                    fraction = tabs_[i].view->ScrollFraction();
            }
            if (fraction >= 0) {
                positions_.Set(path, fraction);
                any = true;
            }
        }
        if (any) positions_.Save(positionsPath_);
    }

    void NextTab(int dir) {
        if (tabs_.empty()) return;
        int count = (int)tabs_.size();
        int next = 0;
        if (active_ < 0) next = dir > 0 ? 0 : count - 1;
        else next = (active_ + dir + count) % count;
        SwitchTab(next);
    }

    void SwitchTab(int index) {
        if (index < -1 || index >= (int)tabs_.size()) return;
        if (index == active_) {
            if (DocView* v = ActiveView()) v->FocusView();
            return;
        }
        if (speech_.Speaking()) StopSpeech();
        RememberTabPosition(active_);
        bool reloadAfter = false;
        if (index >= 0) {
            Tab& next = tabs_[(size_t)index];
            if (next.externalChange) {
                if (next.view->HasUnsavedNotes() && !ConfirmSaveNotes(next.view.get())) return;
                next.externalChange = false;
                reloadAfter = true;
            }
        }
        active_ = index;
        focusedPane_ = 0;
        toolbarFocusActive_ = false;
        toolbarFocusCmd_ = 0;
        EnsureActiveTabVisible();
        LayoutChildren();
        if (active_ >= 0) {
            Tab& activeTab = tabs_[(size_t)active_];
            std::wstring key = SessionKey(activeTab.path);
            bool applied = false;
            auto pit = pendingTabViews_.find(key);
            if (pit != pendingTabViews_.end() && activeTab.view) {
                ApplyViewState(activeTab.view.get(), pit->second);
                pendingTabViews_.erase(pit);
                applied = true;
            }
            auto rit = pendingReadingPositions_.find(key);
            if (rit != pendingReadingPositions_.end()) {
                if (!applied && activeTab.view)
                    activeTab.view->RestoreScrollFraction(std::clamp(rit->second, 0.0, 1.0));
                pendingReadingPositions_.erase(rit);
            }
            MaybeNotifyDraftRestored(activeTab);
        }
        UpdateTitle();
        UpdateOutline();
        workspace_.SetActivePath(ActivePath(), true);
        StartWatching();
        if (reloadAfter) Reload(true);
        UpdateSplitContent();
        ApplyPendingSplitView();
        InvalidateChrome();
        if (DocView* v = ActiveView()) v->FocusView();
        SaveSession();
    }

    void StartWatching() {
        std::wstring path = ActivePath();
        if (path.empty()) {
            watcher_.Stop();
            return;
        }
        std::wstring dir = PathDir(path);
        if (!DirExists(dir)) {
            watcher_.Stop();
            return;
        }
        watcher_.Start(hwnd_, kFileChangedMsg, dir);
    }

    void OnFilesChanged() {
        if (loading_) return;
        bool changed = false;
        for (auto& tab : tabs_) {
            if (tab.path.empty()) continue;
            uint64_t now = FileWriteTimeUtc(tab.path);
            if (now && tab.fileTime && now == tab.fileTime) continue;
            if (tab.view && tab.view->HasUnsavedNotes()) {
                tab.externalChange = true;
                changed = true;
                continue;
            }
            if (&tab == ActiveTab()) {
                Reload(true);
                changed = true;
            } else {
                tab.externalChange = true;
                changed = true;
            }
        }
        if (changed) InvalidateChrome();
    }

    bool ConfirmEndEdit(DocView* view) {
        if (!view || !view->IsEditing()) return true;
        if (!view->EditDirty()) {
            view->CancelEdit();
            return true;
        }
        int result = lithemd::ui::ShowModal(
            hwnd_, settings_.theme, L"未保存的修改",
            L"当前文档有未保存的修改。保存后再退出编辑吗？",
            { { L"取消", false, false }, { L"不保存", false, true }, { L"保存", true, false } },
            2, 0);
        if (result == 0) return false;
        if (result == 2) {
            std::wstring error;
            if (!view->SaveEdit(&error)) {
                std::wstring msg = error.empty() ? L"保存文档失败" : error;
                MessageBoxW(hwnd_, TranslateUi(msg).c_str(), L"LitheMD", MB_OK | MB_ICONERROR);
                return false;
            }
        }
        view->CancelEdit();
        return true;
    }

    bool ConfirmSaveNotes(DocView* view) {
        if (!view || !view->HasUnsavedNotes() || !view->CanSaveNotes()) return true;
        int result = lithemd::ui::ShowModal(
            hwnd_, settings_.theme, TranslateUi(L"未保存的批注"),
            TranslateUi(L"当前文档有未保存的批注。\n\n是否保存后再继续？"),
            { { TranslateUi(L"取消"), false, false },
              { TranslateUi(L"不保存"), false, true },
              { TranslateUi(L"保存"), true, false } },
            2, 0);
        if (result == 0) return false;
        if (result == 1) {
            view->DiscardNotesDraft();
            return true;
        }
        std::wstring error;
        if (!view->SaveNotes(&error)) {
            std::wstring msg = error.empty() ? L"保存笔记失败" : error;
            MessageBoxW(hwnd_, TranslateUi(msg).c_str(),
                        L"LitheMD", MB_OK | MB_ICONERROR);
            return false;
        }
        return true;
    }

    bool ConfirmCloseAll() {
        for (auto& tab : tabs_) {
            if (tab.view && tab.view->IsEditing() && !ConfirmEndEdit(tab.view.get())) return false;
        }
        if (splitView_ && splitView_->IsEditing() && !ConfirmEndEdit(splitView_.get())) return false;
        bool dirty = false;
        for (auto& tab : tabs_)
            if (tab.view && tab.view->HasUnsavedNotes() && tab.view->CanSaveNotes()) dirty = true;
        if (splitView_ && splitView_->HasUnsavedNotes() && splitView_->CanSaveNotes()) dirty = true;
        if (!dirty) return true;
        int result = lithemd::ui::ShowModal(
            hwnd_, settings_.theme, TranslateUi(L"未保存的批注"),
            TranslateUi(L"部分标签页含未保存的批注。\n\n是否保存全部批注后退出？"),
            { { TranslateUi(L"取消"), false, false },
              { TranslateUi(L"不保存"), false, true },
              { TranslateUi(L"保存"), true, false } },
            2, 0);
        if (result == 0) return false;
        if (result == 1) {
            for (auto& tab : tabs_) if (tab.view) tab.view->DiscardNotesDraft();
            if (splitView_) splitView_->DiscardNotesDraft();
            return true;
        }
        for (auto& tab : tabs_) {
            if (!tab.view || !tab.view->HasUnsavedNotes() || !tab.view->CanSaveNotes()) continue;
            std::wstring error;
            if (!tab.view->SaveNotes(&error)) {
                std::wstring msg = error.empty() ? L"保存笔记失败" : error;
                MessageBoxW(hwnd_, TranslateUi(msg).c_str(),
                            L"LitheMD", MB_OK | MB_ICONERROR);
                return false;
            }
        }
        if (splitView_ && splitView_->HasUnsavedNotes() && splitView_->CanSaveNotes()) {
            std::wstring error;
            if (!splitView_->SaveNotes(&error)) {
                std::wstring msg = error.empty() ? L"保存笔记失败" : error;
                MessageBoxW(hwnd_, TranslateUi(msg).c_str(),
                            L"LitheMD", MB_OK | MB_ICONERROR);
                return false;
            }
        }
        return true;
    }

    void CloseTab(int index) {
        if (index < 0 || index >= (int)tabs_.size()) return;
        if (!ConfirmEndEdit(tabs_[(size_t)index].view.get())) return;
        if (!ConfirmSaveNotes(tabs_[(size_t)index].view.get())) return;
        if (index == active_ && speech_.Speaking()) StopSpeech();
        RememberTabPosition(index);
        std::wstring closingKey = SessionKey(tabs_[(size_t)index].path);
        if (!closingKey.empty()) {
            pendingTabViews_.erase(closingKey);
            pendingReadingPositions_.erase(closingKey);
        }
        int old = active_;
        DestroyWindow(tabs_[(size_t)index].view->hwnd());
        tabs_.erase(tabs_.begin() + index);
        if (tabs_.empty()) {
            active_ = -1;
        } else if (old == index) {
            active_ = std::min(index, (int)tabs_.size() - 1);
        } else if (old > index) {
            active_ = old - 1;
        }
        if (active_ < -1) active_ = -1;
        LayoutChildren();
        UpdateTitle();
        UpdateOutline();
        workspace_.SetActivePath(ActivePath(), false);
        StartWatching();
        UpdateSplitContent();
        ApplyPendingSplitView();
        InvalidateChrome();
        if (DocView* v = ActiveView()) v->FocusView();
        SaveSession();
    }

    void CloseCurrentTab() {
        if (SplitViewVisible() && CommandView() == splitView_.get()) {
            ToggleSplit();
            return;
        }
        if (active_ >= 0) CloseTab(active_);
    }

    void LayoutChildren() {
        if (!hwnd_) return;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        int tabStrip = (int)std::lround(kTabStripH * scale);
        int toolbar = (int)std::lround(kToolbarH * scale);
        int status = (int)std::lround(kStatusH * scale);
        int bodyY = tabStrip + toolbar;
        int bodyH = std::max(0, (int)rc.bottom - bodyY - status);
        int bodyW = std::max(0, (int)rc.right);
        DocView* active = ActiveView();
        DocView* focused = CommandView();
        bool outline = !presentation_ && active_ >= 0 && focused && outlineWanted_ &&
                       focused->CanOutline();
        int outlineW = outline ? (int)std::lround(kOutlineW * scale) : 0;
        bool workspaceShown = workspace_.hwnd() && workspace_.HasRoot() && settings_.workspaceVisible &&
                              !presentation_;
        bool workspaceRail = workspaceShown && settings_.workspaceRail;
        int workspaceW = workspaceShown ? (int)std::lround((workspaceRail ? 48 : 248) * scale) : 0;
        int contentX = presentation_ ? 0 : workspaceW;
        int contentW = std::max(0, bodyW - workspaceW - outlineW);
        int contentBodyY = presentation_ ? 0 : bodyY;
        int contentBodyH = presentation_ ? (int)rc.bottom : bodyH;

        // Batch child placement so tab/split/sidebar changes don't repaint
        // every visible pane several times at intermediate sizes.
        HDWP hdwp = BeginDeferWindowPos(12);
        auto place = [&](HWND child, int x, int y, int w, int h, bool show) {
            if (!child) return;
            bool visible = IsWindowVisible(child) != FALSE;
            if (!show) {
                if (!visible) return;
                if (hdwp) {
                    hdwp = DeferWindowPos(hdwp, child, nullptr, 0, 0, 0, 0,
                                          SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                                              SWP_HIDEWINDOW);
                } else {
                    ShowWindow(child, SW_HIDE);
                }
                return;
            }
            UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
            if (!visible) flags |= SWP_SHOWWINDOW;
            if (hdwp) {
                hdwp = DeferWindowPos(hdwp, child, nullptr, x, y, w, h, flags);
            } else {
                MoveWindow(child, x, y, w, h, FALSE);
                if (!visible) ShowWindow(child, SW_SHOW);
            }
        };
        // Do not repaint every tab while the user is dragging the window edge.
        // Move only the active view; hidden tabs are laid out when activated.
        // The home surface owns the whole content area: keep split state for
        // the next tab, but don't paint a stale split pane over the home page.
        bool splitShown = split_ && !presentation_ && active_ >= 0 && active && active->Doc();
        int activeW = splitShown ? contentW / 2 : contentW;
        if (home_)
            place(home_->hwnd(), contentX, contentBodyY, contentW, contentBodyH, active_ < 0);
        for (size_t i = 0; i < tabs_.size(); i++) {
            if (!tabs_[i].view) continue;
            bool show = (int)i == active_;
            place(tabs_[i].view->hwnd(), contentX, contentBodyY,
                  activeW, contentBodyH, show);
        }
        if (splitView_ && splitShown) {
            int leftW = contentW / 2;
            int rightW = contentW - leftW;
            if (DocView* v = ActiveView())
                place(v->hwnd(), contentX, contentBodyY, leftW, contentBodyH, true);
            place(splitView_->hwnd(), contentX + leftW, contentBodyY, rightW, contentBodyH, true);
        } else if (splitView_) {
            place(splitView_->hwnd(), 0, 0, 0, 0, false);
        }
        if (workspace_.hwnd())
            place(workspace_.hwnd(), 0, bodyY, workspaceW, bodyH, workspaceShown && !workspaceRail);
        if (outline_.hwnd())
            place(outline_.hwnd(), contentX + contentW, bodyY, outlineW, bodyH, outline);
        if (hdwp) EndDeferWindowPos(hdwp);
        if (outline && focused && focused->Doc()) outline_.SetItems(focused->Doc()->outline);
        EnsureActiveTabVisible();
    }

    void UpdateOutline() {
        DocView* view = CommandView();
        bool show = active_ >= 0 && view && outlineWanted_ && view->CanOutline();
        if (outline_.hwnd()) {
            if (show) {
                outline_.SetItems(view->Doc() ? view->Doc()->outline : std::vector<Heading>{});
                outline_.SetActive(view->VisibleHeadingBlock());
                ShowWindow(outline_.hwnd(), SW_SHOW);
            } else {
                outline_.SetItems({});
                ShowWindow(outline_.hwnd(), SW_HIDE);
            }
        }
        LayoutChildren();
    }

    void ToggleOutline() {
        DocView* v = CommandView();
        if (active_ < 0 || !v || !v->CanOutline()) return;
        outlineWanted_ = !outlineWanted_;
        UpdateOutline();
        InvalidateChrome();
    }

    void ApplySettingsToViews() {
        if (!positionsPath_.empty() && !FileExists(positionsPath_)) positions_.Clear();
        RebuildShortcuts();
        ForEachView([this](DocView* v) {
            v->ApplyTheme(settings_.theme);
            v->SetWheelStep(settings_.wheelStep);
            v->SetZoom(settings_.zoom);
            v->SetFontScale(settings_.fontScale);
            v->SetContentWidth(settings_.contentWidth);
            v->SetBackground(settings_.backgroundImage, settings_.backgroundOpacity,
                             settings_.backgroundFit, settings_.backgroundAnchor);
        });
        if (home_) {
            home_->SetRecent(settings_.recent);
            home_->SetWorkspaceHistory(settings_.workspaceHistory);
        }
        outline_.ApplyTheme(settings_.theme);
        workspace_.ApplyTheme(settings_.theme);
        SetDarkTitle(hwnd_, settings_.dark);
    }

    bool EncodingApplies() {
        Tab* tab = ActiveTab();
        Document* doc = tab && tab->view ? tab->view->Doc() : nullptr;
        return doc && !IsBinaryKind(doc->kind) && !Trim(doc->text).empty();
    }

    std::wstring EncodingSummary() {
        Tab* tab = ActiveTab();
        if (!tab) return L"当前没有活动文档";
        Document* doc = tab->view ? tab->view->Doc() : nullptr;
        if (!doc) return L"当前文档未加载完成";
        if (IsBinaryKind(doc->kind)) return L"当前文件不支持编码调整";
        if (Trim(doc->text).empty()) return L"文档为空";
        std::wstring s = L"当前编码：";
        s += doc->encoding.empty() ? EncodingName(tab->encoding) : doc->encoding;
        s += L"    文档语言：";
        s += LanguageShortName(doc->language);
        if (doc->encodingUncertain) s += L"    ·    编码不确定";
        if (doc->encodingRepaired) s += L"    ·    已修复乱码";
        return s;
    }

    void OpenFullscreenColorPicker(int presetIndex) {
        if (settings_.inkPresets.empty()) settings_.inkPresets = DefaultInkPresets();
        settings_.NormalizeInkPresets();
        if (presetIndex < 0 || presetIndex >= (int)settings_.inkPresets.size()) presetIndex = 0;
        Color initial = settings_.inkPresets[(size_t)presetIndex];
        HWND owner = overlay_ && overlay_->toolbarHwnd() ? overlay_->toolbarHwnd() : hwnd_;
        auto* win = new ColorPickerWindow(owner, &settings_, presetIndex, initial,
            [this] {
                ForEachView([this](DocView* v) { v->SetSettings(&settings_); });
                if (overlay_) overlay_->ApplySettings();
                InvalidateChrome();
            },
            [this](int index) {
                if (overlay_) overlay_->UsePalettePreset(index);
                ForEachView([this](DocView* v) { v->SetSettings(&settings_); });
                InvalidateChrome();
            });
        if (!win->Create()) delete win;
    }

    void ShowFullscreenInkMenu() {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        AppendMenuW(menu, MF_STRING, CMD_FULLSCREEN_INK, L"进入全屏笔迹");
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd_);
        int picked = (int)TrackPopupMenu(menu,
            TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
        DestroyMenu(menu);
        if (picked == CMD_FULLSCREEN_INK) Command(CMD_FULLSCREEN_INK);
    }

    void EnterFullscreenInk() {
        if (!overlay_) {
            FullscreenInkOverlay::Callbacks cb;
            cb.exit = [this] {
                if (overlay_) overlay_->Hide();
                if (hwnd_) SetForegroundWindow(hwnd_);
                InvalidateChrome();
            };
            cb.settings = [this] { OpenSettings(true, true); };
            cb.palette = [this](int preset) { OpenFullscreenColorPicker(preset); };
            cb.paletteChanged = [this] {
                ForEachView([this](DocView* v) { v->SetSettings(&settings_); });
                InvalidateChrome();
            };
            overlay_ = std::make_unique<FullscreenInkOverlay>(hwnd_, &settings_, std::move(cb));
        }
        overlay_->ApplySettings();
        if (!overlay_->Show()) {
            MessageBoxW(hwnd_, L"无法创建全屏笔迹叠加层。", L"LitheMD",
                        MB_OK | MB_ICONWARNING);
        }
    }

    void UpdateUiTargets() {
        if (!hwnd_) return;
        UINT dpi = GetDpiForWindow(hwnd_);
        float scale = dpi ? dpi / 96.0f : 1.0f;
        RECT client{};
        GetClientRect(hwnd_, &client);
        if (buttons_.empty())
            BuildButtons(client.right / scale);
        POINT origin{ 0, 0 };
        ClientToScreen(hwnd_, &origin);
        auto rectDips = [&](float x, float y, float w, float h) {
            RECT r{ origin.x + (LONG)std::lround(x * scale),
                    origin.y + (LONG)std::lround(y * scale),
                    origin.x + (LONG)std::lround((x + w) * scale),
                    origin.y + (LONG)std::lround((y + h) * scale) };
            return r;
        };
        for (auto& b : buttons_) {
            if (b.cmd == CMD_OPEN_MENU)
                lithemd::ui::SetUiTarget(L"main.open", rectDips(b.rect.x, b.rect.y, b.rect.w, b.rect.h));
            else if (b.cmd == CMD_SETTINGS)
                lithemd::ui::SetUiTarget(L"main.settings", rectDips(b.rect.x, b.rect.y, b.rect.w, b.rect.h));
            else if (b.cmd == CMD_EDIT)
                lithemd::ui::SetUiTarget(L"main.edit", rectDips(b.rect.x, b.rect.y, b.rect.w, b.rect.h));
        }
        lithemd::ui::SetUiTarget(
            L"main.tabs",
            rectDips(0, 0, client.right / scale, (float)kTabStripH));
        if (DocView* view = CommandView(); view && view->hwnd()) {
            RECT vr{};
            GetWindowRect(view->hwnd(), &vr);
            lithemd::ui::SetUiTarget(L"main.content", vr);
            lithemd::ui::SetUiTarget(L"editor.pane", vr);
        }
        if (workspace_.hwnd() && IsWindowVisible(workspace_.hwnd())) {
            RECT wr{};
            GetWindowRect(workspace_.hwnd(), &wr);
            lithemd::ui::SetUiTarget(L"main.workspace", wr);
        }
    }

    void SyncTutorialToOwner() {
        if (!tutorial_ || !tutorial_->active()) return;
        UpdateUiTargets();
        tutorial_->SyncToOwner();
    }

    void ShowTutorial(const std::wstring& id = L"lithemd.getStarted") {
        if (!hwnd_) return;
        std::wstring cfg = settings_.configPath.empty() ? Settings::ResolveConfigPath()
                                                        : settings_.configPath;
        auto catalog = lithemd::ui::LoadTutorialCatalog(PathDir(cfg));
        const lithemd::ui::TutorialEntry* entry = nullptr;
        for (auto& item : catalog) {
            if (_wcsicmp(item.tutorial.id.c_str(), id.c_str()) == 0) {
                entry = &item;
                break;
            }
        }
        if (!entry) {
            ShowToast(L"没有找到教程");
            return;
        }
        UpdateUiTargets();
        if (!tutorial_) tutorial_ = std::make_unique<lithemd::ui::TutorialOverlay>();
        std::wstring tutorialId = entry->tutorial.id;
        if (settingsWin_ && !tutorialHiddenSettings_ && IsWindowVisible(settingsWin_->hwnd())) {
            tutorialHiddenSettings_ = settingsWin_->hwnd();
            ShowWindow(tutorialHiddenSettings_, SW_HIDE);
        }
        int startStep = settings_.IsTutorialDone(tutorialId)
                            ? 0
                            : (settings_.tutorialProgress.count(tutorialId)
                                   ? settings_.tutorialProgress[tutorialId]
                                   : 0);
        bool started = tutorial_->Start(
            hwnd_, entry->tutorial, settings_.theme, startStep,
            [this, tutorialId](int step) {
                settings_.tutorialProgress[tutorialId] = step;
                settings_.Save();
            },
            [this, tutorialId] {
                settings_.SetTutorialDone(tutorialId, true);
                settings_.tutorialProgress.erase(tutorialId);
                settings_.Save();
                if (tutorialHiddenSettings_ && IsWindow(tutorialHiddenSettings_)) {
                    ShowWindow(tutorialHiddenSettings_, SW_SHOW);
                    SetForegroundWindow(tutorialHiddenSettings_);
                }
                tutorialHiddenSettings_ = nullptr;
                InvalidateChrome();
            });
        if (!started && tutorialHiddenSettings_) {
            ShowWindow(tutorialHiddenSettings_, SW_SHOW);
            tutorialHiddenSettings_ = nullptr;
        }
    }

    void ShowTutorialList() {
        if (!hwnd_) return;
        std::wstring cfg = settings_.configPath.empty() ? Settings::ResolveConfigPath()
                                                        : settings_.configPath;
        auto catalog = lithemd::ui::LoadTutorialCatalog(PathDir(cfg));
        if (catalog.empty()) {
            ShowToast(L"没有可用教程");
            return;
        }
        std::vector<lithemd::ui::DrawerItem> items;
        for (size_t i = 0; i < catalog.size(); ++i) {
            lithemd::ui::DrawerItem item;
            item.id = (int)i + 1;
            item.title = catalog[i].tutorial.title.empty() ? catalog[i].tutorial.id
                                                           : catalog[i].tutorial.title;
            item.subtitle = catalog[i].tutorial.description;
            item.done = settings_.IsTutorialDone(catalog[i].tutorial.id);
            items.push_back(std::move(item));
        }
        HWND owner = (settingsWin_ && IsWindowVisible(settingsWin_->hwnd()))
                         ? settingsWin_->hwnd()
                         : hwnd_;
        int picked = lithemd::ui::ShowDrawer(owner, settings_.theme, L"教程",
                                             L"选择要播放的教程；✓ 表示已完成", items);
        if (picked > 0 && picked <= (int)catalog.size()) {
            ShowTutorial(catalog[(size_t)(picked - 1)].tutorial.id);
        }
    }
    void OpenSettings(bool fullscreenSection = false, bool topmost = false) {
        if (settingsWin_) {
            if (topmost) settingsWin_->SetTopmost(true);
            if (fullscreenSection) settingsWin_->FocusFullscreenSection();
            settingsWin_->Activate();
            return;
        }
        ReloadUiLanguages();
        SetUiLanguage(settings_.uiLanguage);
        settingsWin_ = new SettingsWindow(&settings_, ActivePath(), [this] {
            ApplySettingsToViews();
            if (overlay_) overlay_->ApplySettings();
            UpdateTitle();
            InvalidateChrome();
        }, [this] {
            settingsWin_ = nullptr;
            if (home_) home_->SetRecent(settings_.recent);
            if (overlay_) {
                overlay_->SetHotkeysEnabled(true);
                if (HWND tb = overlay_->toolbarHwnd()) SetForegroundWindow(tb);
            }
            InvalidateChrome();
        }, [this](int cmd) {
            Command(cmd);
        }, [this] {
            return EncodingSummary();
        }, [this] {
            return EncodingApplies();
        });
        bool ok = settingsWin_->Create(hwnd_);
        if (!ok) {
            delete settingsWin_;
            settingsWin_ = nullptr;
        } else {
            if (topmost) settingsWin_->SetTopmost(true);
            if (fullscreenSection) settingsWin_->FocusFullscreenSection();
        }
    }

    void ToggleTheme() {
        settings_.theme = settings_.theme == L"dark" ? L"blue" : L"dark";
        settings_.dark = settings_.theme == L"dark";
        settings_.Save();
        ForEachView([this](DocView* v) { v->ApplyTheme(settings_.theme); });
        outline_.ApplyTheme(settings_.theme);
        workspace_.ApplyTheme(settings_.theme);
        SetDarkTitle(hwnd_, settings_.dark);
        if (settingsWin_) settingsWin_->ApplyTheme();
        InvalidateChrome();
    }

    void SetZoom(double z) {
        z = std::max(0.6, std::min(2.5, z));
        z = std::round(z * 100.0) / 100.0;
        if (std::abs(z - settings_.zoom) >= 0.001) {
            settings_.zoom = z;
            settings_.Save();
        }
        // Always forward: pressing Zoom In/Reset while fit-width is active
        // must return the reader to an explicit percentage.
        ForEachView([z](DocView* v) { v->SetZoom(z); });
        InvalidateChrome();
    }

    void ShowViewPresetMenu() {
        DocView* v = CommandView();
        if (!v || !v->SupportsPagedReading()) return;
        UpdateUiTargets();
        RECT anchor{};
        bool found = false;
        UINT dpi = GetDpiForWindow(hwnd_);
        float scale = dpi ? dpi / 96.0f : 1.0f;
        POINT origin{ 0, 0 };
        ClientToScreen(hwnd_, &origin);
        for (auto& b : buttons_) {
            if (b.cmd != CMD_VIEW_MENU) continue;
            anchor.left = origin.x + (LONG)std::lround(b.rect.x * scale);
            anchor.top = origin.y + (LONG)std::lround(b.rect.y * scale);
            anchor.right = origin.x + (LONG)std::lround((b.rect.x + b.rect.w) * scale);
            anchor.bottom = origin.y + (LONG)std::lround((b.rect.y + b.rect.h) * scale);
            found = true;
            break;
        }
        if (!found) {
            POINT pt{};
            GetCursorPos(&pt);
            anchor = { pt.x - 8, pt.y - 8, pt.x + 8, pt.y + 8 };
        }
        auto label = [&](int cmd, bool selected) {
            return std::wstring(selected ? L"✓ " : L"   ") + CommandTooltipLabel(cmd);
        };
        std::vector<lithemd::ui::FlyoutItem> items;
        items.push_back({ CMD_FIT_WIDTH, label(CMD_FIT_WIDTH, v->PageFitWidth()), true });
        items.push_back({ CMD_FIT_HEIGHT, label(CMD_FIT_HEIGHT, v->PageFitHeight()), true });
        items.push_back({ CMD_FIT_PAGE, label(CMD_FIT_PAGE, v->PageFitWholePage()), true });
        int command = lithemd::ui::ShowFlyout(hwnd_, settings_.theme, anchor, items);
        if (command > 0) Command(command);
    }

    void ShowOpenMenu() {
        UpdateUiTargets();
        std::vector<lithemd::ui::FlyoutItem> items;
        items.push_back({ CMD_OPEN, TranslateUi(L"打开文件"), true });
        items.push_back({ CMD_OPEN_FOLDER, TranslateUi(L"打开文件夹"), true });
        if (workspace_.HasRoot()) {
            items.push_back({ 0, L"", true });
            if (!settings_.workspaceVisible) {
                items.push_back({ CMD_WORKSPACE_EXPAND, TranslateUi(L"显示工作区"), true });
            } else {
                if (settings_.workspaceRail)
                    items.push_back({ CMD_WORKSPACE_EXPAND, TranslateUi(L"展开工作区"), true });
                else
                    items.push_back({ CMD_WORKSPACE_RAIL, TranslateUi(L"折叠为图标栏"), true });
                items.push_back({ CMD_WORKSPACE_HIDE, TranslateUi(L"隐藏工作区"), true });
            }
            items.push_back({ CMD_REFRESH_WORKSPACE, TranslateUi(L"刷新工作区"), true });
            if (!ActivePath().empty())
                items.push_back({ CMD_LOCATE, TranslateUi(L"定位当前文件"), true });
        }
        RECT anchor{};
        {
            POINT pt{};
            GetCursorPos(&pt);
            anchor = { pt.x - 8, pt.y - 8, pt.x + 8, pt.y + 8 };
        }
        int command = lithemd::ui::ShowFlyout(hwnd_, settings_.theme, anchor, items);
        if (command > 0) Command(command);
    }

    void OpenFileDialog() {
        wchar_t file[32768] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        std::wstring filter = TranslateUi(L"所有支持的文件") + L'\0' +
            L"*.md;*.markdown;*.mdown;*.mkd;*.mdx;*.json;*.jsonc;*.ipynb;*.csv;*.tsv;*.txt;*.log;*.yml;*.yaml;*.xml;*.ini;*.toml;*.doc;*.docx;*.xls;*.xlsx;*.pdf;*.zip;*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.ico;*.webp\0" +
            L"Markdown\0*.md;*.markdown;*.mdown;*.mkd;*.mdx\0" +
            TranslateUi(L"JSON / Notebook / 对话记录") + L"\0*.json;*.jsonc;*.geojson;*.webmanifest;*.ipynb\0" +
            TranslateUi(L"表格") + L"\0*.csv;*.tsv;*.xls;*.xlsx\0" +
            L"Word\0*.doc;*.docx\0" +
            L"PDF\0*.pdf\0" +
            L"ZIP\0*.zip\0" +
            TranslateUi(L"图片") + L"\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.ico;*.webp\0" +
            TranslateUi(L"纯文本") + L"\0*.txt;*.log;*.yml;*.yaml;*.xml;*.ini;*.toml\0" +
            TranslateUi(L"所有文件") + L"\0*.*\0" + L'\0';
        std::wstring dialogTitle = TranslateUi(L"打开文件 - LitheMD");
        ofn.lpstrFilter = filter.c_str();
        ofn.lpstrFile = file;
        ofn.nMaxFile = 32768;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
        ofn.lpstrTitle = dialogTitle.c_str();
        if (GetOpenFileNameW(&ofn)) OpenFile(file, true, true);
    }

    void OpenFolderDialog() {
        std::wstring folder = PickFolder(hwnd_, TranslateUi(L"打开文件夹 - LitheMD"));
        if (!folder.empty()) OpenWorkspace(folder, true);
    }

    void OpenWorkspace(const std::wstring& path, bool show) {
        std::wstring error;
        if (!workspace_.OpenRoot(path, &error)) {
            MessageBoxW(hwnd_, TranslateUi(error.empty() ? L"无法打开该文件夹。" : error).c_str(),
                        L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        settings_.workspaceRoot = workspace_.Model().Root();
        settings_.workspaceHistory.erase(
            std::remove_if(settings_.workspaceHistory.begin(), settings_.workspaceHistory.end(),
                [&](const std::wstring& p) {
                    return _wcsicmp(p.c_str(), settings_.workspaceRoot.c_str()) == 0;
                }),
            settings_.workspaceHistory.end());
        settings_.workspaceHistory.insert(settings_.workspaceHistory.begin(), settings_.workspaceRoot);
        while (settings_.workspaceHistory.size() > Settings::MaxWorkspaceHistory)
            settings_.workspaceHistory.pop_back();
        settings_.workspaceVisible = show;
        settings_.workspaceRail = false;
        settings_.Save();
        if (home_) home_->SetWorkspaceHistory(settings_.workspaceHistory);
        workspace_.SetActivePath(FocusedPath(), false);
        LayoutChildren();
        InvalidateChrome();
    }

    void ToggleWorkspace() {
        if (settings_.workspaceVisible) {
            settings_.workspaceVisible = false;
            settings_.workspaceRail = false;
            settings_.Save();
            LayoutChildren();
            InvalidateChrome();
            return;
        }
        if (!workspace_.HasRoot()) {
            OpenFolderDialog();
            return;
        }
        settings_.workspaceVisible = true;
        settings_.workspaceRail = false;
        settings_.Save();
        workspace_.SetActivePath(FocusedPath(), false);
        LayoutChildren();
        InvalidateChrome();
    }

    void ShowPathDialog() {
        std::wstring initial = ActivePath();
        if (initial.empty()) initial = settings_.workspaceRoot;
        bool ok = false;
        std::wstring input = ShowTextInput(hwnd_, TranslateUi(L"输入路径 - LitheMD"),
                                           TranslateUi(L"输入文件、文件夹或 ZIP 路径，支持 %USERPROFILE% 和相对路径。"),
                                           initial, false, settings_.dark, &ok);
        if (!ok) return;
        std::wstring base = ActivePath().empty() ? settings_.workspaceRoot : PathDir(ActivePath());
        std::wstring path = ResolveUserPath(input, base);
        if (path.empty()) return;
        if (DirExists(path)) {
            OpenWorkspace(path, true);
        } else if (FileExists(path)) {
            if (IsArchivePath(path)) OpenArchive(path);
            else OpenFile(path, true, true);
        } else {
            MessageBoxW(hwnd_, TranslateUi(L"路径不存在或无法访问。").c_str(), L"LitheMD",
                        MB_OK | MB_ICONWARNING);
        }
    }

    bool EnsureSplitView() {
        if (splitView_) return true;
        auto view = std::make_unique<DocView>();
        view->SetSettings(&settings_);
        if (!view->Create(hwnd_, 300)) return false;
        view->ApplyTheme(settings_.theme);
        view->SetWheelStep(settings_.wheelStep);
        view->SetZoom(settings_.zoom);
        view->SetFontScale(settings_.fontScale);
        view->SetContentWidth(settings_.contentWidth);
        WireView(view.get(), false);
        splitView_ = std::move(view);
        return true;
    }

    void ApplyPendingSplitView() {
        if (!splitView_ || !splitView_->Doc()) return;
        if (hasPendingSplitView_ && !pendingSplitKey_.empty() && split_ && !splitPath_.empty() &&
            SessionKey(splitPath_) == pendingSplitKey_) {
            ApplyViewState(splitView_.get(), pendingSplitView_);
            hasPendingSplitView_ = false;
            pendingSplitKey_.clear();
            pendingSplitScroll_ = -1;
            return;
        }
        if (pendingSplitScroll_ >= 0 && split_ && !splitPath_.empty()) {
            splitView_->RestoreScrollFraction(std::clamp(pendingSplitScroll_, 0.0, 1.0));
            pendingSplitScroll_ = -1;
        }
    }

    void UpdateSplitContent() {
        if (!split_ || !splitView_) return;
        std::wstring path = splitPinned_ ? splitTargetPath_ : ActivePath();
        if (path.empty()) {
            splitView_->ClearDocument();
            splitPath_.clear();
            pendingSplitScroll_ = -1;
            return;
        }
        if (_wcsicmp(splitPath_.c_str(), path.c_str()) == 0 && splitView_->Doc()) return;
        std::wstring err;
        TextEncoding encoding = TextEncoding::Auto;
        DocLanguage language = settings_.documentLanguage;
        std::unique_ptr<Document> doc = LoadDocument(path, err, encoding, language, false);
        pendingSplitScroll_ = -1;
        if (doc) {
            splitView_->SetDocument(std::move(doc));
            double saved = positions_.Get(path);
            if (saved >= 0) pendingSplitScroll_ = saved;
        } else {
            splitView_->SetError(err.empty() ? L"无法打开该文件" : err, path, L"");
        }
        splitPath_ = path;
    }

    void SetSplitPath(const std::wstring& path) {
        if (path.empty()) return;
        if (!EnsureSplitView()) return;
        splitPinned_ = true;
        splitTargetPath_ = path;
        splitPath_.clear();
        split_ = true;
        focusedPane_ = 0;
        UpdateSplitContent();
        LayoutChildren();
        ApplyPendingSplitView();
        InvalidateChrome();
        SaveSession();
    }

    void ToggleSplit() {
        if (split_) {
            split_ = false;
            focusedPane_ = 0;
            if (splitView_) splitView_->ClearDocument();
            splitPath_.clear();
            splitPinned_ = false;
            splitTargetPath_.clear();
            UpdateOutline();
            ApplyPendingSplitView();
            UpdateTitle();
            InvalidateChrome();
            SaveSession();
            return;
        }
        if (active_ < 0 || !ActiveView() || !ActiveView()->Doc()) return;
        if (!EnsureSplitView()) return;
        split_ = true;
        splitPinned_ = false;
        focusedPane_ = 0;
        splitTargetPath_.clear();
        splitPath_.clear();
        UpdateSplitContent();
        LayoutChildren();
        ApplyPendingSplitView();
        UpdateTitle();
        InvalidateChrome();
        SaveSession();
    }

    void OpenSplitFileDialog() {
        wchar_t file[32768] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        std::wstring filter = TranslateUi(L"所有支持的文件") + L'\0' +
            L"*.md;*.markdown;*.mdown;*.mkd;*.mdx;*.json;*.jsonc;*.ipynb;*.csv;*.tsv;*.txt;*.log;*.yml;*.yaml;*.xml;*.ini;*.toml;*.doc;*.docx;*.xls;*.xlsx;*.pdf;*.zip;*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.ico;*.webp\0" +
            L"Markdown\0*.md;*.markdown;*.mdown;*.mkd;*.mdx\0" +
            L"JSON / Notebook\0*.json;*.jsonc;*.geojson;*.webmanifest;*.ipynb\0" +
            TranslateUi(L"表格") + L"\0*.csv;*.tsv;*.xls;*.xlsx\0" +
            L"Word\0*.doc;*.docx\0" +
            L"PDF\0*.pdf\0" +
            L"ZIP\0*.zip\0" +
            TranslateUi(L"图片") + L"\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.ico;*.webp\0" +
            TranslateUi(L"纯文本") + L"\0*.txt;*.log;*.yml;*.yaml;*.xml;*.ini;*.toml\0" +
            TranslateUi(L"所有文件") + L"\0*.*\0" + L'\0';
        std::wstring dialogTitle = TranslateUi(L"选择右侧分屏文档 - LitheMD");
        ofn.lpstrFilter = filter.c_str();
        ofn.lpstrFile = file;
        ofn.nMaxFile = 32768;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
        ofn.lpstrTitle = dialogTitle.c_str();
        if (GetOpenFileNameW(&ofn)) SetSplitPath(file);
    }

    void ShowSplitMenu() {
        UpdateUiTargets();
        RECT anchor{};
        bool found = false;
        UINT dpi = GetDpiForWindow(hwnd_);
        float scale = dpi ? dpi / 96.0f : 1.0f;
        POINT origin{ 0, 0 };
        ClientToScreen(hwnd_, &origin);
        for (auto& b : buttons_) {
            if (b.cmd != CMD_SPLIT_MENU) continue;
            anchor.left = origin.x + (LONG)std::lround(b.rect.x * scale);
            anchor.top = origin.y + (LONG)std::lround(b.rect.y * scale);
            anchor.right = origin.x + (LONG)std::lround((b.rect.x + b.rect.w) * scale);
            anchor.bottom = origin.y + (LONG)std::lround((b.rect.y + b.rect.h) * scale);
            found = true;
            break;
        }
        if (!found) {
            POINT pt{};
            GetCursorPos(&pt);
            anchor = { pt.x - 8, pt.y - 8, pt.x + 8, pt.y + 8 };
        }
        std::vector<lithemd::ui::FlyoutItem> items;
        if (split_) items.push_back({ CMD_SPLIT, TranslateUi(L"关闭分屏"), true });
        items.push_back({ CMD_SPLIT_CURRENT,
            std::wstring(split_ && !splitPinned_ ? L"✓ " : L"   ") + TranslateUi(L"并排当前文档"), true });
        items.push_back({ CMD_SPLIT_CHOOSE, TranslateUi(L"选择右侧文档…"), true });
        bool anyTab = false;
        for (int i = 0; i < (int)tabs_.size(); i++) {
            if (i == active_) continue;
            if (!anyTab) { items.push_back({ 0, L"", true }); anyTab = true; }
            items.push_back({ CMD_SPLIT_TAB_BASE + i,
                std::wstring(split_ && splitPinned_ &&
                    _wcsicmp(splitTargetPath_.c_str(), tabs_[(size_t)i].path.c_str()) == 0 ? L"✓ " : L"   ") +
                TranslateUi(L"右侧打开：") + TabTitle(tabs_[(size_t)i]), true });
        }
        int command = lithemd::ui::ShowFlyout(hwnd_, settings_.theme, anchor, items);
        if (command > 0) Command(command);
    }

    void TogglePresentation() {
        if (active_ < 0 || !CommandView() || !CommandView()->Doc()) return;
        presentation_ = !presentation_;
        if (presentation_) {
            savedStyle_ = (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE);
            savedPlacement_.length = sizeof(savedPlacement_);
            placementSaved_ = GetWindowPlacement(hwnd_, &savedPlacement_) != FALSE;
            MONITORINFO mi{ sizeof(mi) };
            GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        } else {
            SetWindowLongPtrW(hwnd_, GWL_STYLE, savedStyle_);
            if (placementSaved_) SetWindowPlacement(hwnd_, &savedPlacement_);
            SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        }
        SetDarkTitle(hwnd_, settings_.dark);
        LayoutChildren();
        InvalidateChrome();
        if (DocView* v = CommandView()) v->FocusView();
    }

    void OpenColorPicker(DocView* view, int presetIndex = -1) {
        if (!view) return;
        if (presetIndex < 0) {
            int position = view->CurrentInkColorIndex();
            if (position >= 0 && position < (int)settings_.inkToolbarPresets.size())
                presetIndex = settings_.inkToolbarPresets[(size_t)position];
        }
        if (settings_.inkPresets.empty()) settings_.inkPresets = DefaultInkPresets();
        settings_.NormalizeInkPresets();
        if (presetIndex < 0 || presetIndex >= (int)settings_.inkPresets.size()) presetIndex = 0;
        Color initial = settings_.inkPresets[(size_t)presetIndex];
        auto* win = new ColorPickerWindow(hwnd_, &settings_, presetIndex, initial,
            [this] {
                ForEachView([this](DocView* v) { v->SetSettings(&settings_); });
                InvalidateChrome();
            },
            [this](int index) {
                if (index < 0 || index >= (int)settings_.inkPresets.size()) return;
                ForEachView([this, index](DocView* v) {
                    v->SetSettings(&settings_);
                    auto pos = std::find(settings_.inkToolbarPresets.begin(),
                                         settings_.inkToolbarPresets.end(), index);
                    if (pos != settings_.inkToolbarPresets.end())
                        v->SelectInkColor((int)(pos - settings_.inkToolbarPresets.begin()));
                });
                InvalidateChrome();
            });
        if (!win->Create()) delete win;
    }

    void NewCanvas() {
        int w = std::clamp(settings_.canvasWidth, Settings::MinCanvasSize, Settings::MaxCanvasSize);
        int h = std::clamp(settings_.canvasHeight, Settings::MinCanvasSize, Settings::MaxCanvasSize);
        static const unsigned char whitePng[] = {
            0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
            0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x08,0x06,0x00,0x00,0x00,0x1F,0x15,0xC4,
            0x89,0x00,0x00,0x00,0x0C,0x49,0x44,0x41,0x54,0x78,0x9C,0x63,0xF8,0xFF,0xFF,0x3F,
            0x00,0x05,0xFE,0x02,0xFE,0x0D,0xEF,0x46,0xB8,0x00,0x00,0x00,0x00,0x49,0x45,0x4E,
            0x44,0xAE,0x42,0x60,0x82
        };
        static const unsigned char blackPng[] = {
            0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
            0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x08,0x06,0x00,0x00,0x00,0x1F,0x15,0xC4,
            0x89,0x00,0x00,0x00,0x0C,0x49,0x44,0x41,0x54,0x78,0x9C,0x63,0x60,0x60,0x60,0x00,
            0x00,0x00,0x04,0x00,0x01,0xF6,0x17,0x38,0x55,0x00,0x00,0x00,0x00,0x49,0x45,0x4E,
            0x44,0xAE,0x42,0x60,0x82
        };
        auto doc = std::make_unique<Document>();
        doc->kind = DocKind::Image;
        doc->title = L"画布 " + std::to_wstring(w) + L"×" + std::to_wstring(h);
        doc->subtitle = settings_.canvasDark ? L"黑色画布" : L"白色画布";
        doc->image = std::make_shared<ImageRef>();
        const unsigned char* data = settings_.canvasDark ? blackPng : whitePng;
        size_t size = settings_.canvasDark ? sizeof(blackPng) : sizeof(whitePng);
        doc->image->bytes.assign(data, data + size);
        doc->image->mime = L"image/png";
        doc->image->cacheKey = std::wstring(L"canvas:") + (settings_.canvasDark ? L"dark:" : L"light:") +
                               std::to_wstring(w) + L"x" + std::to_wstring(h);
        doc->imageW = w;
        doc->imageH = h;
        doc->sourceAllowed = false;
        doc->sourceDefault = false;

        auto view = std::make_unique<DocView>();
        view->SetSettings(&settings_);
        if (!view->Create(hwnd_, 200 + (int)tabs_.size())) {
            MessageBoxW(hwnd_, TranslateUi(L"无法创建画布窗口。").c_str(), L"LitheMD", MB_OK | MB_ICONWARNING);
            return;
        }
        view->ApplyTheme(settings_.theme);
        view->SetWheelStep(settings_.wheelStep);
        view->SetZoom(settings_.zoom);
        view->SetFontScale(settings_.fontScale);
        view->SetContentWidth(settings_.contentWidth);
        WireView(view.get(), false);
        view->SetDocument(std::move(doc));
        Tab tab;
        tab.title = L"画布 " + std::to_wstring(w) + L"×" + std::to_wstring(h);
        tab.view = std::move(view);
        tabs_.push_back(std::move(tab));
        SwitchTab((int)tabs_.size() - 1);
        if (DocView* v = ActiveView()) v->SetInkMode(true);
        UpdateTitle();
        InvalidateChrome();
    }

    void OpenArchive(const std::wstring& path);

    void OpenFile(const std::wstring& pathIn, bool addRecent, bool activate) {
        if (pathIn.empty()) return;
        if (loading_) {
            if (pendingOpens_.size() < 32)
                pendingOpens_.push_back({ pathIn, addRecent, activate });
            return;
        }
        std::wstring path = AbsolutePath(pathIn);
        if (DirExists(path)) {
            OpenWorkspace(path, true);
            ProcessPendingOpens();
            return;
        }
        if (IsArchivePath(path) && FileExists(path)) {
            OpenArchive(path);
            ProcessPendingOpens();
            return;
        }
        for (size_t i = 0; i < tabs_.size(); i++) {
            if (_wcsicmp(tabs_[i].path.c_str(), path.c_str()) == 0) {
                if (activate) {
                    SwitchTab((int)i);
                    Tab* current = ActiveTab();
                    if (current && _wcsicmp(current->path.c_str(), path.c_str()) == 0) {
                        uint64_t now = FileWriteTimeUtc(path);
                        if (now && now != current->fileTime) Reload(false);
                    }
                }
                ProcessPendingOpens();
                return;
            }
        }
        loading_ = true;
        HCURSOR oldCursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        std::wstring err;
        TextEncoding encoding = TextEncoding::Auto;
        DocLanguage language = settings_.documentLanguage;
        std::unique_ptr<Document> doc = LoadDocument(path, err, encoding, language, false);
        auto view = std::make_unique<DocView>();
        view->SetSettings(&settings_);
        if (!view->Create(hwnd_, 200 + (int)tabs_.size())) {
            loading_ = false;
            SetCursor(oldCursor);
            MessageBoxW(hwnd_, TranslateUi(L"无法创建文档窗口。").c_str(), L"LitheMD", MB_OK | MB_ICONWARNING);
            ProcessPendingOpens();
            return;
        }
        view->ApplyTheme(settings_.theme);
        view->SetWheelStep(settings_.wheelStep);
        view->SetZoom(settings_.zoom);
        view->SetFontScale(settings_.fontScale);
        view->SetContentWidth(settings_.contentWidth);
        WireView(view.get(), false);
        Tab tab;
        tab.path = path;
        tab.fileTime = FileWriteTimeUtc(path);
        tab.encoding = encoding;
        tab.language = language;
        tab.view = std::move(view);
        tab.error = !doc;
        if (doc) {
            tab.view->SetDocument(std::move(doc));
            double saved = positions_.Get(path);
            if (saved >= 0) pendingReadingPositions_[SessionKey(path)] = saved;
            if (addRecent) {
                settings_.AddRecent(path);
                if (home_) home_->SetRecent(settings_.recent);
            }
        } else {
            tab.view->SetError(err.empty() ? L"无法打开该文件" : err, path, SourceTextForError(path));
        }
        tabs_.push_back(std::move(tab));
        loading_ = false;
        SetCursor(oldCursor);
        if (activate) {
            tabScroll_ = 1000000.0f;
            SwitchTab((int)tabs_.size() - 1);
            workspace_.SetActivePath(path, true);
        } else {
            LayoutChildren();
            InvalidateChrome();
        }
        SaveSession();
        ProcessPendingOpens();
    }

    void ProcessPendingOpens() {
        if (loading_) return;
        while (!loading_ && !pendingOpens_.empty()) {
            PendingOpen next = std::move(pendingOpens_.front());
            pendingOpens_.pop_front();
            OpenFile(next.path, next.addRecent, next.activate);
        }
    }

    void Reload(bool automatic, bool repairMojibake = false) {
        Tab* tab = ActiveTab();
        if (!tab || loading_) return;
        if (!FileExists(tab->path)) {
            if (!automatic) {
                tab->view->SetError(L"文件已被移动或删除。", tab->path, L"");
                tab->error = true;
                UpdateTitle();
                InvalidateChrome();
            }
            return;
        }
        if (!automatic && !ConfirmEndEdit(tab->view.get())) return;
        if (automatic && tab->view->IsEditing()) {
            if (tab->view->EditDirty()) {
                tab->externalChange = true;
                InvalidateChrome();
                return;
            }
            tab->view->CancelEdit();
        }
        if (!automatic && !ConfirmSaveNotes(tab->view.get())) return;
        loading_ = true;
        bool wasSource = tab->view->IsSource();
        std::wstring err;
        std::unique_ptr<Document> doc = LoadDocument(tab->path, err, tab->encoding, tab->language,
                                                      repairMojibake);
        bool reloadOk = false;
        if (!doc) {
            tab->view->SetError(err.empty() ? L"无法重新加载该文件" : err, tab->path, SourceTextForError(tab->path));
            tab->error = true;
        } else {
            tab->fileTime = FileWriteTimeUtc(tab->path);
            tab->draftNoticeShown = false;
            tab->view->SetDocument(std::move(doc), true, true);
            if (wasSource && tab->view->CanSource()) tab->view->SetSource(true);
            tab->error = false;
            tab->externalChange = false;
            reloadOk = true;
        }
        loading_ = false;
        if (reloadOk) {
            if (!automatic) ShowToast(TranslateUi(L"已重新加载文档"));
            MaybeNotifyDraftRestored(*tab);
        }
        StartWatching();
        UpdateTitle();
        UpdateOutline();
        if (split_ && _wcsicmp(splitPath_.c_str(), tab->path.c_str()) == 0) {
            splitPath_.clear();
            UpdateSplitContent();
        }
        LayoutChildren();
        ApplyPendingSplitView();
        InvalidateChrome();
    }

    void ReloadSplitView(bool automatic, bool repairMojibake = false) {
        if (!splitView_ || splitPath_.empty() || loading_) return;
        if (!FileExists(splitPath_)) {
            if (!automatic) {
                splitView_->SetError(L"文件已被移动或删除。", splitPath_, L"");
                InvalidateChrome();
            }
            return;
        }
        if (!automatic && !ConfirmEndEdit(splitView_.get())) return;
        if (automatic && splitView_->IsEditing()) {
            if (splitView_->EditDirty()) return;
            splitView_->CancelEdit();
        }
        if (!automatic && !ConfirmSaveNotes(splitView_.get())) return;
        loading_ = true;
        bool wasSource = splitView_->IsSource();
        std::wstring err;
        std::unique_ptr<Document> doc = LoadDocument(splitPath_, err, TextEncoding::Auto,
                                                      settings_.documentLanguage, repairMojibake);
        bool reloadOk = false;
        if (!doc) {
            splitView_->SetError(err.empty() ? L"无法重新加载该文件" : err, splitPath_,
                                 SourceTextForError(splitPath_));
        } else {
            splitView_->SetDocument(std::move(doc), true, true);
            if (wasSource && splitView_->CanSource()) splitView_->SetSource(true);
            reloadOk = true;
        }
        loading_ = false;
        if (reloadOk && !automatic) ShowToast(TranslateUi(L"已重新加载文档"));
        LayoutChildren();
        InvalidateChrome();
    }

    void UpdateTitle() {
        std::wstring title = L"LitheMD";
        if (active_ >= 0 && active_ < (int)tabs_.size()) {
            std::wstring active = FocusedTitle();
            if (active == L"主页" || active.rfind(L"画布", 0) == 0)
                active = TranslateUi(active);
            title += L" — " + active;
        }
        SetWindowTextW(hwnd_, title.c_str());
    }

    std::wstring StatusLeftString() const {
        DocView* view = CommandView();
        Document* doc = view ? view->Doc() : nullptr;
        if (active_ < 0) return L"就绪  ·  拖入文件或按 Ctrl+O 打开";
        if (!doc) {
            std::wstring title = FocusedTitle();
            return title.empty() ? L"打开失败" : title + L"  ·  打开失败";
        }
        std::wstring s = FocusedTitle();
        s += L"  ·  " + DocKindName(doc->kind);
        s += L"  ·  " + FormatBytes(doc->size);
        if (doc->kind == DocKind::Image) {
            if (doc->imageW > 0) s += L"  ·  " + std::to_wstring(doc->imageW) + L" × " + std::to_wstring(doc->imageH);
        } else {
            if (doc->lines > 0) s += L"  ·  " + std::to_wstring(doc->lines) + L" 行";
            if (!doc->encoding.empty()) {
                s += L"  ·  " + doc->encoding;
                if (doc->encodingRepaired) s += L"  ·  已修复乱码";
                else if (doc->encodingUncertain) s += L"  ·  编码待确认";
                std::wstring lang = LanguageShortName(doc->language);
                if (!lang.empty()) s += L"  ·  " + lang;
            }
        }
        switch (doc->kind) {
        case DocKind::Json: s += L"  ·  " + std::to_wstring(doc->jsonNodes) + L" 个节点"; break;
        case DocKind::Notebook:
            if (!doc->meta.empty()) s += L"  ·  " + doc->meta;
            break;
        case DocKind::Chat: s += L"  ·  " + std::to_wstring((int)doc->blocks.size()) + L" 个块"; break;
        case DocKind::Csv:
        case DocKind::Xlsx:
        case DocKind::Xls:
            s += L"  ·  " + std::to_wstring(doc->grid.sheets.size()) + L" 个工作表";
            s += L"  ·  " + std::to_wstring(doc->csvRows) + L" 行";
            break;
        case DocKind::Pdf: s += L"  ·  " + std::to_wstring(doc->pdfPages) + L" 页"; break;
        case DocKind::Docx:
        case DocKind::Doc: s += L"  ·  " + std::to_wstring(doc->docParagraphs) + L" 个段落"; break;
        default: break;
        }
        if (view && view->HasUnsavedNotes())
            s += view->NotesDraftRestored() ? L"  ·  已恢复草稿（未保存）" : L"  ·  笔记未保存";
        if (view && !view->NotesError().empty()) s += L"  ·  笔记文件异常";
        if (view && view->IsEditing()) {
            s += L"  ·  编辑中";
            if (view->EditDirty()) s += L"  ·  未保存";
            if (editLine_ > 0) {
                s += L"  ·  行 " + std::to_wstring(editLine_);
                if (editColumn_ > 0) s += L" 列 " + std::to_wstring(editColumn_);
            }
        }
        if (active_ >= 0 && active_ < (int)tabs_.size() && tabs_[(size_t)active_].externalChange)
            s += L"  ·  文件已在外部修改";
        return s;
    }

    std::wstring StatusRightString() const {
        int pct = (int)std::lround(settings_.zoom * 100.0);
        std::wstring s = std::to_wstring(pct) + L"%";
        DocView* view = CommandView();
        Document* doc = view ? view->Doc() : nullptr;
        if (doc) {
            if (view->IsEditing()) {
                s += L"  ·  编辑中";
                if (view->EditPreviewVisible()) s += L"  ·  实时预览";
            }
            if (view->IsSource()) s += L"  ·  源码";
            else if (doc->kind == DocKind::Json) s += L"  ·  JSON 树";
            else if (doc->kind == DocKind::Csv || doc->kind == DocKind::Xlsx || doc->kind == DocKind::Xls)
                s += L"  ·  可拖动列宽 / 行高";
            else if (view->SupportsPagedReading()) s += L"  ·  " + TranslateUi(L"分页文档");
            else if (doc->kind == DocKind::Image) s += L"  ·  图片视图";
            if (view->SupportsPagedReading()) {
                int page = view->CurrentPageNumber();
                if (page > 0)
                    s += L"  ·  第 " + std::to_wstring(page) + L" / " +
                         std::to_wstring(view->PageCount()) + L" 页";
                if (view->PageFitWidth()) s += L"  ·  适合宽度";
                else if (view->PageFitHeight()) s += L"  ·  适合高度";
                else if (view->PageFitWholePage()) s += L"  ·  整页";
                if (view->TwoPage()) s += L"  ·  双页";
            }
            if (view->InkMode()) s += L"  ·  画笔注释";
            if (doc->renderMs >= 0.5)
                s += L"  ·  渲染 " + std::to_wstring((int)std::lround(doc->renderMs)) + L" ms";
        }
        return s;
    }

    void BuildButtons(float widthDip) {
        buttons_.clear();
        zoomGroupRect_ = DRect{};
        docPillRect_ = DRect{};
        float h = 38.0f;
        float y = (float)kTabStripH + (kToolbarH - h) * 0.5f;
        float lx = 12.0f;
        auto addLeft = [&](int cmd, float w, std::wstring text, std::wstring glyph = L"",
                           bool active = false, bool dropdown = false) {
            CommandState st = QueryCommandState(cmd);
            HeaderBtn b;
            b.cmd = cmd;
            b.rect = { lx, y, w, h };
            b.text = std::move(text);
            b.glyph = std::move(glyph);
            b.active = active;
            b.enabled = st.enabled;
            b.dropdown = dropdown;
            b.disabledReason = st.disabledReason;
            buttons_.push_back(std::move(b));
            lx += w + 6.0f;
        };
        addLeft(CMD_OPEN_MENU, 78, L"打开", L"\uE838", false, true);
        addLeft(CMD_RELOAD, 64, L"刷新", L"\uE72C");
        toolbarLeftEnd_ = lx - 6.0f;

        std::vector<HeaderBtn> right;
        auto addRight = [&](int cmd, float w, std::wstring text, std::wstring glyph = L"",
                            bool active = false, int priority = 50, bool dropdown = false) {
            CommandState st = QueryCommandState(cmd);
            HeaderBtn b;
            b.cmd = cmd;
            b.rect = { 0, y, w, h };
            b.text = std::move(text);
            b.glyph = std::move(glyph);
            b.active = active;
            b.priority = priority;
            b.enabled = st.enabled;
            b.dropdown = dropdown;
            b.disabledReason = st.disabledReason;
            right.push_back(std::move(b));
        };
        auto applicable = [&](int cmd) { return QueryCommandState(cmd).applicable; };
        DocView* view = CommandView();
        if (applicable(CMD_JSON_COLLAPSE)) {
            addRight(CMD_JSON_COLLAPSE, 50, L"折叠", L"", false, 85);
            addRight(CMD_JSON_EXPAND, 50, L"展开", L"", false, 84);
        }
        if (applicable(CMD_SOURCE)) {
            addRight(CMD_SOURCE, 56, L"源码", L"", view->IsSource(), 40);
            addRight(CMD_PREVIEW, 56, L"预览", L"", !view->IsSource(), 40);
        }
        if (applicable(CMD_EDIT_PREVIEW)) {
            addRight(CMD_EDIT_PREVIEW, 64, view->EditPreviewVisible() ? L"仅编辑" : L"分屏",
                     L"", view->EditPreviewVisible(), 35);
        }
        if (applicable(CMD_EDIT)) {
            addRight(CMD_EDIT, 58, view->IsEditing() ? L"完成" : L"编辑", L"", view->IsEditing(), 25);
        }
        if (applicable(CMD_SPLIT_MENU))
            addRight(CMD_SPLIT_MENU, 56, L"分屏", L"", split_, 45, true);
        if (applicable(CMD_SPEECH_STOP)) {
            addRight(CMD_SPEECH_STOP, 62, L"停止", L"\uE71A", false, 61);
            addRight(CMD_SPEECH_PAUSE, 66, speech_.Paused() ? L"继续" : L"暂停",
                     speech_.Paused() ? L"\uE768" : L"\uE769", false, 62);
        } else if (applicable(CMD_READ_ALOUD)) {
            addRight(CMD_READ_ALOUD, 62, L"朗读", L"\uE767", false, 62);
        }
        if (applicable(CMD_GOTO_PAGE)) {
            int current = view->CurrentPageNumber();
            int total = view->PageCount();
            std::wstring pageText = TranslateUi(L"第 ") + std::to_wstring(current) +
                                    L" / " + std::to_wstring(total) + TranslateUi(L" 页");
            addRight(CMD_FIND, 64, L"查找", L"\uE721", view->FindVisible(), 50);
            addRight(CMD_GOTO_PAGE, 86, pageText, L"", false, 67);
            std::wstring fitLabel = L"视图";
            if (view->PageFitWidth()) fitLabel = L"适宽";
            else if (view->PageFitHeight()) fitLabel = L"适高";
            else if (view->PageFitWholePage()) fitLabel = L"整页";
            addRight(CMD_VIEW_MENU, 64, fitLabel, L"", view->PageFit() != DocView::PageFitMode::Free,
                     66, true);
            addRight(CMD_TWO_PAGE, 52, L"双页", L"", view->TwoPage(), 65);
        }
        addRight(CMD_ZOOM_OUT, 36, L"−", L"", false, 20);
        addRight(CMD_ZOOM_RESET, 54, std::to_wstring((int)std::lround(settings_.zoom * 100)) + L"%",
                 L"", false, 20);
        addRight(CMD_ZOOM_IN, 36, L"+", L"", false, 20);
        bool canInk = QueryCommandState(CMD_INK).enabled;
        addRight(CMD_INK, 64, L"画笔", L"\uE70F", canInk && view && view->InkMode(), 60);
        addRight(CMD_TOGGLE_ANNOTATIONS, 56, L"标注", L"",
                 settings_.showAnnotations && QueryCommandState(CMD_TOGGLE_ANNOTATIONS).enabled, 75);
        addRight(CMD_TOC, 64, L"大纲", L"\uE8FD", outlineWanted_, 76);
        addRight(CMD_SAVE_NOTES, 64, L"保存", L"\uE74E", false, 15);
        addRight(CMD_EXPORT, 52, L"导出", L"", false, 60);
        addRight(CMD_THEME, 68, settings_.dark ? L"浅色" : L"深色",
                 settings_.dark ? L"\uE706" : L"\uE708", false, 55);
        addRight(CMD_SETTINGS, 62, L"设置", L"\uE713", false, 10);

        // Keep the title pill readable on narrow windows; lower-priority actions
        // collapse first. Zoom, mode, save and settings stay visible.
        float minPill = 120.0f;
        const float btnGap = 2.0f;
        // First keep every action visible and drop the decorative title pill.
        // Only when even the compact icon+label row cannot fit do we hide
        // lower-priority actions.
        float available = std::max(0.0f, widthDip - 14.0f - toolbarLeftEnd_ - 12.0f);
        auto totalWidth = [&]() {
            float total = 0;
            for (auto& b : right) total += b.rect.w + btnGap;
            return total;
        };
        while (!right.empty() && totalWidth() > available) {
            int drop = -1;
            int worstPriority = -1;
            for (int i = 0; i < (int)right.size(); i++) {
                if (right[(size_t)i].cmd == CMD_SAVE_NOTES ||
                    right[(size_t)i].cmd == CMD_SETTINGS)
                    continue;
                // An open panel or active mode must keep its toggle reachable
                // even on narrow windows; drop inactive secondary actions first.
                if (right[(size_t)i].active) continue;
                if (right[(size_t)i].priority > worstPriority) {
                    worstPriority = right[(size_t)i].priority;
                    drop = i;
                }
            }
            if (drop < 0) break;
            right.erase(right.begin() + drop);
        }

        float rx = widthDip - 14.0f;
        for (auto it = right.rbegin(); it != right.rend(); ++it) {
            rx -= it->rect.w;
            it->rect.x = rx;
            rx -= btnGap;
        }
        toolbarRightStart_ = rx;
        // Zoom group sits on a subtle field surface like Edge's PDF zoom cluster.
        float zx0 = 1e9f, zx1 = -1e9f;
        for (auto& b : right) {
            if (b.cmd == CMD_ZOOM_OUT || b.cmd == CMD_ZOOM_RESET || b.cmd == CMD_ZOOM_IN) {
                zx0 = std::min(zx0, b.rect.x);
                zx1 = std::max(zx1, b.rect.x + b.rect.w);
            }
        }
        if (zx1 > zx0) zoomGroupRect_ = { zx0 - 3.0f, y, zx1 - zx0 + 6.0f, h };
        for (auto& b : right) buttons_.push_back(b);

        // Centered document pill between the left and right toolbar groups.
        float pillX = toolbarLeftEnd_ + 12.0f;
        float pillW = toolbarRightStart_ - pillX - 12.0f;
        if (pillW >= 120.0f)
            docPillRect_ = { pillX, (float)kTabStripH + 7.0f, pillW, kToolbarH - 14.0f };
    }

    void DrawButton(Canvas& c, const HeaderBtn& b) {
        auto& p = c.palette();
        float hover = b.enabled ? HoverLevel(b.cmd) : 0.0f;
        bool zoomBtn = b.cmd == CMD_ZOOM_OUT || b.cmd == CMD_ZOOM_RESET || b.cmd == CMD_ZOOM_IN;
        if (b.active) {
            c.FillRound(b.rect.x, b.rect.y, b.rect.w, b.rect.h, 7, p.accentSoft);
        } else if (hover > 0.01f) {
            Color bg = p.chromeHover;
            bg.a *= hover;
            c.FillRound(b.rect.x, b.rect.y, b.rect.w, b.rect.h, 7, bg);
        }
        Color fg = !b.enabled ? p.muted : (b.active ? p.accent : p.fg);
        if (!b.enabled) fg.a = 0.42f;
        if (!b.glyph.empty()) {
            c.DrawIcon(b.glyph, b.rect.x + 11, b.rect.y, 18, b.rect.h, 15, fg);
            float tx = b.rect.x + 33;
            float tw = b.rect.w - 36;
            if (b.dropdown) tw -= 12;
            c.DrawText(b.text, tx, b.rect.y, tw, b.rect.h, 12.5f, fg, b.active, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        } else {
            c.DrawText(b.text, b.rect.x, b.rect.y, b.rect.w, b.rect.h, zoomBtn ? 13.5f : 12.5f,
                       fg, b.active, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
        if (b.dropdown) {
            float aw = 10.0f;
            float ax = b.rect.x + b.rect.w - aw - 11;
            float ay = b.rect.y + (b.rect.h - aw) * 0.5f;
            c.DrawIcon(L"\uE70D", ax, ay, aw, aw, 7.5f, fg);
        }
        if (toolbarFocusActive_ && b.cmd == toolbarFocusCmd_) {
            c.StrokeRound(b.rect.x + 1.5f, b.rect.y + 1.5f, b.rect.w - 3.0f, b.rect.h - 3.0f,
                          6, p.accent, 1.6f);
        }
    }

    bool TabIsDirty(int index) const {
        if (index < 0 || index >= (int)tabs_.size()) return false;
        DocView* v = tabs_[(size_t)index].view.get();
        if (!v) return false;
        if (v->HasUnsavedNotes() && v->CanSaveNotes()) return true;
        return v->IsEditing() && v->EditDirty();
    }

    std::wstring ShortcutTextForCommand(int cmd) const {
        int lookup = cmd;
        if (cmd == CMD_OPEN_MENU) lookup = CMD_OPEN;
        else if (cmd == CMD_SPLIT_MENU) lookup = CMD_SPLIT;
        for (const auto& def : ShortcutCommands()) {
            if (def.cmd != lookup) continue;
            std::wstring text;
            auto keys = EffectiveShortcuts(settings_, def);
            for (size_t i = 0; i < keys.size() && i < 2; i++) {
                if (!keys[i].Valid()) continue;
                if (!text.empty()) text += L" / ";
                text += ShortcutToString(keys[i]);
            }
            return text;
        }
        return L"";
    }

    std::wstring CommandTooltipLabel(int cmd) const {
        if (const CommandDef* def = FindCommandDef(cmd)) return TranslateUi(def->label);
        return L"";
    }

    std::wstring ToolbarTooltipText(const HeaderBtn& b) const {
        std::wstring label = CommandTooltipLabel(b.cmd);
        std::wstring tip = label.empty() ? b.text : label;
        if (b.enabled) {
            std::wstring shortcut = ShortcutTextForCommand(b.cmd);
            if (!shortcut.empty()) tip += L"  (" + shortcut + L")";
        } else {
            tip += L"  ·  " + (b.disabledReason.empty() ? TranslateUi(L"当前不可用")
                                                        : TranslateUi(b.disabledReason));
        }
        return tip;
    }

    void UpdateTooltipArea(const DRect& rect, const std::wstring& text) {
        if (!tooltip_) return;
        if (text.empty()) {
            tooltipText_.clear();
            SendMessageW(tooltip_, TTM_POP, 0, 0);
            return;
        }
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        if (scale <= 0.01f) scale = 1.0f;
        tooltipText_ = text;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = hwnd_;
        ti.uId = 1;
        ti.rect.left = (LONG)std::lround(rect.x * scale);
        ti.rect.top = (LONG)std::lround(rect.y * scale);
        ti.rect.right = (LONG)std::lround((rect.x + rect.w) * scale);
        ti.rect.bottom = (LONG)std::lround((rect.y + rect.h) * scale);
        ti.lpszText = &tooltipText_[0];
        SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
        SendMessageW(tooltip_, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
    }

    void UpdateTabTooltip(int token, bool close = false) {
        if (!tooltip_) return;
        if (token == -2) {
            UpdateTooltipArea(DRect{}, L"");
            return;
        }
        const TabHit* hit = nullptr;
        for (auto& h : tabHits_) {
            if (h.token == token) { hit = &h; break; }
        }
        if (!hit) {
            UpdateTooltipArea(DRect{}, L"");
            return;
        }
        std::wstring text;
        int index = hit->index;
        if (hit->split) {
            if (close) text = TranslateUi(L"关闭分屏");
            else {
                text = splitPath_.empty() ? TranslateUi(L"右侧文档") : splitPath_;
                if (splitView_ && splitView_->HasUnsavedNotes())
                    text += L"  ·  " + TranslateUi(L"未保存");
            }
        } else if (close && !hit->home) {
            text = TranslateUi(L"关闭标签页");
        } else if (hit->home) {
            text = TranslateUi(L"主页");
        } else if (index >= 0 && index < (int)tabs_.size()) {
            text = tabs_[(size_t)index].path;
            if (TabIsDirty(index)) text += L"  ·  " + TranslateUi(L"未保存");
        }
        UpdateTooltipArea(hit->closeRect.w > 0 && close ? hit->closeRect : hit->rect, text);
    }

    void UpdateToolbarTooltip(int cmd) {
        if (!tooltip_) return;
        if (cmd <= 0) {
            UpdateTooltipArea(DRect{}, L"");
            return;
        }
        for (const auto& b : buttons_) {
            if (b.cmd == cmd) {
                UpdateTooltipArea(b.rect, ToolbarTooltipText(b));
                return;
            }
        }
        UpdateTooltipArea(DRect{}, L"");
    }

    void DrawTabs(Canvas& c, float viewW) {
        auto& p = c.palette();
        c.FillRect(0, 0, viewW, kTabStripH, p.chromeBg);

        // Small brand mark at the far left keeps the tab strip anchored like a browser.
        c.FillRound(12, 7, 24, 24, 6, p.accent);
        c.DrawText(L"md", 12, 7, 24, 24, 10.5f, HexColor(L"#FFFFFF"), true, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        DocView* activeView = ActiveView();
        DocView* focusedView = CommandView();
        bool splitShown = split_ && !presentation_ && active_ >= 0 && activeView && activeView->Doc() &&
                          !splitPath_.empty();
        float splitX = splitShown ? std::floor(viewW * 0.5f) : viewW;
        bool leftFocused = !splitShown || focusedView != splitView_.get();
        bool rightFocused = splitShown && focusedView == splitView_.get();

        struct TabDesc {
            int index = -1;
            int token = -1;
            bool home = false;
            bool active = false;
            bool dirty = false;
            std::wstring title;
            float width = 0;
        };
        std::vector<TabDesc> desc;
        desc.reserve(tabs_.size() + 1);
        auto add = [&](int index, bool home, bool active, std::wstring title) {
            TabDesc d;
            d.index = index;
            d.token = index;
            d.home = home;
            d.active = active;
            d.dirty = !home && TabIsDirty(index);
            d.title = std::move(title);
            d.width = home ? 88.0f
                           : Clampf(c.MeasureText(d.title, 12.5f, false, false, 400, false) + 58.0f,
                                    136.0f, 236.0f);
            desc.push_back(std::move(d));
        };
        add(-1, true, active_ < 0, L"主页");
        for (size_t i = 0; i < tabs_.size(); i++)
            add((int)i, false, active_ == (int)i, TabTitle(tabs_[i]));

        float leftRight = splitShown ? splitX - 6.0f : viewW;
        float total = 0;
        for (auto& d : desc) total += d.width + 2.0f;
        tabTotal_ = total;
        float maxScroll = std::max(0.0f, tabTotal_ - std::max(80.0f, leftRight - 44.0f));
        tabScroll_ = Clampf(tabScroll_, 0.0f, maxScroll);

        tabHits_.clear();
        float x = 44.0f - tabScroll_;
        auto drawTabContent = [&](const TabDesc& d, const DRect& r, bool strong, bool softActive,
                                  int token, bool splitTab, const std::wstring& tooltip) {
            float hover = HoverLevel(TabHoverKey(token));
            if (strong) {
                c.FillRound(r.x, r.y, r.w, r.h, 8, p.paperBg);
                c.StrokeRound(r.x, r.y, r.w, r.h, 8, p.chromeBorder);
            } else if (softActive || hover > 0.01f) {
                Color bg = softActive ? p.chromeHover : p.chromeHover;
                if (!softActive) bg.a *= hover;
                else bg.a = std::max(bg.a, 0.55f);
                c.FillRound(r.x, r.y, r.w, r.h, 8, bg);
                if (softActive) c.StrokeRound(r.x, r.y, r.w, r.h, 8, p.chromeBorder);
            }
            float leftPad = d.home ? 34.0f : 14.0f;
            float rightReserve = d.home ? 12.0f : 40.0f;
            if (d.home) {
                c.DrawIcon(L"\uE80F", r.x + 11, r.y, 18, r.h, 13,
                           strong ? p.fg : p.muted);
            }
            float dotReserve = d.dirty ? 10.0f : 0.0f;
            float textW = std::max(20.0f, r.w - leftPad - rightReserve - dotReserve);
            c.DrawText(FitText(c, d.title, 12.5f, strong, textW), r.x + leftPad, r.y, textW,
                       r.h, 12.5f, strong ? p.fg : p.muted, strong, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                       false);
            if (d.dirty) {
                Color dotColor = strong ? p.accent : p.muted;
                c.FillCircle(r.x + r.w - 43.0f, r.y + r.h * 0.5f, 3.2f, dotColor);
            }
            DRect closeR{};
            if (!d.home) {
                closeR = { r.x + r.w - 34, r.y + (r.h - 30) / 2, 30, 30 };
                float ch = HoverLevel(TabCloseKey(token));
                if (ch > 0.01f) {
                    Color cb = p.chromeHover;
                    cb.a *= ch;
                    c.FillRound(closeR.x, closeR.y, closeR.w, closeR.h, 6, cb);
                }
                Color closeFg = MixColor(p.muted, p.fg, ch);
                c.DrawText(L"×", closeR.x, closeR.y - 1, closeR.w, closeR.h, 15.0f,
                           closeFg, false, false,
                           DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                           false);
            }
            TabHit hit;
            hit.index = d.index;
            hit.token = token;
            hit.home = d.home;
            hit.split = splitTab;
            hit.rect = r;
            hit.closeRect = closeR;
            tabHits_.push_back(hit);
        };
        for (auto& d : desc) {
            DRect r{ x, 4, d.width, kTabStripH - 5.0f };
            if (r.x + r.w > 40 && r.x < leftRight) {
                bool strong = d.active && leftFocused;
                bool softActive = d.active && !leftFocused;
                float drawW = r.w;
                // Clip the final visible tab at the split divider by narrowing its rect.
                if (splitShown && r.x + drawW > leftRight) drawW = std::max(0.0f, leftRight - r.x);
                DRect clipped{ r.x, r.y, drawW, r.h };
                if (drawW > 8.0f) drawTabContent(d, clipped, strong, softActive, d.token, false, L"");
            }
            x += d.width + 2.0f;
        }

        if (splitShown) {
            // VS Code style tab groups: a thin splitter separates the two panes,
            // and each pane owns the elevated active-tab cue for its own group.
            float lineX = splitX - 2.0f;
            c.FillRect(lineX, 7.0f, 1.0f, kTabStripH - 14.0f, p.chromeBorder);
            std::wstring title = PathName(splitPath_);
            if (title.empty()) title = L"右侧文档";
            TabDesc rd;
            rd.index = -2;
            rd.token = 5000;
            rd.dirty = splitView_ && splitView_->HasUnsavedNotes();
            rd.title = title;
            rd.width = Clampf(c.MeasureText(title, 12.5f, rightFocused, false, rightFocused ? 600 : 400, false) + 58.0f,
                              136.0f, std::min(236.0f, std::max(120.0f, viewW - splitX - 16.0f)));
            DRect r{ splitX + 6.0f, 4, rd.width, kTabStripH - 5.0f };
            if (r.x + r.w > viewW - 4.0f) r.w = std::max(0.0f, viewW - 4.0f - r.x);
            if (r.w > 8.0f) drawTabContent(rd, r, rightFocused, false, rd.token, true, splitPath_);
        }
        // No underline indicator: the elevated active tab card is the VS Code/Edge-style cue.
    }

    static int TabHoverKey(int token) { return 100000 + token + 10; }
    static int TabCloseKey(int token) { return 200000 + token + 10; }

    bool HoverIsOn(int key) const {
        if (key >= 200000) return hoverTabClose_ && TabCloseKey(hoverTab_) == key;
        if (key >= 100000) return TabHoverKey(hoverTab_) == key;
        return hoverCmd_ == key;
    }

    float HoverLevel(int key) const {
        if (lithemd::ui::anim::ReducedMotion()) return HoverIsOn(key) ? 1.0f : 0.0f;
        auto it = hoverFades_.find(key);
        return it == hoverFades_.end() ? 0.0f : it->second;
    }

    void SyncHoverAnim() {
        if (!hwnd_) return;
        if (lithemd::ui::anim::ReducedMotion()) {
            hoverFades_.clear();
            if (hoverTimer_) {
                KillTimer(hwnd_, 4);
                hoverTimer_ = 0;
            }
            return;
        }
        if (hoverCmd_ > 0) hoverFades_.try_emplace(hoverCmd_, 0.0f);
        if (hoverTab_ != -2) hoverFades_.try_emplace(TabHoverKey(hoverTab_), 0.0f);
        if (hoverTab_ != -2 && hoverTabClose_)
            hoverFades_.try_emplace(TabCloseKey(hoverTab_), 0.0f);
        if (!hoverFades_.empty() && !hoverTimer_) {
            hoverLast_ = GetTickCount64();
            hoverTimer_ = SetTimer(hwnd_, 4, 15, nullptr);
        }
    }

    void AdvanceHoverAnim() {
        if (!hoverTimer_ || !hwnd_) return;
        ULONGLONG now = GetTickCount64();
        float dt = std::min(0.05f, (now - hoverLast_) / 1000.0f);
        hoverLast_ = now;
        bool busy = false;
        for (auto it = hoverFades_.begin(); it != hoverFades_.end();) {
            float target = HoverIsOn(it->first) ? 1.0f : 0.0f;
            it->second = lithemd::ui::anim::Approach(
                it->second, target, dt, lithemd::ui::tokens::MotionHoverMs);
            if (std::abs(it->second - target) < 0.01f) {
                it->second = target;
                if (target <= 0.0f) {
                    it = hoverFades_.erase(it);
                    continue;
                }
            } else {
                busy = true;
            }
            ++it;
        }
        if (!busy) {
            KillTimer(hwnd_, 4);
            hoverTimer_ = 0;
        }
        InvalidateChrome();
    }

    void SetTabIndicatorTarget(float x, float width) {
        if (width <= 0) return;
        if (!tabIndicatorReady_) {
            tabIndicatorX_ = tabIndicatorTargetX_ = x;
            tabIndicatorW_ = tabIndicatorTargetW_ = width;
            tabIndicatorReady_ = true;
            return;
        }
        if (std::abs(x - tabIndicatorTargetX_) < 0.5f &&
            std::abs(width - tabIndicatorTargetW_) < 0.5f)
            return;
        tabIndicatorTargetX_ = x;
        tabIndicatorTargetW_ = width;
        if (lithemd::ui::anim::ReducedMotion()) {
            tabIndicatorX_ = x;
            tabIndicatorW_ = width;
            return;
        }
        if (!tabAnimTimer_ && hwnd_) {
            tabAnimLast_ = GetTickCount64();
            tabAnimTimer_ = SetTimer(hwnd_, 2, 15, nullptr);
        }
    }

    void AnimateTabIndicator() {
        if (!tabAnimTimer_ || !hwnd_) return;
        ULONGLONG now = GetTickCount64();
        float dt = (float)(now - tabAnimLast_) / 1000.0f;
        tabAnimLast_ = now;
        tabIndicatorX_ = lithemd::ui::anim::Approach(
            tabIndicatorX_, tabIndicatorTargetX_, dt, lithemd::ui::tokens::MotionIndicatorMs);
        tabIndicatorW_ = lithemd::ui::anim::Approach(
            tabIndicatorW_, tabIndicatorTargetW_, dt, lithemd::ui::tokens::MotionIndicatorMs);
        if (std::abs(tabIndicatorX_ - tabIndicatorTargetX_) < 0.4f &&
            std::abs(tabIndicatorW_ - tabIndicatorTargetW_) < 0.4f) {
            tabIndicatorX_ = tabIndicatorTargetX_;
            tabIndicatorW_ = tabIndicatorTargetW_;
            KillTimer(hwnd_, 2);
            tabAnimTimer_ = 0;
        }
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        RECT strip{0, 0, rc.right,
                   (LONG)std::lround(kChromeH * lithemd::ui::anim::ScaleForWindow(hwnd_))};
        InvalidateRect(hwnd_, &strip, FALSE);
    }

    void ShowToast(std::wstring text, UINT durationMs = 2600) {
        toastText_ = std::move(text);
        toastStart_ = GetTickCount64();
        toastUntil_ = toastStart_ + durationMs;
        if (hwnd_) {
            if (toastTimer_) KillTimer(hwnd_, 3);
            toastTimer_ = SetTimer(hwnd_, 3, 15, nullptr);
        }
        InvalidateChrome();
    }

    void DrawWorkspaceRail(Canvas& c) {
        if (presentation_ || !settings_.workspaceVisible || !settings_.workspaceRail ||
            !workspace_.HasRoot())
            return;
        auto& p = c.palette();
        float h = c.heightDip();
        float y = (float)kChromeH;
        float bh = std::max(0.0f, h - kStatusH - y);
        c.FillRect(0, y, 48, bh, p.surface);
        c.FillRect(47, y, 1, bh, p.border);
        c.DrawIcon(L"\uE8B7", 12, y + 12, 24, 24, 16, p.accent);
        c.DrawText(L"文件", 0, y + 36, 48, 16, 9.0f, p.muted, false, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        c.FillRect(8, y + bh - 92, 32, 1, p.border);
        c.DrawIcon(L"\uE76C", 12, y + bh - 78, 24, 24, 12, p.muted);
        c.DrawIcon(L"\uE711", 12, y + bh - 42, 24, 24, 12, p.muted);
    }

    void PaintChrome() {
        if (!chromeCanvas_) chromeCanvas_ = std::make_unique<Canvas>();
        Canvas& c = *chromeCanvas_;
        if (!c.Begin(hwnd_, Palette::Get(settings_.theme), true)) return;
        c.SetTranslateUi(true);
        auto& p = c.palette();
        float w = c.widthDip(), h = c.heightDip();
        if (presentation_) {
            c.FillRect(0, 0, w, h, p.bg);
            c.End();
            return;
        }
        // Edge-style light chrome: a quiet tab strip on top, a single toolbar
        // row beneath it, a hairline separator, then the reading canvas.
        c.FillRect(0, 0, w, kChromeH, p.chromeBg);
        DrawTabs(c, w);
        c.FillRect(0, kTabStripH, w, kToolbarH, p.chromeBg);
        c.FillRect(0, kChromeH - 1, w, 1, p.chromeBorder);

        BuildButtons(w);

        if (docPillRect_.w >= 120.0f) {
            float px = docPillRect_.x, py = docPillRect_.y;
            float pw = docPillRect_.w, ph = docPillRect_.h;
            c.FillRound(px, py, pw, ph, 8, p.paperBg);
            c.StrokeRound(px, py, pw, ph, 8, p.chromeBorder);
            DocView* view = CommandView();
            Document* doc = view ? view->Doc() : nullptr;
            std::wstring title = L"LitheMD";
            std::wstring sub = L"轻量本地文档阅读器";
            if (active_ >= 0) {
                title = FocusedTitle();
                sub = doc ? (DocKindName(doc->kind) + L"  ·  " + FormatBytes(doc->size)) : L"打开失败";
                if (doc && view->IsSource()) sub += L"  ·  源码";
            }
            c.DrawIcon(L"\uE8A5", px + 12, py, 18, ph, 13, p.muted);
            float textX = px + 38;
            float avail = std::max(20.0f, pw - 52.0f);
            float titleW = c.MeasureText(title, 13.0f, true, false, 100000.0f, false);
            float subW = c.MeasureText(sub, 11.0f, false, false, 100000.0f, false);
            if (avail >= titleW + subW + 18.0f) {
                c.DrawText(title, textX, py, titleW + 2, ph, 13.0f, p.fg, true, false,
                           DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                c.DrawText(L"·", textX + titleW + 6, py, 10, ph, 12.0f, p.muted, false, false,
                           DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                c.DrawText(FitText(c, sub, 11.0f, false, avail - titleW - 24.0f),
                           textX + titleW + 20, py, avail - titleW - 20, ph, 11.0f, p.muted,
                           false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                           DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            } else {
                c.DrawText(FitText(c, title, 13.0f, true, avail), textX, py, avail, ph, 13.0f,
                           p.fg, true, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                           DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
        }

        if (zoomGroupRect_.w > 0) {
            c.FillRound(zoomGroupRect_.x, zoomGroupRect_.y, zoomGroupRect_.w,
                        zoomGroupRect_.h, 8, p.paperBg);
            c.StrokeRound(zoomGroupRect_.x, zoomGroupRect_.y, zoomGroupRect_.w,
                          zoomGroupRect_.h, 8, p.chromeBorder);
        }
        for (auto& b : buttons_) DrawButton(c, b);
        DrawWorkspaceRail(c);

        float statusY = h - kStatusH;
        c.FillRect(0, statusY, w, kStatusH, p.chromeBg);
        c.FillRect(0, statusY, w, 1, p.chromeBorder);
        std::wstring right = StatusRightString();
        float rightW = c.MeasureText(right, 11.0f, false, false, 100000.0f, false);
        float avail = std::max(40.0f, w - rightW - 60);
        std::wstring left = StatusLeftString();
        c.DrawText(FitText(c, left, 11.0f, false, avail), 16, statusY + 1, avail, kStatusH - 2, 11.0f,
                   p.muted, false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        if (rightW < w - 100)
            c.DrawText(right, w - rightW - 16, statusY + 1, rightW + 2, kStatusH - 2, 11.0f,
                       p.muted, false, false, DWRITE_TEXT_ALIGNMENT_TRAILING,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        if (!toastText_.empty()) {
            float tw = std::min(w - 48.0f,
                                c.MeasureText(toastText_, lithemd::ui::tokens::FontBodySm, false,
                                              false, 100000.0f, false) +
                                    40.0f);
            tw = std::max(tw, 120.0f);
            float tx = (w - tw) * 0.5f;
            float alpha = 1.0f, slide = 0.0f;
            if (!lithemd::ui::anim::ReducedMotion() && toastStart_ > 0) {
                ULONGLONG now = GetTickCount64();
                float inT = std::clamp((now - toastStart_) / 120.0f, 0.0f, 1.0f);
                float outT = std::clamp((toastUntil_ - now) / 120.0f, 0.0f, 1.0f);
                float easeIn = lithemd::ui::anim::EaseStandard(inT);
                alpha = std::min(easeIn, outT);
                slide = (1.0f - easeIn) * 6.0f;
            }
            Color bg = p.paperBg;
            bg.a *= alpha;
            Color border = p.chromeBorder;
            border.a *= alpha;
            Color fg = p.fg;
            fg.a *= alpha;
            float ty = statusY - 44.0f + slide;
            c.FillRound(tx, ty, tw, 34.0f, lithemd::ui::tokens::RadiusCard, bg);
            c.StrokeRound(tx, ty, tw, 34.0f, lithemd::ui::tokens::RadiusCard, border);
            c.DrawText(toastText_, tx + 16, ty, tw - 32, 34, lithemd::ui::tokens::FontBodySm,
                       fg, false, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
        UpdateUiTargets();
        c.End();
    }

    void scrollTabs(float delta) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        float viewW = scale > 0 ? rc.right / scale : 0.0f;
        bool splitShown = split_ && !presentation_ && active_ >= 0 && ActiveView() && ActiveView()->Doc() &&
                          !splitPath_.empty();
        float groupW = splitShown ? std::floor(viewW * 0.5f) : viewW;
        float maxScroll = std::max(0.0f, tabTotal_ - std::max(80.0f, groupW - 50.0f));
        float before = tabScroll_;
        tabScroll_ = Clampf(tabScroll_ + delta, 0, maxScroll);
        if (tabScroll_ != before) InvalidateChrome();
    }

    void InvalidateChrome() {
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT_PTR resizeTimer_ = 0;
    std::unique_ptr<Canvas> chromeCanvas_;
    Settings settings_;
    std::vector<std::wstring> initialFiles_;
    bool openSettings_ = false;
    bool loading_ = false;
    std::deque<PendingOpen> pendingOpens_;
    bool outlineWanted_ = false;
    std::unique_ptr<DocView> home_;
    std::vector<Tab> tabs_;
    int active_ = -1;
    int editLine_ = 0;
    int editColumn_ = 0;
    OutlineView outline_;
    WorkspaceView workspace_;
    FileWatcher watcher_;
    ReadingPositions positions_;
    std::wstring positionsPath_;
    std::wstring sessionPath_;
    bool restoringSession_ = false;
    std::map<std::wstring, SessionViewState> pendingTabViews_;
    std::map<std::wstring, double> pendingReadingPositions_;
    bool hasPendingSplitView_ = false;
    std::wstring pendingSplitKey_;
    SessionViewState pendingSplitView_;
    double pendingSplitScroll_ = -1.0;
    bool split_ = false;
    bool splitPinned_ = false;
    std::unique_ptr<DocView> splitView_;
    std::wstring splitPath_;
    std::wstring splitTargetPath_;
    SpeechReader speech_;
    UINT_PTR speechTimer_ = 0;
    mutable int focusedPane_ = 0;
    bool presentation_ = false;
    DWORD savedStyle_ = 0;
    WINDOWPLACEMENT savedPlacement_{};
    bool placementSaved_ = false;
    SettingsWindow* settingsWin_ = nullptr;
    std::unique_ptr<lithemd::ui::TutorialOverlay> tutorial_;
    HWND tutorialHiddenSettings_ = nullptr;
    std::unique_ptr<FullscreenInkOverlay> overlay_;
    std::vector<HeaderBtn> buttons_;
    float toolbarLeftEnd_ = 0;
    float toolbarRightStart_ = 0;
    DRect docPillRect_{};
    DRect zoomGroupRect_{};
    std::vector<TabHit> tabHits_;
    HWND tooltip_ = nullptr;
    std::vector<ActiveShortcut> shortcuts_;
    bool toolbarFocusActive_ = false;
    int toolbarFocusCmd_ = 0;
    int hoverCmd_ = 0;
    int hoverTipCmd_ = 0;
    std::wstring tooltipText_;
    int hoverTab_ = -2;
    bool hoverTabClose_ = false;
    float tabScroll_ = 0;
    float tabTotal_ = 0;
    float tabIndicatorX_ = 0;
    float tabIndicatorW_ = 0;
    float tabIndicatorTargetX_ = 0;
    float tabIndicatorTargetW_ = 0;
    bool tabIndicatorReady_ = false;
    UINT_PTR tabAnimTimer_ = 0;
    ULONGLONG tabAnimLast_ = 0;
    std::map<int, float> hoverFades_;
    UINT_PTR hoverTimer_ = 0;
    ULONGLONG hoverLast_ = 0;
    std::wstring toastText_;
    ULONGLONG toastStart_ = 0;
    ULONGLONG toastUntil_ = 0;
    UINT_PTR toastTimer_ = 0;
};

void MainWindow::OpenArchive(const std::wstring& path) {
    auto* window = new ArchiveWindow(&settings_, path, [this](const std::wstring& temp,
                                                              const std::wstring& display) {
        OpenFile(temp, false, true);
        if (Tab* tab = ActiveTab(); tab && _wcsicmp(tab->path.c_str(), temp.c_str()) == 0) {
            tab->title = display;
            UpdateTitle();
            InvalidateChrome();
        }
    });
    if (!window->Create(hwnd_)) delete window;
}

} // namespace

int RunApp(HINSTANCE inst, std::vector<std::wstring> initialFiles, bool openSettings) {
    Engine::Instance().Init();
    RemoveTree(PathJoin(LocalDataDir(), L"preview"));
    Settings settings = Settings::Load();
    SetUiLanguage(settings.uiLanguage);
    MainWindow window(std::move(settings), std::move(initialFiles), openSettings);
    if (!window.Create(inst)) {
        MessageBoxW(nullptr, TranslateUi(L"无法创建 LitheMD 窗口。").c_str(), L"LitheMD", MB_OK | MB_ICONERROR);
        return 1;
    }
    return window.Run();
}
