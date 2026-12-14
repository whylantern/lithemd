#pragma once
#include <memory>
#include <string>

struct Document;

namespace lithemd::ui {

// Builds a read-only Markdown Document from text without touching the file
// system. Relative resource paths use baseDir only for later rendering.
std::unique_ptr<Document> BuildMarkdownPreview(const std::wstring& text,
                                               const std::wstring& baseDir);

}  // namespace lithemd::ui
