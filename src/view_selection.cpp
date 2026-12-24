#include "view.h"
#include "view_internal.h"
#include "json.h"
#include <algorithm>
#include <cmath>

namespace {

std::wstring GridCell(const GridSheet& sheet, int r, int c) {
    if (r < 0 || r >= (int)sheet.rows.size()) return L"";
    const auto& row = sheet.rows[(size_t)r];
    if (c < 0 || c >= (int)row.size()) return L"";
    return row[(size_t)c];
}

int GridCols(const GridSheet& sheet) {
    int n = sheet.maxCols;
    for (const auto& row : sheet.rows) n = std::max(n, (int)row.size());
    return n;
}

} // namespace

std::wstring DocView::JsonRowText(int row) const {
    if (row < 0 || row >= (int)json_.rows.size()) return L"";
    const JsonRow& r = json_.rows[(size_t)row];
    if (r.closing) {
        std::wstring close = r.valueType == 4 ? L"}" : L"]";
        if (r.hasComma) close += L",";
        return close;
    }
    std::wstring out;
    if (!r.key.empty()) out += r.key + L": ";
    std::wstring value = r.value;
    if (r.container) {
        value = r.valueType == 4 ? L"{" : L"[";
        if (!r.expanded) {
            value += r.valueType == 4 ? L"…}" : L"…]";
            if (r.hasComma) value += L",";
        }
    } else if (r.hasComma) {
        value += L",";
    }
    out += value;
    return out;
}

bool DocView::ReadSelLinearHit(float sx, float sy, int& row, int& col) {
    if (!doc_ && !sourceMode_) return false;
    row = col = 0;
    if (sourceMode_) {
        if (!source_.built) BuildSource();
        if (source_.built) {
            float z0 = (float)zoom_;
            float gutter0 = 60.0f * z0;
            float avail = std::max(32.0f, PageWidth() - gutter0 - 24.0f);
            BuildSourceRows(avail);
        }
        if (source_.rows.empty()) return false;
        float z = (float)zoom_;
        float lineH = 19.0f * z;
        float gutter = 60.0f * z;
        float font = 13.0f * z;
        float cell = std::max(1.0f, font * 0.62f);
        int r = (int)std::floor((sy - 16.0f + scrollY_) / std::max(1.0f, lineH));
        r = std::clamp(r, 0, (int)source_.rows.size() - 1);
        const std::wstring& text = source_.rows[(size_t)r];
        float x0 = gutter + 12.0f * z;
        int c = (int)std::lround((sx - x0) / cell);
        row = r;
        col = std::clamp(c, 0, (int)text.size());
        return true;
    }
    if (!doc_) return false;
    if (doc_->kind == DocKind::Json) {
        if (!json_.built) BuildJson();
        if (json_.rows.empty()) return false;
        float z = (float)zoom_;
        float rowH = 24.0f * z;
        float font = 13.0f * z;
        float indent = 18.0f * z;
        float cell = std::max(1.0f, font * 0.62f);
        int r = (int)std::floor((sy - 16.0f + scrollY_) / std::max(1.0f, rowH));
        r = std::clamp(r, 0, (int)json_.rows.size() - 1);
        const JsonRow& jr = json_.rows[(size_t)r];
        std::wstring text = JsonRowText(r);
        float x0 = 16.0f + jr.depth * indent - scrollX_ + (jr.container ? 14.0f * z : 2.0f * z);
        int c = (int)std::lround((sx - x0) / cell);
        row = r;
        col = std::clamp(c, 0, (int)text.size());
        return true;
    }
    if (doc_->kind == DocKind::Csv || doc_->kind == DocKind::Xlsx || doc_->kind == DocKind::Xls) {
        if (doc_->grid.sheets.empty()) return false;
        int s = std::min(grid_.sheet, (int)doc_->grid.sheets.size() - 1);
        const auto& sheet = doc_->grid.sheets[(size_t)s];
        float z = (float)zoom_;
        float numW = 52.0f * z;
        float headerH = 30.0f * z;
        float tabH = doc_->grid.sheets.size() > 1 ? 30.0f * z : 0;
        float bodyH = heightDip() - tabH;
        if (sx <= numW || sy <= headerH || sy >= bodyH) return false;
        float cx = numW - scrollX_;
        int cFound = -1;
        int cols = GridCols(sheet);
        for (int c = 0; c < cols; c++) {
            float cw = c < (int)grid_.colWidths[s].size() ? grid_.colWidths[s][c] * z : 84.0f * z;
            if (sx >= cx && sx < cx + cw) { cFound = c; break; }
            cx += cw;
        }
        float ry = headerH - scrollY_;
        int rFound = -1;
        for (int r = 1; r < (int)sheet.rows.size(); r++) {
            float rh = r < (int)grid_.rowHeights[s].size() ? grid_.rowHeights[s][r] * z : 27.0f * z;
            if (sy >= ry && sy < ry + rh) { rFound = r; break; }
            ry += rh;
        }
        if (cFound < 0 || rFound < 0) return false;
        row = rFound;
        col = cFound;
        return true;
    }
    return false;
}

