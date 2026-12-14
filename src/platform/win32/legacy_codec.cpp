#include "platform/win32/legacy_codec.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <climits>
#include <vector>

namespace lithemd::platform {
namespace {

bool ToWide(uint32_t codePage, const uint8_t* data, size_t size, std::wstring& out) {
    out.clear();
    if (!data || size == 0) return true;
    UINT cp = codePage == 0 ? CP_ACP : codePage;
    if (size > static_cast<size_t>(INT_MAX)) return false;
    int inLen = static_cast<int>(size);
    int need = MultiByteToWideChar(cp, 0, reinterpret_cast<const char*>(data), inLen,
                                   nullptr, 0);
    if (need <= 0) return false;
    out.resize(static_cast<size_t>(need));
    int written = MultiByteToWideChar(cp, 0, reinterpret_cast<const char*>(data), inLen,
                                      out.data(), need);
    if (written <= 0) {
        out.clear();
        return false;
    }
    out.resize(static_cast<size_t>(written));
    return true;
}

bool FromWide(uint32_t codePage, const std::wstring& text, std::vector<uint8_t>& out) {
    out.clear();
    if (text.empty()) return true;
    UINT cp = codePage == 0 ? CP_ACP : codePage;
    if (text.size() > static_cast<size_t>(INT_MAX)) return false;
    int inLen = static_cast<int>(text.size());
    BOOL usedDefault = FALSE;
    int need = WideCharToMultiByte(cp, 0, text.data(), inLen, nullptr, 0, nullptr,
                                   &usedDefault);
    if (need <= 0) return false;
    out.resize(static_cast<size_t>(need));
    int written = WideCharToMultiByte(cp, 0, text.data(), inLen,
                                      reinterpret_cast<char*>(out.data()), need, nullptr,
                                      &usedDefault);
    if (written <= 0) {
        out.clear();
        return false;
    }
    out.resize(static_cast<size_t>(written));
    return true;
}

}  // namespace

const core::LegacyCodec& LegacyCodec() {
    static const core::LegacyCodec codec{ToWide, FromWide};
    return codec;
}

}  // namespace lithemd::platform
