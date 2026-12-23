// Generic paged-document contract shared by every paged format.
// No Windows or UI types belong here; format loaders implement this interface
// so the reader UI never needs to special-case a particular file kind.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct PagedChar {
    float left = 0, top = 0, right = 0, bottom = 0;
    wchar_t ch = 0;
};

class PagedDocument {
public:
    virtual ~PagedDocument() = default;

    virtual int PageCount() const = 0;
    virtual bool PageSize(int index, float& width, float& height) const = 0;
    // Extracts the existing text layer only. Scanned/image-only pages return
    // true with no glyphs; the reader never performs OCR.
    virtual bool PageText(int index, std::vector<PagedChar>& chars) = 0;
    virtual bool RenderPage(int index, int targetWidth, std::vector<uint8_t>& png,
                            std::wstring& error) = 0;
};