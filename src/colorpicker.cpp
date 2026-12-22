#include "colorpicker.h"
#include "render.h"
#include "i18n.h"
#include "ui/ui_anim.h"
#include "ui/ui_tokens.h"
#include <algorithm>
#include <cmath>
#include <windowsx.h>
#include <dwmapi.h>

namespace {

constexpr float kPickerW = 800.0f;
constexpr float kPickerH = 520.0f;
constexpr float kLeftX = 24.0f;
constexpr float kGridY = 96.0f;
constexpr int kGridCols = 6;
constexpr float kCellW = 56.0f;
constexpr float kCellH = 44.0f;
constexpr float kDividerX = 376.0f;
constexpr float kRightX = 392.0f;
constexpr float kRightW = 384.0f;
constexpr float kSvY = 164.0f;
constexpr float kSvH = 164.0f;
constexpr float kAlphaY = 354.0f;
constexpr float kFieldLabelY = 376.0f;
constexpr float kFieldY = 392.0f;
constexpr float kFieldH = 26.0f;

int ToByte(float v) {
    return (int)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f);
}

COLORREF ToRef(const Color& c) {
    return RGB(ToByte(c.r), ToByte(c.g), ToByte(c.b));
}

float Luminance(const Color& c) {
    return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
}

bool ParseHexColor(const std::wstring& text, int& r, int& g, int& b, int& a) {
    std::wstring s = Trim(text);
    if (!s.empty() && s[0] == L'#') s.erase(s.begin());
    if (s.size() != 6 && s.size() != 8) return false;
    auto nib = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    unsigned v = 0;
    for (wchar_t c : s) {
        int n = nib(c);
        if (n < 0) return false;
        v = (v << 4) | (unsigned)n;
    }
    if (s.size() == 8) {
        a = (int)((v >> 24) & 0xFF);
        r = (int)((v >> 16) & 0xFF);
        g = (int)((v >> 8) & 0xFF);
        b = (int)(v & 0xFF);
    } else {
        a = 255;
        r = (int)((v >> 16) & 0xFF);
        g = (int)((v >> 8) & 0xFF);
        b = (int)(v & 0xFF);
    }
    return true;
}

void RgbToHsv(int r, int g, int b, int& hue, float& sat, float& val) {
    float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
    float mx = std::max(rf, std::max(gf, bf));
    float mn = std::min(rf, std::min(gf, bf));
    float delta = mx - mn;
    val = mx;
    sat = mx <= 0.0001f ? 0.0f : delta / mx;
    float h = 0.0f;
    if (delta > 0.0001f) {
        if (mx == rf) h = (gf - bf) / delta;
        else if (mx == gf) h = 2.0f + (bf - rf) / delta;
        else h = 4.0f + (rf - gf) / delta;
        h *= 60.0f;
        if (h < 0) h += 360.0f;
    }
    hue = (int)std::lround(h) % 360;
}

Color HsvToColor(int hue, float sat, float val, int alpha) {
    float h = (float)(hue % 360) / 60.0f;
    float c = val * sat;
    float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    float m = val - c;
    float rf = 0, gf = 0, bf = 0;
    int sector = (int)h;
    switch (sector) {
    case 0: rf = c; gf = x; break;
    case 1: rf = x; gf = c; break;
    case 2: gf = c; bf = x; break;
    case 3: gf = x; bf = c; break;
    case 4: rf = x; bf = c; break;
    default: rf = c; bf = x; break;
    }
    return Color(rf + m, gf + m, bf + m, alpha / 255.0f);
}

} // namespace

ColorPickerWindow::ColorPickerWindow(HWND owner, Settings* settings, int presetIndex, Color initial,
                                     ChangedFn onChanged, AppliedFn onApplied)
    : owner_(owner), settings_(settings), presetIndex_(presetIndex),
      onChanged_(std::move(onChanged)), onApplied_(std::move(onApplied)) {
    if (settings_ && settings_->inkPresets.empty())
        settings_->inkPresets = DefaultInkPresets();
    if (settings_) settings_->NormalizeInkPresets();
    r_ = ToByte(initial.r);
    g_ = ToByte(initial.g);
    b_ = ToByte(initial.b);
    a_ = ToByte(initial.a);
    UpdateHsvFromRgb();
    if (presetIndex_ < 0 || !settings_ || presetIndex_ >= (int)settings_->inkPresets.size())
        presetIndex_ = 0;
}

ColorPickerWindow::~ColorPickerWindow() {
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
}

Color ColorPickerWindow::Current() const {
    return Color(r_ / 255.0f, g_ / 255.0f, b_ / 255.0f, a_ / 255.0f);
}