bool DocView::ReadSelLinearRects(std::vector<DRect>& rects) const {
    rects.clear();
    if (!readSel_.active || !readSel_.linear) return false;
    const int r0 = std::min(readSel_.ab, readSel_.fb);
    const int r1 = std::max(readSel_.ab, readSel_.fb);
    bool forward = (readSel_.ab < readSel_.fb) || (readSel_.ab == readSel_.fb && readSel_.ap <= readSel_.fp);
    if (readSel_.linear == 1) {
        if (source_.rows.empty()) return false;
        float z = (float)zoom_;
        float lineH = 19.0f * z;
        float gutter = 60.0f * z;
        float font = 13.0f * z;
        float cell = std::max(1.0f, font * 0.62f);
        float x0 = gutter + 12.0f * z;
        int first = std::max(r0, (int)std::floor((scrollY_ - 16.0f) / std::max(1.0f, lineH)) - 1);
        int last = std::min(r1, first + (int)(heightDip() / std::max(1.0f, lineH)) + 3);
        first = std::clamp(first, 0, (int)source_.rows.size() - 1);
        last = std::clamp(last, first, (int)source_.rows.size() - 1);
        for (int r = first; r <= last; r++) {
            const std::wstring& text = source_.rows[(size_t)r];
            int len = (int)text.size();
            int start = (r == r0) ? (forward ? std::clamp(readSel_.ap, 0, len) : std::clamp(readSel_.fp, 0, len)) : 0;
            int end = (r == r1) ? (forward ? std::clamp(readSel_.fp, 0, len) : std::clamp(readSel_.ap, 0, len)) : len;
            if (end <= start) continue;
            auto prefixWidth = [&](int to) {
                float w = 0;
                for (int i = 0; i < to && i < len; i++) w += (text[(size_t)i] > 0x7F ? 2.0f : 1.0f) * cell;
                return w;
            };
            float px0 = x0 + prefixWidth(start);
            float px1 = x0 + prefixWidth(end);
            float py = 16.0f + r * lineH - scrollY_;
            rects.push_back({ px0, py, px1 - px0, lineH });
        }
        return !rects.empty();
    }
    if (readSel_.linear == 2) {
        if (json_.rows.empty()) return false;
        float z = (float)zoom_;
        float rowH = 24.0f * z;
        float font = 13.0f * z;
        float indent = 18.0f * z;
        float cell = std::max(1.0f, font * 0.62f);
        int first = std::max(r0, (int)std::floor((scrollY_ - 16.0f) / std::max(1.0f, rowH)) - 1);
        int last = std::min(r1, first + (int)(heightDip() / std::max(1.0f, rowH)) + 3);
        first = std::clamp(first, 0, (int)json_.rows.size() - 1);
        last = std::clamp(last, first, (int)json_.rows.size() - 1);
        for (int r = first; r <= last; r++) {
            const JsonRow& jr = json_.rows[(size_t)r];
            std::wstring text = JsonRowText(r);
            int len = (int)text.size();
            int start = (r == r0) ? (forward ? std::clamp(readSel_.ap, 0, len) : std::clamp(readSel_.fp, 0, len)) : 0;
            int end = (r == r1) ? (forward ? std::clamp(readSel_.fp, 0, len) : std::clamp(readSel_.ap, 0, len)) : len;
            if (end <= start) continue;
            auto widthTo = [&](int to) {
                float w = 0;
                for (int i = 0; i < to && i < len; i++) w += (text[(size_t)i] > 0x7F ? 2.0f : 1.0f) * cell;
                return w;
            };
            float bx = 16.0f + jr.depth * indent - scrollX_ + (jr.container ? 14.0f * z : 2.0f * z);
            float py = 16.0f + r * rowH - scrollY_;
            rects.push_back({ bx + widthTo(start), py, widthTo(end) - widthTo(start), rowH });
        }
        return !rects.empty();
    }
    if (readSel_.linear == 3 && doc_) {
        if (doc_->grid.sheets.empty()) return false;
        int s = std::min(grid_.sheet, (int)doc_->grid.sheets.size() - 1);
        const auto& sheet = doc_->grid.sheets[(size_t)s];
        float z = (float)zoom_;
        float numW = 52.0f * z;
        float headerH = 30.0f * z;
        float tabH = doc_->grid.sheets.size() > 1 ? 30.0f * z : 0;
        float bodyH = heightDip() - tabH;
        int cr0 = std::min(readSel_.ab, readSel_.fb);
        int cr1 = std::max(readSel_.ab, readSel_.fb);
        int cc0 = std::min(readSel_.ap, readSel_.fp);
        int cc1 = std::max(readSel_.ap, readSel_.fp);
        int cols = GridCols(sheet);
        cc0 = std::max(0, cc0);
        cc1 = std::min(cols - 1, cc1);
        cr0 = std::max(1, cr0);
        cr1 = std::min((int)sheet.rows.size() - 1, cr1);
        if (cc0 > cc1 || cr0 > cr1) return false;
        std::vector<float> colX((size_t)cols, 0);
        float cx = numW - scrollX_;
        for (int c = 0; c < cols; c++) {
            colX[(size_t)c] = cx;
            cx += c < (int)grid_.colWidths[s].size() ? grid_.colWidths[s][c] * z : 84.0f * z;
        }
        float ry = headerH - scrollY_;
        for (int r = 1; r < (int)sheet.rows.size(); r++) {
            float rh = r < (int)grid_.rowHeights[s].size() ? grid_.rowHeights[s][r] * z : 27.0f * z;
            if (r >= cr0 && r <= cr1 && ry + rh >= headerH && ry <= bodyH) {
                for (int c = cc0; c <= cc1; c++) {
                    float cw = c < (int)grid_.colWidths[s].size() ? grid_.colWidths[s][c] * z : 84.0f * z;
                    float px = colX[(size_t)c];
                    if (px + cw < numW || px > PageWidth()) continue;
                    rects.push_back({ px, ry, cw, rh });
                }
            }
            if (r > cr1 || ry > bodyH) break;
            ry += rh;
        }
        return !rects.empty();
    }
    return false;
}

