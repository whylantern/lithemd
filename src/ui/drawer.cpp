#include "ui/drawer.h"

#include "common.h"
#include "render.h"
#include "view.h"
#include "ui/ui_anim.h"
#include "ui/ui_overlay.h"
#include "ui/ui_tokens.h"

#include <algorithm>
#include <cmath>
#include <windowsx.h>

namespace lithemd::ui {
namespace {

constexpr int kDrawerW = 380;
constexpr int kItemH = 56;
constexpr int kHeaderH = 96;

struct DrawerState {
    HWND owner = nullptr;
    HWND panel = nullptr;
    HWND scrim = nullptr;
    std::wstring theme = L"blue";
    std::wstring title;
    std::wstring subtitle;
    std::vector<DrawerItem> items;
    std::vector<DRect> rects;
    std::vector<int> rectItems;
    int selected = 0;
    int hover = -1;
    int result = 0;
    float scroll = 0;
    float maxScroll = 0;
    int currentX = 0;
    int targetX = 0;
    UINT_PTR animTimer = 0;
    ULONGLONG animLast = 0;
    bool done = false;
    Canvas canvas;
};

float DrawerScale(HWND hwnd) {
    return OverlayScale(hwnd);
}

void DrawerPaint(DrawerState& s) {
    if (!s.panel) return;
    if (!s.canvas.Begin(s.panel, Palette::Get(s.theme))) return;
    auto& p = s.canvas.palette();
    float w = s.canvas.widthDip(), h = s.canvas.heightDip();
    s.canvas.FillRect(0, 0, w, h, p.surface);
    s.canvas.FillRect(0, 0, 1, h, p.border);

    s.canvas.DrawText(s.title, 24, 20, w - 80, 28, 18, p.fg, true);
    s.canvas.DrawText(s.subtitle, 24, 50, w - 56, 22, 11.5f, p.muted);
    s.canvas.DrawText(L"×", w - 42, 16, 26, 26, 17, p.muted, false, false,
                      DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    s.canvas.FillRect(0, kHeaderH - 1, w, 1, p.border);

    float viewTop = (float)kHeaderH;
    float viewH = std::max(0.0f, h - viewTop);
    float contentH = s.items.size() * (float)kItemH;
    s.maxScroll = std::max(0.0f, contentH - viewH);
    s.scroll = std::clamp(s.scroll, 0.0f, s.maxScroll);

    s.rects.clear();
    s.rectItems.clear();
    s.canvas.PushClip(0, viewTop, w, viewH);
    float y = viewTop - s.scroll;
    for (size_t i = 0; i < s.items.size(); ++i) {
        const auto& item = s.items[i];
        DRect r{ 12.0f, y + 4.0f, w - 24.0f, (float)kItemH - 8.0f };
        if (r.y + r.h > viewTop && r.y < viewTop + viewH) {
            bool hovered = s.hover == (int)i;
            if (hovered) s.canvas.FillRound(r.x, r.y, r.w, r.h, 8, p.hover);
            s.canvas.DrawText(item.title, r.x + 14, r.y + 8, r.w - 90, 22, 13,
                              p.fg, true, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                              DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);
            if (!item.subtitle.empty())
                s.canvas.DrawText(item.subtitle, r.x + 14, r.y + 30, r.w - 90, 18, 10.5f,
                                  p.muted, false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                                  DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);
            if (item.done)
                s.canvas.DrawText(L"\u2713", r.x + r.w - 42, r.y, 28, r.h, 13, p.accent,
                                  true, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                                  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            s.rects.push_back(r);
            s.rectItems.push_back((int)i);
        }
        y += kItemH;
    }
    s.canvas.PopClip();
    s.canvas.End();
}

void DrawerClose(DrawerState& s, int result) {
    if (s.done) return;
    s.result = result;
    s.done = true;
    PostMessageW(s.panel, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK ScrimProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DrawerState* s = reinterpret_cast<DrawerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<DrawerState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (s && msg == WM_LBUTTONDOWN) {
        DrawerClose(*s, 0);
        return 0;
    }
    if (s && msg == WM_ERASEBKGND) return 1;
    if (s && msg == WM_PAINT) {
        PaintTintedClient(hwnd, s->theme, 0.22f);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DrawerState* s = reinterpret_cast<DrawerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<DrawerState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        s->panel = hwnd;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            DrawerPaint(*s);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float sc = DrawerScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            int hover = -1;
            for (size_t i = 0; i < s->rects.size(); ++i) {
                if (s->rects[i].Contains((float)x, (float)y)) {
                    hover = s->rectItems[i];
                    break;
                }
            }
            if (hover != s->hover) {
                s->hover = hover;
                if (hover >= 0) s->selected = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float sc = DrawerScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            float w = rc.right / sc;
            if (x >= w - 48 && y < 48) {
                DrawerClose(*s, 0);
                return 0;
            }
            for (size_t i = 0; i < s->rects.size(); ++i) {
                if (s->rects[i].Contains((float)x, (float)y)) {
                    DrawerClose(*s, s->items[(size_t)s->rectItems[i]].id);
                    return 0;
                }
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
            s->scroll = std::clamp(s->scroll - delta * 64.0f, 0.0f, s->maxScroll);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) DrawerClose(*s, 0);
            else if (wp == VK_DOWN) {
                if (!s->items.empty())
                    s->selected = std::min((int)s->items.size() - 1, s->selected + 1);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == VK_UP) {
                s->selected = std::max(0, s->selected - 1);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == VK_RETURN) {
                if (s->selected >= 0 && s->selected < (int)s->items.size())
                    DrawerClose(*s, s->items[(size_t)s->selected].id);
            }
            return 0;
        case WM_TIMER:
            if (wp == 1) {
                ULONGLONG now = GetTickCount64();
                float dt = (float)(now - s->animLast) / 1000.0f;
                s->animLast = now;
                float x = anim::Approach((float)s->currentX, (float)s->targetX, dt, 200.0f);
                s->currentX = (int)std::lround(x);
                if (std::abs(s->currentX - s->targetX) <= 1) {
                    s->currentX = s->targetX;
                    KillTimer(hwnd, 1);
                    s->animTimer = 0;
                }
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                SetWindowPos(hwnd, nullptr, s->currentX, rc.top, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        case WM_CLOSE:
            if (!s->done) {
                s->done = true;
                s->result = 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            s->panel = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int ShowDrawer(HWND owner, const std::wstring& theme, const std::wstring& title,
               const std::wstring& subtitle, const std::vector<DrawerItem>& items) {
    if (!owner || items.empty()) return 0;

    static bool registered = false;
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
    if (!registered) {
        WNDCLASSEXW scrim{};
        scrim.cbSize = sizeof(scrim);
        scrim.lpfnWndProc = ScrimProc;
        scrim.hInstance = inst;
        scrim.hbrBackground = nullptr;
        scrim.lpszClassName = L"LitheMdDrawerScrim";
        RegisterClassExW(&scrim);

        WNDCLASSEXW panel{};
        panel.cbSize = sizeof(panel);
        panel.lpfnWndProc = PanelProc;
        panel.hInstance = inst;
        panel.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        panel.hbrBackground = nullptr;
        panel.lpszClassName = L"LitheMdDrawerPanel";
        RegisterClassExW(&panel);
        registered = true;
    }

    DrawerState state;
    state.owner = owner;
    state.theme = theme.empty() ? L"blue" : theme;
    state.title = title;
    state.subtitle = subtitle;
    state.items = items;

    RECT client{};
    GetClientRect(owner, &client);
    POINT origin{ 0, 0 };
    ClientToScreen(owner, &origin);
    RECT ownerRect{ origin.x, origin.y, origin.x + client.right, origin.y + client.bottom };
    float scale = DrawerScale(owner);
    int pw = (int)std::lround(kDrawerW * scale);
    int ph = ownerRect.bottom - ownerRect.top;
    state.targetX = ownerRect.right - pw;
    state.currentX = ownerRect.right;

    state.scrim = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW,
                                  L"LitheMdDrawerScrim", L"", WS_POPUP, ownerRect.left,
                                  ownerRect.top, ownerRect.right - ownerRect.left,
                                  ownerRect.bottom - ownerRect.top, nullptr, nullptr, inst,
                                  &state);
    if (state.scrim) {
        SetLayeredWindowAttributes(state.scrim, 0, 110, LWA_ALPHA);
        ShowWindow(state.scrim, SW_SHOWNOACTIVATE);
    }

    state.panel = CreateWindowExW(WS_EX_TOOLWINDOW, L"LitheMdDrawerPanel", L"", WS_POPUP,
                                  state.currentX, ownerRect.top, pw, ph, owner, nullptr, inst,
                                  &state);
    if (!state.panel) {
        if (state.scrim) DestroyWindow(state.scrim);
        return 0;
    }
    ShowWindow(state.panel, SW_SHOW);
    SetForegroundWindow(state.panel);
    SetFocus(state.panel);
    state.animLast = GetTickCount64();
    state.animTimer = SetTimer(state.panel, 1, 15, nullptr);
    InvalidateRect(state.panel, nullptr, FALSE);

    RunOverlayLoop(state.done);
    if (state.panel && IsWindow(state.panel)) {        KillTimer(state.panel, 1);
        DestroyWindow(state.panel);
    }
    if (state.scrim && IsWindow(state.scrim)) DestroyWindow(state.scrim);
    SetForegroundWindow(owner);
    return state.result;
}

}  // namespace lithemd::ui
