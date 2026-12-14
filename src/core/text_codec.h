// Portable text encoding / newline helpers for the editor.
// This module must not depend on Windows headers.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/text_types.h"

namespace lithemd::core {

enum class Eol { Crlf, Lf, Cr };
enum class Bom { None, Utf8, Utf16LE, Utf16BE, Utf32LE, Utf32BE };

// Legacy code page conversion is supplied by the platform layer. Code page
// numbers use the Windows values (936, 950, 932, 949, 1252, ...).
struct LegacyCodec {
    bool (*to_wide)(uint32_t codePage, const uint8_t* data, size_t size,
                    std::wstring& out) = nullptr;
    bool (*from_wide)(uint32_t codePage, const std::wstring& text,
                      std::vector<uint8_t>& out) = nullptr;
};

struct DecodedText {
    bool ok = false;
    std::wstring text;              // newlines normalized to LF
    TextEncoding encoding = TextEncoding::Auto;
    Bom bom = Bom::None;
    Eol eol = Eol::Lf;
    std::wstring error;
};

struct EncodedText {
    bool ok = false;
    std::vector<uint8_t> bytes;
    std::wstring error;
};

// Detect a BOM and the dominant newline style. Does not convert anything.
Bom DetectBom(const std::vector<uint8_t>& bytes, size_t* bomSize = nullptr);
Eol DetectEol(const std::wstring& text, Eol fallback = Eol::Lf);
uint32_t LegacyCodePage(TextEncoding encoding);

// Decode bytes into wide text. requested == Auto means BOM/heuristic.
DecodedText DecodeText(const std::vector<uint8_t>& bytes, TextEncoding requested,
                       const LegacyCodec* legacy = nullptr);

// Encode wide text using the given encoding, BOM and newline style.
// The input may use any newline style; it is normalized before writing.
EncodedText EncodeText(const std::wstring& text, TextEncoding encoding, Bom bom,
                       Eol eol, const LegacyCodec* legacy = nullptr);

// Newline helpers. NormalizeText returns LF-only text.
std::wstring NormalizeNewlines(const std::wstring& text);
std::wstring ApplyEol(const std::wstring& text, Eol eol);
bool HasMixedEol(const std::wstring& text);

// UTF conversion helpers. Return false on invalid input.
bool Utf8ToWide(const uint8_t* data, size_t size, std::wstring& out);
bool WideToUtf8(const std::wstring& text, std::vector<uint8_t>& out);
bool Utf16ToWide(const uint8_t* data, size_t size, bool bigEndian, std::wstring& out);
bool WideToUtf16(const std::wstring& text, bool bigEndian, std::vector<uint8_t>& out);
bool Utf32ToWide(const uint8_t* data, size_t size, bool bigEndian, std::wstring& out);
bool WideToUtf32(const std::wstring& text, bool bigEndian, std::vector<uint8_t>& out);

}  // namespace lithemd::core
