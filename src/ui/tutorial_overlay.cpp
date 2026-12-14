#include "ui/tutorial_overlay.h"

#include "common.h"
#include "ui/ui_anim.h"
#include "ui/ui_ids.h"
#include "ui/ui_overlay.h"
#include "ui/ui_tokens.h"

#include <algorithm>
#include <cmath>
#include <windowsx.h>

namespace lithemd::ui {
namespace {

constexpr int kCardW = 460;
constexpr int kCardH = 300;

}  // namespace

TutorialOverlay::~TutorialOverlay() {
    Close();
}

void TutorialOverlay::Register(HINSTANCE inst) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW card{};
    card.cbSize = sizeof(card);
    card.lpfnWndProc = WndProc;
    card.hInstance = inst;
    card.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    card.hbrBackground = nullptr;
    card.lpszClassName = L"LitheMdTutorialCard";
    RegisterClassExW(&card);

    WNDCLASSEXW scrim{};
    scrim.cbSize = sizeof(scrim);
    scrim.lpfnWndProc = ScrimProc;
    scrim.hInstance = inst;
    scrim.hbrBackground = nullptr;
    scrim.lpszClassName = L"LitheMdTutorialScrim";
    RegisterClassExW(&scrim);

    WNDCLASSEXW frame{};
    frame.cbSize = sizeof(frame);
    frame.lpfnWndProc = FrameProc;
    frame.hInstance = inst;
    frame.hbrBackground = nullptr;
    frame.lpszClassName = L"LitheMdTutorialFrame";
    RegisterClassExW(&frame);
    registered = true;
}

bool TutorialOverlay::Start(HWND owner, const core::Tutorial& tutorial,
                            const std::wstring& theme, int startStep,
                            std::function<void(int)> progress,
                            std::function<void()> closed) {
    if (!owner || tutorial.empty()) return false;
    Close();
    owner_ = owner;
    tutorial_ = tutorial;
    theme_ = theme.empty() ? L"blue" : theme;
    step_ = std::clamp(startStep, 0, (int)tutorial_.steps.size() - 1);
    hover_ = 0;
    finished_ = false;
    visible_ = true;
    progress_ = std::move(progress);
    closed_ = std::move(closed);

    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
    for (HWND& scrim : scrim_) {
        scrim = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                L"LitheMdTutorialScrim", L"", WS_POPUP, 0, 0, 1, 1,
                                owner, nullptr, inst, this);
        if (scrim) {
            SetLayeredWindowAttributes(scrim, 0, 120, LWA_ALPHA);
            ShowWindow(scrim, SW_SHOWNOACTIVATE);
        }
    }
    for (HWND& frame : frame_) {
        frame = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                L"LitheMdTutorialFrame", L"", WS_POPUP, 0, 0, 1, 1,
                                owner, nullptr, inst, this);
        if (frame) {
            SetLayeredWindowAttributes(frame, 0, 220, LWA_ALPHA);
            ShowWindow(frame, SW_SHOWNOACTIVATE);
        }
    }
    animateCard_ = true;

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, L"LitheMdTutorialCard", L"",
                            WS_POPUP, 0, 0, 100, 100, owner, nullptr, inst, this);
    if (!hwnd_) {
        Close();
        return false;
    }
    ApplyStep();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (progress_) progress_(step_);
    return true;
}

void TutorialOverlay::Close() {
    if (cardTimer_ && hwnd_) {
        KillTimer(hwnd_, 2);
        cardTimer_ = 0;
    }
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    for (HWND& scrim : scrim_) {
        if (scrim && IsWindow(scrim)) DestroyWindow(scrim);
        scrim = nullptr;
    }
    for (HWND& frame : frame_) {
        if (frame && IsWindow(frame)) DestroyWindow(frame);
        frame = nullptr;
    }
}

void TutorialOverlay::SyncToOwner() {
    if (!owner_ || !hwnd_) return;
    animateCard_ = false;
    ApplyStep();
}

