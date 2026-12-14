#pragma once
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace lithemd::ui {

// Shared by Modal / Flyout / Drawer / Tutorial.
float OverlayScale(HWND hwnd);
void PaintTintedClient(HWND hwnd, const std::wstring& theme, float blackMix);
// Runs a nested message loop until done becomes true. Returns false when the
// application is quitting.
bool RunOverlayLoop(bool& done);

}  // namespace lithemd::ui
