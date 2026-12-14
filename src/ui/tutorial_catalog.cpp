#include "ui/tutorial_catalog.h"

#include "common.h"
#include "core/text_codec.h"

#include <algorithm>
#include <map>
#include <vector>

namespace lithemd::ui {
namespace {

const wchar_t* kBuiltinTutorial = LR"({
  "id": "lithemd.getStarted",
  "version": 1,
  "title": "快速上手",
  "description": "用 4 步了解 LitheMD 的常用入口。",
  "steps": [
    {
      "id": "welcome",
      "title": "欢迎使用 LitheMD",
      "content": "LitheMD 是原生、离线、单文件的文档阅读器。它不依赖 .NET、Java、Node 或浏览器运行时。",
      "target": "",
      "actions": [ { "kind": "next", "label": "开始" } ]
    },
    {
      "id": "open",
      "title": "打开文档",
      "content": "点击顶部的“打开”，或把文件拖进窗口；Ctrl+O 也可以。最近打开和工作区会显示在主页。",
      "target": "main.open",
      "actions": [ { "kind": "next", "label": "下一步" } ]
    },
    {
      "id": "edit",
      "title": "编辑与保存",
      "content": "Markdown/Text 按 Ctrl+E 进入编辑：左侧输入，右侧实时预览；Ctrl+S 保存。其他格式保持只读预览。",
      "target": "main.tabs",
      "actions": [ { "kind": "next", "label": "下一步" } ]
    },
    {
      "id": "settings",
      "title": "让它更像你的",
      "content": "设置里可以切换主题、字号、正文宽度、背景图片和画笔；设置侧栏可折叠为图标。",
      "target": "main.settings",
      "actions": [ { "kind": "next", "label": "完成" } ]
    }
  ]
})";

constexpr uint64_t kMaxTutorialBytes = 1024ull * 1024ull;
constexpr size_t kMaxTutorials = 64;

void AddDirectory(const std::wstring& dir, std::vector<TutorialEntry>& out,
                  std::map<std::wstring, int>& seen) {
    if (dir.empty() || out.size() >= kMaxTutorials) return;
    std::wstring pattern = PathJoin(dir, L"*.json");
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (out.size() >= kMaxTutorials) break;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        uint64_t size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        if (size == 0 || size > kMaxTutorialBytes) continue;
        std::wstring path = PathJoin(dir, fd.cFileName);
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(path, bytes, nullptr)) continue;
        core::DecodedText decoded = core::DecodeText(bytes, TextEncoding::Auto, nullptr);
        if (!decoded.ok) continue;
        core::Tutorial tutorial;
        if (!core::ParseTutorial(decoded.text, tutorial, nullptr)) continue;
        if (tutorial.id.empty() || seen.count(tutorial.id)) continue;
        seen[tutorial.id] = 1;
        TutorialEntry entry;
        entry.tutorial = std::move(tutorial);
        entry.source = path;
        entry.builtin = false;
        out.push_back(std::move(entry));
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

}  // namespace

std::vector<TutorialEntry> LoadTutorialCatalog(const std::wstring& configDir) {
    std::vector<TutorialEntry> entries;
    std::map<std::wstring, int> seen;

    core::Tutorial builtin;
    if (core::ParseTutorial(kBuiltinTutorial, builtin, nullptr)) {
        seen[builtin.id] = 1;
        TutorialEntry entry;
        entry.tutorial = std::move(builtin);
        entry.source = L"builtin";
        entry.builtin = true;
        entries.push_back(std::move(entry));
    }

    if (!configDir.empty()) {
        std::wstring tutorialDir = PathJoin(configDir, L"tutorials");
        EnsureDir(tutorialDir);
        AddDirectory(tutorialDir, entries, seen);
    }

    std::stable_sort(entries.begin() + (entries.empty() ? 0 : 1), entries.end(),
                     [](const TutorialEntry& a, const TutorialEntry& b) {
                         return a.tutorial.title < b.tutorial.title;
                     });
    return entries;
}

}  // namespace lithemd::ui
