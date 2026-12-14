// Portable text types shared by Core and UI.
// This header must not include any Windows headers.
#pragma once

// Text encoding identifiers. Values are persisted in config.json, so keep the
// numeric assignments stable.
enum class TextEncoding : int {
    Auto = 0,
    Utf8,
    Utf16LE,
    Utf16BE,
    Utf32LE,
    Utf32BE,
    Gb18030,
    Gbk,
    Big5,
    ShiftJis,
    EucKr,
    Windows1252,
    Windows1251,
    Windows1250,
    Latin1,
    Ansi
};

// Document language is used as a hint when ranking legacy encodings.
enum class DocLanguage : int {
    Auto = 0,
    SimplifiedChinese,
    TraditionalChinese,
    Japanese,
    Korean,
    Western
};
