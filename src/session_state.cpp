#include "session_state.h"
#include "common.h"
#include "json.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

bool ReadObjectNumber(const JNode& node, const wchar_t* key, double& out) {
    const JNode* value = node.Get(key);
    if (!value) return false;
    if (value->kind == JKind::Number) {
        if (!std::isfinite(value->number)) return false;
        out = value->number;
        return true;
    }
    if (value->kind == JKind::String) {
        wchar_t* end = nullptr;
        double parsed = wcstod(value->str.c_str(), &end);
        if (end && end != value->str.c_str() && *end == 0 && std::isfinite(parsed)) {
            out = parsed;
            return true;
        }
    }
    return false;
}

int RoundClamped(double value, int lo, int hi) {
    if (!std::isfinite(value)) return lo;
    if (value <= (double)lo) return lo;
    if (value >= (double)hi) return hi;
    return (int)std::lround(value);
}

bool ReadObjectBool(const JNode& node, const wchar_t* key, bool& out) {
    const JNode* value = node.Get(key);
    if (!value) return false;
    if (value->kind == JKind::Bool) { out = value->boolean; return true; }
    if (value->kind == JKind::Number) {
        if (!std::isfinite(value->number)) return false;
        out = value->number != 0;
        return true;
    }
    if (value->kind == JKind::String) {
        std::wstring v = ToLower(value->str);
        if (v == L"true" || v == L"1") { out = true; return true; }
        if (v == L"false" || v == L"0") { out = false; return true; }
    }
    return false;
}

bool ReadViewState(const JNode& node, SessionViewState& out) {
    if (node.kind != JKind::Object) return false;
    double scroll = 0;
    if (ReadObjectNumber(node, L"scroll", scroll)) out.scroll = std::clamp(scroll, 0.0, 1.0);
    double fit = 0;
    if (ReadObjectNumber(node, L"fit", fit)) out.fit = RoundClamped(fit, 0, 3);
    ReadObjectBool(node, L"twoPage", out.twoPage);
    ReadObjectBool(node, L"source", out.source);
    return true;
}

std::wstring FormatDouble(double value) {
    wchar_t buf[40];
    swprintf(buf, 40, L"%.6f", std::isfinite(value) ? value : 0.0);
    return buf;
}

} // namespace

SessionState SessionState::Load(const std::wstring& filePath) {
    SessionState result;
    std::vector<uint8_t> bytes;
    if (filePath.empty() || !FileExists(filePath)) return result;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(filePath.c_str(), GetFileExInfoStandard, &fad)) return result;
    uint64_t fileSize = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
    if (fileSize > 4ull * 1024 * 1024 || !ReadFileBytes(filePath, bytes)) return result;
    std::wstring encoding;
    std::wstring text = DecodeBytes(bytes, encoding);
    JNode root;
    if (!ParseJson(text, root) || root.kind != JKind::Object) return result;
    double active = -1;
    if (ReadObjectNumber(root, L"active", active))
        result.active = RoundClamped(active, -1, (int)MaxTabs - 1);
    if (const JNode* tabs = root.Get(L"tabs"); tabs && tabs->kind == JKind::Array) {
        for (const auto& item : tabs->items) {
            if (item.kind != JKind::Object || result.tabs.size() >= MaxTabs) continue;
            const JNode* path = item.Get(L"path");
            if (!path || path->kind != JKind::String || path->str.empty() ||
                path->str.size() > 32768) continue;
            SessionTabState tab;
            tab.path = path->str;
            ReadViewState(item, tab.view);
            result.tabs.push_back(std::move(tab));
        }
    }
    ReadObjectBool(root, L"split", result.split);
    ReadObjectBool(root, L"splitPinned", result.splitPinned);
    if (const JNode* splitPath = root.Get(L"splitPath");
        splitPath && splitPath->kind == JKind::String && splitPath->str.size() <= 32768)
        result.splitPath = splitPath->str;
    if (const JNode* splitView = root.Get(L"splitView")) ReadViewState(*splitView, result.splitView);
    if (result.active < -1 || result.active >= (int)result.tabs.size()) result.active = -1;
    result.valid = true;
    return result;
}

bool SessionState::Save(const std::wstring& filePath) const {
    if (filePath.empty()) return false;
    std::wstring out = L"{\n  \"version\": 1,\n  \"active\": " + std::to_wstring(active) + L",\n";
    out += L"  \"tabs\": [\n";
    for (size_t i = 0; i < tabs.size(); i++) {
        const auto& tab = tabs[i];
        out += L"    { \"path\": " + JsonEscape(tab.path) +
               L", \"scroll\": " + FormatDouble(tab.view.scroll) +
               L", \"fit\": " + std::to_wstring(tab.view.fit) +
               L", \"twoPage\": " + (tab.view.twoPage ? L"true" : L"false") +
               L", \"source\": " + (tab.view.source ? L"true" : L"false") + L" }";
        if (i + 1 < tabs.size()) out += L",";
        out += L"\n";
    }
    out += L"  ],\n";
    out += std::wstring(L"  \"split\": ") + (split ? L"true" : L"false") + L",\n";
    out += std::wstring(L"  \"splitPinned\": ") + (splitPinned ? L"true" : L"false") + L",\n";
    out += L"  \"splitPath\": " + JsonEscape(splitPath) + L",\n";
    out += L"  \"splitView\": { \"scroll\": " + FormatDouble(splitView.scroll) +
           L", \"fit\": " + std::to_wstring(splitView.fit) +
           L", \"twoPage\": " + (splitView.twoPage ? L"true" : L"false") +
           L", \"source\": " + (splitView.source ? L"true" : L"false") + L" }\n";
    out += L"}\n";
    EnsureDir(PathDir(filePath));
    return WriteTextFile(filePath, out);
}
