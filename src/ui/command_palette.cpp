#include "ui/command_palette.h"

#include "common.h"
#include "i18n.h"
#include "render.h"
#include "view.h"
#include "ui/ui_overlay.h"
#include "ui/ui_tokens.h"

#include <algorithm>
#include <cmath>
#include <windowsx.h>

namespace lithemd::ui {
namespace {

constexpr float kPaletteW = 560.0f;
constexpr float kPaletteH = 440.0f;
constexpr float kHeaderH = 52.0f;
constexpr float kFooterH = 28.0f;
constexpr float kRowH = 40.0f;
constexpr float kPadX = 8.0f;

struct PaletteState {
    HWND owner = nullptr;
    HWND wnd = nullptr;
    HWND catcher = nullptr;
    std::wstring theme = L"blue";
    std::vector<CommandPaletteItem> items;
    std::vector<int> filtered;
    std::wstring query;
    bool selectAll = false;
    int selected = 0;
    int scroll = 0;
    int result = 0;
    bool done = false;
    std::vector<DRect> rowRects;
    std::vector<int> rowMap;
    Canvas canvas;
};

float PaletteScale(HWND hwnd) {
    return OverlayScale(hwnd);
}

int VisibleRows(const PaletteState& s) {
    if (!s.wnd) return 6;
    RECT rc{};
    GetClientRect(s.wnd, &rc);
    float scale = PaletteScale(s.wnd);
    float h = scale > 0.01f ? rc.bottom / scale : 0.0f;
    int rows = (int)std::floor((h - kHeaderH - kFooterH) / kRowH);
    return std::max(1, rows);
}

bool MatchesQuery(const CommandPaletteItem& item, const std::wstring& query) {
    if (query.empty()) return true;
    std::wstring hay = ToLower(item.title + L" " + item.id + L" " + item.shortcut +
                               L" " + item.target + L" " + item.disabledReason);
    std::wstring q = ToLower(query);
    std::wstring compactQuery, compactHay;
    for (wchar_t ch : q) {
        if (ch != L' ' && ch != L'+') compactQuery.push_back(ch);
    }
    for (wchar_t ch : hay) {
        if (ch != L' ' && ch != L'+') compactHay.push_back(ch);
    }
    if (!compactQuery.empty() && compactHay.find(compactQuery) != std::wstring::npos) return true;
    size_t pos = 0;
    while (pos < q.size()) {
        while (pos < q.size() && q[pos] == L' ') ++pos;
        if (pos >= q.size()) break;
        size_t end = q.find(L' ', pos);
        if (end == std::wstring::npos) end = q.size();
        std::wstring token = q.substr(pos, end - pos);
        if (!token.empty() && hay.find(token) == std::wstring::npos) return false;
        pos = end;
    }
    return true;
}

void Refilter(PaletteState& s) {
    s.selectAll = false;
    s.filtered.clear();
    std::vector<int> disabled;
    for (int i = 0; i < (int)s.items.size(); ++i) {
        if (!MatchesQuery(s.items[(size_t)i], s.query)) continue;
        if (s.items[(size_t)i].enabled) s.filtered.push_back(i);
        else disabled.push_back(i);
    }
    s.filtered.insert(s.filtered.end(), disabled.begin(), disabled.end());
    if (s.filtered.empty()) s.selected = -1;
    else if (s.selected < 0 || s.selected >= (int)s.filtered.size()) s.selected = 0;
    s.scroll = 0;
    if (s.selected >= 0) {
        int rows = VisibleRows(s);
        if (s.selected >= rows) s.scroll = s.selected - rows + 1;
    }
}

void EnsureVisible(PaletteState& s) {
    if (s.selected < 0) return;
    int rows = VisibleRows(s);
    if (s.selected < s.scroll) s.scroll = s.selected;
    if (s.selected >= s.scroll + rows) s.scroll = s.selected - rows + 1;
    int maxScroll = std::max(0, (int)s.filtered.size() - rows);
    s.scroll = std::clamp(s.scroll, 0, maxScroll);
}

void MoveSelection(PaletteState& s, int delta) {
    s.selectAll = false;
    if (s.filtered.empty()) return;
    int next = s.selected < 0 ? 0 : s.selected + delta;
    next = std::clamp(next, 0, (int)s.filtered.size() - 1);
    s.selected = next;
    EnsureVisible(s);
    InvalidateRect(s.wnd, nullptr, FALSE);
}

void ClosePalette(PaletteState& s, int result) {
    if (s.done) return;
    s.done = true;
    s.result = result;
    PostMessageW(s.wnd, WM_CLOSE, 0, 0);
}

int HitRow(const PaletteState& s, float x, float y) {
    for (size_t i = 0; i < s.rowRects.size(); ++i) {
        if (s.rowRects[i].w > 0 && s.rowRects[i].Contains(x, y))
            return (int)i;
    }
    return -1;
}

void PaintPalette(PaletteState& s) {
    if (!s.wnd) return;
    if (!s.canvas.Begin(s.wnd, Palette::Get(s.theme))) return;
    s.canvas.SetTranslateUi(true);
    auto& p = s.canvas.palette();
    float w = s.canvas.widthDip(), h = s.canvas.heightDip();
    s.canvas.FillRound(0, 0, w, h, tokens::RadiusPanel, p.surface);
    s.canvas.StrokeRound(0, 0, w, h, tokens::RadiusPanel, p.border);

    // Search field
    s.canvas.DrawIcon(L"\uE721", 16, 0, 20, kHeaderH, 12, p.muted);
    std::wstring queryText = s.query.empty() ? TranslateUi(L"搜索命令或输入快捷键") : s.query;
    Color queryColor = s.query.empty() ? p.muted : p.fg;
    float queryW = s.query.empty() ? 0.0f
        : std::min(w - 64.0f, s.canvas.MeasureText(s.query, 13.0f, false, false, 10000.0f, false));
    if (s.selectAll && !s.query.empty()) {
        s.canvas.FillRound(43, (kHeaderH - 22) * 0.5f, queryW + 4, 22, 4, p.accentSoft);
    }
    s.canvas.DrawText(queryText, 44, 0, w - 60, kHeaderH, 13.0f, queryColor, false, false,
                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    if (!s.query.empty()) {
        s.canvas.FillRect(46 + queryW, (kHeaderH - 18) * 0.5f, 1, 18, p.accent);
    } else {
        s.canvas.FillRect(46, (kHeaderH - 18) * 0.5f, 1, 18, p.accent);
    }
    s.canvas.FillRect(0, kHeaderH - 1, w, 1, p.border);

    s.rowRects.clear();
    s.rowMap.clear();
    int rows = VisibleRows(s);
    float listTop = kHeaderH;
    float listBottom = h - kFooterH;
    if (s.filtered.empty()) {
        s.canvas.DrawText(TranslateUi(L"没有匹配的命令"), 24, listTop, w - 48,
                          std::max(40.0f, listBottom - listTop), 12.0f, p.muted, false, false,
                          DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    } else {
        int maxScroll = std::max(0, (int)s.filtered.size() - rows);
        s.scroll = std::clamp(s.scroll, 0, maxScroll);
        for (int r = 0; r < rows; ++r) {
            int fi = s.scroll + r;
            if (fi >= (int)s.filtered.size()) break;
            int itemIndex = s.filtered[(size_t)fi];
            const auto& item = s.items[(size_t)itemIndex];
            DRect row{ kPadX, listTop + r * kRowH, w - kPadX * 2, kRowH };
            s.rowRects.push_back(row);
            s.rowMap.push_back(fi);
            if (fi == s.selected) {
                s.canvas.FillRound(row.x, row.y + 2, row.w, row.h - 4, tokens::RadiusButton, p.accentSoft);
            } else if (row.Contains(0, 0)) {
                // hover uses selected; no separate hover state.
            }
            float textLeft = row.x + 12.0f;
            float textW = row.w - 24.0f;
            float shortcutW = 0.0f;
            if (!item.shortcut.empty() && item.enabled) {
                shortcutW = std::min(row.w * 0.32f,
                    s.canvas.MeasureText(item.shortcut, 10.5f, false, false, 180.0f, false));
                s.canvas.DrawText(item.shortcut, row.x + row.w - 12.0f - shortcutW, row.y + 3.0f,
                                  shortcutW, 20.0f, 10.5f, p.muted, false, false,
                                  DWRITE_TEXT_ALIGNMENT_TRAILING,
                                  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
            float titleW = std::max(24.0f, textW - (shortcutW > 0 ? shortcutW + 10.0f : 0.0f));
            s.canvas.DrawText(item.title, textLeft, row.y + 3.0f, titleW, 20.0f, 12.5f,
                              item.enabled ? p.fg : p.muted, false, false,
                              DWRITE_TEXT_ALIGNMENT_LEADING,
                              DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            std::wstring meta = item.target;
            if (!item.enabled) {
                if (!item.disabledReason.empty()) {
                    if (!meta.empty()) meta += L" · ";
                    meta += item.disabledReason;
                }
            } else if (!item.id.empty()) {
                if (!meta.empty()) meta += L" · ";
                meta += item.id;
            }
            if (!meta.empty()) {
                s.canvas.DrawText(meta, textLeft, row.y + 21.0f, textW, 16.0f, 10.5f,
                                  p.muted, false, false,
                                  DWRITE_TEXT_ALIGNMENT_LEADING,
                                  DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
        }
    }

    std::wstring count = std::to_wstring(s.filtered.size()) + TranslateUi(L" 条命令");
    s.canvas.DrawText(count, 16, h - kFooterH, w * 0.45f, kFooterH, 10.5f, p.muted, false, false,
                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    s.canvas.DrawText(TranslateUi(L"↑↓ 选择   Enter 执行   Esc 关闭"),
                      w * 0.45f, h - kFooterH, w * 0.55f - 16, kFooterH, 10.5f, p.muted,
                      false, false, DWRITE_TEXT_ALIGNMENT_TRAILING,
                      DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    s.canvas.FillRect(0, h - kFooterH, w, 1, p.border);
    s.canvas.End();
}

LRESULT CALLBACK CatcherProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PaletteState* s = reinterpret_cast<PaletteState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<PaletteState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (s && (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN)) {
        ClosePalette(*s, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK PaletteProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    PaletteState* s = reinterpret_cast<PaletteState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = reinterpret_cast<PaletteState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        s->wnd = hwnd;
    }
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        PaintPalette(*s);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CHAR: {
        wchar_t ch = (wchar_t)wp;
        if (ch == 8) {
            if (s->selectAll) s->query.clear();
            else if (!s->query.empty()) s->query.pop_back();
            s->selected = 0;
            Refilter(*s);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ch >= 32 && ch != 127) {
            if (s->selectAll) s->query.clear();
            if (s->query.size() < 160) {
                s->query.push_back(ch);
                s->selected = 0;
                Refilter(*s);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (wp == VK_ESCAPE) {
            ClosePalette(*s, 0);
            return 0;
        }
        if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (!s->query.empty()) {
                s->selectAll = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wp == VK_DOWN) {
            MoveSelection(*s, 1);
            return 0;
        }
        if (wp == VK_UP) {
            MoveSelection(*s, -1);
            return 0;
        }
        if (wp == VK_PRIOR) {
            MoveSelection(*s, -VisibleRows(*s));
            return 0;
        }
        if (wp == VK_NEXT) {
            MoveSelection(*s, VisibleRows(*s));
            return 0;
        }
        if (wp == VK_HOME) {
            s->selectAll = false;
            if (!s->filtered.empty()) { s->selected = 0; EnsureVisible(*s); InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        }
        if (wp == VK_END) {
            s->selectAll = false;
            if (!s->filtered.empty()) { s->selected = (int)s->filtered.size() - 1; EnsureVisible(*s); InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        }
        if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000) && s->owner) {
            std::wstring clean = GetClipboardSingleLine(s->owner, 512);
            if (!clean.empty()) {
                if (s->selectAll) s->query.clear();
                s->selectAll = false;
                size_t room = s->query.size() >= 160 ? 0 : 160 - s->query.size();
                if (clean.size() > room) clean.resize(room);
                if (!clean.empty()) {
                    s->query += clean;
                    s->selected = 0;
                    Refilter(*s);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            if (s->selected >= 0 && s->selected < (int)s->filtered.size()) {
                int idx = s->filtered[(size_t)s->selected];
                const auto& item = s->items[(size_t)idx];
                if (item.enabled) ClosePalette(*s, item.cmd);
                else InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        float sc = PaletteScale(hwnd);
        float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
        int row = HitRow(*s, x, y);
        if (row >= 0 && row < (int)s->rowMap.size()) {
            int fi = s->rowMap[(size_t)row];
            if (fi != s->selected) {
                s->selected = fi;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        SetCursor(LoadCursorW(nullptr, row >= 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float sc = PaletteScale(hwnd);
        float x = GET_X_LPARAM(lp) / sc, y = GET_Y_LPARAM(lp) / sc;
        int row = HitRow(*s, x, y);
        if (row >= 0 && row < (int)s->rowMap.size()) {
            int fi = s->rowMap[(size_t)row];
            s->selected = fi;
            s->selectAll = false;
            if (fi >= 0 && fi < (int)s->filtered.size()) {
                const auto& item = s->items[(size_t)s->filtered[(size_t)fi]];
                if (item.enabled) ClosePalette(*s, item.cmd);
                else InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        int rows = VisibleRows(*s);
        int maxScroll = std::max(0, (int)s->filtered.size() - rows);
        if (maxScroll > 0) {
            int step = delta > 0 ? -1 : 1;
            if (std::abs(delta) >= 240) step *= 2;
            s->scroll = std::clamp(s->scroll + step, 0, maxScroll);
            InvalidateRect(hwnd, nullptr, FALSE);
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
        s->wnd = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int ShowCommandPalette(HWND owner, const std::wstring& theme,
                       const std::vector<CommandPaletteItem>& items) {
    if (!owner || items.empty()) return 0;
    static bool registered = false;
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE);
    if (!registered) {
        WNDCLASSEXW palette{};
        palette.cbSize = sizeof(palette);
        palette.lpfnWndProc = PaletteProc;
        palette.hInstance = inst;
        palette.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        palette.hbrBackground = nullptr;
        palette.lpszClassName = L"LitheMdCommandPalette";
        RegisterClassExW(&palette);

        WNDCLASSEXW catcher{};
        catcher.cbSize = sizeof(catcher);
        catcher.lpfnWndProc = CatcherProc;
        catcher.hInstance = inst;
        catcher.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        catcher.lpszClassName = L"LitheMdCommandPaletteCatcher";
        RegisterClassExW(&catcher);
        registered = true;
    }

    PaletteState state;
    state.owner = owner;
    state.theme = theme.empty() ? L"blue" : theme;
    state.items = items;
    Refilter(state);

    float scale = PaletteScale(owner);
    RECT orc{};
    GetWindowRect(owner, &orc);
    int ow = orc.right - orc.left, oh = orc.bottom - orc.top;
    float widthDip = std::min(kPaletteW, std::max(300.0f, (ow / scale) - 24.0f));
    float heightDip = std::min(kPaletteH, std::max(220.0f, (oh / scale) - 80.0f));
    int pw = (int)std::lround(widthDip * scale);
    int ph = (int)std::lround(heightDip * scale);
    int x = orc.left + (ow - pw) / 2;
    int y = orc.top + (int)std::lround(64 * scale);
    RECT work{};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        x = std::clamp(x, (int)work.left + 8, std::max((int)work.left + 8, (int)work.right - pw - 8));
        y = std::clamp(y, (int)work.top + 8, std::max((int)work.top + 8, (int)work.bottom - ph - 8));
    }

    HWND previousFocus = GetFocus();
    state.catcher = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                                    L"LitheMdCommandPaletteCatcher", L"", WS_POPUP,
                                    orc.left, orc.top, ow, oh, nullptr, nullptr, inst, &state);
    if (state.catcher) {
        SetLayeredWindowAttributes(state.catcher, 0, 1, LWA_ALPHA);
        ShowWindow(state.catcher, SW_SHOWNOACTIVATE);
    }
    state.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LitheMdCommandPalette",
                                L"", WS_POPUP, x, y, pw, ph, owner, nullptr, inst, &state);
    if (!state.wnd) {
        if (state.catcher) DestroyWindow(state.catcher);
        return 0;
    }
    int radius = (int)std::lround(tokens::RadiusPanel * scale);
    SetWindowRgn(state.wnd, CreateRoundRectRgn(0, 0, pw + 1, ph + 1, radius, radius), TRUE);
    ShowWindow(state.wnd, SW_SHOW);
    SetForegroundWindow(state.wnd);
    SetFocus(state.wnd);
    InvalidateRect(state.wnd, nullptr, FALSE);

    RunOverlayLoop(state.done);
    if (state.wnd && IsWindow(state.wnd)) DestroyWindow(state.wnd);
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
