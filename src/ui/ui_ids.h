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

// Stable UI target registry for tutorials/automation. Rects are in screen
// coordinates and are refreshed by the host window.
void SetUiTarget(const std::wstring& id, const RECT& screenRect);
bool GetUiTarget(const std::wstring& id, RECT& out);
void ClearUiTargets();

}  // namespace lithemd::ui
