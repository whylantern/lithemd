// PDF rendering through the open-source PDFium engine (BSD licence), embedded
// into the executable as an RCDATA resource. No .NET dependency.
#pragma once
#include <string>
#include <vector>
#include <memory>
#include <cstdint>
#include "core/paged_document.h"

class PdfDocument : public PagedDocument {
public:
    PdfDocument();
    ~PdfDocument();
    PdfDocument(const PdfDocument&) = delete;
    PdfDocument& operator=(const PdfDocument&) = delete;

    bool Load(const std::wstring& path, std::wstring& error);
    int PageCount() const override;
    bool PageSize(int index, float& width, float& height) const override;
    bool PageText(int index, std::vector<PagedChar>& chars) override;
    bool RenderPage(int index, int targetWidth, std::vector<uint8_t>& png,
                    std::wstring& error) override;
    bool passwordProtected() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
