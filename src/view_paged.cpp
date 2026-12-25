#include "view.h"
#include "view_internal.h"
#include "i18n.h"
#include "render.h"
#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <windows.h>

namespace {

LRESULT CALLBACK FindEditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN) {
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wp == VK_RETURN) {
            PostMessageW(GetParent(hwnd), shift ? WM_FIND_PREV : WM_FIND_NEXT, 0, 0);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            PostMessageW(GetParent(hwnd), WM_FIND_CLOSE, 0, 0);
            return 0;
        }
        if (wp == VK_F3) {
            PostMessageW(GetParent(hwnd), shift ? WM_FIND_PREV : WM_FIND_NEXT, 0, 0);
            return 0;
        }
        if (wp == VK_UP) {
            PostMessageW(GetParent(hwnd), WM_FIND_PREV, 0, 0);
            return 0;
        }
        if (wp == VK_DOWN) {
            PostMessageW(GetParent(hwnd), WM_FIND_NEXT, 0, 0);
            return 0;
        }
    }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, FindEditSubclassProc, 1);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool FoldedSpace(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

} // namespace

bool DocView::SupportsPagedReading() const {
    return paged_ && doc_ && !sourceMode_ && pagedState_.error.empty() &&
           paged_->PageCount() > 0;
}

bool DocView::CanSearchText() const {
    return SupportsPagedReading() && !editor_;
}

DocView::PagedGeometry DocView::ComputePagedGeometry(float viewW) const {
    PagedGeometry g;
    if (!paged_ || !doc_ || sourceMode_ || !pagedState_.error.empty()) return g;
    int n = paged_->PageCount();
    if (n <= 0) return g;
    viewW = std::max(1.0f, viewW);
    float viewH = std::max(1.0f, heightDip());
    const float gap = 18.0f;
    const float margin = 24.0f;
    const float top = 18.0f;
    const int cols = twoPage_ ? 2 : 1;

    auto pageAspect = [&](int i) {
        float pw = 1, ph = 1;
        if (i < (int)pagedState_.pageSizes.size()) {
            pw = pagedState_.pageSizes[(size_t)i].first;
            ph = pagedState_.pageSizes[(size_t)i].second;
        } else if (!paged_->PageSize(i, pw, ph)) {
            pw = 1;
            ph = 1;
        }
        if (pw <= 0 || ph <= 0) return 1.0f;
        return ph / pw;
    };

    float availW = std::max(160.0f, viewW - margin * 2.0f);
    float widthFitW = cols == 2 ? std::max(120.0f, (availW - gap) * 0.5f) : availW;
    float pageBase = std::min(viewW - 96.0f, 900.0f);
    if (pageBase < 260.0f) pageBase = std::max(180.0f, viewW - 40.0f);
    float fixedW = pageBase * (float)zoom_;
    float refAspect = pageAspect(0);
    float heightFitW = std::max(120.0f, viewH - top * 2.0f) / refAspect;
    float pageW = fixedW;
    switch (pageFitMode_) {
    case PageFitMode::Width: pageW = widthFitW; break;
    case PageFitMode::Height: pageW = heightFitW; break;
    case PageFitMode::Page: pageW = std::min(widthFitW, heightFitW); break;
    default: break;
    }
    pageW = std::max(40.0f, pageW);
    float pairW = cols == 2 ? pageW * 2.0f + gap : pageW;
    float startX = (viewW - pairW) * 0.5f;
    if (startX < margin) startX = margin;
    float y = top;
    g.pages.resize((size_t)n);
    for (int rowStart = 0; rowStart < n; rowStart += cols) {
        float rowH = 0;
        for (int c = 0; c < cols; c++) {
            int i = rowStart + c;
            if (i >= n) break;
            float pageH = pageW * pageAspect(i);
            rowH = std::max(rowH, pageH);
        }
        for (int c = 0; c < cols; c++) {
            int i = rowStart + c;
            if (i >= n) break;
            float pageH = pageW * pageAspect(i);
            g.pages[(size_t)i].rect = { startX + c * (pageW + gap), y, pageW, pageH };
            g.pages[(size_t)i].pageW = pageW;
            g.pages[(size_t)i].pageH = pageH;
        }
        y += rowH + gap;
    }
    g.contentW = std::max(viewW, pairW + margin * 2.0f);
    g.contentH = std::max(0.0f, y - gap + 4.0f);
    g.valid = true;
    return g;
}

