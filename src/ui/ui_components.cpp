#include "ui/ui_components.h"

#include "common.h"
#include "render.h"
#include "view.h"
#include "ui/ui_overlay.h"
#include "ui/ui_tokens.h"

#include <algorithm>
#include <cmath>
#include <windowsx.h>

namespace lithemd::ui {
namespace {

constexpr int kModalW = 460;
constexpr int kModalH = 230;

struct ModalState {
    HWND owner = nullptr;
    HWND card = nullptr;
    HWND scrim = nullptr;
    std::wstring theme = L"blue";
    std::wstring title;
    std::wstring message;
    std::vector<ModalButton> buttons;
    std::vector<DRect> rects;
    DRect closeRect;
    int selected = 0;
    int hover = -1;
    int result = -1;
    int cancelIndex = 0;
    bool popup = false;
    bool done = false;
    Canvas canvas;
};

float ModalScale(HWND hwnd) {
    return OverlayScale(hwnd);
}

void ModalPaint(ModalState& s) {
    if (!s.card) return;
    if (!s.canvas.Begin(s.card, Palette::Get(s.theme))) return;
    auto& p = s.canvas.palette();
    float w = s.canvas.widthDip(), h = s.canvas.heightDip();
    s.canvas.FillRound(0, 0, w, h, tokens::RadiusModal, p.surface);
    s.canvas.StrokeRound(0, 0, w, h, tokens::RadiusModal, p.border);
    s.canvas.DrawText(s.title, 24, 18, w - 72, 26, 16, p.fg, true);
    s.closeRect = { w - 42, 12, 26, 26 };
    s.canvas.DrawText(L"×", s.closeRect.x, s.closeRect.y - 2, s.closeRect.w, s.closeRect.h, 16,
                      p.muted, false, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                      DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    s.canvas.DrawText(s.message, 24, 56, w - 48, std::max(40.0f, h - 110.0f), 12.5f, p.muted);

    float by = h - 46.0f, bh = 32.0f;
    float rx = w - 24.0f;
    s.rects.assign(s.buttons.size(), DRect{});
    for (int i = (int)s.buttons.size() - 1; i >= 0; --i) {
        float bw = std::max(72.0f, s.canvas.MeasureText(s.buttons[(size_t)i].text, 12, false,
                                                         false, 200, false) +
                                      28.0f);
        rx -= bw;
        DRect r{ rx, by, bw, bh };
        s.rects[(size_t)i] = r;
        bool selected = s.selected == i;
        if (s.buttons[(size_t)i].primary) {
            s.canvas.FillRound(r.x, r.y, r.w, r.h, 6, p.accent);
            s.canvas.DrawText(s.buttons[(size_t)i].text, r.x, r.y, r.w, r.h, 12,
                              HexColor(L"#FFFFFF"), true, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                              DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        } else {
            if (selected) s.canvas.FillRound(r.x, r.y, r.w, r.h, 6, p.hover);
            s.canvas.StrokeRound(r.x, r.y, r.w, r.h, 6, p.border);
            s.canvas.DrawText(s.buttons[(size_t)i].text, r.x, r.y, r.w, r.h, 12,
                              s.buttons[(size_t)i].danger ? p.danger : p.fg, false, false,
                              DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                              false);
        }
        if (selected) {
            s.canvas.StrokeRound(r.x - 2, r.y - 2, r.w + 4, r.h + 4, 7, p.accent, 1.5f);
        }
        rx -= 8;
    }
    s.canvas.End();
}

void ModalSetResult(ModalState& s, int index) {
    s.result = index;
    s.done = true;
    PostMessageW(s.card, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK ModalScrimProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ModalState* s = reinterpret_cast<ModalState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<ModalState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (s && s->popup && msg == WM_LBUTTONDOWN) {
        if (s->card) PostMessageW(s->card, WM_CLOSE, 0, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK ModalProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = reinterpret_cast<ModalState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<ModalState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        s->card = hwnd;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            ModalPaint(*s);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float sc = ModalScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            int hover = -1;
            for (int i = 0; i < (int)s->rects.size(); ++i) {
                if (s->rects[(size_t)i].Contains((float)x, (float)y)) { hover = i; break; }
            }
            if (hover != s->hover) {
                s->hover = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float sc = ModalScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            if (s->closeRect.Contains((float)x, (float)y)) {
                s->result = s->cancelIndex;
                s->done = true;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            for (int i = 0; i < (int)s->rects.size(); ++i) {
                if (s->rects[(size_t)i].Contains((float)x, (float)y)) {
                    s->result = i;
                    s->done = true;
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                }
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                s->result = s->cancelIndex;
                s->done = true;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            } else if (wp == VK_TAB) {
                int n = (int)s->buttons.size();
                if (n > 0) s->selected = (s->selected + ((GetKeyState(VK_SHIFT) & 0x8000) ? n - 1 : 1)) % n;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == VK_LEFT) {
                if (!s->buttons.empty())
                    s->selected = (s->selected + (int)s->buttons.size() - 1) % (int)s->buttons.size();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == VK_RIGHT) {
                if (!s->buttons.empty())
                    s->selected = (s->selected + 1) % (int)s->buttons.size();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == VK_RETURN) {
                s->result = s->selected;
                s->done = true;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        case WM_CLOSE:
            if (!s->done) {
                s->result = s->cancelIndex;
                s->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            s->card = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int ShowModal(HWND owner, const std::wstring& theme, const std::wstring& title,
              const std::wstring& message, const std::vector<ModalButton>& buttons,
              int defaultIndex, int cancelIndex, const RECT* anchor) {
    if (!owner || buttons.empty()) return cancelIndex;

    static bool registered = false;
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
    if (!registered) {
        WNDCLASSEXW card{};
        card.cbSize = sizeof(card);
        card.lpfnWndProc = ModalProc;
        card.hInstance = inst;
        card.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        card.hbrBackground = nullptr;
        card.lpszClassName = L"LitheMdModalCard";
        RegisterClassExW(&card);

        WNDCLASSEXW scrim{};
        scrim.cbSize = sizeof(scrim);
        scrim.lpfnWndProc = ModalScrimProc;
        scrim.hInstance = inst;
        scrim.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        scrim.lpszClassName = L"LitheMdModalScrim";
        RegisterClassExW(&scrim);
        registered = true;
    }

    ModalState state;
    state.owner = owner;
    state.theme = theme.empty() ? L"blue" : theme;
    state.title = title;
    state.message = message;
    state.buttons = buttons;
    state.selected = std::clamp(defaultIndex, 0, (int)buttons.size() - 1);
    state.cancelIndex = std::clamp(cancelIndex, 0, (int)buttons.size() - 1);
    state.popup = anchor != nullptr;

    float scale = ModalScale(owner);
    int cw = (int)std::lround((state.popup ? 320 : kModalW) * scale);
    int ch = (int)std::lround((state.popup ? 170 : kModalH) * scale);
    RECT orc{};
    GetWindowRect(owner, &orc);
    int x = orc.left + ((orc.right - orc.left) - cw) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - ch) / 2;
    if (anchor) {
        x = anchor->left;
        y = anchor->bottom + (int)std::lround(8 * scale);
        if (y + ch > orc.bottom - 8)
            y = anchor->top - ch - (int)std::lround(8 * scale);
    }
    x = std::clamp(x, (int)orc.left + 8,
                   std::max((int)orc.left + 8, (int)orc.right - cw - 8));
    y = std::clamp(y, (int)orc.top + 8,
                   std::max((int)orc.top + 8, (int)orc.bottom - ch - 8));

    state.scrim = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                                  L"LitheMdModalScrim", L"", WS_POPUP, orc.left, orc.top,
                                  orc.right - orc.left, orc.bottom - orc.top, nullptr, nullptr,
                                  inst, &state);
    if (state.scrim) {
        SetLayeredWindowAttributes(state.scrim, 0, state.popup ? 20 : 140, LWA_ALPHA);
        ShowWindow(state.scrim, SW_SHOWNOACTIVATE);
    }

    state.card = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LitheMdModalCard", L"",
                                 WS_POPUP, x, y, cw, ch, owner, nullptr, inst, &state);
    if (!state.card) {
        if (state.scrim) DestroyWindow(state.scrim);
        return cancelIndex;
    }
    SetWindowRgn(state.card, CreateRoundRectRgn(0, 0, cw + 1, ch + 1,
                                                (int)std::lround(14 * scale),
                                                (int)std::lround(14 * scale)),
                 TRUE);
    EnableWindow(owner, FALSE);
    ShowWindow(state.card, SW_SHOW);
    SetForegroundWindow(state.card);
    SetFocus(state.card);
    InvalidateRect(state.card, nullptr, FALSE);

    RunOverlayLoop(state.done);
    if (state.card && IsWindow(state.card)) DestroyWindow(state.card);
    if (state.scrim && IsWindow(state.scrim)) DestroyWindow(state.scrim);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return state.result >= 0 ? state.result : cancelIndex;
}

}  // namespace lithemd::ui
