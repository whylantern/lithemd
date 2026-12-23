#include "core/text_search.h"
#include <algorithm>
#include <cwctype>

namespace lithemd::core {

namespace {

bool IsSearchSpace(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' ||
           ch == 0x00A0 || ch == 0x3000 || ch == 0x200B || ch == 0xFEFF;
}

wchar_t FoldChar(wchar_t ch) {
    // Fold full-width ASCII forms into their regular equivalents first.
    if (ch >= 0xFF01 && ch <= 0xFF5E) ch = (wchar_t)(ch - 0xFEE0);
    std::wint_t low = std::towlower((std::wint_t)ch);
    return low == WEOF ? ch : (wchar_t)low;
}

} // namespace

void TextSearchIndex::Clear() {
    pages_.clear();
}

void TextSearchIndex::AddPage(int page, const std::vector<PagedChar>& chars) {
    PageEntry entry;
    entry.page = page;
    entry.folded.reserve(chars.size());
    entry.glyphIndex.reserve(chars.size());
    for (size_t i = 0; i < chars.size(); ++i) {
        wchar_t ch = chars[i].ch;
        if (ch == 0 || IsSearchSpace(ch)) continue;
        ch = FoldChar(ch);
        if (ch == 0 || IsSearchSpace(ch)) continue;
        entry.folded.push_back(ch);
        entry.glyphIndex.push_back((int)i);
    }
    if (!entry.folded.empty()) pages_.push_back(std::move(entry));
}

std::wstring FoldSearchText(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t ch : text) {
        if (ch == 0 || IsSearchSpace(ch)) continue;
        ch = FoldChar(ch);
        if (ch == 0 || IsSearchSpace(ch)) continue;
        out.push_back(ch);
    }
    return out;
}

std::vector<TextSearchMatch> TextSearchIndex::Search(const std::wstring& query) const {
    std::vector<TextSearchMatch> matches;
    std::wstring needle = FoldSearchText(query);
    if (needle.empty()) return matches;
    for (const auto& page : pages_) {
        size_t pos = 0;
        while (pos + needle.size() <= page.folded.size()) {
            pos = page.folded.find(needle, pos);
            if (pos == std::wstring::npos) break;
            if (pos + needle.size() <= page.glyphIndex.size()) {
                int first = page.glyphIndex[pos];
                int last = page.glyphIndex[pos + needle.size() - 1];
                if (last >= first) {
                    TextSearchMatch match;
                    match.page = page.page;
                    match.start = first;
                    match.count = last - first + 1;
                    matches.push_back(match);
                }
            }
            pos += needle.size();
        }
    }
    std::sort(matches.begin(), matches.end(), [](const TextSearchMatch& a, const TextSearchMatch& b) {
        if (a.page != b.page) return a.page < b.page;
        return a.start < b.start;
    });
    return matches;
}

} // namespace lithemd::core