void ColorPickerWindow::UpdateHsvFromRgb() {
    RgbToHsv(r_, g_, b_, hue_, sat_, val_);
}

void ColorPickerWindow::SetFromHsv() {
    Color color = HsvToColor(hue_, sat_, val_, a_);
    r_ = ToByte(color.r);
    g_ = ToByte(color.g);
    b_ = ToByte(color.b);
    SyncEdits();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ColorPickerWindow::Create() {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXSMICON),
                                       GetSystemMetrics(SM_CYSMICON), 0);
        if (!wc.hIconSm) wc.hIconSm = wc.hIcon;
        wc.lpszClassName = L"LitheMdColorPicker";
        RegisterClassExW(&wc);
        registered = true;
    }
    UINT dpi = GetDpiForWindow(owner_);
    if (!dpi) dpi = 96;
    float sc = dpi / 96.0f;
    RECT rc{ 0, 0, (LONG)std::lround(kPickerW * sc), (LONG)std::lround(kPickerH * sc) };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
    int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
    RECT orc{};
    GetWindowRect(owner_, &orc);
    int ox = orc.left + ((orc.right - orc.left) - ww) / 2;
    int oy = orc.top + ((orc.bottom - orc.top) - wh) / 2;
    RECT work{};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        ox = std::max((int)work.left + 8, std::min(ox, (int)work.right - ww - 8));
        oy = std::max((int)work.top + 8, std::min(oy, (int)work.bottom - wh - 8));
    }
    EnableWindow(owner_, FALSE);
    hwnd_ = CreateWindowExW(0, L"LitheMdColorPicker", TranslateUi(L"调色盘").c_str(), style, ox, oy, ww, wh,
                            owner_, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        EnableWindow(owner_, TRUE);
        return false;
    }
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);
    {
        bool dark = settings_ && settings_->dark;
        BOOL value = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20, &value, sizeof(value));
        DwmSetWindowAttribute(hwnd_, 19, &value, sizeof(value));
        ApplyDarkWindowTheme(hwnd_, dark);
    }
    return true;
}

