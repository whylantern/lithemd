#include "core/text_codec.h"

#include <algorithm>
#include <cstring>

namespace lithemd::core {
namespace {

void AppendUtf8(std::vector<uint8_t>& out, char32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<uint8_t>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<uint8_t>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<uint8_t>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<uint8_t>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<uint8_t>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<uint8_t>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<uint8_t>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<uint8_t>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<uint8_t>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<uint8_t>(0x80 | (cp & 0x3F)));
    }
}

void AppendUtf16(std::vector<uint8_t>& out, char32_t cp, bool bigEndian) {
    auto put = [&](uint16_t unit) {
        if (bigEndian) {
            out.push_back(static_cast<uint8_t>(unit >> 8));
            out.push_back(static_cast<uint8_t>(unit & 0xFF));
        } else {
            out.push_back(static_cast<uint8_t>(unit & 0xFF));
            out.push_back(static_cast<uint8_t>(unit >> 8));
        }
    };
    if (cp <= 0xFFFF) {
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        put(static_cast<uint16_t>(cp));
    } else {
        cp -= 0x10000;
        put(static_cast<uint16_t>(0xD800 + (cp >> 10)));
        put(static_cast<uint16_t>(0xDC00 + (cp & 0x3FF)));
    }
}

void AppendUtf32(std::vector<uint8_t>& out, char32_t cp, bool bigEndian) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (bigEndian) {
        out.push_back(static_cast<uint8_t>(cp >> 24));
        out.push_back(static_cast<uint8_t>((cp >> 16) & 0xFF));
        out.push_back(static_cast<uint8_t>((cp >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(cp & 0xFF));
    } else {
        out.push_back(static_cast<uint8_t>(cp & 0xFF));
        out.push_back(static_cast<uint8_t>((cp >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>((cp >> 16) & 0xFF));
        out.push_back(static_cast<uint8_t>(cp >> 24));
    }
}

Bom BomForEncoding(TextEncoding encoding) {
    switch (encoding) {
        case TextEncoding::Utf8: return Bom::Utf8;
        case TextEncoding::Utf16LE: return Bom::Utf16LE;
        case TextEncoding::Utf16BE: return Bom::Utf16BE;
        case TextEncoding::Utf32LE: return Bom::Utf32LE;
        case TextEncoding::Utf32BE: return Bom::Utf32BE;
        default: return Bom::None;
    }
}

}  // namespace

Bom DetectBom(const std::vector<uint8_t>& bytes, size_t* bomSize) {
    auto set = [&](Bom b, size_t n) {
        if (bomSize) *bomSize = n;
        return b;
    };
    if (bytes.size() >= 4) {
        if (bytes[0] == 0xFF && bytes[1] == 0xFE && bytes[2] == 0x00 && bytes[3] == 0x00)
            return set(Bom::Utf32LE, 4);
        if (bytes[0] == 0x00 && bytes[1] == 0x00 && bytes[2] == 0xFE && bytes[3] == 0xFF)
            return set(Bom::Utf32BE, 4);
    }
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        return set(Bom::Utf8, 3);
    if (bytes.size() >= 2) {
        if (bytes[0] == 0xFF && bytes[1] == 0xFE) return set(Bom::Utf16LE, 2);
        if (bytes[0] == 0xFE && bytes[1] == 0xFF) return set(Bom::Utf16BE, 2);
    }
    if (bomSize) *bomSize = 0;
    return Bom::None;
}

Eol DetectEol(const std::wstring& text, Eol fallback) {
    size_t crlf = 0, lf = 0, cr = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++crlf;
                ++i;
            } else {
                ++cr;
            }
        } else if (text[i] == L'\n') {
            ++lf;
        }
    }
    if (crlf == 0 && lf == 0 && cr == 0) return fallback;
    if (crlf >= lf && crlf >= cr) return Eol::Crlf;
    if (lf >= cr) return Eol::Lf;
    return Eol::Cr;
}

bool HasMixedEol(const std::wstring& text) {
    size_t crlf = 0, lf = 0, cr = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++crlf;
                ++i;
            } else {
                ++cr;
            }
        } else if (text[i] == L'\n') {
            ++lf;
        }
    }
    int kinds = (crlf ? 1 : 0) + (lf ? 1 : 0) + (cr ? 1 : 0);
    return kinds > 1;
}

