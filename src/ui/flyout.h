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

struct FlyoutItem {
    int id = 0;              // 0 = separator
    std::wstring text;
    bool enabled = true;
    std::wstring hint;       // Optional right-aligned hint, e.g. disabled reason.
};

// Shows a custom menu below/above anchor. The menu stays open while the
// pointer moves through the safe triangle between anchor and menu.
// Returns the selected item id, or 0 when dismissed.
int ShowFlyout(HWND owner, const std::wstring& theme, const RECT& anchor,
               const std::vector<FlyoutItem>& items);

}  // namespace lithemd::ui
