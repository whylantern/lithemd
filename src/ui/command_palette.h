#pragma once
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace lithemd::ui {

struct CommandPaletteItem {
    int cmd = 0;
    std::wstring title;
    std::wstring id;
    std::wstring shortcut;
    std::wstring target;
    bool applicable = true;
    bool enabled = true;
    std::wstring disabledReason;
};

// Shows the searchable command palette and returns the selected command id,
// or 0 when dismissed.
int ShowCommandPalette(HWND owner, const std::wstring& theme,
                       const std::vector<CommandPaletteItem>& items);

}  // namespace lithemd::ui