LRESULT CALLBACK ColorPickerWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ColorPickerWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<ColorPickerWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    } else {
        self = reinterpret_cast<ColorPickerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void ColorPickerWindow::SyncEdits() {
    if (!hwnd_) return;
    updating_ = true;
    auto set = [&](int i, const std::wstring& text) {
        if (edits_[i]) SetWindowTextW(edits_[i], text.c_str());
    };
    set(0, std::to_wstring(r_));
    set(1, std::to_wstring(g_));
    set(2, std::to_wstring(b_));
    set(3, std::to_wstring(a_));
    set(4, ColorToHex(Current(), a_ < 255));
    updating_ = false;
}

void ColorPickerWindow::LayoutEdits() {
    if (!hwnd_) return;
    UINT dpi = GetDpiForWindow(hwnd_);
    if (!dpi) dpi = 96;
    float sc = dpi / 96.0f;
    for (int i = 0; i < 4; i++) {
        int x = (int)std::lround((kRightX + i * 60.0f) * sc);
        if (edits_[i]) SetWindowPos(edits_[i], nullptr, x, (int)std::lround(kFieldY * sc),
            (int)std::lround(52.0f * sc), (int)std::lround(kFieldH * sc), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (edits_[4])
        SetWindowPos(edits_[4], nullptr, (int)std::lround((kRightX + 244.0f) * sc),
                     (int)std::lround(kFieldY * sc), (int)std::lround(140.0f * sc),
                     (int)std::lround(kFieldH * sc), SWP_NOZORDER | SWP_NOACTIVATE);
}

void ColorPickerWindow::SetChannel(int channel, int value) {
    value = std::clamp(value, 0, 255);
    if (channel == 0) r_ = value;
    else if (channel == 1) g_ = value;
    else if (channel == 2) b_ = value;
    else a_ = value;
    if (channel < 3) UpdateHsvFromRgb();
    SyncEdits();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::ParseHexEdit() {
    if (updating_ || !edits_[4]) return;
    wchar_t buf[64]{};
    GetWindowTextW(edits_[4], buf, 64);
    int r = r_, g = g_, b = b_, a = a_;
    if (!ParseHexColor(buf, r, g, b, a)) return;
    r_ = r; g_ = g; b_ = b; a_ = a;
    UpdateHsvFromRgb();
    SyncEdits();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ColorPickerWindow::ToolbarContains(int index) const {
    if (!settings_) return false;
    for (int value : settings_->inkToolbarPresets)
        if (value == index) return true;
    return false;
}

int ColorPickerWindow::ToolbarCount() const {
    if (!settings_) return 0;
    return (int)settings_->inkToolbarPresets.size();
}

bool ColorPickerWindow::CanAddPreset() const {
    if (!settings_) return true;
    return settings_->inkPresets.size() < (size_t)Settings::MaxInkPresets;
}

bool ColorPickerWindow::HoverIsOn(int key) const {
    if (key < 100) return hoverPreset_ == key;
    return hoverButton_ == key - 100;
}

float ColorPickerWindow::HoverLevel(int key) const {
    if (lithemd::ui::anim::ReducedMotion()) return HoverIsOn(key) ? 1.0f : 0.0f;
    auto it = hoverFades_.find(key);
    return it == hoverFades_.end() ? 0.0f : it->second;
}

void ColorPickerWindow::SyncHoverAnim() {
    if (lithemd::ui::anim::ReducedMotion()) {
        hoverFades_.clear();
        if (hoverTimer_ && hwnd_) {
            KillTimer(hwnd_, 1);
            hoverTimer_ = 0;
        }
        return;
    }
    if (hoverPreset_ >= 0) hoverFades_.try_emplace(hoverPreset_, 0.0f);
    if (hoverButton_ != HoverNone) hoverFades_.try_emplace(ButtonKey(hoverButton_), 0.0f);
    if (!hoverFades_.empty() && !hoverTimer_ && hwnd_) {
        hoverLast_ = GetTickCount64();
        hoverTimer_ = SetTimer(hwnd_, 1, 15, nullptr);
    }
}

void ColorPickerWindow::AdvanceHoverAnim() {
    if (!hoverTimer_ || !hwnd_) return;
    ULONGLONG now = GetTickCount64();
    float dt = std::min(0.05f, (now - hoverLast_) / 1000.0f);
    hoverLast_ = now;
    bool busy = false;
    for (auto it = hoverFades_.begin(); it != hoverFades_.end();) {
        float target = HoverIsOn(it->first) ? 1.0f : 0.0f;
        it->second = lithemd::ui::anim::Approach(
            it->second, target, dt, lithemd::ui::tokens::MotionHoverMs);
        if (std::abs(it->second - target) < 0.01f) {
            it->second = target;
            if (target <= 0.0f) {
                it = hoverFades_.erase(it);
                continue;
            }
        } else {
            busy = true;
        }
        ++it;
    }
    if (!busy) {
        KillTimer(hwnd_, 1);
        hoverTimer_ = 0;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::SelectPreset(int index) {
    if (!settings_ || index < 0 || index >= (int)settings_->inkPresets.size()) return;
    presetIndex_ = index;
    Color color = settings_->inkPresets[(size_t)index];
    r_ = ToByte(color.r); g_ = ToByte(color.g); b_ = ToByte(color.b); a_ = ToByte(color.a);
    UpdateHsvFromRgb();
    SyncEdits();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::NewPreset() {
    if (!settings_ || !CanAddPreset()) return;
    // Add immediately so the new palette entry is visible even if the user
    // then edits it or closes the window. Applying updates this entry.
    settings_->inkPresets.push_back(Current());
    settings_->NormalizeInkPresets();
    presetIndex_ = (int)settings_->inkPresets.size() - 1;
    settings_->Save();
    if (onChanged_) onChanged_();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::DeletePreset() {
    if (!settings_ || settings_->inkPresets.size() <= 1) return;
    int index = presetIndex_;
    if (index < 0 || index >= (int)settings_->inkPresets.size()) return;
    settings_->inkPresets.erase(settings_->inkPresets.begin() + index);
    for (int& slot : settings_->inkToolbarPresets) {
        if (slot == index) slot = -1;
        else if (slot > index) slot--;
    }
    for (int& slot : settings_->fullscreenInkPresets) {
        if (slot == index) slot = -1;
        else if (slot > index) slot--;
    }
    settings_->NormalizeInkPresets();
    if (presetIndex_ >= (int)settings_->inkPresets.size())
        presetIndex_ = (int)settings_->inkPresets.size() - 1;
    if (presetIndex_ >= 0) {
        Color color = settings_->inkPresets[(size_t)presetIndex_];
        r_ = ToByte(color.r); g_ = ToByte(color.g); b_ = ToByte(color.b); a_ = ToByte(color.a);
        UpdateHsvFromRgb();
        SyncEdits();
    }
    settings_->Save();
    if (onChanged_) onChanged_();
    if (onApplied_) onApplied_(presetIndex_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::ResetPresets() {
    if (!settings_) return;
    settings_->inkPresets = DefaultInkPresets();
    settings_->inkToolbarPresets = DefaultInkToolbarSlots();
    settings_->fullscreenInkPresets = DefaultFullscreenInkSlots();
    settings_->NormalizeInkPresets();
    settings_->Save();
    presetIndex_ = settings_->inkPresets.size() > 2 ? 2 : 0;
    Color color = settings_->inkPresets[(size_t)presetIndex_];
    r_ = ToByte(color.r); g_ = ToByte(color.g); b_ = ToByte(color.b); a_ = ToByte(color.a);
    UpdateHsvFromRgb();
    SyncEdits();
    if (onChanged_) onChanged_();
    if (onApplied_) onApplied_(presetIndex_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::ReplacePreset(int index) {
    if (!settings_ || index < 0 || index >= (int)settings_->inkPresets.size()) return;
    settings_->inkPresets[(size_t)index] = Current();
    presetIndex_ = index;
    settings_->Save();
    if (onChanged_) onChanged_();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::ToggleToolbarPreset(int index) {
    if (!settings_ || index < 0 || index >= (int)settings_->inkPresets.size()) return;
    settings_->NormalizeInkPresets();
    auto& slots = settings_->inkToolbarPresets;
    auto it = std::find(slots.begin(), slots.end(), index);
    if (it != slots.end()) {
        // Unpin. The toolbar may temporarily hold fewer than five colors;
        // pin another color to fill the freed slot.
        slots.erase(it);
        settings_->NormalizeInkPresets();
        settings_->Save();
        if (onChanged_) onChanged_();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (slots.size() >= 5) slots.back() = index;
    else slots.push_back(index);
    settings_->NormalizeInkPresets();
    settings_->Save();
    if (onChanged_) onChanged_();
    if (onApplied_) onApplied_(index);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ColorPickerWindow::Apply() {
    Color color = Current();
    if (settings_) {
        if (presetIndex_ < 0 || presetIndex_ >= (int)settings_->inkPresets.size())
            presetIndex_ = 0;
        if (settings_->inkPresets.empty()) settings_->inkPresets = DefaultInkPresets();
        settings_->inkPresets[(size_t)presetIndex_] = color;
        settings_->NormalizeInkPresets();
        settings_->Save();
    }
    if (onChanged_) onChanged_();
    if (onApplied_) onApplied_(presetIndex_);
    Close();
}

void ColorPickerWindow::Close() {
    DestroyWindow(hwnd_);
}

void ColorPickerWindow::Paint() {
    if (!hwnd_) return;
    if (!canvas_) canvas_ = std::make_unique<Canvas>();
    Canvas& c = *canvas_;
    if (!c.Begin(hwnd_, Palette::Get(settings_ ? settings_->theme : L"blue"))) return;
    c.SetTranslateUi(true);
    auto& p = c.palette();
    const float w = c.widthDip(), h = c.heightDip();
    c.FillRect(0, 0, w, h, p.bg);

    c.DrawText(L"调色盘", kLeftX, 14, 220, 28, 17, p.fg, true, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);

    const auto& presets = settings_ ? settings_->inkPresets : DefaultInkPresets();
    int count = std::min(Settings::MaxInkPresets, (int)presets.size());

    // ---- left: Edge-style circular preset swatches ----
    c.DrawText(L"预设颜色", kLeftX, 62, 140, 18, 11.5f, p.fg, true, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    if (hoverPreset_ >= 0 && hoverPreset_ < count) {
        c.DrawText(ColorToHex(presets[(size_t)hoverPreset_]), 220, 62, 140, 18, 10.5f, p.muted,
                   false, true, DWRITE_TEXT_ALIGNMENT_TRAILING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    } else {
        c.DrawText(std::to_wstring(count) + L" 色 · 按色系排列", 180, 62, 180, 18, 10.5f,
                   p.muted, false, false, DWRITE_TEXT_ALIGNMENT_TRAILING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
    for (int i = 0; i < Settings::MaxInkPresets; i++) {
        int col = i % kGridCols, row = i / kGridCols;
        DRect cell{ kLeftX + col * kCellW, kGridY + row * kCellH, kCellW, kCellH };
        presetRects_[i] = cell;
        if (i >= count) continue;
        float cx = cell.x + cell.w * 0.5f;
        float cy = cell.y + cell.h * 0.5f;
        bool selected = presetIndex_ == i;
        float hv = HoverLevel(i);
        if (selected) {
            c.FillCircle(cx, cy, 19.0f, p.accentSoft);
            c.DrawEllipse(cx, cy, 17.5f, 17.5f, p.accent, 2.0f);
        } else if (hv > 0.01f) {
            Color halo = p.hover;
            halo.a *= hv;
            c.FillCircle(cx, cy, 19.0f, halo);
        }
        Color color = presets[(size_t)i];
        // Blend over the window background so alpha presets stay legible.
        Color shown = color;
        shown.a = 1.0f;
        if (color.a < 0.999f)
            shown = MixColor(p.bg, Color(color.r, color.g, color.b, 1.0f), color.a);
        c.FillCircle(cx, cy, 14.0f, shown);
        float lum = Luminance(shown);
        if (lum > 0.86f) {
            c.DrawEllipse(cx, cy, 14.0f, 14.0f, p.border, 1.0f);
        } else if (p.dark && lum < 0.22f) {
            c.DrawEllipse(cx, cy, 14.0f, 14.0f, Color(1.0f, 1.0f, 1.0f, 0.22f), 1.0f);
        }
        if (ToolbarContains(i)) {
            float bx = cx + 12.5f, by = cy - 12.5f;
            c.FillCircle(bx, by, 4.5f, p.bg);
            c.FillCircle(bx, by, 3.0f, p.accent);
        }
    }

    auto drawSecondary = [&](const DRect& r, const std::wstring& label, int button,
                             bool enabled, bool danger) {
        float hv = enabled ? HoverLevel(ButtonKey(button)) : 0.0f;
        Color fill = p.surface;
        if (hv > 0.01f)
            fill = MixColor(fill, danger ? p.dangerSoft : p.hover, hv);
        Color stroke = p.border;
        Color fg = enabled ? p.fg : p.muted;
        if (!enabled) fg.a = 0.46f;
        if (enabled && danger && hv > 0.01f)
            fg = MixColor(p.fg, p.danger, hv);
        c.FillRound(r.x, r.y, r.w, r.h, lithemd::ui::tokens::RadiusButton, fill);
        c.StrokeRound(r.x, r.y, r.w, r.h, lithemd::ui::tokens::RadiusButton, stroke);
        c.DrawText(label, r.x, r.y, r.w, r.h, 11.5f, fg, false, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    };

    newRect_ = { kLeftX, 372, 120, 32 };
    resetRect_ = { kLeftX + 128, 372, 110, 32 };
    deleteRect_ = { kLeftX + 246, 372, 90, 32 };
    bool canNew = CanAddPreset();
    drawSecondary(newRect_, L"添加当前", HoverAdd, canNew, false);
    drawSecondary(resetRect_, L"恢复默认", HoverReset, true, false);
    bool canDelete = settings_ && settings_->inkPresets.size() > 1 &&
                     presetIndex_ >= 0 && presetIndex_ < (int)settings_->inkPresets.size();
    drawSecondary(deleteRect_, L"删除", HoverDelete, canDelete, true);
    c.DrawText(L"预设 " + std::to_wstring(count) + L"/" +
                   std::to_wstring(Settings::MaxInkPresets) + L"　·　主栏 " +
                   std::to_wstring(ToolbarCount()) + L"/5",
               kLeftX, 414, 336, 16, 10.5f, p.muted, false, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    c.FillRect(kDividerX, 62, 1, h - 126, p.border);

    // ---- right: selected color and custom editor ----
    c.DrawText(L"自定义颜色", kRightX, 62, 180, 18, 11.5f, p.fg, true, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    previewRect_ = { kRightX, 86, kRightW, 64 };
    c.FillRound(previewRect_.x, previewRect_.y, previewRect_.w, previewRect_.h,
                lithemd::ui::tokens::RadiusCard, p.surface);
    c.StrokeRound(previewRect_.x, previewRect_.y, previewRect_.w, previewRect_.h,
                  lithemd::ui::tokens::RadiusCard, p.border);
    DRect swatch{ previewRect_.x + 12, previewRect_.y + 10, 44, 44 };
    for (int yy = 0; yy < 44; yy += 6) {
        for (int xx = 0; xx < 44; xx += 6) {
            if ((xx == 0 || xx >= 36) && (yy == 0 || yy >= 36)) continue;
            Color q = (((xx / 6) + (yy / 6)) & 1) ? Color(0.82f, 0.82f, 0.82f)
                                                   : Color(0.95f, 0.95f, 0.95f);
            float cw = (float)std::min(6, 44 - xx), ch = (float)std::min(6, 44 - yy);
            c.FillRect(swatch.x + xx, swatch.y + yy, cw, ch, q);
        }
    }
    c.FillRound(swatch.x, swatch.y, swatch.w, swatch.h, 8, Current());
    c.StrokeRound(swatch.x, swatch.y, swatch.w, swatch.h, 8, p.border);
    c.DrawText(ColorToHex(Current(), a_ < 255), swatch.x + 58, previewRect_.y + 10, 180, 24, 15,
               p.fg, true, true, DWRITE_TEXT_ALIGNMENT_LEADING,
               DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    std::wstring summary = L"R " + std::to_wstring(r_) + L"　G " + std::to_wstring(g_) +
                           L"　B " + std::to_wstring(b_) + L"　A " +
                           std::to_wstring((int)std::lround(a_ * 100.0f / 255.0f)) + L"%";
    c.DrawText(summary, swatch.x + 58, previewRect_.y + 36, 230, 18, 10.5f, p.muted,
               false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
               DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    pinToggleRect_ = { previewRect_.x + previewRect_.w - 104, previewRect_.y + 18, 92, 28 };
    {
        bool pinned = ToolbarContains(presetIndex_);
        float hv = HoverLevel(ButtonKey(HoverPin));
        Color fill = pinned ? p.accentSoft : p.bg;
        if (!pinned && hv > 0.01f) fill = MixColor(fill, p.hover, hv);
        if (pinned && hv > 0.01f) fill = MixColor(fill, p.accentSoft, hv);
        Color stroke = pinned ? p.accent : p.border;
        Color fg = pinned ? p.accent : p.fg;
        c.FillRound(pinToggleRect_.x, pinToggleRect_.y, pinToggleRect_.w, pinToggleRect_.h, 14, fill);
        c.StrokeRound(pinToggleRect_.x, pinToggleRect_.y, pinToggleRect_.w, pinToggleRect_.h, 14, stroke);
        const bool toolbarFull = settings_ && settings_->inkToolbarPresets.size() >= 5;
        const wchar_t* pinLabel = pinned ? L"已固定" : (toolbarFull ? L"替换末位" : L"固定主栏");
        c.DrawText(pinLabel, pinToggleRect_.x, pinToggleRect_.y,
                   pinToggleRect_.w, pinToggleRect_.h, 10.5f, fg, pinned, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }

    // Saturation/value field.
    svRect_ = { kRightX, kSvY, 350, kSvH };
    for (float yy = 0; yy < svRect_.h; yy += 4.0f) {
        float v = 1.0f - (yy + 2.0f) / svRect_.h;
        float ch = std::min(4.0f, svRect_.h - yy);
        for (float xx = 0; xx < svRect_.w; xx += 4.0f) {
            float s = (xx + 2.0f) / svRect_.w;
            float cw = std::min(4.0f, svRect_.w - xx);
            c.FillRect(svRect_.x + xx, svRect_.y + yy, cw, ch, HsvToColor(hue_, s, v, 255));
        }
    }
    c.StrokeRound(svRect_.x, svRect_.y, svRect_.w, svRect_.h, 6, p.border);
    float sx = svRect_.x + sat_ * svRect_.w;
    float sy = svRect_.y + (1.0f - val_) * svRect_.h;
    c.FillCircle(sx, sy, 8.0f, Color(1, 1, 1, 1));
    c.DrawEllipse(sx, sy, 8.0f, 8.0f, p.border, 1.0f);
    c.FillCircle(sx, sy, 5.5f, Current());

    // Hue strip.
    hueRect_ = { kRightX + kRightW - 18, kSvY, 18, kSvH };
    for (int i = 0; i < 60; i++) {
        float y0 = hueRect_.y + hueRect_.h * i / 60.0f;
        float y1 = hueRect_.y + hueRect_.h * (i + 1) / 60.0f;
        c.FillRect(hueRect_.x, y0, hueRect_.w, y1 - y0 + 0.5f, HsvToColor(i * 6, 1, 1, 255));
    }
    c.StrokeRound(hueRect_.x, hueRect_.y, hueRect_.w, hueRect_.h, 4, p.border);
    float hy = hueRect_.y + (hue_ / 360.0f) * hueRect_.h;
    c.FillRound(hueRect_.x - 4, hy - 4, hueRect_.w + 8, 8, 4, Color(1, 1, 1, 1));
    c.StrokeRound(hueRect_.x - 4, hy - 4, hueRect_.w + 8, 8, 4, p.border);

    // Alpha slider with checkerboard.
    int alphaPct = (int)std::lround(a_ * 100.0f / 255.0f);
    c.DrawText(L"不透明度 " + std::to_wstring(alphaPct) + L"%", kRightX, 336, 180, 16, 10.5f,
               p.muted, false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
               DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    alphaRect_ = { kRightX, kAlphaY, kRightW, 14 };
    for (int yy = 0; yy < 14; yy += 7) {
        for (int xx = 0; xx < (int)alphaRect_.w; xx += 6) {
            Color q = (((xx / 6) + yy / 7) & 1) ? Color(0.82f, 0.82f, 0.82f)
                                                 : Color(0.95f, 0.95f, 0.95f);
            c.FillRect(alphaRect_.x + xx, alphaRect_.y + yy, std::min(6, (int)alphaRect_.w - xx),
                       (float)std::min(7, 14 - yy), q);
        }
    }
    for (int i = 0; i < 64; i++) {
        float t = i / 63.0f;
        c.FillRect(alphaRect_.x + alphaRect_.w * i / 64.0f, alphaRect_.y,
                   alphaRect_.w / 64.0f + 0.5f, alphaRect_.h,
                   Color(r_ / 255.0f, g_ / 255.0f, b_ / 255.0f, t));
    }
    c.StrokeRound(alphaRect_.x, alphaRect_.y, alphaRect_.w, alphaRect_.h, 4, p.border);
    float ax = alphaRect_.x + (a_ / 255.0f) * alphaRect_.w;
    c.FillCircle(ax, alphaRect_.y + 7, 7, Color(1, 1, 1, 1));
    c.DrawEllipse(ax, alphaRect_.y + 7, 7, 7, p.border, 1.0f);
    c.FillCircle(ax, alphaRect_.y + 7, 4.0f, Current());

    const wchar_t* labels[4] = { L"R", L"G", L"B", L"A" };
    for (int i = 0; i < 4; i++)
        c.DrawText(labels[i], kRightX + i * 60.0f, kFieldLabelY, 52, 14, 10.5f, p.muted, true, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    c.DrawText(L"十六进制", kRightX + 244.0f, kFieldLabelY, 140, 14, 10.5f, p.muted, true, false,
               DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    c.DrawText(L"右键预设色块：用当前颜色替换", kRightX, 436, kRightW, 16, 10.5f, p.muted,
               false, false, DWRITE_TEXT_ALIGNMENT_LEADING,
               DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    // ---- bottom actions ----
    applyRect_ = { w - 24 - 118, h - 54, 118, 36 };
    cancelRect_ = { applyRect_.x - 8 - 92, h - 54, 92, 36 };
    auto hoverOverlay = [&](const DRect& r, const Color& base, int button) {
        c.FillRound(r.x, r.y, r.w, r.h, lithemd::ui::tokens::RadiusButton, base);
        float hv = HoverLevel(ButtonKey(button));
        if (hv > 0.01f)
            c.FillRound(r.x, r.y, r.w, r.h, lithemd::ui::tokens::RadiusButton,
                        Color(1.0f, 1.0f, 1.0f, 0.14f * hv));
    };
    hoverOverlay(applyRect_, p.accent, HoverApply);
    c.DrawText(L"确定", applyRect_.x, applyRect_.y, applyRect_.w, applyRect_.h, 12.5f,
               Color(1, 1, 1, 1), true, false, DWRITE_TEXT_ALIGNMENT_CENTER,
               DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    drawSecondary(cancelRect_, L"取消", HoverCancel, true, false);

    c.End();
    LayoutEdits();
}

LRESULT ColorPickerWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_CREATE: {
        for (int i = 0; i < 5; i++) {
            DWORD style = WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL;
            if (i < 4) style |= ES_NUMBER;
            edits_[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", style, 0, 0, 60, 24,
                                        hwnd_, (HMENU)(INT_PTR)(2001 + i), GetModuleHandleW(nullptr), nullptr);
            if (edits_[i]) {
                SendMessageW(edits_[i], WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
                ApplyDarkWindowTheme(edits_[i], settings_ && settings_->dark);
            }
        }
        SyncEdits();
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        auto& p = Palette::Get(settings_ ? settings_->theme : L"blue");
        SetTextColor(dc, ToRef(p.fg));
        SetBkColor(dc, ToRef(p.surface));
        if (!editBrush_) editBrush_ = CreateSolidBrush(ToRef(p.surface));
        return (LRESULT)editBrush_;
    }
    case WM_SIZE:
        LayoutEdits();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd_, &ps);
        Paint();
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {
            AdvanceHoverAnim();
            return 0;
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (HIWORD(wp) == EN_CHANGE && !updating_) {
            if (id >= 2001 && id <= 2004) {
                wchar_t buf[32]{};
                GetWindowTextW(edits_[id - 2001], buf, 32);
                wchar_t* end = nullptr;
                long v = wcstol(buf, &end, 10);
                if (end && end != buf && v >= 0 && v <= 255)
                    SetChannel(id - 2001, (int)v);
            } else if (id == 2005) {
                ParseHexEdit();
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        SetFocus(hwnd_);
        float sc = GetDpiForWindow(hwnd_) / 96.0f;
        float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
        int count = settings_ ? (int)settings_->inkPresets.size() : 0;
        for (int i = 0; i < std::min(Settings::MaxInkPresets, count); i++) {
            if (presetRects_[i].Contains(x, y)) {
                SelectPreset(i);
                return 0;
            }
        }
        if (newRect_.Contains(x, y)) { if (CanAddPreset()) NewPreset(); return 0; }
        if (deleteRect_.Contains(x, y)) { DeletePreset(); return 0; }
        if (resetRect_.Contains(x, y)) { ResetPresets(); return 0; }
        if (pinToggleRect_.Contains(x, y)) { ToggleToolbarPreset(presetIndex_); return 0; }
        if (svRect_.Contains(x, y)) {
            drag_ = 0;
            sat_ = std::clamp((x - svRect_.x) / svRect_.w, 0.0f, 1.0f);
            val_ = std::clamp(1.0f - (y - svRect_.y) / svRect_.h, 0.0f, 1.0f);
            SetCapture(hwnd_);
            SetFromHsv();
            return 0;
        }
        if (hueRect_.Contains(x, y)) {
            drag_ = 1;
            hue_ = (int)(std::clamp((y - hueRect_.y) / hueRect_.h, 0.0f, 0.999f) * 360.0f);
            SetCapture(hwnd_);
            SetFromHsv();
            return 0;
        }
        if (x >= alphaRect_.x - 4 && x <= alphaRect_.x + alphaRect_.w + 4 &&
            y >= alphaRect_.y - 5 && y <= alphaRect_.y + alphaRect_.h + 5) {
            drag_ = 2;
            SetCapture(hwnd_);
            SetChannel(3, (int)std::lround(std::clamp((x - alphaRect_.x) / alphaRect_.w, 0.0f, 1.0f) * 255.0f));
            return 0;
        }
        if (applyRect_.Contains(x, y)) { Apply(); return 0; }
        if (cancelRect_.Contains(x, y)) { Close(); return 0; }
        break;
    }
    case WM_RBUTTONUP: {
        float sc = GetDpiForWindow(hwnd_) / 96.0f;
        float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
        int count = settings_ ? (int)settings_->inkPresets.size() : 0;
        for (int i = 0; i < std::min(Settings::MaxInkPresets, count); i++) {
            if (presetRects_[i].Contains(x, y)) { ReplacePreset(i); return 0; }
        }
        break;
    }
    case WM_MOUSEMOVE: {
        float sc = GetDpiForWindow(hwnd_) / 96.0f;
        float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
        if (drag_ >= 0) {
            if (drag_ == 0) {
                sat_ = std::clamp((x - svRect_.x) / svRect_.w, 0.0f, 1.0f);
                val_ = std::clamp(1.0f - (y - svRect_.y) / svRect_.h, 0.0f, 1.0f);
                SetFromHsv();
            } else if (drag_ == 1) {
                hue_ = (int)(std::clamp((y - hueRect_.y) / hueRect_.h, 0.0f, 0.999f) * 360.0f);
                SetFromHsv();
            } else {
                SetChannel(3, (int)std::lround(std::clamp((x - alphaRect_.x) / alphaRect_.w, 0.0f, 1.0f) * 255.0f));
            }
            return 0;
        }
        int count = settings_ ? (int)settings_->inkPresets.size() : 0;
        int hoverPreset = -1;
        for (int i = 0; i < std::min(Settings::MaxInkPresets, count); i++) {
            if (presetRects_[i].Contains(x, y)) { hoverPreset = i; break; }
        }
        int hoverButton = HoverNone;
        if (hoverPreset < 0) {
            if (newRect_.Contains(x, y) && CanAddPreset()) hoverButton = HoverAdd;
            else if (resetRect_.Contains(x, y)) hoverButton = HoverReset;
            else if (deleteRect_.Contains(x, y) && settings_ && settings_->inkPresets.size() > 1)
                hoverButton = HoverDelete;
            else if (pinToggleRect_.Contains(x, y)) hoverButton = HoverPin;
            else if (applyRect_.Contains(x, y)) hoverButton = HoverApply;
            else if (cancelRect_.Contains(x, y)) hoverButton = HoverCancel;
        }
        if (hoverPreset != hoverPreset_ || hoverButton != hoverButton_) {
            hoverPreset_ = hoverPreset;
            hoverButton_ = hoverButton;
            SyncHoverAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        bool hand = hoverPreset >= 0 || hoverButton != HoverNone;
        SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (hoverPreset_ >= 0 || hoverButton_ != HoverNone) {
            hoverPreset_ = -1;
            hoverButton_ = HoverNone;
            SyncHoverAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag_ >= 0) {
            drag_ = -1;
            if (GetCapture() == hwnd_) ReleaseCapture();
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { Close(); return 0; }
        if (wp == VK_RETURN) { Apply(); return 0; }
        break;
    case WM_CLOSE:
        Close();
        return 0;
    case WM_NCDESTROY:
        if (hoverTimer_) {
            KillTimer(hwnd_, 1);
            hoverTimer_ = 0;
        }
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        if (owner_) {
            EnableWindow(owner_, TRUE);
            SetForegroundWindow(owner_);
            RedrawWindow(owner_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        delete this;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
