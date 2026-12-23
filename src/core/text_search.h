// Portable full-text search over an already extracted paged text layer.
// Matching is case-insensitive for common scripts and ignores whitespace so a
// phrase still matches when the source wraps it across lines or columns.
#pragma once
#include "core/paged_document.h"
#include <string>
#include <vector>

namespace lithemd::core {

struct TextSearchMatch {
    int page = 0;
    int start = 0; // inclusive glyph index in the page's text layer
    int count = 0; // glyph span length, including whitespace inside the match
};

class TextSearchIndex {
public:
    void Clear();
    void AddPage(int page, const std::vector<PagedChar>& chars);
    std::vector<TextSearchMatch> Search(const std::wstring& query) const;
    bool empty() const { return pages_.empty(); }
    size_t pageCount() const { return pages_.size(); }

private:
    struct PageEntry {
        int page = 0;
        std::wstring folded;
        std::vector<int> glyphIndex;
    };
    std::vector<PageEntry> pages_;
};

// Exposed for tests and callers that need the same folding rules.
std::wstring FoldSearchText(const std::wstring& text);

} // namespace lithemd::core