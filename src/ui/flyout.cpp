#include "ui/flyout.h"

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

constexpr int kItemH = 32;
constexpr int kSeparatorH = 9;
constexpr int kMenuW = 240;
constexpr int kPad = 8;

struct FlyoutState {
    HWND owner = nullptr;
    HWND menu = nullptr;
    HWND catcher = nullptr;
    std::wstring theme = L"blue";
    RECT anchor{};
    std::vector<FlyoutItem> items;
    std::vector<DRect> rects;
    std::vector<int> selectable;
    int selected = 0;
    int hover = -1;
    int result = 0;
    bool done = false;
    bool trackPointer = true;
    ULONGLONG outsideSince = 0;
    Canvas canvas;
};

float FlyoutScale(HWND hwnd) {
    return OverlayScale(hwnd);
}

bool PointInRect(const RECT& r, POINT p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

float Cross(POINT a, POINT b, POINT p) {
    return (float)(b.x - a.x) * (p.y - a.y) - (float)(b.y - a.y) * (p.x - a.x);
}

bool PointInTriangle(POINT p, POINT a, POINT b, POINT c) {
    float d1 = Cross(a, b, p);
    float d2 = Cross(b, c, p);
    float d3 = Cross(c, a, p);
    bool hasNeg = d1 < 0 || d2 < 0 || d3 < 0;
    bool hasPos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(hasNeg && hasPos);
}

bool InSafeTriangle(const RECT& anchor, const RECT& menu, POINT p) {
    if (PointInRect(anchor, p) || PointInRect(menu, p)) return true;
    POINT a1{ anchor.left, anchor.bottom };
    POINT a2{ anchor.right, anchor.bottom };
    POINT m1{ menu.left, menu.top };
    POINT m2{ menu.right, menu.top };
    if (menu.top >= anchor.bottom) {
        if (PointInTriangle(p, a1, a2, m1)) return true;
        if (PointInTriangle(p, a2, m2, m1)) return true;
    } else if (menu.bottom <= anchor.top) {
        POINT b1{ anchor.left, anchor.top };
        POINT b2{ anchor.right, anchor.top };
        POINT n1{ menu.left, menu.bottom };
        POINT n2{ menu.right, menu.bottom };
        if (PointInTriangle(p, b1, b2, n1)) return true;
        if (PointInTriangle(p, b2, n2, n1)) return true;
    }
    return false;
}

void FlyoutPaint(FlyoutState& s) {
    if (!s.menu) return;
    if (!s.canvas.Begin(s.menu, Palette::Get(s.theme))) return;
    auto& p = s.canvas.palette();
    float w = s.canvas.widthDip(), h = s.canvas.heightDip();
    s.canvas.FillRound(0, 0, w, h, tokens::RadiusCard, p.surface);
    s.canvas.StrokeRound(0, 0, w, h, tokens::RadiusCard, p.border);
    s.rects.assign(s.items.size(), DRect{});
    s.selectable.clear();
    float y = (float)kPad;
    for (size_t i = 0; i < s.items.size(); ++i) {
        const auto& item = s.items[i];
        if (item.id == 0) {
            s.canvas.FillRect(12, y + kSeparatorH / 2, w - 24, 1, p.border);
            y += kSeparatorH;
            continue;
        }
        DRect r{ (float)kPad, y, w - kPad * 2, (float)kItemH };
        s.rects[i] = r;
        if (item.enabled) s.selectable.push_back((int)i);
        bool hovered = s.hover == (int)i;
        if (hovered) s.canvas.FillRound(r.x, r.y + 2, r.w, r.h - 4, 6, p.hover);
        float hintW = 0.0f;
        if (!item.hint.empty()) {
            hintW = std::min(r.w * 0.55f,
                             s.canvas.MeasureText(item.hint, 10.5f, false, false, 180.0f, false));
            Color hintColor = p.muted;
            hintColor.a *= item.enabled ? 0.78f : 0.64f;
            s.canvas.DrawText(item.hint, r.x + r.w - 12.0f - hintW, r.y, hintW, r.h,
                              10.5f, hintColor, false, false,
                              DWRITE_TEXT_ALIGNMENT_TRAILING,
                              DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
        float textW = std::max(24.0f, r.w - 24.0f - (hintW > 0.0f ? hintW + 8.0f : 0.0f));
        s.canvas.DrawText(item.text, r.x + 12, r.y, textW, r.h, 12,
                          item.enabled ? p.fg : p.muted, false, false,
                          DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                          false);
        y += kItemH;
    }
    s.canvas.End();
}

void SelectNext(FlyoutState& s, int dir) {
    if (s.selectable.empty()) return;
    int cur = 0;
    for (int i = 0; i < (int)s.selectable.size(); ++i) {
        if (s.selectable[(size_t)i] == s.selected) { cur = i; break; }
    }
    cur = (cur + dir + (int)s.selectable.size()) % (int)s.selectable.size();
    s.selected = s.selectable[(size_t)cur];
    s.hover = s.selected;
    InvalidateRect(s.menu, nullptr, FALSE);
}

void SelectEdge(FlyoutState& s, bool last) {
    if (s.selectable.empty()) return;
    s.selected = last ? s.selectable.back() : s.selectable.front();
    s.hover = s.selected;
    InvalidateRect(s.menu, nullptr, FALSE);
}

void CloseFlyout(FlyoutState& s, int result) {
    if (s.done) return;
    s.result = result;
    s.done = true;
    PostMessageW(s.menu, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK CatcherProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FlyoutState* s = reinterpret_cast<FlyoutState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<FlyoutState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (s && (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN)) {
        CloseFlyout(*s, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FlyoutState* s = reinterpret_cast<FlyoutState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<FlyoutState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        s->menu = hwnd;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            FlyoutPaint(*s);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float sc = FlyoutScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            int hover = -1;
            for (size_t i = 0; i < s->rects.size(); ++i) {
                if (s->rects[i].w > 0 && s->rects[i].Contains((float)x, (float)y)) {
                    hover = (int)i;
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
            float sc = FlyoutScale(hwnd);
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            for (size_t i = 0; i < s->rects.size(); ++i) {
                if (s->rects[i].w > 0 && s->rects[i].Contains((float)x, (float)y) &&
                    s->items[i].enabled) {
                    CloseFlyout(*s, s->items[i].id);
                    return 0;
                }
            }
            return 0;
        }
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            CloseFlyout(*s, 0);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) CloseFlyout(*s, 0);
            else if (wp == VK_DOWN || wp == VK_RIGHT) SelectNext(*s, 1);
            else if (wp == VK_UP || wp == VK_LEFT) SelectNext(*s, -1);
            else if (wp == VK_TAB) {
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                SelectNext(*s, shift ? -1 : 1);
            } else if (wp == VK_HOME) SelectEdge(*s, false);
            else if (wp == VK_END) SelectEdge(*s, true);
            else if (wp == VK_RETURN || wp == VK_SPACE) {
                if (s->selected >= 0 && s->selected < (int)s->items.size() &&
                    s->items[(size_t)s->selected].enabled)
                    CloseFlyout(*s, s->items[(size_t)s->selected].id);
            }
            return 0;
        case WM_TIMER: {
            if (wp != 1) break;
            if (!s->trackPointer) return 0;
            RECT menuRect{};
            GetWindowRect(hwnd, &menuRect);
            POINT p{};
            GetCursorPos(&p);
            bool inside = InSafeTriangle(s->anchor, menuRect, p);
            ULONGLONG now = GetTickCount64();
            if (inside) {
                s->outsideSince = 0;
            } else {
                if (!s->outsideSince) s->outsideSince = now;
                else if (now - s->outsideSince > 180) CloseFlyout(*s, 0);
            }
            return 0;
        }
        case WM_CLOSE:
            if (!s->done) {
                s->done = true;
                s->result = 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            s->menu = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int ShowFlyout(HWND owner, const std::wstring& theme, const RECT& anchor,
               const std::vector<FlyoutItem>& items) {
    if (!owner || items.empty()) return 0;

    static bool registered = false;
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
    if (!registered) {
        WNDCLASSEXW menu{};
        menu.cbSize = sizeof(menu);
        menu.lpfnWndProc = MenuProc;
        menu.hInstance = inst;
        menu.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        menu.hbrBackground = nullptr;
        menu.lpszClassName = L"LitheMdFlyoutMenu";
        RegisterClassExW(&menu);

        WNDCLASSEXW catcher{};
        catcher.cbSize = sizeof(catcher);
        catcher.lpfnWndProc = CatcherProc;
        catcher.hInstance = inst;
        catcher.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        catcher.lpszClassName = L"LitheMdFlyoutCatcher";
        RegisterClassExW(&catcher);
        registered = true;
    }

    FlyoutState state;
    state.owner = owner;
    state.theme = theme.empty() ? L"blue" : theme;
    state.anchor = anchor;
    state.items = items;
    int firstSelectable = -1;
    for (int i = 0; i < (int)items.size(); ++i) {
        if (items[(size_t)i].id != 0 && items[(size_t)i].enabled) { firstSelectable = i; break; }
    }
    state.selected = firstSelectable;
    state.hover = firstSelectable;

    int height = kPad * 2;
    float widthDip = (float)kMenuW;
    for (auto& item : items) {
        if (item.id == 0) { height += kSeparatorH; continue; }
        height += kItemH;
        float est = 36.0f;
        if (!item.text.empty()) est += item.text.size() * 11.5f;
        if (!item.hint.empty()) est += item.hint.size() * 9.5f + 20.0f;
        widthDip = std::max(widthDip, est);
    }
    widthDip = std::min(widthDip, 340.0f);
    float scale = FlyoutScale(owner);
    int mw = (int)std::lround(widthDip * scale);
    HWND previousFocus = GetFocus();
    int mh = (int)std::lround(height * scale);
    RECT orc{};
    GetWindowRect(owner, &orc);
    int x = anchor.left;
    int y = anchor.bottom + (int)std::lround(6 * scale);
    if (y + mh > orc.bottom - 8)
        y = anchor.top - mh - (int)std::lround(6 * scale);
    x = std::clamp(x, (int)orc.left + 8, std::max((int)orc.left + 8, (int)orc.right - mw - 8));
    y = std::clamp(y, (int)orc.top + 8, std::max((int)orc.top + 8, (int)orc.bottom - mh - 8));

    state.catcher = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                                    L"LitheMdFlyoutCatcher", L"", WS_POPUP, orc.left, orc.top,
                                    orc.right - orc.left, orc.bottom - orc.top, nullptr, nullptr,
                                    inst, &state);
    if (state.catcher) {
        SetLayeredWindowAttributes(state.catcher, 0, 1, LWA_ALPHA);
        ShowWindow(state.catcher, SW_SHOWNOACTIVATE);
    }

    state.menu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LitheMdFlyoutMenu", L"",
                                 WS_POPUP, x, y, mw, mh, owner, nullptr, inst, &state);
    if (!state.menu) {
        if (state.catcher) DestroyWindow(state.catcher);
        return 0;
    }
    SetWindowRgn(state.menu, CreateRoundRectRgn(0, 0, mw + 1, mh + 1,
                                                (int)std::lround(8 * scale),
                                                (int)std::lround(8 * scale)),
                 TRUE);
    ShowWindow(state.menu, SW_SHOW);
    SetForegroundWindow(state.menu);
    SetFocus(state.menu);
    SetTimer(state.menu, 1, 30, nullptr);
    {
        POINT cursor{};
        GetCursorPos(&cursor);
        RECT menuRect{};
        GetWindowRect(state.menu, &menuRect);
        state.trackPointer = PointInRect(anchor, cursor) || PointInRect(menuRect, cursor);
    }
    InvalidateRect(state.menu, nullptr, FALSE);

    RunOverlayLoop(state.done);
    if (state.menu && IsWindow(state.menu)) {
        KillTimer(state.menu, 1);
        DestroyWindow(state.menu);
    }
    if (state.catcher && IsWindow(state.catcher)) DestroyWindow(state.catcher);
    SetForegroundWindow(owner);
    if (previousFocus && IsWindow(previousFocus) && previousFocus != state.catcher &&
        previousFocus != owner)
        SetFocus(previousFocus);
    else
        SetFocus(owner);
    return state.result;
}

}  // namespace lithemd::ui
