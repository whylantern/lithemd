#include "xml.h"
#include "common.h"
#include "../vendor/pugixml/pugixml.hpp"
#include <cwctype>

std::wstring XmlNode::LocalName() const {
    size_t p = name.find(L':');
    return p == std::wstring::npos ? name : name.substr(p + 1);
}
bool XmlNode::Is(const std::wstring& local) const { return LocalName() == local; }
const XmlNode* XmlNode::Child(const std::wstring& local) const {
    for (auto& c : children) if (c->Is(local)) return c.get();
    return nullptr;
}
std::vector<const XmlNode*> XmlNode::Children(const std::wstring& local) const {
    std::vector<const XmlNode*> out;
    for (auto& c : children) if (c->Is(local)) out.push_back(c.get());
    return out;
}
std::wstring XmlNode::Attr(const std::wstring& n) const {
    for (auto& a : attrs) if (a.first == n) return a.second;
    return L"";
}
std::wstring XmlNode::AttrLocal(const std::wstring& local) const {
    for (auto& a : attrs) {
        size_t p = a.first.find(L':');
        std::wstring ln = p == std::wstring::npos ? a.first : a.first.substr(p + 1);
        if (ln == local) return a.second;
    }
    return L"";
}
std::wstring XmlNode::AllText() const {
    std::wstring out = text;
    for (auto& c : children) out += c->AllText();
    return out;
}

namespace {

constexpr int kMaxXmlDepth = 512;

// Convert pugixml's UTF-8 DOM into LitheMD's existing wide-string DOM so all
// OOXML readers keep their current lookup semantics.
bool CopyXmlNode(const pugi::xml_node& src, XmlNode& dst, int depth) {
    if (depth > kMaxXmlDepth) return false;
    dst.name = WideFromUtf8(src.name());
    for (const auto& attr : src.attributes()) {
        dst.attrs.emplace_back(WideFromUtf8(attr.name()), WideFromUtf8(attr.value()));
    }
    for (const auto& child : src.children()) {
        if (child.type() == pugi::node_element) {
            auto node = std::make_unique<XmlNode>();
            if (!CopyXmlNode(child, *node, depth + 1)) return false;
            dst.children.push_back(std::move(node));
        } else if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata) {
            dst.text += WideFromUtf8(child.value());
        }
    }
    return true;
}

} // namespace

bool ParseXml(const std::wstring& text, XmlNode& root, std::wstring* error) {
    root = XmlNode{};
    std::string utf8 = Utf8FromWide(text);
    if (utf8.size() >= 3 && (unsigned char)utf8[0] == 0xEF &&
        (unsigned char)utf8[1] == 0xBB && (unsigned char)utf8[2] == 0xBF) {
        utf8.erase(0, 3);
    }
    pugi::xml_document doc;
    pugi::xml_parse_result result = doc.load_buffer(
        utf8.data(), utf8.size(),
        pugi::parse_default | pugi::parse_ws_pcdata, pugi::encoding_utf8);
    if (!result) {
        if (error) {
            const char* desc = result.description();
            *error = L"XML 解析失败（位置 " + std::to_wstring((unsigned long long)result.offset) +
                     L"）：" + WideFromUtf8(desc ? desc : "XML error");
        }
        return false;
    }
    pugi::xml_node documentElement = doc.document_element();
    if (!documentElement) {
        if (error) *error = L"缺少 XML 根元素";
        return false;
    }
    if (!CopyXmlNode(documentElement, root, 0)) {
        root = XmlNode{};
        if (error) *error = L"XML 嵌套过深";
        return false;
    }
    return true;
}