std::wstring NormalizeNewlines(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            out.push_back(L'\n');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::wstring ApplyEol(const std::wstring& text, Eol eol) {
    std::wstring normalized = NormalizeNewlines(text);
    if (eol == Eol::Lf) return normalized;
    std::wstring out;
    out.reserve(normalized.size() + normalized.size() / 16);
    for (wchar_t c : normalized) {
        if (c == L'\n') {
            if (eol == Eol::Crlf) {
                out.push_back(L'\r');
                out.push_back(L'\n');
            } else {
                out.push_back(L'\r');
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

uint32_t LegacyCodePage(TextEncoding encoding) {
    switch (encoding) {
        case TextEncoding::Gb18030: return 54936;
        case TextEncoding::Gbk: return 936;
        case TextEncoding::Big5: return 950;
        case TextEncoding::ShiftJis: return 932;
        case TextEncoding::EucKr: return 949;
        case TextEncoding::Windows1252: return 1252;
        case TextEncoding::Windows1251: return 1251;
        case TextEncoding::Windows1250: return 1250;
        case TextEncoding::Latin1: return 28591;
        case TextEncoding::Ansi: return 0;
        default: return 0;
    }
}

bool Utf8ToWide(const uint8_t* data, size_t size, std::wstring& out) {
    out.clear();
    out.reserve(size);
    size_t i = 0;
    while (i < size) {
        uint8_t b = data[i++];
        char32_t cp = 0;
        int extra = 0;
        if (b < 0x80) {
            cp = b;
        } else if ((b & 0xE0) == 0xC0) {
            cp = b & 0x1F;
            extra = 1;
        } else if ((b & 0xF0) == 0xE0) {
            cp = b & 0x0F;
            extra = 2;
        } else if ((b & 0xF8) == 0xF0) {
            cp = b & 0x07;
            extra = 3;
        } else {
            return false;
        }
        if (i + static_cast<size_t>(extra) > size) return false;
        for (int k = 0; k < extra; ++k) {
            uint8_t c = data[i++];
            if ((c & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (c & 0x3F);
        }
        if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) ||
            (extra == 3 && cp < 0x10000))
            return false;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return true;
}

bool WideToUtf8(const std::wstring& text, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t cp = static_cast<char32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size()) {
            char32_t low = static_cast<char32_t>(text[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            } else {
                cp = 0xFFFD;
            }
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;
        }
        AppendUtf8(out, cp);
    }
    return true;
}

bool Utf16ToWide(const uint8_t* data, size_t size, bool bigEndian, std::wstring& out) {
    if (size % 2 != 0) return false;
    out.clear();
    out.reserve(size / 2);
    auto get = [&](size_t i) -> uint16_t {
        if (bigEndian) return static_cast<uint16_t>((data[i] << 8) | data[i + 1]);
        return static_cast<uint16_t>((data[i + 1] << 8) | data[i]);
    };
    for (size_t i = 0; i < size; i += 2) {
        uint16_t unit = get(i);
        if (unit >= 0xD800 && unit <= 0xDBFF) {
            if (i + 3 >= size) return false;
            uint16_t low = get(i + 2);
            if (low < 0xDC00 || low > 0xDFFF) return false;
            char32_t cp = 0x10000 + ((static_cast<char32_t>(unit) - 0xD800) << 10) +
                          (low - 0xDC00);
            out.push_back(static_cast<wchar_t>(0xD800 + ((cp - 0x10000) >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + ((cp - 0x10000) & 0x3FF)));
            i += 2;
        } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
            return false;
        } else {
            out.push_back(static_cast<wchar_t>(unit));
        }
    }
    return true;
}

bool WideToUtf16(const std::wstring& text, bool bigEndian, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(text.size() * 2);
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t cp = static_cast<char32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size()) {
            char32_t low = static_cast<char32_t>(text[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            } else {
                cp = 0xFFFD;
            }
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;
        }
        AppendUtf16(out, cp, bigEndian);
    }
    return true;
}

bool Utf32ToWide(const uint8_t* data, size_t size, bool bigEndian, std::wstring& out) {
    if (size % 4 != 0) return false;
    out.clear();
    out.reserve(size / 4);
    for (size_t i = 0; i < size; i += 4) {
        uint32_t cp = 0;
        if (bigEndian) {
            cp = (static_cast<uint32_t>(data[i]) << 24) |
                 (static_cast<uint32_t>(data[i + 1]) << 16) |
                 (static_cast<uint32_t>(data[i + 2]) << 8) | data[i + 3];
        } else {
            cp = (static_cast<uint32_t>(data[i + 3]) << 24) |
                 (static_cast<uint32_t>(data[i + 2]) << 16) |
                 (static_cast<uint32_t>(data[i + 1]) << 8) | data[i];
        }
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return true;
}

bool WideToUtf32(const std::wstring& text, bool bigEndian, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(text.size() * 4);
    for (size_t i = 0; i < text.size(); ++i) {
        char32_t cp = static_cast<char32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size()) {
            char32_t low = static_cast<char32_t>(text[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            } else {
                cp = 0xFFFD;
            }
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;
        }
        AppendUtf32(out, cp, bigEndian);
    }
    return true;
}

DecodedText DecodeText(const std::vector<uint8_t>& bytes, TextEncoding requested,
                       const LegacyCodec* legacy) {
    DecodedText result;
    size_t bomSize = 0;
    Bom bom = DetectBom(bytes, &bomSize);
    TextEncoding encoding = requested;
    if (encoding == TextEncoding::Auto) {
        switch (bom) {
            case Bom::Utf8: encoding = TextEncoding::Utf8; break;
            case Bom::Utf16LE: encoding = TextEncoding::Utf16LE; break;
            case Bom::Utf16BE: encoding = TextEncoding::Utf16BE; break;
            case Bom::Utf32LE: encoding = TextEncoding::Utf32LE; break;
            case Bom::Utf32BE: encoding = TextEncoding::Utf32BE; break;
            default: encoding = TextEncoding::Auto; break;
        }
    }

    const uint8_t* data = bytes.data() + bomSize;
    size_t size = bytes.size() - bomSize;
    bool ok = false;
    if (encoding == TextEncoding::Auto) {
        // Prefer strict UTF-8. Fall back to GB18030 when a legacy callback is
        // available, matching the Chinese-first product default.
        if (Utf8ToWide(data, size, result.text)) {
            encoding = TextEncoding::Utf8;
            bom = Bom::None;
            ok = true;
        } else if (legacy && legacy->to_wide) {
            if (legacy->to_wide(54936, data, size, result.text)) {
                encoding = TextEncoding::Gb18030;
                bom = Bom::None;
                ok = true;
            }
        }
        if (!ok) {
            result.error = L"unable to detect text encoding";
            return result;
        }
    } else {
        switch (encoding) {
            case TextEncoding::Utf8:
                ok = Utf8ToWide(data, size, result.text);
                break;
            case TextEncoding::Utf16LE:
                ok = Utf16ToWide(data, size, false, result.text);
                break;
            case TextEncoding::Utf16BE:
                ok = Utf16ToWide(data, size, true, result.text);
                break;
            case TextEncoding::Utf32LE:
                ok = Utf32ToWide(data, size, false, result.text);
                break;
            case TextEncoding::Utf32BE:
                ok = Utf32ToWide(data, size, true, result.text);
                break;
            default:
                if (legacy && legacy->to_wide) {
                    ok = legacy->to_wide(LegacyCodePage(encoding), data, size, result.text);
                }
                break;
        }
    }

    if (!ok) {
        result.error = L"text decoding failed";
        return result;
    }

    result.ok = true;
    result.encoding = encoding;
    // Only report the BOM when it matches the selected encoding.
    result.bom = (bom == BomForEncoding(encoding)) ? bom : Bom::None;
    result.eol = DetectEol(result.text);
    result.text = NormalizeNewlines(result.text);
    result.text.erase(std::remove(result.text.begin(), result.text.end(), L'\0'),
                      result.text.end());
    return result;
}

EncodedText EncodeText(const std::wstring& text, TextEncoding encoding, Bom bom, Eol eol,
                       const LegacyCodec* legacy) {
    EncodedText result;
    if (encoding == TextEncoding::Auto) encoding = TextEncoding::Utf8;
    std::wstring normalized = ApplyEol(text, eol);

    auto appendBom = [&](Bom b) {
        switch (b) {
            case Bom::Utf8: result.bytes.insert(result.bytes.end(), {0xEF, 0xBB, 0xBF}); break;
            case Bom::Utf16LE: result.bytes.insert(result.bytes.end(), {0xFF, 0xFE}); break;
            case Bom::Utf16BE: result.bytes.insert(result.bytes.end(), {0xFE, 0xFF}); break;
            case Bom::Utf32LE:
                result.bytes.insert(result.bytes.end(), {0xFF, 0xFE, 0x00, 0x00});
                break;
            case Bom::Utf32BE:
                result.bytes.insert(result.bytes.end(), {0x00, 0x00, 0xFE, 0xFF});
                break;
            default: break;
        }
    };

    Bom effectiveBom = (bom == BomForEncoding(encoding)) ? bom : Bom::None;
    std::vector<uint8_t> body;
    bool ok = false;
    switch (encoding) {
        case TextEncoding::Utf8:
        case TextEncoding::Auto:
            ok = WideToUtf8(normalized, body);
            break;
        case TextEncoding::Utf16LE:
            ok = WideToUtf16(normalized, false, body);
            break;
        case TextEncoding::Utf16BE:
            ok = WideToUtf16(normalized, true, body);
            break;
        case TextEncoding::Utf32LE:
            ok = WideToUtf32(normalized, false, body);
            break;
        case TextEncoding::Utf32BE:
            ok = WideToUtf32(normalized, true, body);
            break;
        default:
            if (legacy && legacy->from_wide) {
                ok = legacy->from_wide(LegacyCodePage(encoding), normalized, body);
            }
            break;
    }
    if (!ok) {
        result.error = L"text encoding failed";
        return result;
    }
    result.bytes.reserve(body.size() + 4);
    appendBom(effectiveBom);
    result.bytes.insert(result.bytes.end(), body.begin(), body.end());
    result.ok = true;
    return result;
}

}  // namespace lithemd::core
