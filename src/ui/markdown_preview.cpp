#include "ui/markdown_preview.h"

#include "common.h"
#include "document.h"
#include "docmodel.h"
#include "markdown.h"

#include <chrono>

namespace lithemd::ui {

std::unique_ptr<Document> BuildMarkdownPreview(const std::wstring& text,
                                               const std::wstring& baseDir) {
    auto started = std::chrono::steady_clock::now();
    auto doc = std::make_unique<Document>();
    doc->kind = DocKind::Markdown;
    doc->text = NormalizeNewlines(text);
    doc->title = L"预览";
    doc->subtitle = L"Markdown";
    doc->sourceAllowed = true;
    doc->sourceDefault = false;
    doc->lines = CountLines(doc->text);
    doc->size = doc->text.size();
    doc->eol = lithemd::core::DetectEol(text);

    MarkdownContext ctx;
    ctx.baseDir = baseDir;
    AppendMarkdownToDocument(*doc, doc->text, ctx);
    doc->meta = std::to_wstring(doc->blocks.size()) + L" 个块";
    doc->renderMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    return doc;
}

}  // namespace lithemd::ui
