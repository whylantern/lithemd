#include "view.h"
#include "render.h"
#include <algorithm>
#include <cmath>
#include <windowsx.h>

namespace {
constexpr float kHeaderH = 46.0f;
constexpr float kRowH = 30.0f;

std::wstring FitText(Canvas& c, const std::wstring& text, float size, bool bold, float maxWidth) {
    if (maxWidth <= 8) return L"";
    if (c.MeasureText(text, size, bold, false, 100000.0f, false) <= maxWidth) return text;
    std::wstring t = text;
    while (!t.empty()) {
        t.pop_back();
        std::wstring cand = t + L"…";
        if (c.MeasureText(cand, size, bold, false, 100000.0f, false) <= maxWidth) return cand;
    }
    return L"…";
}
} // namespace

void OutlineView::Register(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"LitheMdOutline";
    RegisterClassExW(&wc);
}

bool OutlineView::Create(HWND parent, int id) {
    hwnd_ = CreateWindowExW(0, L"LitheMdOutline", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                            WS_CLIPCHILDREN | WS_TABSTOP,
                            0, 0, 100, 100, parent, (HMENU)(INT_PTR)id,
                            (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), this);
    return hwnd_ != nullptr;
}

void OutlineView::SetItems(const std::vector<Heading>& items) {
    if (items_.size() == items.size()) {
        bool same = true;
        for (size_t i = 0; i < items.size(); i++) {
            if (items_[i].block != items[i].block || items_[i].level != items[i].level ||
                items_[i].text != items[i].text) {
                same = false;
                break;
            }
        }
        if (same) return;
    }
    items_ = items;
    active_ = -1;
    hover_ = -1;
    scroll_ = 0;
    UpdateScroll();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void OutlineView::SetActive(int block) {
    if (active_ == block) return;
    active_ = block;
    for (int i = 0; i < (int)items_.size(); i++) {
        if (items_[(size_t)i].block == block) {
            EnsureRowVisible(i);
            break;
        }
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void OutlineView::ApplyTheme(const std::wstring& theme) {
    theme_ = theme.empty() ? L"blue" : theme;
    dark_ = theme_ == L"dark";
    ApplyDarkWindowTheme(hwnd_, dark_);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void OutlineView::UpdateScroll() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = GetDpiForWindow(hwnd_) / 96.0f;
    float h = (rc.bottom - rc.top) / scale;
    float total = kHeaderH + items_.size() * kRowH + 24;
    int maxScroll = (int)std::max(0.0f, total - h);
    scroll_ = std::max(0, std::min(scroll_, maxScroll));
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = (int)std::max(total, h);
    si.nPage = (int)h;
    si.nPos = scroll_;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
    ShowScrollBar(hwnd_, SB_VERT, maxScroll > 0);
}

void OutlineView::EnsureRowVisible(int row) {
    if (!hwnd_ || row < 0 || row >= (int)items_.size()) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = GetDpiForWindow(hwnd_) / 96.0f;
    float h = (rc.bottom - rc.top) / scale;
    float top = kHeaderH + row * kRowH;
    float bottom = top + kRowH;
    if (top - scroll_ < kHeaderH) scroll_ = (int)std::floor(top - kHeaderH);
    if (bottom - scroll_ > h) scroll_ = (int)std::ceil(bottom - h);
    if (scroll_ < 0) scroll_ = 0;
    UpdateScroll();
}

void OutlineView::ActivateRow(int row) {
    if (row < 0 || row >= (int)items_.size()) return;
    int block = items_[(size_t)row].block;
    active_ = block;
    EnsureRowVisible(row);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    if (callback_) callback_(block);
}

void OutlineView::Paint() {
    if (!hwnd_) return;
    Canvas c;
    if (!c.Begin(hwnd_, Palette::Get(theme_))) return;
    auto& p = c.palette();
    c.FillRect(0, 0, c.widthDip(), c.heightDip(), p.bg);
    c.FillRect(0, 0, 1, c.heightDip(), p.border);
    c.DrawText(L"大纲", 16, 11, c.widthDip() - 32, 24, 13.5f, p.fg, true);
    float y = kHeaderH - scroll_;
    if (items_.empty()) {
        c.DrawText(L"本文档没有标题大纲", 16, kHeaderH, c.widthDip() - 32, 24, 11.5f, p.muted);
    } else {
        c.PushClip(0, kHeaderH - 2, c.widthDip(), c.heightDip() - kHeaderH + 2);
        for (size_t i = 0; i < items_.size(); i++) {
            auto& h = items_[(size_t)i];
            float rowY = y + i * kRowH;
            if (rowY + kRowH < kHeaderH - 2 || rowY > c.heightDip()) continue;
            float ind = 8.0f + std::max(0, h.level - 1) * 13.0f;
            if ((int)i == hover_) c.FillRound(6, rowY + 1, c.widthDip() - 12, kRowH - 2, 5, p.hover);
            if (h.block == active_) {
                c.FillRound(6, rowY + 1, c.widthDip() - 12, kRowH - 2, 5, p.accentSoft);
                if (focused_)
                    c.StrokeRound(6.5f, rowY + 1.5f, c.widthDip() - 13, kRowH - 3, 5, p.accent, 1.2f);
            }
            std::wstring text = FitText(c, h.text, 12.0f, h.block == active_, c.widthDip() - ind - 20);
            c.DrawText(text, ind, rowY, c.widthDip() - ind - 12, kRowH,
                       12.0f, h.block == active_ ? p.accent : p.fg, h.block == active_, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }
        c.PopClip();
    }
    c.End();
}

LRESULT CALLBACK OutlineView::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OutlineView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        self = (OutlineView*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = hwnd;
    } else {
        self = (OutlineView*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        self->UpdateScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        self->Paint();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(hwnd, SB_VERT, &si);
        int pos = si.nPos;
        switch (LOWORD(wp)) {
        case SB_LINEUP: pos -= (int)kRowH; break;
        case SB_LINEDOWN: pos += (int)kRowH; break;
        case SB_PAGEUP: pos -= (int)si.nPage; break;
        case SB_PAGEDOWN: pos += (int)si.nPage; break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        }
        self->scroll_ = std::max(0, pos);
        self->UpdateScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        self->scroll_ -= delta / 120 * 64;
        if (self->scroll_ < 0) self->scroll_ = 0;
        self->UpdateScroll();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_SETFOCUS:
        self->focused_ = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_KILLFOCUS:
        self->focused_ = false;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_KEYDOWN: {
        if (self->items_.empty()) return 0;
        int count = (int)self->items_.size();
        int cur = -1;
        for (int i = 0; i < count; i++)
            if (self->items_[(size_t)i].block == self->active_) { cur = i; break; }
        int target = cur;
        switch (wp) {
        case VK_DOWN: target = cur < 0 ? 0 : std::min(count - 1, cur + 1); break;
        case VK_UP: target = cur < 0 ? count - 1 : std::max(0, cur - 1); break;
        case VK_HOME: target = 0; break;
        case VK_END: target = count - 1; break;
        case VK_NEXT: target = cur < 0 ? 0 : std::min(count - 1, cur + 5); break;
        case VK_PRIOR: target = cur < 0 ? count - 1 : std::max(0, cur - 5); break;
        case VK_RETURN:
        case VK_SPACE:
            if (cur >= 0) self->ActivateRow(cur);
            return 0;
        default:
            return 0;
        }
        if (target != cur) self->ActivateRow(target);
        return 0;
    }
    case WM_MOUSEMOVE: {
        float scale = GetDpiForWindow(hwnd) / 96.0f;
        int y = (int)(GET_Y_LPARAM(lp) / scale);
        int row = -1;
        if (y >= kHeaderH) row = (int)((y - kHeaderH + self->scroll_) / kRowH);
        if (row < 0 || row >= (int)self->items_.size()) row = -1;
        if (row != self->hover_) {
            self->hover_ = row;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        SetCursor(LoadCursorW(nullptr, row >= 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        self->hover_ = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        float scale = GetDpiForWindow(hwnd) / 96.0f;
        int y = (int)(GET_Y_LPARAM(lp) / scale);
        if (y >= kHeaderH) {
            int row = (int)((y - kHeaderH + self->scroll_) / kRowH);
            if (row >= 0 && row < (int)self->items_.size()) {
                SetFocus(hwnd);
                self->ActivateRow(row);
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
