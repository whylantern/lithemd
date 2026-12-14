#include "ui/ui_overlay.h"

#include "common.h"
#include "ui/ui_tokens.h"

#include <algorithm>
#include <cmath>

namespace lithemd::ui {

float OverlayScale(HWND hwnd) {
    if (!hwnd) return 1.0f;
    UINT dpi = GetDpiForWindow(hwnd);
    return dpi ? dpi / 96.0f : 1.0f;
}

void PaintTintedClient(HWND hwnd, const std::wstring& theme, float blackMix) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const Palette& p = Palette::Get(theme);
    Color tint = MixColor(HexColor(L"#000000"), p.bg, std::clamp(blackMix, 0.0f, 1.0f));
    HBRUSH brush = CreateSolidBrush(RGB((int)std::lround(tint.r * 255),
                                        (int)std::lround(tint.g * 255),
                                        (int)std::lround(tint.b * 255)));
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    EndPaint(hwnd, &ps);
}

bool RunOverlayLoop(bool& done) {
    MSG msg{};
    while (!done) {
        BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0) {
            PostQuitMessage((int)msg.wParam);
            return false;
        }
        if (got < 0) return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

}  // namespace lithemd::ui