std::wstring DocView::ReadSelLinearText() const {
    if (!readSel_.active || !readSel_.linear) return L"";
    const int r0 = std::min(readSel_.ab, readSel_.fb);
    const int r1 = std::max(readSel_.ab, readSel_.fb);
    std::wstring out;
    if (readSel_.linear == 1) {
        for (int r = r0; r <= r1 && r < (int)source_.rows.size(); r++) {
            const std::wstring& text = source_.rows[(size_t)r];
            int len = (int)text.size();
            int start = (r == r0) ? ((readSel_.ab <= readSel_.fb) ? std::clamp(readSel_.ap, 0, len) : std::clamp(readSel_.fp, 0, len)) : 0;
            int end = (r == r1) ? ((readSel_.ab <= readSel_.fb) ? std::clamp(readSel_.fp, 0, len) : std::clamp(readSel_.ap, 0, len)) : len;
            if (end < start) std::swap(start, end);
            if (r > r0) {
                int prevLine = r - 1 < (int)source_.rowLines.size() ? source_.rowLines[(size_t)(r - 1)] : -1;
                int curLine = r < (int)source_.rowLines.size() ? source_.rowLines[(size_t)r] : -2;
                if (prevLine != curLine) out += L'\n';
            }
            if (end > start) out += text.substr((size_t)start, (size_t)(end - start));
        }
        return out;
    }
    if (readSel_.linear == 2) {
        for (int r = r0; r <= r1 && r < (int)json_.rows.size(); r++) {
            std::wstring text = JsonRowText(r);
            int len = (int)text.size();
            int start = (r == r0) ? ((readSel_.ab <= readSel_.fb) ? std::clamp(readSel_.ap, 0, len) : std::clamp(readSel_.fp, 0, len)) : 0;
            int end = (r == r1) ? ((readSel_.ab <= readSel_.fb) ? std::clamp(readSel_.fp, 0, len) : std::clamp(readSel_.ap, 0, len)) : len;
            if (end < start) std::swap(start, end);
            if (r > r0) out += L'\n';
            if (end > start) out += text.substr((size_t)start, (size_t)(end - start));
        }
        return out;
    }
    if (readSel_.linear == 3 && doc_ && !doc_->grid.sheets.empty()) {
        int s = std::min(grid_.sheet, (int)doc_->grid.sheets.size() - 1);
        const auto& sheet = doc_->grid.sheets[(size_t)s];
        int cr0 = std::min(readSel_.ab, readSel_.fb);
        int cr1 = std::max(readSel_.ab, readSel_.fb);
        int cc0 = std::min(readSel_.ap, readSel_.fp);
        int cc1 = std::max(readSel_.ap, readSel_.fp);
        cr0 = std::max(0, cr0);
        cr1 = std::min((int)sheet.rows.size() - 1, cr1);
        int cols = GridCols(sheet);
        cc0 = std::clamp(cc0, 0, std::max(0, cols - 1));
        cc1 = std::clamp(cc1, 0, std::max(0, cols - 1));
        for (int r = cr0; r <= cr1; r++) {
            if (r > cr0) out += L'\n';
            for (int c = cc0; c <= cc1; c++) {
                if (c > cc0) out += L'\t';
                out += GridCell(sheet, r, c);
            }
        }
        return out;
    }
    return out;
}

