#include "ui/editor_pane.h"

#include "common.h"
#include "render.h"
#include "ui/markdown_preview.h"
#include "view.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <cwchar>
#include <uxtheme.h>
#include <windowsx.h>

namespace lithemd::ui {
namespace {

constexpr int kEditId = 201;
constexpr int kPreviewId = 301;
constexpr UINT_PTR kPreviewTimer = 1;

COLORREF ToColorRef(const Color& c) {
    return RGB(static_cast<int>(std::lround(std::clamp(c.r, 0.0f, 1.0f) * 255.0f)),
               static_cast<int>(std::lround(std::clamp(c.g, 0.0f, 1.0f) * 255.0f)),
               static_cast<int>(std::lround(std::clamp(c.b, 0.0f, 1.0f) * 255.0f)));
}

}  // namespace

EditorPane::EditorPane(Settings* settings, std::wstring path, std::wstring baseDir,
                       bool markdown)
    : settings_(settings), path_(std::move(path)), baseDir_(std::move(baseDir)),
      markdown_(markdown) {
    if (settings_) {
        theme_ = settings_->theme;
        fontScale_ = settings_->fontScale;
    }
}

EditorPane::~EditorPane() {
    Destroy();
}

void EditorPane::Register(HINSTANCE inst) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"LitheMdEditorPane";
    RegisterClassExW(&wc);

    WNDCLASSEXW divider{};
    divider.cbSize = sizeof(divider);
    divider.lpfnWndProc = DividerProc;
    divider.hInstance = inst;
    divider.hCursor = LoadCursorW(nullptr, IDC_SIZEWE);
    divider.hbrBackground = nullptr;
    divider.lpszClassName = L"LitheMdEditorDivider";
    RegisterClassExW(&divider);
    registered = true;
}

bool EditorPane::Create(HWND parent) {
    if (hwnd_) return true;
    hwnd_ = CreateWindowExW(0, L"LitheMdEditorPane", nullptr,
                            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) return false;
    CreateEdit();
    if (markdown_) CreatePreview();
    if (markdown_) CreateDivider();
    UpdateEditTheme();
    Layout();
    return edit_ != nullptr;
}

void EditorPane::Destroy() {
    if (previewTimer_) {
        if (hwnd_) KillTimer(hwnd_, kPreviewTimer);
        previewTimer_ = 0;
    }
    if (preview_) preview_.reset();
    if (divider_ && IsWindow(divider_)) DestroyWindow(divider_);
    divider_ = nullptr;
    if (edit_ && IsWindow(edit_)) {
        RemoveWindowSubclass(edit_, EditProc, 1);
        DestroyWindow(edit_);
    }
    edit_ = nullptr;
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
}

void EditorPane::CreateEdit() {
    edit_ = CreateWindowExW(0, L"EDIT", nullptr,
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE |
                                ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                            0, 0, 100, 100, hwnd_, (HMENU)(INT_PTR)kEditId,
                            GetModuleHandleW(nullptr), nullptr);
    if (!edit_) return;
    SendMessageW(edit_, EM_SETLIMITTEXT, (WPARAM)(core::EditSession::MaxFileBytes + 1), 0);
    SetWindowSubclass(edit_, EditProc, 1, reinterpret_cast<DWORD_PTR>(this));
    RecreateFont();
}

void EditorPane::CreatePreview() {
    preview_ = std::make_unique<DocView>();
    if (!preview_->Create(hwnd_, kPreviewId)) {
        preview_.reset();
        return;
    }
    preview_->SetPreviewMode(true);
    preview_->SetEmbedded(true);
    preview_->SetSettings(settings_);
    preview_->ApplyTheme(theme_);
    preview_->SetBackground(L"", 0, 0, 0);
    preview_->SetEvents({});
    preview_->SetFontScale(fontScale_);
}

void EditorPane::CreateDivider() {
    divider_ = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, L"LitheMdEditorDivider",
                               L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, hwnd_, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
}

