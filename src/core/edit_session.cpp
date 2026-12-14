#include "core/edit_session.h"

#include <algorithm>

namespace lithemd::core {

EditBlockReason EditSession::CheckEditable(uint64_t fileBytes, bool writable) {
    if (!writable) return EditBlockReason::NotWritable;
    if (fileBytes > MaxFileBytes) return EditBlockReason::TooLarge;
    return EditBlockReason::None;
}

void EditSession::Start(std::wstring path, const std::wstring& text, TextEncoding encoding,
                        Bom bom, Eol eol, uint64_t fileBytes, uint64_t writeTime) {
    active_ = true;
    path_ = std::move(path);
    text_ = NormalizeNewlines(text);
    savedText_ = text_;
    encoding_ = encoding;
    bom_ = bom;
    eol_ = eol;
    fileBytes_ = fileBytes;
    writeTime_ = writeTime;
    dirty_ = false;
    externalChanged_ = false;
}

void EditSession::Reset() {
    active_ = false;
    path_.clear();
    text_.clear();
    savedText_.clear();
    encoding_ = TextEncoding::Auto;
    bom_ = Bom::None;
    eol_ = Eol::Lf;
    fileBytes_ = 0;
    writeTime_ = 0;
    dirty_ = false;
    externalChanged_ = false;
}

bool EditSession::SetText(const std::wstring& text) {
    if (!active_) return false;
    std::wstring normalized = NormalizeNewlines(text);
    if (normalized == text_) return false;
    text_ = std::move(normalized);
    bool nextDirty = (text_ != savedText_);
    if (nextDirty == dirty_) return false;
    dirty_ = nextDirty;
    return true;
}

void EditSession::MarkSaved(uint64_t writeTime, uint64_t fileBytes) {
    savedText_ = text_;
    dirty_ = false;
    externalChanged_ = false;
    writeTime_ = writeTime;
    fileBytes_ = fileBytes;
}

EncodedText EditSession::Encode(const LegacyCodec* legacy) const {
    return EncodeText(text_, encoding_, bom_, eol_, legacy);
}

}  // namespace lithemd::core
