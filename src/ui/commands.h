// Central command registry metadata and availability evaluation.
#pragma once
#include "common.h"

#include <string>
#include <vector>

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
    CMD_FULLSCREEN_INK,
    CMD_COMMAND_PALETTE
};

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

struct CommandState {
    bool applicable = true;
    bool enabled = true;
    std::wstring disabledReason;
};

// Snapshot of document/application capabilities used to evaluate command gates.
// The UI host fills this; registry metadata and gate rules stay in commands.cpp.
struct CommandContext {
    bool hasPrimaryTab = false;
    bool hasFocusedDoc = false;
    bool hasFocusedPath = false;
    bool sourceCapable = false;
    bool editCapable = false;
    bool editPreview = false;
    bool splitMenu = false;
    bool speechPlaying = false;
    bool readAloud = false;
    bool paged = false;
    bool searchablePaged = false;
    bool jsonDoc = false;
    bool canAnnotate = false;
    bool annotationsDoc = false;
    bool outlineCapable = false;
    bool saveable = false;
    bool exportDoc = false;
    bool workspaceOpen = false;
    bool workspaceAndPath = false;
};

using ShortcutCommandDef = CommandDef;

const std::vector<CommandDef>& CommandRegistry();
const CommandDef* FindCommandDef(int cmd);
const std::vector<ShortcutCommandDef>& ShortcutCommands();
std::vector<ShortcutKey> EffectiveShortcuts(const Settings& settings, const CommandDef& def);
std::wstring EffectiveShortcutsText(const Settings& settings, const CommandDef& def,
                                    const wchar_t* separator = L" / ", size_t maxCount = 2);
CommandState EvaluateCommand(const CommandDef& def, const CommandContext& context);
std::vector<std::wstring> ValidateCommandRegistry();
bool IsPaletteCommand(int cmd);
