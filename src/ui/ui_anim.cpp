#include "ui/ui_anim.h"

#include <algorithm>
#include <cmath>

namespace lithemd::ui::anim {

bool ReducedMotion() {
    BOOL enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0)) {
        return enabled == FALSE;
    }
    return false;
}

float EaseStandard(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    // Approximate cubic-bezier(0.2, 0, 0, 1).
    return 1.0f - std::pow(1.0f - t, 3.0f);
}

float EaseEnter(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float EaseExit(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t;
}

float Approach(float current, float target, float dtSeconds, float durationMs) {
    if (ReducedMotion() || durationMs <= 0.0f) return target;
    if (std::abs(target - current) < 0.01f) return target;
    // Time constant chosen so 99% of the distance is covered in durationMs.
    const float tau = std::max(0.001f, durationMs / 1000.0f / 4.6f);
    const float t = 1.0f - std::exp(-std::max(0.0f, dtSeconds) / tau);
    return current + (target - current) * t;
}

float ScaleForWindow(HWND hwnd) {
    if (!hwnd) return 1.0f;
    UINT dpi = GetDpiForWindow(hwnd);
    return dpi ? dpi / 96.0f : 1.0f;
}

}  // namespace lithemd::ui::anim