void EditorPane::Start(core::EditSession session) {
    session_ = std::move(session);
    if (!edit_) return;
    suppressChange_ = true;
    std::wstring editorText = core::ApplyEol(session_.text(), core::Eol::Crlf);
    SetWindowTextW(edit_, editorText.c_str());
    SendMessageW(edit_, EM_SETMODIFY, FALSE, 0);
    suppressChange_ = false;
    lastLine_ = lastColumn_ = -1;
    NotifyCaret();
    RefreshPreview();
}

void EditorPane::MarkSaved(uint64_t writeTime, uint64_t fileBytes) {
    session_.MarkSaved(writeTime, fileBytes);
    if (edit_) SendMessageW(edit_, EM_SETMODIFY, FALSE, 0);
    NotifyDirty();
}

std::wstring EditorPane::Text() const {
    if (!edit_) return L"";
    int len = GetWindowTextLengthW(edit_);
    if (len <= 0) return L"";
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    int got = GetWindowTextW(edit_, text.data(), len + 1);
    if (got < 0) return L"";
    text.resize(static_cast<size_t>(got));
    return text;
}

void EditorPane::SetBounds(int x, int y, int width, int height) {
    if (!hwnd_) return;
    MoveWindow(hwnd_, x, y, std::max(1, width), std::max(1, height), FALSE);
    ShowWindow(hwnd_, SW_SHOWNA);
    Layout();
}

float EditorPane::Scale() const {
    if (!hwnd_) return 1.0f;
    UINT dpi = GetDpiForWindow(hwnd_);
    return dpi ? dpi / 96.0f : 1.0f;
}