int DocView::CurrentPageIndex() const {
    if (!paged_ || !doc_ || sourceMode_ || !pagedState_.error.empty()) return -1;
    PagedGeometry g = ComputePagedGeometry(PageWidth());
    if (!g.valid || g.pages.empty()) return -1;
    float viewW = PageWidth(), viewH = heightDip();
    float sx0 = scrollX_, sy0 = scrollY_, sx1 = sx0 + viewW, sy1 = sy0 + viewH;
    int best = -1;
    float bestArea = 0;
    for (int i = 0; i < (int)g.pages.size(); i++) {
        const DRect& r = g.pages[(size_t)i].rect;
        float ix0 = std::max(r.x, sx0), iy0 = std::max(r.y, sy0);
        float ix1 = std::min(r.x + r.w, sx1), iy1 = std::min(r.y + r.h, sy1);
        if (ix1 <= ix0 || iy1 <= iy0) continue;
        float area = (ix1 - ix0) * (iy1 - iy0);
        if (area > bestArea + 0.5f) {
            bestArea = area;
            best = i;
        }
    }
    if (best >= 0) return best;
    // Between rows: choose the page closest to the viewport center.
    float cx = sx0 + viewW * 0.5f, cy = sy0 + viewH * 0.5f;
    float nearest = 1e30f;
    for (int i = 0; i < (int)g.pages.size(); i++) {
        const DRect& r = g.pages[(size_t)i].rect;
        float dx = r.x + r.w * 0.5f - cx, dy = r.y + r.h * 0.5f - cy;
        float d = dx * dx + dy * dy;
        if (d < nearest) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

int DocView::CurrentPageNumber() const {
    int index = CurrentPageIndex();
    return index >= 0 ? index + 1 : 0;
}

bool DocView::ScrollToPage(int index) {
    if (!SupportsPagedReading()) return false;
    if (index < 0 || index >= paged_->PageCount()) return false;
    UpdateScrollBars();
    PagedGeometry g = ComputePagedGeometry(PageWidth());
    if (!g.valid || index >= (int)g.pages.size()) return false;
    float viewW = PageWidth();
    const DRect& r = g.pages[(size_t)index].rect;
    scrollY_ = std::max(0.0f, r.y - 14.0f);
    if (twoPage_) {
        int rowStart = index - (index % 2);
        const DRect& first = g.pages[(size_t)rowStart].rect;
        float rowRight = first.x + first.w;
        if (rowStart + 1 < (int)g.pages.size()) {
            const DRect& second = g.pages[(size_t)rowStart + 1].rect;
            rowRight = second.x + second.w;
        }
        float rowW = rowRight - first.x;
        scrollX_ = rowW > viewW - 24.0f ? std::max(0.0f, first.x - 12.0f) : 0.0f;
    } else {
        scrollX_ = r.w > viewW - 24.0f ? std::max(0.0f, r.x - 12.0f) : 0.0f;
    }
    UpdateScrollBars();
    InvalidateAll();
    return true;
}

void DocView::SetPageFit(PageFitMode mode) {
    if (!SupportsPagedReading() || pageFitMode_ == mode) return;
    int current = CurrentPageIndex();
    pageFitMode_ = mode;
    twoPageAutoFit_ = false;
    if (current >= 0) {
        PagedGeometry g = ComputePagedGeometry(PageWidth());
        if (g.valid && current < (int)g.pages.size()) {
            int rowStart = twoPage_ ? current - (current % 2) : current;
            scrollY_ = std::max(0.0f, g.pages[(size_t)rowStart].rect.y - 14.0f);
            scrollX_ = 0;
        }
    }
    UpdateScrollBars();
    InvalidateAll();
    if (events_.statusChanged) events_.statusChanged();
}

void DocView::SetPageFitWidth(bool on) {
    SetPageFit(on ? PageFitMode::Width : PageFitMode::Free);
}

void DocView::SetTwoPage(bool on) {
    if (!SupportsPagedReading() || twoPage_ == on) return;
    int current = CurrentPageIndex();
    twoPage_ = on;
    // Entering spread view should show both facing pages at once. Remember
    // whether fit-width was auto-enabled so leaving spread view restores it.
    if (on) {
        twoPageAutoFit_ = pageFitMode_ == PageFitMode::Free;
        if (twoPageAutoFit_) pageFitMode_ = PageFitMode::Width;
    } else if (twoPageAutoFit_) {
        pageFitMode_ = PageFitMode::Free;
        twoPageAutoFit_ = false;
    }
    if (current >= 0) {
        PagedGeometry g = ComputePagedGeometry(PageWidth());
        if (g.valid && current < (int)g.pages.size()) {
            int rowStart = on ? current - (current % 2) : current;
            scrollY_ = std::max(0.0f, g.pages[(size_t)rowStart].rect.y - 14.0f);
            scrollX_ = 0;
        }
    }
    UpdateScrollBars();
    InvalidateAll();
    if (events_.statusChanged) events_.statusChanged();
}

void DocView::ResetFindState() {
    if (findVisible_) {
        findVisible_ = false;
        if (findEdit_) ShowWindow(findEdit_, SW_HIDE);
    }
    findMatches_.clear();
    findCurrent_ = -1;
    findQuery_.clear();
    if (findEdit_) SetWindowTextW(findEdit_, L"");
    findIndex_.reset();
    findIndexReady_ = false;
}

void DocView::CreateFindEdit() {
    if (findEdit_ || !hwnd_) return;
    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(parent_ ? parent_ : hwnd_, GWLP_HINSTANCE);
    if (!inst) inst = GetModuleHandleW(nullptr);
    findEdit_ = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | ES_AUTOHSCROLL | ES_LEFT | WS_TABSTOP,
                                0, 0, 100, 24, hwnd_, (HMENU)(INT_PTR)ID_FIND_EDIT, inst, nullptr);
    if (!findEdit_) return;
    UINT dpi = GetDpiForWindow(hwnd_);
    if (!dpi) dpi = 96;
    findEditFont_ = CreateFontW(-MulDiv(14, (int)dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (findEditFont_) SendMessageW(findEdit_, WM_SETFONT, (WPARAM)findEditFont_, TRUE);
    SetWindowSubclass(findEdit_, FindEditSubclassProc, 1, (DWORD_PTR)this);
}

void DocView::OpenFindBar() {
    if (!CanSearchText()) return;
    CreateFindEdit();
    if (!findEdit_) return;
    findVisible_ = true;
    UpdateFindRects(PageWidth());
    ShowWindow(findEdit_, SW_SHOW);
    UpdateFindRects(PageWidth());
    SetFocus(findEdit_);
    SendMessageW(findEdit_, EM_SETSEL, 0, -1);
    if (!findQuery_.empty()) RunFindSearch(true);
    if (events_.statusChanged) events_.statusChanged();
}

void DocView::CloseFindBar() {
    if (!findVisible_) return;
    findVisible_ = false;
    findMatches_.clear();
    findCurrent_ = -1;
    if (findEdit_) ShowWindow(findEdit_, SW_HIDE);
    if (hwnd_) SetFocus(hwnd_);
    InvalidateAll();
    if (events_.statusChanged) events_.statusChanged();
}

void DocView::EnsureFindIndex() {
    if (!findIndex_) findIndex_ = std::make_unique<lithemd::core::TextSearchIndex>();
    if (findIndexReady_ || !paged_) return;
    findIndex_->Clear();
    int pages = paged_->PageCount();
    for (int i = 0; i < pages; i++) {
        LoadPageText(i);
        auto it = pageTextCache_.find(i);
        if (it != pageTextCache_.end()) findIndex_->AddPage(i, it->second);
    }
    findIndexReady_ = true;
}

void DocView::FindQueryChanged() {
    if (!findEdit_ || !findVisible_) return;
    int len = GetWindowTextLengthW(findEdit_);
    std::wstring query((size_t)std::max(0, len) + 1, L'\0');
    if (len > 0) GetWindowTextW(findEdit_, &query[0], len + 1);
    query.resize((size_t)std::max(0, len));
    if (query == findQuery_) return;
    findQuery_ = std::move(query);
    RunFindSearch(true);
}

void DocView::RunFindSearch(bool scrollToFirst) {
    findMatches_.clear();
    findCurrent_ = -1;
    if (!findQuery_.empty() && SupportsPagedReading()) {
        EnsureFindIndex();
        if (findIndex_) findMatches_ = findIndex_->Search(findQuery_);
        if (!findMatches_.empty()) {
            findCurrent_ = 0;
            if (scrollToFirst) ScrollToFindMatch(findMatches_[0]);
        }
    }
    InvalidateAll();
}

void DocView::FindNext(int dir) {
    if (!findVisible_) {
        OpenFindBar();
        return;
    }
    if (findMatches_.empty() || dir == 0) return;
    int n = (int)findMatches_.size();
    if (findCurrent_ < 0 || findCurrent_ >= n) findCurrent_ = dir >= 0 ? 0 : n - 1;
    else findCurrent_ = (findCurrent_ + (dir > 0 ? 1 : -1) + n) % n;
    ScrollToFindMatch(findMatches_[(size_t)findCurrent_]);
    InvalidateAll();
}

void DocView::ScrollToFindMatch(const lithemd::core::TextSearchMatch& match) {
    if (!SupportsPagedReading() || !paged_) return;
    if (match.page < 0 || match.page >= paged_->PageCount()) return;
    UpdateScrollBars();
    PagedGeometry g = ComputePagedGeometry(PageWidth());
    if (!g.valid || match.page >= (int)g.pages.size()) return;
    const auto& entry = g.pages[(size_t)match.page];
    LoadPageText(match.page);
    float normY = 0.35f;
    auto it = pageTextCache_.find(match.page);
    if (it != pageTextCache_.end() && !it->second.empty()) {
        const auto& chars = it->second;
        int start = std::clamp(match.start, 0, (int)chars.size() - 1);
        int end = std::min((int)chars.size(), start + std::max(1, match.count));
        float y0 = 1e9f, y1 = -1e9f;
        for (int i = start; i < end; i++) {
            const PagedChar& c = chars[(size_t)i];
            if (c.bottom > c.top) {
                y0 = std::min(y0, c.top);
                y1 = std::max(y1, c.bottom);
            }
        }
        if (y1 >= y0) normY = (y0 + y1) * 0.5f;
    }
    float viewW = PageWidth(), viewH = heightDip();
    if (entry.rect.x < scrollX_ + 12.0f || entry.rect.x + entry.rect.w > scrollX_ + viewW - 12.0f)
        scrollX_ = std::max(0.0f, entry.rect.x - 24.0f);
    float targetY = entry.rect.y + normY * entry.rect.h - viewH * 0.38f;
    scrollY_ = std::max(0.0f, targetY);
    UpdateScrollBars();
    InvalidateAll();
}

void DocView::UpdateFindRects(float viewW) {
    float w = std::clamp(viewW - 24.0f, 260.0f, 372.0f);
    if (viewW < 284.0f) w = std::max(180.0f, viewW - 12.0f);
    float x = std::max(6.0f, viewW - w - 12.0f);
    float y = 14.0f;
    float h = 44.0f;
    findBarRect_ = { x, y, w, h };
    const float btn = 30.0f;
    findCloseRect_ = { x + w - 38.0f, y + 7.0f, btn, btn };
    findNextRect_ = { findCloseRect_.x - 32.0f, y + 7.0f, btn, btn };
    findPrevRect_ = { findNextRect_.x - 32.0f, y + 7.0f, btn, btn };
    float editX = x + 36.0f;
    float editW = std::max(36.0f, findPrevRect_.x - 64.0f - editX);
    findEditRect_ = { editX, y + 7.0f, editW, 30.0f };
    if (findEdit_ && findVisible_ && hwnd_) {
        float scale = GetDpiForWindow(hwnd_) / 96.0f;
        if (scale <= 0.01f) scale = 1.0f;
        int px = (int)std::lround(findEditRect_.x * scale);
        int py = (int)std::lround(findEditRect_.y * scale);
        int pw = (int)std::lround(findEditRect_.w * scale);
        int ph = (int)std::lround(findEditRect_.h * scale);
        RECT current{};
        if (GetWindowRect(findEdit_, &current)) {
            POINT tl{ current.left, current.top }, br{ current.right, current.bottom };
            ScreenToClient(hwnd_, &tl);
            ScreenToClient(hwnd_, &br);
            if (tl.x != px || tl.y != py || br.x != tl.x + pw || br.y != tl.y + ph) {
                MoveWindow(findEdit_, px, py, pw, ph, TRUE);
            }
        }
    }
}

bool DocView::HandleFindClick(float x, float y) {
    if (!findVisible_) return false;
    UpdateFindRects(PageWidth());
    if (findPrevRect_.Contains(x, y)) {
        FindNext(-1);
        return true;
    }
    if (findNextRect_.Contains(x, y)) {
        FindNext(1);
        return true;
    }
    if (findCloseRect_.Contains(x, y)) {
        CloseFindBar();
        return true;
    }
    if (findBarRect_.Contains(x, y)) {
        if (findEdit_) SetFocus(findEdit_);
        return true;
    }
    return false;
}

void DocView::PaintPageSearchHighlights(Canvas& c, int page, float x, float y, float w, float h) {
    if (!findVisible_ || findMatches_.empty() || w < 1 || h < 1) return;
    auto it = pageTextCache_.find(page);
    if (it == pageTextCache_.end() || it->second.empty()) return;
    const auto& chars = it->second;
    auto& pal = c.palette();
    for (size_t mi = 0; mi < findMatches_.size(); mi++) {
        const auto& m = findMatches_[mi];
        if (m.page != page) continue;
        int start = std::clamp(m.start, 0, (int)chars.size() - 1);
        int end = std::min((int)chars.size(), start + std::max(1, m.count));
        if (end <= start) continue;
        bool active = (int)mi == findCurrent_;
        Color fill = active ? Color(pal.accent.r, pal.accent.g, pal.accent.b, 0.34f)
                            : Color(1.0f, 0.84f, 0.20f, 0.28f);
        struct LineRect { float x0, y0, x1, y1; };
        std::vector<LineRect> lines;
        for (int i = start; i < end; i++) {
            const PagedChar& ch = chars[(size_t)i];
            if (FoldedSpace(ch.ch)) continue;
            float nx0 = ch.left, nx1 = ch.right;
            float ny0 = ch.top, ny1 = ch.bottom;
            if (nx1 <= nx0 || ny1 <= ny0) continue;
            bool merged = false;
            if (!lines.empty()) {
                auto& l = lines.back();
                float lh = std::max(1e-4f, l.y1 - l.y0);
                if (std::abs(l.y0 - ny0) < lh * 0.35f && std::abs(l.y1 - ny1) < lh * 0.35f &&
                    nx0 >= l.x1 - lh * 0.4f && nx0 <= l.x1 + lh * 1.2f) {
                    l.x1 = std::max(l.x1, nx1);
                    l.x0 = std::min(l.x0, nx0);
                    l.y0 = std::min(l.y0, ny0);
                    l.y1 = std::max(l.y1, ny1);
                    merged = true;
                }
            }
            if (!merged) lines.push_back({ nx0, ny0, nx1, ny1 });
        }
        for (const auto& l : lines) {
            float rx = x + l.x0 * w, ry = y + l.y0 * h;
            float rw = (l.x1 - l.x0) * w, rh = (l.y1 - l.y0) * h;
            if (rw > 0.5f && rh > 0.5f) c.FillRound(rx, ry, rw, rh, 1.5f, fill);
        }
    }
}

void DocView::PaintFindBar(Canvas& c) {
    if (!findVisible_) return;
    c.ResetTransform();
    c.SetTranslateUi(true);
    auto& p = c.palette();
    UpdateFindRects(c.widthDip());
    const DRect& bar = findBarRect_;
    c.FillRound(bar.x + 1.0f, bar.y + 2.0f, bar.w, bar.h, 12, p.paperShadow);
    c.FillRound(bar.x, bar.y, bar.w, bar.h, 12, p.paperBg);
    c.StrokeRound(bar.x, bar.y, bar.w, bar.h, 12, p.chromeBorder);
    c.DrawIcon(L"\uE721", bar.x + 10.0f, bar.y, 22.0f, bar.h, 13.0f, p.muted);
    c.StrokeRound(findEditRect_.x - 1.0f, findEditRect_.y - 1.0f,
                  findEditRect_.w + 2.0f, findEditRect_.h + 2.0f, 6.0f, p.chromeBorder);

    std::wstring count;
    if (!findQuery_.empty()) {
        if (findMatches_.empty()) {
            count = TranslateUi(L"无结果");
        } else {
            count = std::to_wstring(findCurrent_ + 1) + L" / " + std::to_wstring(findMatches_.size());
        }
    }
    if (!count.empty()) {
        float cx = findPrevRect_.x - 64.0f;
        c.DrawText(count, cx, bar.y + 1.0f, 60.0f, bar.h - 2.0f, 11.5f, p.muted, false, false,
                   DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
    bool hasMatches = !findMatches_.empty();
    Color arrowColor = hasMatches ? p.fg : p.muted;
    if (!hasMatches) arrowColor.a = 0.32f;
    c.DrawIcon(L"\uE70E", findPrevRect_.x + 7.0f, findPrevRect_.y, 16.0f, findPrevRect_.h, 10.0f, arrowColor);
    c.DrawIcon(L"\uE70D", findNextRect_.x + 7.0f, findNextRect_.y, 16.0f, findNextRect_.h, 10.0f, arrowColor);
    c.DrawIcon(L"\uE711", findCloseRect_.x + 7.0f, findCloseRect_.y, 16.0f, findCloseRect_.h, 10.0f, p.muted);
}