bool DocView::HasTextSelection() const {
    return readSel_.active && readSel_.moved;
}

std::wstring DocView::SelectedText() const {
    if (!HasTextSelection()) return L"";
    return ReadSelText();
}

void DocView::SelectAllText() {
    if (!doc_) return;
    ReadSelClear();
    if (sourceMode_) {
        if (!source_.built) BuildSource();
        if (!source_.built) return;
        float z = (float)zoom_;
        float gutter = 60.0f * z;
        float avail = std::max(32.0f, PageWidth() - gutter - 24.0f);
        BuildSourceRows(avail);
        if (source_.rows.empty()) return;
        readSel_.active = readSel_.moved = true;
        readSel_.linear = 1;
        readSel_.ab = readSel_.ap = 0;
        readSel_.fb = (int)source_.rows.size() - 1;
        readSel_.fp = (int)source_.rows.back().size();
        InvalidateAll();
        return;
    }
    if (doc_->kind == DocKind::Json) {
        if (!json_.built) BuildJson();
        if (json_.rows.empty()) return;
        readSel_.active = readSel_.moved = true;
        readSel_.linear = 2;
        readSel_.ab = readSel_.ap = 0;
        readSel_.fb = (int)json_.rows.size() - 1;
        readSel_.fp = (int)JsonRowText(readSel_.fb).size();
        InvalidateAll();
        return;
    }
    if (doc_->kind == DocKind::Csv || doc_->kind == DocKind::Xlsx || doc_->kind == DocKind::Xls) {
        if (doc_->grid.sheets.empty()) return;
        int s = std::min(grid_.sheet, (int)doc_->grid.sheets.size() - 1);
        const auto& sheet = doc_->grid.sheets[(size_t)s];
        if (sheet.rows.size() <= 1) return;
        int cols = GridCols(sheet);
        if (cols <= 0) return;
        readSel_.active = readSel_.moved = true;
        readSel_.linear = 3;
        readSel_.ab = 1;
        readSel_.ap = 0;
        readSel_.fb = (int)sheet.rows.size() - 1;
        readSel_.fp = cols - 1;
        selectedRow_ = 1;
        selectedCol_ = 0;
        InvalidateAll();
        return;
    }
    if (paged_) {
        int firstPage = -1, lastPage = -1, firstCount = 0, lastCount = 0;
        for (int p = 0; p < PageCount(); p++) {
            LoadPageText(p);
            auto it = pageTextCache_.find(p);
            if (it == pageTextCache_.end() || it->second.empty()) continue;
            if (firstPage < 0) { firstPage = p; firstCount = (int)it->second.size(); }
            lastPage = p;
            lastCount = (int)it->second.size();
        }
        if (firstPage < 0) return;
        readSel_.active = readSel_.moved = true;
        readSel_.paged = true;
        readSel_.linear = 0;
        readSel_.apage = readSel_.fpage = firstPage;
        readSel_.achar = 0;
        readSel_.fpage = lastPage;
        readSel_.fchar = std::max(0, lastCount - 1);
        (void)firstCount;
        InvalidateAll();
        return;
    }
    SelectAllRichText();
}