void EditorPane::Layout() {
    if (!hwnd_ || !edit_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int width = std::max(0L, rc.right);
    int height = std::max(0L, rc.bottom);
    float scale = Scale();
    int margin = (int)std::lround(10.0f * scale);
    int innerX = std::min(margin, width / 2);
    int innerY = std::min(margin, height / 2);
    int innerW = std::max(1, width - innerX * 2);
    int innerH = std::max(1, height - innerY * 2);
    int thickness = std::max(6, (int)std::lround(6.0f * scale));
    dividerW_ = thickness;
    int minPane = (int)std::lround(200.0f * scale);
    if (PreviewVisible() && markdown_ && preview_ && preview_->hwnd()) {
        int usable = std::max(1, innerW - thickness);
        int maxLeft = std::max(minPane, usable - minPane);
        int left = (int)std::lround(usable * splitRatio_);
        left = std::clamp(left, minPane, maxLeft);
        dividerX_ = innerX + left;
        MoveWindow(edit_, innerX, innerY, left, innerH, FALSE);
        MoveWindow(preview_->hwnd(), dividerX_ + thickness, innerY,
                   std::max(1, innerW - left - thickness), innerH, FALSE);
        ShowWindow(preview_->hwnd(), SW_SHOW);
        if (divider_) {
            SetWindowPos(divider_, HWND_TOP, dividerX_, innerY, thickness, innerH,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
            InvalidateRect(divider_, nullptr, FALSE);
        }
    } else {
        dividerX_ = -1;
        MoveWindow(edit_, innerX, innerY, innerW, innerH, FALSE);
        if (preview_) ShowWindow(preview_->hwnd(), SW_HIDE);
        if (divider_) ShowWindow(divider_, SW_HIDE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorPane::FocusEditor() {
    if (edit_) SetFocus(edit_);
}

void EditorPane::ApplyTheme(const std::wstring& theme) {
    theme_ = theme;
    UpdateEditTheme();
    if (preview_) preview_->ApplyTheme(theme_);
    if (divider_) InvalidateRect(divider_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void EditorPane::SetFontScale(double scale) {
    fontScale_ = std::clamp(scale, 0.85, 1.35);
    RecreateFont();
    if (preview_) preview_->SetFontScale(fontScale_);
    Layout();
}

void EditorPane::SetPreviewVisible(bool visible) {
    if (!markdown_ || !preview_) visible = false;
    previewVisible_ = visible;
    Layout();
    if (previewVisible_) RefreshPreview();
}

void EditorPane::SetSplitRatio(float ratio) {
    splitRatio_ = std::clamp(ratio, 0.25f, 0.75f);
    Layout();
}

void EditorPane::RefreshPreview() {
    if (!preview_ || !markdown_ || !previewVisible_) return;
    if (!session_.autoPreview()) return;
    std::wstring text = Text();
    auto doc = BuildMarkdownPreview(text, baseDir_);
    preview_->SetDocument(std::move(doc), true);
    preview_->SetPreviewMode(true);
}

void EditorPane::InvalidatePreview() {
    if (preview_) InvalidateRect(preview_->hwnd(), nullptr, FALSE);
}

void EditorPane::RecreateFont() {
    if (!edit_) return;
    HDC dc = GetDC(edit_);
    UINT dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(edit_, dc);
    int px = std::max(9, (int)std::lround(12.5 * fontScale_ * (dpi / 96.0)));
    HFONT font = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Cascadia Code");
    if (!font)
        font = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           FIXED_PITCH | FF_MODERN, L"Consolas");
    if (!font) return;
    SendMessageW(edit_, WM_SETFONT, (WPARAM)font, TRUE);
    if (editFont_) DeleteObject(editFont_);
    editFont_ = font;
    int margin = std::max(4, (int)std::lround(8.0 * Scale()));
    SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(margin, margin));
}

void EditorPane::UpdateEditTheme() {
    if (!edit_) return;
    const Palette& p = Palette::Get(theme_);
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
    editBrush_ = CreateSolidBrush(ToColorRef(p.paperBg));
    SetWindowTheme(edit_, p.dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    InvalidateRect(edit_, nullptr, TRUE);
}

COLORREF EditorPane::EditBackground() const {
    return ToColorRef(Palette::Get(theme_).paperBg);
}

COLORREF EditorPane::EditForeground() const {
    return ToColorRef(Palette::Get(theme_).fg);
}

void EditorPane::OnEditChanged() {
    if (suppressChange_ || !session_.active()) return;
    bool changed = session_.SetText(Text());
    if (changed) NotifyDirty();
    NotifyCaret();
    if (markdown_ && PreviewVisible() && session_.autoPreview()) {
        if (previewTimer_) KillTimer(hwnd_, kPreviewTimer);
        previewTimer_ = SetTimer(hwnd_, kPreviewTimer, 220, nullptr);
    }
}

void EditorPane::NotifyCaret() {
    if (!edit_) return;
    LRESULT line = SendMessageW(edit_, EM_LINEFROMCHAR, (WPARAM)-1, 0);
    int lineIndex = (int)line;
    int column = 1;
    LRESULT sel = SendMessageW(edit_, EM_GETSEL, 0, 0);
    int start = LOWORD(sel);
    int lineStart = (int)SendMessageW(edit_, EM_LINEINDEX, (WPARAM)lineIndex, 0);
    if (lineStart >= 0 && start >= lineStart) column = start - lineStart + 1;
    if (lineIndex != lastLine_ || column != lastColumn_) {
        lastLine_ = lineIndex;
        lastColumn_ = column;
        if (events_.caretChanged) events_.caretChanged(lineIndex + 1, column);
    }
}

void EditorPane::NotifyDirty() {
    if (events_.dirtyChanged) events_.dirtyChanged();
}

bool EditorPane::DividerHit(int x, int) const {
    if (dividerX_ < 0) return false;
    int tolerance = std::max(4, (int)std::lround(6.0 * Scale()));
    return x >= dividerX_ - tolerance && x <= dividerX_ + dividerW_ + tolerance;
}

LRESULT CALLBACK EditorPane::EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<EditorPane*>(ref);
    if (!self) return DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_KEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && (wp == 'S' || wp == 's')) {
            if (self->events_.saveRequested) self->events_.saveRequested();
            return 0;
        }
        if (ctrl && (wp == 'E' || wp == 'e')) {
            if (self->events_.exitRequested) self->events_.exitRequested();
            return 0;
        }
    }
    if (msg == WM_KEYUP || msg == WM_LBUTTONUP || msg == WM_CHAR) {
        self->NotifyCaret();
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK EditorPane::DividerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HWND parent = GetParent(hwnd);
            EditorPane* self = parent ? reinterpret_cast<EditorPane*>(
                                            GetWindowLongPtrW(parent, GWLP_USERDATA))
                                      : nullptr;
            Color color = self ? Palette::Get(self->theme_).chromeBorder : HexColor(L"#D8DEE4");
            HBRUSH brush = CreateSolidBrush(ToColorRef(color));
            FillRect(dc, &rc, brush);
            DeleteObject(brush);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK EditorPane::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    EditorPane* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = reinterpret_cast<EditorPane*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<EditorPane*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->Handle(msg, wp, lp);
}

LRESULT EditorPane::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_SETFOCUS:
            FocusEditor();
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == kEditId && HIWORD(wp) == EN_CHANGE) {
                OnEditChanged();
                return 0;
            }
            break;
        case WM_TIMER:
            if (wp == kPreviewTimer) {
                KillTimer(hwnd_, kPreviewTimer);
                previewTimer_ = 0;
                RefreshPreview();
                if (events_.textChanged) events_.textChanged();
                return 0;
            }
            break;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, EditForeground());
            SetBkColor(dc, EditBackground());
            return reinterpret_cast<LRESULT>(editBrush_);
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd_, &ps);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            const Palette& p = Palette::Get(theme_);
            HBRUSH bg = CreateSolidBrush(ToColorRef(p.canvasBg));
            FillRect(dc, &rc, bg);
            DeleteObject(bg);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                if (DividerHit(pt.x, pt.y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
            }
            break;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lp);
            if (DividerHit(x, GET_Y_LPARAM(lp))) {
                draggingDivider_ = true;
                dragLeft_ = dividerX_;
                SetCapture(hwnd_);
                return 0;
            }
            break;
        }
        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lp);
            if (DividerHit(x, GET_Y_LPARAM(lp))) {
                SetSplitRatio(0.5f);
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE:
            if (draggingDivider_) {
                RECT rc{};
                GetClientRect(hwnd_, &rc);
                if (rc.right > 0) {
                    float scale = Scale();
                    int margin = (int)std::lround(10.0f * scale);
                    int innerX = std::min(margin, (int)rc.right / 2);
                    int innerY = std::min(margin, (int)rc.bottom / 2);
                    int innerW = std::max(1, (int)rc.right - innerX * 2);
                    int innerH = std::max(1, (int)rc.bottom - innerY * 2);
                    int thickness = dividerW_;
                    int usable = std::max(1, innerW - thickness);
                    int minPane = (int)std::lround(200.0f * scale);
                    int maxLeft = std::max(minPane, usable - minPane);
                    int left = std::clamp((int)GET_X_LPARAM(lp) - innerX, minPane, maxLeft);
                    dragLeft_ = left;
                    dividerX_ = innerX + left;
                    if (divider_) {
                        SetWindowPos(divider_, HWND_TOP, dividerX_, innerY, thickness, innerH,
                                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
                        InvalidateRect(divider_, nullptr, FALSE);
                    }
                }
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (draggingDivider_) {
                draggingDivider_ = false;
                ReleaseCapture();
                RECT rc{};
                GetClientRect(hwnd_, &rc);
                float scale = Scale();
                int margin = (int)std::lround(10.0f * scale);
                int innerX = std::min(margin, (int)rc.right / 2);
                int innerW = std::max(1, (int)rc.right - innerX * 2);
                int usable = std::max(1, innerW - dividerW_);
                if (rc.right > 0)
                    SetSplitRatio((float)dragLeft_ / (float)usable);
                return 0;
            }
            break;
        case WM_NCDESTROY:
            hwnd_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace lithemd::ui
