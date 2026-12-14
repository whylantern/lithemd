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

struct DrawerItem {
    int id = 0;
    std::wstring title;
    std::wstring subtitle;
    bool done = false;
};

// Shows a right-side drawer over the owner client area. Returns the selected
// item id, or 0 when dismissed.
int ShowDrawer(HWND owner, const std::wstring& theme, const std::wstring& title,
               const std::wstring& subtitle, const std::vector<DrawerItem>& items);

}  // namespace lithemd::ui