void TutorialOverlay::SetVisible(bool visible) {
    if (!hwnd_ || visible_ == visible) return;
    visible_ = visible;
    if (!visible_) {
        ShowWindow(hwnd_, SW_HIDE);
        for (HWND scrim : scrim_)
            if (scrim) ShowWindow(scrim, SW_HIDE);
        for (HWND frame : frame_)
            if (frame) ShowWindow(frame, SW_HIDE);
        if (cardTimer_) {
            KillTimer(hwnd_, 2);
            cardTimer_ = 0;
        }
    } else {
        animateCard_ = false;
        ApplyStep();
        ShowWindow(hwnd_, SW_SHOW);
        for (HWND scrim : scrim_)
            if (scrim) ShowWindow(scrim, SW_SHOWNOACTIVATE);
        for (HWND frame : frame_)
            if (frame) ShowWindow(frame, SW_SHOWNOACTIVATE);
        SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void TutorialOverlay::ScrimPaint(HWND hwnd) {
    PaintTintedClient(hwnd, theme_, 0.18f);
}

LRESULT CALLBACK TutorialOverlay::ScrimProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    TutorialOverlay* self = reinterpret_cast<TutorialOverlay*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<TutorialOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self && msg == WM_ERASEBKGND) return 1;
    if (self && msg == WM_PAINT) {
        self->ScrimPaint(hwnd);
        return 0;
    }
    if (self && msg == WM_SIZE) {
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void TutorialOverlay::FramePaint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    Color accent = Palette::Get(theme_).accent;
    HBRUSH brush = CreateSolidBrush(RGB((int)std::lround(accent.r * 255),
                                        (int)std::lround(accent.g * 255),
                                        (int)std::lround(accent.b * 255)));
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK TutorialOverlay::FrameProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    TutorialOverlay* self = reinterpret_cast<TutorialOverlay*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<TutorialOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self && msg == WM_ERASEBKGND) return 1;
    if (self && msg == WM_PAINT) {
        self->FramePaint(hwnd);
        return 0;
    }
    if (self && msg == WM_SIZE) {
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void TutorialOverlay::ApplyStep() {
    if (!hwnd_ || !owner_ || tutorial_.steps.empty() || !visible_) return;
    float scale = Scale();
    int cw = (int)std::lround(kCardW * scale);
    int ch = (int)std::lround(kCardH * scale);
    RECT client{};
    GetClientRect(owner_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    POINT origin{ 0, 0 };
    ClientToScreen(owner_, &origin);
    RECT ownerRect{ origin.x, origin.y, origin.x + client.right, origin.y + client.bottom };
    int ownerW = ownerRect.right - ownerRect.left;
    int ownerH = ownerRect.bottom - ownerRect.top;

    const auto& step = tutorial_.steps[(size_t)std::clamp(step_, 0, (int)tutorial_.steps.size() - 1)];
    hasTarget_ = !step.target.empty() && GetUiTarget(step.target, target_);
    if (hasTarget_) {
        target_.left = std::max(target_.left, ownerRect.left);
        target_.top = std::max(target_.top, ownerRect.top);
        target_.right = std::min(target_.right, ownerRect.right);
        target_.bottom = std::min(target_.bottom, ownerRect.bottom);
        hasTarget_ = target_.right > target_.left + 8 && target_.bottom > target_.top + 8;
    }

    if (!hasTarget_) {
        if (scrim_[0]) {
            SetWindowPos(scrim_[0], HWND_TOP, ownerRect.left, ownerRect.top, ownerW, ownerH,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
            InvalidateRect(scrim_[0], nullptr, TRUE);
        }
        for (int i = 1; i < 4; ++i)
            if (scrim_[i]) ShowWindow(scrim_[i], SW_HIDE);
    } else {
        RECT top{ ownerRect.left, ownerRect.top, ownerRect.right, target_.top };
        RECT bottom{ ownerRect.left, target_.bottom, ownerRect.right, ownerRect.bottom };
        RECT left{ ownerRect.left, target_.top, target_.left, target_.bottom };
        RECT right{ target_.right, target_.top, ownerRect.right, target_.bottom };
        RECT parts[4] = { top, bottom, left, right };
        for (int i = 0; i < 4; ++i) {
            RECT& r = parts[i];
            if (!scrim_[i]) continue;
            if (r.right <= r.left || r.bottom <= r.top) {
                ShowWindow(scrim_[i], SW_HIDE);
            } else {
                SetWindowPos(scrim_[i], HWND_TOP, r.left, r.top, r.right - r.left,
                             r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                InvalidateRect(scrim_[i], nullptr, TRUE);
            }
        }
    }

    int thickness = std::max(2, (int)std::lround(2 * scale));
    auto placeFrame = [&](int index, int x, int y, int fw, int fh) {
        if (!frame_[index]) return;
        if (fw <= 0 || fh <= 0) {
            ShowWindow(frame_[index], SW_HIDE);
            return;
        }
        SetWindowPos(frame_[index], HWND_TOP, x, y, fw, fh,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(frame_[index], nullptr, TRUE);
    };
    if (hasTarget_) {
        int topY = std::max((int)ownerRect.top, (int)target_.top - thickness);
        int leftX = std::max((int)ownerRect.left, (int)target_.left - thickness);
        placeFrame(0, target_.left, topY, target_.right - target_.left, thickness);
        placeFrame(1, (int)target_.left,
                   std::min((int)ownerRect.bottom - thickness, (int)target_.bottom),
                   (int)target_.right - (int)target_.left, thickness);
        placeFrame(2, leftX, (int)target_.top, thickness,
                   (int)target_.bottom - (int)target_.top);
        placeFrame(3, std::min((int)ownerRect.right - thickness, (int)target_.right),
                   (int)target_.top, thickness, (int)target_.bottom - (int)target_.top);
    } else {
        for (HWND frame : frame_)
            if (frame) ShowWindow(frame, SW_HIDE);
    }

    int cx = ownerRect.left + (ownerW - cw) / 2;
    int cy = ownerRect.top + (ownerH - ch) / 2;
    if (hasTarget_) {
        cx = target_.left + ((target_.right - target_.left) - cw) / 2;
        int below = target_.bottom + (int)std::lround(12 * scale);
        int above = target_.top - (int)std::lround(12 * scale) - ch;
        if (below + ch <= ownerRect.bottom - 8) cy = below;
        else if (above >= ownerRect.top + 8) cy = above;
    }
    cx = std::clamp(cx, (int)ownerRect.left + 8,
                    std::max((int)ownerRect.left + 8, (int)ownerRect.right - cw - 8));
    cy = std::clamp(cy, (int)ownerRect.top + 8,
                    std::max((int)ownerRect.top + 8, (int)ownerRect.bottom - ch - 8));

    SetWindowRgn(hwnd_, CreateRoundRectRgn(0, 0, cw + 1, ch + 1,
                                           (int)std::lround(14 * scale),
                                           (int)std::lround(14 * scale)),
                 TRUE);
    if (animateCard_ && visible_) {
        animateCard_ = false;
        cardTargetX_ = cx;
        cardTargetY_ = cy;
        if (cardTimer_) KillTimer(hwnd_, 2);
        cardLastTick_ = GetTickCount64();
        cardTimer_ = SetTimer(hwnd_, 2, 15, nullptr);
        SetWindowPos(hwnd_, HWND_TOP, cx, cy + (int)std::lround(8 * scale), cw, ch,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        if (cardTimer_) {
            KillTimer(hwnd_, 2);
            cardTimer_ = 0;
        }
        SetWindowPos(hwnd_, HWND_TOP, cx, cy, cw, ch,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TutorialOverlay::AnimateCard() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    ULONGLONG now = GetTickCount64();
    float dt = (float)(now - cardLastTick_) / 1000.0f;
    cardLastTick_ = now;
    float y = anim::Approach((float)rc.top, (float)cardTargetY_, dt, 160.0f);
    int nextY = (int)std::lround(y);
    if (std::abs(nextY - cardTargetY_) <= 1) {
        nextY = cardTargetY_;
        KillTimer(hwnd_, 2);
        cardTimer_ = 0;
    }
    SetWindowPos(hwnd_, nullptr, cardTargetX_, nextY, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void TutorialOverlay::Layout() {
    ApplyStep();
}

float TutorialOverlay::Scale() const {
    return OverlayScale(owner_);
}

void TutorialOverlay::Paint() {
    if (!hwnd_ || tutorial_.steps.empty()) return;
    if (!canvas_.Begin(hwnd_, Palette::Get(theme_))) return;
    auto& p = canvas_.palette();
    float w = canvas_.widthDip(), h = canvas_.heightDip();
    canvas_.FillRound(0, 0, w, h, lithemd::ui::tokens::RadiusModal, p.surface);
    canvas_.StrokeRound(0, 0, w, h, lithemd::ui::tokens::RadiusModal, p.border);

    const auto& step = tutorial_.steps[(size_t)std::clamp(step_, 0, (int)tutorial_.steps.size() - 1)];
    canvas_.DrawText(tutorial_.title, 24, 18, w - 80, 26, 18, p.fg, true);
    canvas_.DrawText(std::to_wstring(step_ + 1) + L" / " +
                         std::to_wstring(tutorial_.steps.size()),
                     24, 46, 160, 18, 10.5f, p.muted);
    closeRect_ = { w - 38.0f, 14.0f, 24.0f, 24.0f };
    canvas_.DrawText(L"×", closeRect_.x, closeRect_.y - 2, closeRect_.w, closeRect_.h, 16,
                     hover_ == 4 ? p.fg : p.muted, false, false,
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    if (!step.title.empty())
        canvas_.DrawText(step.title, 24, 78, w - 48, 24, 15, p.fg, true);
    canvas_.DrawText(step.content, 24, 106, w - 48, 116, 12.5f, p.muted);
    canvas_.FillRect(24, h - 58, w - 48, 1, p.border);

    float by = h - 44.0f, bh = 30.0f;
    nextRect_ = { w - 24 - 88, by, 88, bh };
    canvas_.FillRound(nextRect_.x, nextRect_.y, nextRect_.w, nextRect_.h, 6, p.accent);
    bool last = step_ + 1 >= (int)tutorial_.steps.size();
    canvas_.DrawText(last ? L"完成" : L"下一步", nextRect_.x, nextRect_.y, nextRect_.w,
                     nextRect_.h, 12, HexColor(L"#FFFFFF"), true, false,
                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    if (step_ > 0) {
        prevRect_ = { nextRect_.x - 8 - 76, by, 76, bh };
        canvas_.StrokeRound(prevRect_.x, prevRect_.y, prevRect_.w, prevRect_.h, 6, p.border);
        canvas_.DrawText(L"上一步", prevRect_.x, prevRect_.y, prevRect_.w, prevRect_.h, 12,
                         p.fg, false, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    } else {
        prevRect_ = {};
    }
    skipRect_ = { 24, by, 64, bh };
    canvas_.DrawText(L"跳过", skipRect_.x, skipRect_.y, skipRect_.w, skipRect_.h, 11.5f,
                     hover_ == 3 ? p.fg : p.muted, false, false,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    canvas_.End();
}

void TutorialOverlay::UpdateHover(int x, int y) {
    int next = 0;
    if (closeRect_.Contains((float)x, (float)y)) next = 4;
    else if (nextRect_.Contains((float)x, (float)y)) next = 2;
    else if (prevRect_.Contains((float)x, (float)y)) next = 1;
    else if (skipRect_.Contains((float)x, (float)y)) next = 3;
    if (next != hover_) {
        hover_ = next;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TutorialOverlay::Next() {
    if (step_ + 1 >= (int)tutorial_.steps.size()) {
        Finish(false);
        return;
    }
    ++step_;
    hover_ = 0;
    animateCard_ = true;
    ApplyStep();
    if (progress_) progress_(step_);
}

void TutorialOverlay::Prev() {
    if (step_ <= 0) return;
    --step_;
    hover_ = 0;
    animateCard_ = true;
    ApplyStep();
    if (progress_) progress_(step_);
}

void TutorialOverlay::Finish(bool skipped) {
    if (finished_) return;
    finished_ = true;
    auto callback = closed_;
    closed_ = nullptr;
    Close();
    if (callback) callback();
}

LRESULT CALLBACK TutorialOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    TutorialOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<TutorialOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TutorialOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->Handle(msg, wp, lp);
}

LRESULT TutorialOverlay::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            Paint();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            float sc = Scale();
            UpdateHover((int)std::lround(GET_X_LPARAM(lp) / sc),
                        (int)std::lround(GET_Y_LPARAM(lp) / sc));
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float sc = Scale();
            int x = (int)std::lround(GET_X_LPARAM(lp) / sc);
            int y = (int)std::lround(GET_Y_LPARAM(lp) / sc);
            if (closeRect_.Contains((float)x, (float)y)) Finish(true);
            else if (nextRect_.Contains((float)x, (float)y)) Next();
            else if (prevRect_.Contains((float)x, (float)y)) Prev();
            else if (skipRect_.Contains((float)x, (float)y)) Finish(true);
            return 0;
        }
        case WM_TIMER:
            if (wp == 2) {
                AnimateCard();
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) Finish(true);
            else if (wp == VK_RETURN || wp == VK_RIGHT) Next();
            else if (wp == VK_LEFT) Prev();
            return 0;
        case WM_CLOSE:
            Finish(true);
            return 0;
        case WM_NCDESTROY:
            hwnd_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace lithemd::ui
