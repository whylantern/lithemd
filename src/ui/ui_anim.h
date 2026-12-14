#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace lithemd::ui::anim {

bool ReducedMotion();
float EaseStandard(float t);
float EaseEnter(float t);
float EaseExit(float t);
// Frame-rate independent approach. durationMs is the visual settle time.
float Approach(float current, float target, float dtSeconds, float durationMs);
float ScaleForWindow(HWND hwnd);

}  // namespace lithemd::ui::anim
