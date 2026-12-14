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

struct ModalButton {
    std::wstring text;
    bool primary = false;
    bool danger = false;
};

// Shows a synchronous modal card and returns the clicked button index.
// Returns cancelIndex on Esc/close. Buttons are laid out right-to-left.
int ShowModal(HWND owner, const std::wstring& theme, const std::wstring& title,
              const std::wstring& message, const std::vector<ModalButton>& buttons,
              int defaultIndex, int cancelIndex, const RECT* anchor = nullptr);

}  // namespace lithemd::ui
