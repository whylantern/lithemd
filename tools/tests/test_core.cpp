// Minimal portable core tests. Build with:
//   g++ -std=c++20 -I src tools/tests/test_core.cpp src/core/text_codec.cpp src/core/edit_session.cpp -o build/test_core.exe
#include "core/edit_session.h"
#include "core/text_codec.h"
#include "core/tutorial_model.h"
#include "core/text_search.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace lithemd::core;

static int failures = 0;

static void Check(bool ok, const char* name) {
    if (!ok) {
        std::printf("FAIL %s\n", name);
        ++failures;
    } else {
        std::printf("ok   %s\n", name);
    }
}

static bool BytesEqual(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    return a == b;
}

int main() {
    const std::wstring sample = L"# 标题\n\nHello 世界 😀\nsecond line\n";

    for (TextEncoding enc : {TextEncoding::Utf8, TextEncoding::Utf16LE, TextEncoding::Utf16BE,
                             TextEncoding::Utf32LE, TextEncoding::Utf32BE}) {
        Bom bom = Bom::None;
        switch (enc) {
            case TextEncoding::Utf8: bom = Bom::Utf8; break;
            case TextEncoding::Utf16LE: bom = Bom::Utf16LE; break;
            case TextEncoding::Utf16BE: bom = Bom::Utf16BE; break;
            case TextEncoding::Utf32LE: bom = Bom::Utf32LE; break;
            case TextEncoding::Utf32BE: bom = Bom::Utf32BE; break;
            default: break;
        }
        auto encoded = EncodeText(sample, enc, bom, Eol::Crlf);
        Check(encoded.ok, "encode ok");
        auto decoded = DecodeText(encoded.bytes, enc);
        Check(decoded.ok, "decode ok");
        Check(decoded.text == NormalizeNewlines(sample), "roundtrip text");
        Check(decoded.bom == bom, "roundtrip bom");
        Check(decoded.eol == Eol::Crlf, "roundtrip eol");
    }

    // No BOM must stay without BOM.
    auto noBom = EncodeText(sample, TextEncoding::Utf8, Bom::None, Eol::Lf);
    Check(noBom.ok && (noBom.bytes.empty() || noBom.bytes[0] != 0xEF), "utf8 no bom");

    // Newline helpers.
    Check(DetectEol(L"a\nb\n") == Eol::Lf, "detect lf");
    Check(DetectEol(L"a\r\nb\r\n") == Eol::Crlf, "detect crlf");
    Check(DetectEol(L"a\rb\r") == Eol::Cr, "detect cr");
    Check(HasMixedEol(L"a\r\nb\n"), "mixed eol");
    Check(!HasMixedEol(L"a\r\nb\r\n"), "uniform eol");
    Check(ApplyEol(L"a\nb", Eol::Crlf) == L"a\r\nb", "apply crlf");
    Check(NormalizeNewlines(L"a\r\nb\rc\nd") == L"a\nb\nc\nd", "normalize eol");

    // EditSession dirty tracking and save.
    EditSession session;
    session.Start(L"C:\\tmp\\a.md", L"one\r\ntwo\r\n", TextEncoding::Utf8, Bom::None,
                  Eol::Crlf, 11, 100);
    Check(session.active() && !session.dirty(), "session clean");
    Check(session.text() == L"one\ntwo\n", "session normalizes");
    Check(!session.SetText(L"one\ntwo\n"), "same text not dirty");
    Check(session.SetText(L"one\ntwo\nthree\n"), "new text dirties");
    Check(session.dirty(), "session dirty");
    auto save = session.Encode(nullptr);
    Check(save.ok, "session encode");
    Check(!save.bytes.empty() && save.bytes[0] == 'o', "session body");
    // CRLF should appear in the encoded body.
    bool hasCrlf = false;
    for (size_t i = 0; i + 1 < save.bytes.size(); ++i) {
        if (save.bytes[i] == '\r' && save.bytes[i + 1] == '\n') hasCrlf = true;
    }
    Check(hasCrlf, "session eol preserved");
    session.MarkSaved(200, save.bytes.size());
    Check(!session.dirty(), "session saved clean");

    // Editable limits.
    Check(EditSession::CheckEditable(0, true) == EditBlockReason::None, "editable small");
    Check(EditSession::CheckEditable(EditSession::MaxFileBytes + 1, true) ==
              EditBlockReason::TooLarge,
          "editable too large");
    Check(EditSession::CheckEditable(10, false) == EditBlockReason::NotWritable,
          "editable read only");

    // Tutorial JSON parsing.
    Tutorial tutorial;
    const std::wstring tutorialJson = LR"({
        "id": "test.tour", "version": 1, "title": "Tour",
        "steps": [
            { "id": "one", "title": "One", "content": "First", "target": "main.open",
              "placement": "bottom", "highlight": true,
              "actions": [ { "kind": "next", "label": "Next" } ] },
            { "id": "two", "title": "Two", "content": "Second" }
        ]
    })";
    Check(ParseTutorial(tutorialJson, tutorial, nullptr), "tutorial parses");
    Check(tutorial.steps.size() == 2, "tutorial step count");
    Check(tutorial.steps[0].target == L"main.open", "tutorial target");
    Check(tutorial.steps[0].actions.size() == 1 &&
              tutorial.steps[0].actions[0].kind == L"next",
          "tutorial action");
    Check(tutorial.steps[1].actions.size() == 1 &&
              tutorial.steps[1].actions[0].kind == L"next",
          "tutorial default action");
    Tutorial bad;
    Check(!ParseTutorial(L"{ not json", bad, nullptr), "tutorial rejects bad json");
    Check(!ParseTutorial(L"{\"id\":\"x\"}", bad, nullptr), "tutorial rejects no steps");

    // Generic paged text search (no OCR): folding, whitespace and page mapping.
    {
        auto makePage = [](const std::wstring& text) {
            std::vector<PagedChar> chars;
            for (wchar_t ch : text) {
                PagedChar c;
                c.ch = ch;
                c.left = c.bottom = 0;
                c.right = c.top = 1;
                chars.push_back(c);
            }
            return chars;
        };
        TextSearchIndex index;
        index.AddPage(0, makePage(L"Hello   World"));
        index.AddPage(1, makePage(L"第二页 hello"));
        index.AddPage(2, makePage(L"   \n\t"));
        auto hello = index.Search(L"hello");
        Check(hello.size() == 2, "search finds case-insensitive matches");
        Check(hello.size() == 2 && hello[0].page == 0 && hello[0].start == 0 && hello[0].count == 5,
              "search maps page and glyph span");
        auto phrase = index.Search(L"helloworld");
        Check(phrase.size() == 1 && phrase[0].page == 0 && phrase[0].count == 13,
              "search ignores whitespace across words");
        auto fullWidth = index.Search(L"ＨＥＬＬＯ");
        Check(fullWidth.size() == 2, "search folds fullwidth latin");
        Check(index.Search(L"   ").empty(), "search ignores empty query");
        Check(index.Search(L"missing").empty(), "search reports no result");
        auto cjk = index.Search(L"第二页");
        Check(cjk.size() == 1 && cjk[0].page == 1, "search finds CJK text");
    }

    if (failures == 0) {
        std::printf("ALL CORE TESTS PASSED\n");
        return 0;
    }
    std::printf("%d FAILURE(S)\n", failures);
    return 1;
}