bool DocView::CanReadText() const {
    if (!doc_ || errorMessage_.size() > 0) return false;
    if (doc_->kind == DocKind::Image) return false;
    if (doc_->kind == DocKind::Csv || doc_->kind == DocKind::Xlsx || doc_->kind == DocKind::Xls)
        return !doc_->grid.sheets.empty();
    return true;
}

std::wstring DocView::SpeechText() {
    if (!doc_) return L"";
    std::wstring selected = SelectedText();
    if (!selected.empty()) return selected;
    if (sourceMode_) return doc_->text;
    if (doc_->kind == DocKind::Json) return PrettyJson(doc_->json);
    if (doc_->kind == DocKind::Csv || doc_->kind == DocKind::Xlsx || doc_->kind == DocKind::Xls) {
        if (doc_->grid.sheets.empty()) return L"";
        int s = std::min(grid_.sheet, (int)doc_->grid.sheets.size() - 1);
        const auto& sheet = doc_->grid.sheets[(size_t)s];
        int cols = GridCols(sheet);
        std::wstring out;
        for (int r = 0; r < (int)sheet.rows.size(); r++) {
            if (r > 0) out += L'\n';
            for (int c = 0; c < cols; c++) {
                if (c > 0) out += L'\t';
                out += GridCell(sheet, r, c);
            }
        }
        return out;
    }
    if (paged_) {
        std::wstring out;
        for (int p = 0; p < PageCount(); p++) {
            LoadPageText(p);
            auto it = pageTextCache_.find(p);
            if (it == pageTextCache_.end() || it->second.empty()) continue;
            if (!out.empty()) out += L'\n';
            for (const auto& c : it->second) out += c.ch;
        }
        return out;
    }
    return BlocksPlainText(doc_->blocks);
}
