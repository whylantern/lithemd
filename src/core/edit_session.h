// Editor session state. Pure C++: no file system and no Windows headers.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/text_codec.h"

namespace lithemd::core {

enum class EditBlockReason {
    None = 0,
    MissingPath,
    TooLarge,
    NotWritable
};

class EditSession {
public:
    static constexpr uint64_t MaxFileBytes = 8ull * 1024 * 1024;
    static constexpr uint64_t MaxAutoPreviewBytes = 2ull * 1024 * 1024;

    static EditBlockReason CheckEditable(uint64_t fileBytes, bool writable);

    // Start a session from an already decoded document. Text may use any
    // newline style; it is normalized to LF internally.
    void Start(std::wstring path, const std::wstring& text, TextEncoding encoding,
               Bom bom, Eol eol, uint64_t fileBytes, uint64_t writeTime);

    void Reset();

    bool active() const { return active_; }
    bool dirty() const { return dirty_; }
    const std::wstring& path() const { return path_; }
    const std::wstring& text() const { return text_; }
    const std::wstring& savedText() const { return savedText_; }
    TextEncoding encoding() const { return encoding_; }
    Bom bom() const { return bom_; }
    Eol eol() const { return eol_; }
    uint64_t fileBytes() const { return fileBytes_; }
    uint64_t writeTime() const { return writeTime_; }
    bool externalChanged() const { return externalChanged_; }
    bool autoPreview() const { return text_.size() <= MaxAutoPreviewBytes; }

    // Returns true when the dirty flag changed.
    bool SetText(const std::wstring& text);
    void MarkSaved(uint64_t writeTime, uint64_t fileBytes);

    void SetExternalChanged(bool changed) { externalChanged_ = changed; }

    // Encode the current text with the original encoding/BOM/newline style.
    EncodedText Encode(const LegacyCodec* legacy) const;

private:
    bool active_ = false;
    std::wstring path_;
    std::wstring text_;       // LF-normalized editor text
    std::wstring savedText_;  // LF-normalized last saved text
    TextEncoding encoding_ = TextEncoding::Auto;
    Bom bom_ = Bom::None;
    Eol eol_ = Eol::Lf;
    uint64_t fileBytes_ = 0;
    uint64_t writeTime_ = 0;
    bool dirty_ = false;
    bool externalChanged_ = false;
};

}  // namespace lithemd::core
