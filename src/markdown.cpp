#include "markdown.h"
#include "latex.h"
#include "../vendor/md4c/md4c.h"
#include <algorithm>
#include <cwctype>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

std::wstring UnescapeUrl(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'%' && i + 2 < s.size()) {
            auto hv = [](wchar_t c) -> int {
                if (c >= L'0' && c <= L'9') return c - L'0';
                if (c >= L'a' && c <= L'f') return c - L'a' + 10;
                if (c >= L'A' && c <= L'F') return c - L'A' + 10;
                return -1;
            };
            int a = hv(s[i + 1]), b = hv(s[i + 2]);
            if (a >= 0 && b >= 0) {
                out += (wchar_t)((a << 4) | b);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

std::wstring HtmlEntity(const std::wstring& name) {
    if (name == L"amp") return L"&";
    if (name == L"lt") return L"<";
    if (name == L"gt") return L">";
    if (name == L"quot") return L"\"";
    if (name == L"apos") return L"'";
    if (name == L"nbsp") return L" ";
    if (name == L"hellip") return L"…";
    if (name == L"mdash") return L"—";
    if (name == L"ndash") return L"–";
    if (name == L"copy") return L"©";
    if (name == L"reg") return L"®";
    if (name == L"trade") return L"™";
    if (name == L"times") return L"×";
    if (name == L"divide") return L"÷";
    if (name == L"rarr") return L"→";
    if (name == L"larr") return L"←";
    if (name == L"harr") return L"↔";
    if (name == L"le") return L"≤";
    if (name == L"ge") return L"≥";
    if (name == L"ne") return L"≠";
    if (name == L"deg") return L"°";
    if (name == L"middot") return L"·";
    return L"&" + name + L";";
}

std::wstring EmojiFor(const std::wstring& raw) {
    std::wstring name = ToLower(raw);
    static const std::map<std::wstring, std::wstring> table = {
        { L"smile", L"😄" }, { L"grin", L"😁" }, { L"joy", L"😂" }, { L"wink", L"😉" },
        { L"heart", L"❤️" }, { L"broken_heart", L"💔" }, { L"thumbsup", L"👍" }, { L"+1", L"👍" },
        { L"thumbsdown", L"👎" }, { L"-1", L"👎" }, { L"ok_hand", L"👌" }, { L"clap", L"👏" },
        { L"pray", L"🙏" }, { L"wave", L"👋" }, { L"fire", L"🔥" }, { L"star", L"⭐" },
        { L"sparkles", L"✨" }, { L"tada", L"🎉" }, { L"rocket", L"🚀" }, { L"warning", L"⚠️" },
        { L"bulb", L"💡" }, { L"check", L"✅" }, { L"x", L"❌" }, { L"heavy_check_mark", L"✔️" },
        { L"information_source", L"ℹ️" }, { L"question", L"❓" }, { L"exclamation", L"❗" },
        { L"book", L"📖" }, { L"books", L"📚" }, { L"memo", L"📝" }, { L"pushpin", L"📌" },
        { L"link", L"🔗" }, { L"lock", L"🔒" }, { L"key", L"🔑" }, { L"gear", L"⚙️" },
        { L"computer", L"💻" }, { L"package", L"📦" }, { L"chart", L"📊" }, { L"calendar", L"📅" },
        { L"clock", L"🕒" }, { L"zap", L"⚡" }, { L"bug", L"🐛" }, { L"white_check_mark", L"✅" },
        { L"eyes", L"👀" }, { L"thinking", L"🤔" }, { L"100", L"💯" }
    };
    auto it = table.find(name);
    return it == table.end() ? L"" : it->second;
}

std::wstring SuperscriptNumber(const std::wstring& digits) {
    static const wchar_t* map[] = { L"⁰", L"¹", L"²", L"³", L"⁴", L"⁵", L"⁶", L"⁷", L"⁸", L"⁹" };
    std::wstring out;
    for (wchar_t c : digits)
        out += (c >= L'0' && c <= L'9') ? map[c - L'0'] : std::wstring(1, c);
    return out;
}

std::wstring ScriptText(const std::wstring& text, bool superscript) {
    static const wchar_t* supDigits[] = { L"⁰", L"¹", L"²", L"³", L"⁴", L"⁵", L"⁶", L"⁷", L"⁸", L"⁹" };
    static const wchar_t* subDigits[] = { L"₀", L"₁", L"₂", L"₃", L"₄", L"₅", L"₆", L"₇", L"₈", L"₉" };
    static const std::map<wchar_t, std::wstring> supLetters = {
        { L'a', L"ᵃ" }, { L'b', L"ᵇ" }, { L'c', L"ᶜ" }, { L'd', L"ᵈ" }, { L'e', L"ᵉ" },
        { L'f', L"ᶠ" }, { L'g', L"ᵍ" }, { L'h', L"ʰ" }, { L'i', L"ⁱ" }, { L'j', L"ʲ" },
        { L'k', L"ᵏ" }, { L'l', L"ˡ" }, { L'm', L"ᵐ" }, { L'n', L"ⁿ" }, { L'o', L"ᵒ" },
        { L'p', L"ᵖ" }, { L'r', L"ʳ" }, { L's', L"ˢ" }, { L't', L"ᵗ" }, { L'u', L"ᵘ" },
        { L'v', L"ᵛ" }, { L'w', L"ʷ" }, { L'x', L"ˣ" }, { L'y', L"ʸ" }, { L'z', L"ᶻ" },
        { L'A', L"ᴬ" }, { L'B', L"ᴮ" }, { L'D', L"ᴰ" }, { L'E', L"ᴱ" }, { L'G', L"ᴳ" },
        { L'H', L"ᴴ" }, { L'I', L"ᴵ" }, { L'J', L"ᴶ" }, { L'K', L"ᴷ" }, { L'L', L"ᴸ" },
        { L'M', L"ᴹ" }, { L'N', L"ᴺ" }, { L'O', L"ᴼ" }, { L'P', L"ᴾ" }, { L'R', L"ᴿ" },
        { L'T', L"ᵀ" }, { L'U', L"ᵁ" }, { L'V', L"ⱽ" }, { L'W', L"ᵂ" },
        { L'+', L"⁺" }, { L'-', L"⁻" }, { L'=', L"⁼" }, { L'(', L"⁽" }, { L')', L"⁾" }
    };
    static const std::map<wchar_t, std::wstring> subLetters = {
        { L'a', L"ₐ" }, { L'e', L"ₑ" }, { L'h', L"ₕ" }, { L'i', L"ᵢ" }, { L'j', L"ⱼ" },
        { L'k', L"ₖ" }, { L'l', L"ₗ" }, { L'm', L"ₘ" }, { L'n', L"ₙ" }, { L'o', L"ₒ" },
        { L'p', L"ₚ" }, { L'r', L"ᵣ" }, { L's', L"ₛ" }, { L't', L"ₜ" }, { L'u', L"ᵤ" },
        { L'v', L"ᵥ" }, { L'x', L"ₓ" },
        { L'+', L"₊" }, { L'-', L"₋" }, { L'=', L"₌" }, { L'(', L"₍" }, { L')', L"₎" }
    };
    std::wstring out;
    for (wchar_t c : text) {
        if (c >= L'0' && c <= L'9') {
            out += superscript ? supDigits[c - L'0'] : subDigits[c - L'0'];
            continue;
        }
        const auto& table = superscript ? supLetters : subLetters;
        auto it = table.find(c);
        if (it != table.end()) out += it->second;
        else out += c;
    }
    return out;
}

std::wstring DecodeEntities(const std::wstring& s) {
    std::wstring out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != L'&') { out += s[i]; continue; }
        size_t semi = s.find(L';', i + 1);
        if (semi == std::wstring::npos || semi - i > 12) { out += s[i]; continue; }
        std::wstring name = s.substr(i + 1, semi - i - 1);
        if (!name.empty() && name[0] == L'#') {
            unsigned v = 0;
            bool hex = name.size() > 1 && (name[1] == L'x' || name[1] == L'X');
            size_t start = hex ? 2 : 1;
            for (size_t k = start; k < name.size(); k++) {
                wchar_t c = name[k];
                int d = (c >= L'0' && c <= L'9') ? c - L'0' :
                        (c >= L'a' && c <= L'f') ? c - L'a' + 10 :
                        (c >= L'A' && c <= L'F') ? c - L'A' + 10 : -1;
                if (d < 0) { v = 0; break; }
                v = v * (hex ? 16 : 10) + (unsigned)d;
            }
            if (v > 0 && v <= 0x10FFFF) {
                if (v <= 0xFFFF) out += (wchar_t)v;
                else {
                    v -= 0x10000;
                    out += (wchar_t)(0xD800 + (v >> 10));
                    out += (wchar_t)(0xDC00 + (v & 0x3FF));
                }
                i = semi;
                continue;
            }
        } else {
            std::wstring e = HtmlEntity(name);
            if (e != L"&" + name + L";") {
                out += e;
                i = semi;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

void AddRun(std::vector<Inline>& out, Inline run) {
    if (run.text.empty() && !run.math) return;
    if (!run.math && !out.empty()) {
        Inline& prev = out.back();
        if (!prev.math && prev.bold == run.bold && prev.italic == run.italic &&
            prev.underline == run.underline && prev.strike == run.strike &&
            prev.code == run.code && prev.link == run.link && prev.url == run.url &&
            prev.highlight == run.highlight && prev.role == run.role) {
            prev.text += run.text;
            return;
        }
    }
    out.push_back(std::move(run));
}

std::wstring TrimCodeSpan(const std::wstring& s) {
    if (s.size() >= 2 && s.front() == L' ' && s.back() == L' ' && Trim(s).size() > 0)
        return s.substr(1, s.size() - 2);
    return s;
}

std::wstring StripHtmlTag(const std::wstring& tag) {
    std::wstring t = ToLower(tag);
    if (t == L"<br>" || t == L"<br/>" || t == L"<br />") return L"\n";
    return L"";
}

std::wstring ExpandEmoji(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == L':' && i + 1 < s.size()) {
            size_t close = s.find(L':', i + 1);
            if (close != std::wstring::npos && close > i + 1 && close - i <= 34) {
                std::wstring name = s.substr(i + 1, close - i - 1);
                bool valid = !name.empty();
                for (wchar_t x : name)
                    if (!iswalnum(x) && x != L'_' && x != L'+' && x != L'-') { valid = false; break; }
                if (valid) {
                    std::wstring emoji = EmojiFor(name);
                    if (!emoji.empty()) {
                        out += emoji;
                        i = close + 1;
                        continue;
                    }
                }
            }
        }
        out += s[i++];
    }
    return out;
}

std::wstring PlainInlines(const std::vector<Inline>& inlines) {
    std::wstring out;
    for (auto& r : inlines) {
        if (r.math) out += MathPlainText(*r.math);
        else out += r.text;
    }
    return out;
}

std::wstring AttrText(const MD_ATTRIBUTE& attr) {
    if (!attr.text || attr.size == 0) return L"";
    return DecodeEntities(WideFromUtf8(std::string(attr.text, attr.size)));
}

// md4c supports $...$ and $$...$$ math spans. Preserve LitheMD's legacy
// \(...\) and \[...\] delimiters by normalizing them outside code spans.
std::wstring NormalizeMathDelimiters(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size());
    bool inFence = false;
    size_t i = 0;
    while (i < in.size()) {
        bool lineStart = (i == 0 || in[i - 1] == L'\n');
        if (lineStart) {
            size_t j = i;
            while (j < in.size() && (in[j] == L' ' || in[j] == L'\t')) j++;
            if (j + 2 < in.size() && (in[j] == L'`' || in[j] == L'~')) {
                wchar_t fc = in[j];
                size_t k = j;
                while (k < in.size() && in[k] == fc) k++;
                if (k - j >= 3) {
                    inFence = (in[j] == fc) ? !inFence : inFence;
                    // copy the rest of this line verbatim
                    size_t e = in.find(L'\n', i);
                    if (e == std::wstring::npos) e = in.size();
                    out.append(in, i, e - i);
                    i = e;
                    continue;
                }
            }
        }
        if (inFence) {
            out += in[i++];
            continue;
        }
        if (in[i] == L'`') {
            size_t n = 0;
            while (i + n < in.size() && in[i + n] == L'`') n++;
            std::wstring fence(in.begin() + (std::ptrdiff_t)i, in.begin() + (std::ptrdiff_t)(i + n));
            size_t close = in.find(fence, i + n);
            size_t e = close == std::wstring::npos ? in.size() : close + n;
            out.append(in, i, e - i);
            i = e;
            continue;
        }
        if (in[i] == L'\\' && i + 1 < in.size() && (in[i + 1] == L'(' || in[i + 1] == L'[')) {
            wchar_t close = in[i + 1] == L'(' ? L')' : L']';
            size_t j = i + 2;
            bool found = false;
            while (j + 1 < in.size()) {
                if (in[j] == L'\\' && in[j + 1] == close) { found = true; break; }
                j++;
            }
            if (found) {
                bool display = close == L']';
                out += display ? L"$$" : L"$";
                out.append(in, i + 2, j - (i + 2));
                out += display ? L"$$" : L"$";
                i = j + 2;
                continue;
            }
        }
        out += in[i++];
    }
    return out;
}

std::shared_ptr<ImageRef> MakeImage(const std::wstring& targetRaw, const std::wstring& alt,
                                    const MarkdownContext& ctx) {
    std::wstring target = UnescapeUrl(Trim(targetRaw));
    if (target.empty()) return nullptr;
    auto img = std::make_shared<ImageRef>();
    img->alt = alt;
    if (StartsWithI(target, L"data:")) {
        size_t comma = target.find(L',');
        if (comma == std::wstring::npos) return nullptr;
        std::wstring header = ToLower(target.substr(0, comma));
        size_t semi = header.find(L';');
        img->mime = semi == std::wstring::npos ? header.substr(5) : header.substr(5, semi - 5);
        std::wstring data = target.substr(comma + 1);
        if (header.find(L"base64") != std::wstring::npos) img->bytes = Base64DecodeBytes(data);
        else {
            std::string u = Utf8FromWide(data);
            img->bytes.assign(u.begin(), u.end());
        }
        img->cacheKey = L"data:" + img->mime + L":" + std::to_wstring(img->bytes.size());
        return img;
    }
    if (StartsWithI(target, L"attachment:") && ctx.attachments) {
        std::wstring key = target.substr(11);
        auto it = ctx.attachments->find(key);
        if (it == ctx.attachments->end()) {
            for (auto& kv : *ctx.attachments)
                if (_wcsicmp(kv.first.c_str(), key.c_str()) == 0) { it = ctx.attachments->find(kv.first); break; }
        }
        if (it != ctx.attachments->end()) {
            img->bytes = it->second;
            img->cacheKey = L"attachment:" + key + L":" + std::to_wstring(img->bytes.size());
            return img;
        }
        return nullptr;
    }
    if (StartsWithI(target, L"file:///")) {
        target = target.substr(8);
        target = ReplaceAll(target, L"/", L"\\");
    }
    if (!IsWebUrl(target) && !(target.size() > 1 && target[1] == L':') &&
        !(target.size() > 0 && (target[0] == L'\\' || target[0] == L'/'))) {
        target = PathJoin(ctx.baseDir, target);
    }
    img->path = target;
    img->cacheKey = target;
    return img;
}

std::wstring HeadingAnchor(const std::wstring& text, std::set<std::wstring>& used) {
    std::wstring base = Slugify(text);
    if (base.empty()) base = L"section";
    std::wstring anchor = base;
    int n = 2;
    while (used.count(anchor)) anchor = base + L"-" + std::to_wstring(n++);
    used.insert(anchor);
    return anchor;
}

int MapAlign(MD_ALIGN align) {
    switch (align) {
    case MD_ALIGN_CENTER: return 1;
    case MD_ALIGN_RIGHT: return 2;
    case MD_ALIGN_LEFT: return 0;
    default: return 0;
    }
}

// md4c SAX -> LitheMD Document model adapter.
struct MdBuilder {
    const MarkdownContext& ctx;
    std::vector<Block> blocks;
    std::set<std::wstring> anchors;

    struct Frame {
        MD_BLOCKTYPE type = MD_BLOCK_DOC;
        int savedLeaf = -1;
        bool savedLeafIsCell = false;
    };
    std::vector<Frame> frames;
    int leafIndex = -1;
    bool leafIsCell = false;
    std::vector<Inline> cellInlines;

    int quoteDepth = 0;
    struct ListCtx {
        bool ordered = false;
        int nextNumber = 1;
    };
    std::vector<ListCtx> lists;
    std::vector<int> liBlocks;
    std::vector<bool> liHasContent;

    struct AlertCtx {
        std::wstring label;
        bool danger = false;
        bool placed = false;
    };
    std::vector<AlertCtx> alerts;

    int emDepth = 0;
    int strongDepth = 0;
    int delDepth = 0;
    int underlineDepth = 0;
    int markDepth = 0;
    int supDepth = 0;
    int subDepth = 0;
    int linkDepth = 0;
    std::wstring linkUrl;
    bool linkAutolink = false;
    struct SpanFrame {
        MD_SPANTYPE type = MD_SPAN_EM;
        int savedLinkDepth = 0;
        std::wstring savedLinkUrl;
        bool savedLinkAutolink = false;
    };
    std::vector<SpanFrame> spans;
    std::vector<bool> mathDisplayStack;
    std::wstring mathBuffer;
    struct ImageCtx {
        std::shared_ptr<ImageRef> ref;
        std::wstring alt;
    };
    std::vector<ImageCtx> images;
    std::map<int, std::vector<std::shared_ptr<ImageRef>>> blockImages;
    std::set<int> displayMathBlocks;

    int tableIndex = -1;
    int tableRow = -1;
    bool cellHeader = false;
    int cellAlign = 0;

    int footnoteSectionStart = -1;
    int footnoteDefIndex = -1;
    bool footnoteDefHasContent = false;
    unsigned footnoteDefNumber = 0;

    explicit MdBuilder(const MarkdownContext& context) : ctx(context) {}

    void ApplyAlert(Block& block) {
        if (alerts.empty()) return;
        AlertCtx& alert = alerts.back();
        if (alert.placed) return;
        Inline badge;
        badge.text = alert.label + L"  ";
        badge.bold = true;
        badge.role = alert.danger ? InlineRole::Danger : InlineRole::Accent;
        block.inlines.insert(block.inlines.begin(), std::move(badge));
        alert.placed = true;
    }

    void AddInline(Inline run) {
        if (leafIsCell) {
            AddRun(cellInlines, std::move(run));
            return;
        }
        if (leafIndex >= 0 && leafIndex < (int)blocks.size())
            AddRun(blocks[(size_t)leafIndex].inlines, std::move(run));
    }

    void AddStyled(const std::wstring& text, bool forceCode = false) {
        if (text.empty()) return;
        Inline r;
        r.text = text;
        r.bold = strongDepth > 0;
        r.italic = emDepth > 0;
        r.underline = underlineDepth > 0;
        r.strike = delDepth > 0;
        r.highlight = markDepth > 0;
        r.code = forceCode;
        r.link = linkDepth > 0;
        r.url = linkUrl;
        if (forceCode) r.role = InlineRole::CodeString;
        else if (linkDepth > 0 && linkAutolink) r.role = InlineRole::Accent;
        AddInline(std::move(r));
    }

    void FinalizeParagraph(int idx) {
        if (idx < 0 || idx >= (int)blocks.size()) return;
        Block& b = blocks[(size_t)idx];
        if (b.kind != BlockKind::Paragraph) return;
        if (idx != footnoteDefIndex) {
            if (b.inlines.size() == 1 && b.inlines[0].math && displayMathBlocks.count(idx)) {
                Block m;
                m.kind = BlockKind::Math;
                m.quote = b.quote;
                m.math = b.inlines[0].math;
                blocks[(size_t)idx] = std::move(m);
                return;
            }
            auto it = blockImages.find(idx);
            if (it != blockImages.end() && it->second.size() == 1 && b.inlines.size() == 1) {
                std::shared_ptr<ImageRef> img = it->second[0];
                if (img) {
                    Block ib;
                    ib.kind = BlockKind::Image;
                    ib.quote = b.quote;
                    ib.image = img;
                    ib.text = img->alt;
                    blocks[(size_t)idx] = std::move(ib);
                    return;
                }
            }
        }
        b.text = PlainInlines(b.inlines);
    }

    int EnterBlock(MD_BLOCKTYPE type, void* detail) {
        Frame frame;
        frame.type = type;
        frame.savedLeaf = leafIndex;
        frame.savedLeafIsCell = leafIsCell;
        frames.push_back(frame);

        switch (type) {
        case MD_BLOCK_DOC:
            return 0;
        case MD_BLOCK_QUOTE:
            quoteDepth++;
            leafIndex = -1;
            leafIsCell = false;
            return 0;
        case MD_BLOCK_UL: {
            leafIndex = -1;
            leafIsCell = false;
            ListCtx list;
            list.ordered = false;
            lists.push_back(list);
            return 0;
        }
        case MD_BLOCK_OL: {
            leafIndex = -1;
            leafIsCell = false;
            ListCtx list;
            list.ordered = true;
            auto* d = (MD_BLOCK_OL_DETAIL*)detail;
            list.nextNumber = d ? (int)d->start : 1;
            if (list.nextNumber <= 0) list.nextNumber = 1;
            lists.push_back(list);
            return 0;
        }
        case MD_BLOCK_LI: {
            Block b;
            b.kind = BlockKind::ListItem;
            b.quote = quoteDepth > 0;
            b.indent = std::max(0, (int)lists.size() - 1);
            if (!lists.empty()) {
                ListCtx& list = lists.back();
                b.ordered = list.ordered;
                if (list.ordered) b.number = list.nextNumber++;
            }
            auto* d = (MD_BLOCK_LI_DETAIL*)detail;
            if (d && d->is_task) {
                b.task = true;
                b.checked = d->task_mark == L'x' || d->task_mark == L'X';
            }
            int idx = (int)blocks.size();
            blocks.push_back(std::move(b));
            leafIndex = idx;
            leafIsCell = false;
            liBlocks.push_back(idx);
            liHasContent.push_back(false);
            ApplyAlert(blocks[(size_t)idx]);
            return 0;
        }
        case MD_BLOCK_H: {
            Block b;
            b.kind = BlockKind::Heading;
            b.quote = quoteDepth > 0;
            auto* d = (MD_BLOCK_H_DETAIL*)detail;
            b.level = d ? (int)d->level : 1;
            int idx = (int)blocks.size();
            blocks.push_back(std::move(b));
            leafIndex = idx;
            leafIsCell = false;
            ApplyAlert(blocks[(size_t)idx]);
            return 0;
        }
        case MD_BLOCK_P: {
            bool useLi = !liBlocks.empty() && !liHasContent.back();
            bool useFn = footnoteDefIndex >= 0 && !footnoteDefHasContent;
            if (useLi) {
                leafIndex = liBlocks.back();
                liHasContent.back() = true;
                leafIsCell = false;
            } else if (useFn) {
                leafIndex = footnoteDefIndex;
                footnoteDefHasContent = true;
                leafIsCell = false;
            } else {
                Block b;
                b.kind = BlockKind::Paragraph;
                b.quote = quoteDepth > 0;
                b.indent = lists.empty() ? 0 : std::max(0, (int)lists.size() - 1);
                int idx = (int)blocks.size();
                blocks.push_back(std::move(b));
                leafIndex = idx;
                leafIsCell = false;
                ApplyAlert(blocks[(size_t)idx]);
            }
            return 0;
        }
        case MD_BLOCK_CODE: {
            Block b;
            b.kind = BlockKind::Code;
            b.quote = quoteDepth > 0;
            auto* d = (MD_BLOCK_CODE_DETAIL*)detail;
            if (d) b.lang = Trim(AttrText(d->lang));
            if (b.lang.empty() && d) {
                std::wstring info = Trim(AttrText(d->info));
                size_t sp = info.find_first_of(L" \t{");
                b.lang = sp == std::wstring::npos ? info : info.substr(0, sp);
            }
            int idx = (int)blocks.size();
            blocks.push_back(std::move(b));
            leafIndex = idx;
            leafIsCell = false;
            return 0;
        }
        case MD_BLOCK_HTML: {
            Block b;
            b.kind = BlockKind::Paragraph;
            b.quote = quoteDepth > 0;
            int idx = (int)blocks.size();
            blocks.push_back(std::move(b));
            leafIndex = idx;
            leafIsCell = false;
            return 0;
        }
        case MD_BLOCK_HR: {
            Block b;
            b.kind = BlockKind::Hr;
            b.quote = quoteDepth > 0;
            blocks.push_back(std::move(b));
            leafIndex = -1;
            leafIsCell = false;
            return 0;
        }
        case MD_BLOCK_TABLE: {
            leafIndex = -1;
            leafIsCell = false;
            Block b;
            b.kind = BlockKind::Table;
            b.quote = quoteDepth > 0;
            auto* d = (MD_BLOCK_TABLE_DETAIL*)detail;
            unsigned cols = d ? d->col_count : 0;
            b.table.aligns.assign(cols, 0);
            tableIndex = (int)blocks.size();
            blocks.push_back(std::move(b));
            tableRow = -1;
            return 0;
        }
        case MD_BLOCK_THEAD:
        case MD_BLOCK_TBODY:
            leafIndex = -1;
            leafIsCell = false;
            return 0;
        case MD_BLOCK_TR: {
            leafIndex = -1;
            leafIsCell = false;
            if (tableIndex >= 0 && tableIndex < (int)blocks.size()) {
                auto& rows = blocks[(size_t)tableIndex].table.rows;
                rows.push_back({});
                tableRow = (int)rows.size() - 1;
            }
            return 0;
        }
        case MD_BLOCK_TH:
        case MD_BLOCK_TD: {
            leafIndex = -1;
            leafIsCell = true;
            cellInlines.clear();
            cellHeader = type == MD_BLOCK_TH;
            auto* d = (MD_BLOCK_TD_DETAIL*)detail;
            cellAlign = d ? MapAlign(d->align) : 0;
            return 0;
        }
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            leafIndex = -1;
            leafIsCell = false;
            footnoteSectionStart = (int)blocks.size();
            return 0;
        case MD_BLOCK_FOOTNOTE_DEF: {
            leafIndex = -1;
            leafIsCell = false;
            auto* d = (MD_BLOCK_FOOTNOTE_DEF_DETAIL*)detail;
            footnoteDefNumber = d ? d->id : 1;
            Block b;
            b.kind = BlockKind::Paragraph;
            int idx = (int)blocks.size();
            blocks.push_back(std::move(b));
            footnoteDefIndex = idx;
            footnoteDefHasContent = false;
            leafIndex = idx;
            return 0;
        }
        case MD_BLOCK_ADMONITION: {
            leafIndex = -1;
            leafIsCell = false;
            quoteDepth++;
            AlertCtx alert;
            auto* d = (MD_BLOCK_ADMONITION_DETAIL*)detail;
            std::wstring typeName = d ? ToLower(AttrText(d->type)) : L"note";
            if (typeName == L"tip") alert.label = L"提示";
            else if (typeName == L"important") alert.label = L"重要";
            else if (typeName == L"warning") { alert.label = L"警告"; alert.danger = true; }
            else if (typeName == L"caution") { alert.label = L"注意"; alert.danger = true; }
            else alert.label = L"说明";
            alerts.push_back(std::move(alert));
            return 0;
        }
        default:
            leafIndex = -1;
            leafIsCell = false;
            return 0;
        }
    }

    int LeaveBlock(MD_BLOCKTYPE type, void* detail) {
        (void)detail;
        switch (type) {
        case MD_BLOCK_P:
            if (leafIndex >= 0 && leafIndex < (int)blocks.size() &&
                blocks[(size_t)leafIndex].kind == BlockKind::Paragraph) {
                FinalizeParagraph(leafIndex);
            }
            break;
        case MD_BLOCK_H:
            if (leafIndex >= 0 && leafIndex < (int)blocks.size()) {
                Block& b = blocks[(size_t)leafIndex];
                b.text = PlainInlines(b.inlines);
                b.anchor = HeadingAnchor(b.text, anchors);
            }
            break;
        case MD_BLOCK_CODE:
            if (leafIndex >= 0 && leafIndex < (int)blocks.size()) {
                Block& b = blocks[(size_t)leafIndex];
                if (!b.text.empty() && b.text.back() == L'\n') b.text.pop_back();
                b.inlines = HighlightCode(b.text, b.lang);
            }
            break;
        case MD_BLOCK_LI:
            if (leafIndex >= 0 && leafIndex < (int)blocks.size() &&
                blocks[(size_t)leafIndex].kind == BlockKind::ListItem) {
                blocks[(size_t)leafIndex].text = PlainInlines(blocks[(size_t)leafIndex].inlines);
            }
            if (!liBlocks.empty()) liBlocks.pop_back();
            if (!liHasContent.empty()) liHasContent.pop_back();
            break;
        case MD_BLOCK_QUOTE:
            if (quoteDepth > 0) quoteDepth--;
            break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            if (!lists.empty()) lists.pop_back();
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD: {
            if (tableIndex >= 0 && tableIndex < (int)blocks.size() && tableRow >= 0) {
                auto& table = blocks[(size_t)tableIndex].table;
                if (tableRow < (int)table.rows.size()) {
                    TableCell cell;
                    cell.header = cellHeader;
                    cell.align = cellAlign;
                    cell.inlines = std::move(cellInlines);
                    int col = (int)table.rows[(size_t)tableRow].size();
                    if (col < (int)table.aligns.size()) table.aligns[(size_t)col] = cellAlign;
                    table.rows[(size_t)tableRow].push_back(std::move(cell));
                }
            }
            cellInlines.clear();
            break;
        }
        case MD_BLOCK_TABLE:
            tableIndex = -1;
            tableRow = -1;
            break;
        case MD_BLOCK_TR:
            tableRow = -1;
            break;
        case MD_BLOCK_FOOTNOTE_DEF: {
            if (footnoteDefIndex >= 0 && footnoteDefIndex < (int)blocks.size()) {
                Block& b = blocks[(size_t)footnoteDefIndex];
                if (b.kind == BlockKind::Paragraph) FinalizeParagraph(footnoteDefIndex);
                Inline num;
                num.text = SuperscriptNumber(std::to_wstring(footnoteDefNumber)) + L"  ";
                b.inlines.insert(b.inlines.begin(), std::move(num));
            }
            footnoteDefIndex = -1;
            footnoteDefHasContent = false;
            break;
        }
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            if (footnoteSectionStart >= 0 && footnoteSectionStart < (int)blocks.size()) {
                Block hr;
                hr.kind = BlockKind::Hr;
                blocks.insert(blocks.begin() + (std::ptrdiff_t)footnoteSectionStart, std::move(hr));
            }
            footnoteSectionStart = -1;
            break;
        case MD_BLOCK_ADMONITION:
            if (quoteDepth > 0) quoteDepth--;
            if (!alerts.empty()) alerts.pop_back();
            break;
        default:
            break;
        }
        if (!frames.empty()) {
            Frame frame = frames.back();
            frames.pop_back();
            leafIndex = frame.savedLeaf;
            leafIsCell = frame.savedLeafIsCell;
        }
        return 0;
    }

    int EnterSpan(MD_SPANTYPE type, void* detail) {
        SpanFrame frame;
        frame.type = type;
        frame.savedLinkDepth = linkDepth;
        frame.savedLinkUrl = linkUrl;
        frame.savedLinkAutolink = linkAutolink;
        spans.push_back(std::move(frame));
        switch (type) {
        case MD_SPAN_EM: emDepth++; break;
        case MD_SPAN_STRONG: strongDepth++; break;
        case MD_SPAN_DEL: delDepth++; break;
        case MD_SPAN_U: underlineDepth++; break;
        case MD_SPAN_MARK: markDepth++; break;
        case MD_SPAN_SUPERSCRIPT: supDepth++; break;
        case MD_SPAN_SUBSCRIPT: subDepth++; break;
        case MD_SPAN_A: {
            auto* d = (MD_SPAN_A_DETAIL*)detail;
            linkDepth++;
            linkUrl = d ? UnescapeUrl(AttrText(d->href)) : L"";
            linkAutolink = d && d->is_autolink != 0;
            break;
        }
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            mathDisplayStack.push_back(type == MD_SPAN_LATEXMATH_DISPLAY);
            mathBuffer.clear();
            break;
        case MD_SPAN_IMG: {
            auto* d = (MD_SPAN_IMG_DETAIL*)detail;
            ImageCtx image;
            if (d) image.ref = MakeImage(AttrText(d->src), L"", ctx);
            images.push_back(std::move(image));
            break;
        }
        case MD_SPAN_FOOTNOTE_REF: {
            auto* d = (MD_SPAN_FOOTNOTE_REF_DETAIL*)detail;
            if (d) {
                Inline r;
                r.text = SuperscriptNumber(std::to_wstring(d->id));
                AddInline(std::move(r));
            }
            break;
        }
        default: break;
        }
        return 0;
    }

    int LeaveSpan(MD_SPANTYPE type, void* detail) {
        (void)detail;
        switch (type) {
        case MD_SPAN_EM: if (emDepth > 0) emDepth--; break;
        case MD_SPAN_STRONG: if (strongDepth > 0) strongDepth--; break;
        case MD_SPAN_DEL: if (delDepth > 0) delDepth--; break;
        case MD_SPAN_U: if (underlineDepth > 0) underlineDepth--; break;
        case MD_SPAN_MARK: if (markDepth > 0) markDepth--; break;
        case MD_SPAN_SUPERSCRIPT: if (supDepth > 0) supDepth--; break;
        case MD_SPAN_SUBSCRIPT: if (subDepth > 0) subDepth--; break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY: {
            bool display = !mathDisplayStack.empty() && mathDisplayStack.back();
            auto node = ParseMath(Trim(mathBuffer), display);
            if (node) {
                Inline r;
                r.math = node;
                AddInline(std::move(r));
                if (display && !leafIsCell && leafIndex >= 0) displayMathBlocks.insert(leafIndex);
                mathBuffer.clear();
            } else {
                AddStyled(mathBuffer);
                mathBuffer.clear();
            }
            if (!mathDisplayStack.empty()) mathDisplayStack.pop_back();
            break;
        }
        case MD_SPAN_IMG: {
            if (!images.empty()) {
                ImageCtx image = std::move(images.back());
                images.pop_back();
                if (image.ref) image.ref->alt = image.alt;
                Inline placeholder;
                placeholder.text = L"🖼 " + image.alt;
                placeholder.role = InlineRole::Muted;
                placeholder.italic = true;
                AddInline(std::move(placeholder));
                if (image.ref && !leafIsCell && leafIndex >= 0)
                    blockImages[leafIndex].push_back(image.ref);
            }
            break;
        }
        default: break;
        }
        if (!spans.empty()) {
            SpanFrame frame = spans.back();
            spans.pop_back();
            if (type == MD_SPAN_A) {
                linkDepth = frame.savedLinkDepth;
                linkUrl = frame.savedLinkUrl;
                linkAutolink = frame.savedLinkAutolink;
            }
        }
        return 0;
    }

    int OnText(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size) {
        std::wstring w = WideFromUtf8(std::string(text ? text : "", text ? size : 0));
        if (!images.empty()) {
            if (type == MD_TEXT_ENTITY) images.back().alt += DecodeEntities(w);
            else if (type == MD_TEXT_BR || type == MD_TEXT_SOFTBR) images.back().alt += L" ";
            else images.back().alt += w;
            return 0;
        }
        if (leafIndex >= 0 && leafIndex < (int)blocks.size() &&
            blocks[(size_t)leafIndex].kind == BlockKind::Code) {
            blocks[(size_t)leafIndex].text += w;
            return 0;
        }
        if (type == MD_TEXT_NULLCHAR) {
            AddStyled(L"\uFFFD");
            return 0;
        }
        if (type == MD_TEXT_BR) {
            AddStyled(L"\n");
            return 0;
        }
        if (type == MD_TEXT_SOFTBR) {
            AddStyled(L" ");
            return 0;
        }
        if (type == MD_TEXT_ENTITY) {
            AddStyled(DecodeEntities(w));
            return 0;
        }
        if (type == MD_TEXT_CODE) {
            Inline r;
            r.text = TrimCodeSpan(w);
            r.code = true;
            r.role = InlineRole::CodeString;
            AddInline(std::move(r));
            return 0;
        }
        if (type == MD_TEXT_HTML) {
            std::wstring br = StripHtmlTag(w);
            if (!br.empty()) AddStyled(br);
            return 0;
        }
        if (type == MD_TEXT_LATEXMATH) {
            mathBuffer += w;
            return 0;
        }
        std::wstring t = ExpandEmoji(w);
        if (supDepth > 0) t = ScriptText(t, true);
        else if (subDepth > 0) t = ScriptText(t, false);
        AddStyled(t);
        return 0;
    }

    static int EnterBlockCb(MD_BLOCKTYPE type, void* detail, void* ud) {
        return ((MdBuilder*)ud)->EnterBlock(type, detail);
    }
    static int LeaveBlockCb(MD_BLOCKTYPE type, void* detail, void* ud) {
        return ((MdBuilder*)ud)->LeaveBlock(type, detail);
    }
    static int EnterSpanCb(MD_SPANTYPE type, void* detail, void* ud) {
        return ((MdBuilder*)ud)->EnterSpan(type, detail);
    }
    static int LeaveSpanCb(MD_SPANTYPE type, void* detail, void* ud) {
        return ((MdBuilder*)ud)->LeaveSpan(type, detail);
    }
    static int TextCb(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* ud) {
        return ((MdBuilder*)ud)->OnText(type, text, size);
    }
};

} // namespace

std::wstring Slugify(const std::wstring& text) {
    std::wstring out;
    for (wchar_t c : text) {
        if (iswalnum(c)) out += (wchar_t)towlower(c);
        else if (c == L' ' || c == L'-' || c == L'_') {
            if (!out.empty() && out.back() != L'-') out += L'-';
        }
    }
    while (!out.empty() && out.back() == L'-') out.pop_back();
    return out;
}

std::vector<Inline> ParseMarkdownInlines(const std::wstring& text, const MarkdownContext& ctx,
                                         const std::map<std::wstring, std::wstring>* refs) {
    (void)refs;
    std::vector<Inline> out;
    for (auto& block : ParseMarkdown(text, ctx)) {
        for (auto& run : block.inlines) AddRun(out, run);
    }
    return out;
}

std::vector<Block> ParseMarkdown(const std::wstring& text, const MarkdownContext& ctx) {
    std::wstring src = NormalizeNewlines(text);
    if (!src.empty() && src[0] == 0xFEFF) src.erase(0, 1);
    src = NormalizeMathDelimiters(src);
    std::string utf8 = Utf8FromWide(src);

    MD_PARSER parser{};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_PERMISSIVEAUTOLINKS |
                   MD_FLAG_TASKLISTS | MD_FLAG_LATEXMATHSPANS | MD_FLAG_SUPERSCRIPTS |
                   MD_FLAG_SUBSCRIPTS | MD_FLAG_ADMONITIONS | MD_FLAG_FOOTNOTES |
                   MD_FLAG_HIGHLIGHT;
    parser.enter_block = MdBuilder::EnterBlockCb;
    parser.leave_block = MdBuilder::LeaveBlockCb;
    parser.enter_span = MdBuilder::EnterSpanCb;
    parser.leave_span = MdBuilder::LeaveSpanCb;
    parser.text = MdBuilder::TextCb;

    MdBuilder builder(ctx);
    if (!utf8.empty()) md_parse(utf8.data(), (MD_SIZE)utf8.size(), &parser, &builder);
    return std::move(builder.blocks);
}

// ---------------------------------------------------------------- highlight
namespace {
std::set<std::wstring> KeywordSet(const std::wstring& lang) {
    std::wstring l = ToLower(lang);
    if (l == L"c" || l == L"cpp" || l == L"c++" || l == L"cxx" || l == L"h" || l == L"hpp" || l == L"cc") {
        return { L"auto",L"break",L"case",L"catch",L"char",L"class",L"const",L"constexpr",L"continue",
            L"default",L"delete",L"do",L"double",L"else",L"enum",L"explicit",L"export",L"extern",L"false",
            L"float",L"for",L"friend",L"goto",L"if",L"inline",L"int",L"long",L"mutable",L"namespace",L"new",
            L"noexcept",L"nullptr",L"operator",L"private",L"protected",L"public",L"register",L"return",
            L"short",L"signed",L"sizeof",L"static",L"struct",L"switch",L"template",L"this",L"throw",L"true",
            L"try",L"typedef",L"typename",L"union",L"unsigned",L"using",L"virtual",L"void",L"volatile",
            L"while",L"override",L"final",L"concept",L"requires",L"co_await",L"co_return",L"co_yield" };
    }
    if (l == L"cs" || l == L"csharp" || l == L"c#") {
        return { L"abstract",L"as",L"base",L"bool",L"break",L"byte",L"case",L"catch",L"char",L"checked",
            L"class",L"const",L"continue",L"decimal",L"default",L"delegate",L"do",L"double",L"else",L"enum",
            L"event",L"explicit",L"extern",L"false",L"finally",L"fixed",L"float",L"for",L"foreach",L"goto",
            L"if",L"implicit",L"in",L"int",L"interface",L"internal",L"is",L"lock",L"long",L"namespace",L"new",
            L"null",L"object",L"operator",L"out",L"override",L"params",L"private",L"protected",L"public",
            L"readonly",L"ref",L"return",L"sbyte",L"sealed",L"short",L"sizeof",L"stackalloc",L"static",
            L"string",L"struct",L"switch",L"this",L"throw",L"true",L"try",L"typeof",L"uint",L"ulong",
            L"unchecked",L"unsafe",L"ushort",L"using",L"virtual",L"void",L"volatile",L"while",L"var",
            L"async",L"await",L"record",L"init",L"required" };
    }
    if (l == L"js" || l == L"javascript" || l == L"ts" || l == L"typescript" || l == L"jsx" || l == L"tsx") {
        return { L"await",L"async",L"break",L"case",L"catch",L"class",L"const",L"continue",L"debugger",
            L"default",L"delete",L"do",L"else",L"export",L"extends",L"false",L"finally",L"for",L"function",
            L"if",L"import",L"in",L"instanceof",L"let",L"new",L"null",L"of",L"return",L"static",L"super",
            L"switch",L"this",L"throw",L"true",L"try",L"typeof",L"undefined",L"var",L"void",L"while",L"with",
            L"yield",L"interface",L"type",L"enum",L"implements",L"readonly",L"as",L"namespace",L"declare" };
    }
    if (l == L"py" || l == L"python" || l == L"python3") {
        return { L"and",L"as",L"assert",L"async",L"await",L"break",L"class",L"continue",L"def",L"del",
            L"elif",L"else",L"except",L"False",L"finally",L"for",L"from",L"global",L"if",L"import",L"in",
            L"is",L"lambda",L"None",L"nonlocal",L"not",L"or",L"pass",L"raise",L"return",L"True",L"try",
            L"while",L"with",L"yield",L"match",L"case",L"self" };
    }
    if (l == L"rs" || l == L"rust") {
        return { L"as",L"async",L"await",L"break",L"const",L"continue",L"crate",L"dyn",L"else",L"enum",
            L"extern",L"false",L"fn",L"for",L"if",L"impl",L"in",L"let",L"loop",L"match",L"mod",L"move",
            L"mut",L"pub",L"ref",L"return",L"self",L"Self",L"static",L"struct",L"super",L"trait",L"true",
            L"type",L"unsafe",L"use",L"where",L"while",L"Some",L"None",L"Ok",L"Err" };
    }
    if (l == L"go" || l == L"golang") {
        return { L"break",L"case",L"chan",L"const",L"continue",L"default",L"defer",L"else",L"fallthrough",
            L"for",L"func",L"go",L"goto",L"if",L"import",L"interface",L"map",L"package",L"range",L"return",
            L"select",L"struct",L"switch",L"type",L"var",L"true",L"false",L"nil" };
    }
    if (l == L"java" || l == L"kt" || l == L"kotlin" || l == L"swift") {
        return { L"abstract",L"as",L"break",L"case",L"catch",L"class",L"const",L"continue",L"default",
            L"do",L"else",L"enum",L"extends",L"false",L"final",L"finally",L"for",L"fun",L"if",L"implements",
            L"import",L"in",L"instanceof",L"interface",L"internal",L"is",L"let",L"new",L"null",L"object",
            L"override",L"package",L"private",L"protected",L"public",L"return",L"sealed",L"static",L"super",
            L"switch",L"this",L"throw",L"throws",L"true",L"try",L"var",L"val",L"void",L"when",L"while" };
    }
    if (l == L"sh" || l == L"bash" || l == L"shell" || l == L"zsh" || l == L"ps1" || l == L"powershell") {
        return { L"if",L"then",L"else",L"elif",L"fi",L"for",L"while",L"do",L"done",L"case",L"esac",
            L"function",L"in",L"select",L"until",L"time",L"return",L"exit",L"local",L"export",L"readonly",
            L"declare",L"unset",L"shift",L"source",L"echo",L"set",L"param",L"begin",L"process",L"end",
            L"try",L"catch",L"finally",L"throw",L"foreach",L"filter",L"function" };
    }
    if (l == L"sql") {
        return { L"select",L"from",L"where",L"insert",L"into",L"values",L"update",L"set",L"delete",
            L"create",L"table",L"alter",L"drop",L"index",L"view",L"join",L"inner",L"left",L"right",
            L"outer",L"full",L"on",L"group",L"by",L"order",L"having",L"limit",L"offset",L"union",L"all",
            L"distinct",L"as",L"and",L"or",L"not",L"null",L"is",L"in",L"like",L"between",L"exists",
            L"case",L"when",L"then",L"else",L"end",L"primary",L"key",L"foreign",L"references",L"default",
            L"constraint",L"unique",L"check",L"asc",L"desc",L"with",L"returning" };
    }
    if (l == L"json" || l == L"jsonc" || l == L"json5") {
        return { L"true", L"false", L"null" };
    }
    if (l == L"yaml" || l == L"yml") {
        return { L"true", L"false", L"null", L"yes", L"no", L"on", L"off" };
    }
    return {};
}
std::set<std::wstring> TypeSet(const std::wstring& lang) {
    std::wstring l = ToLower(lang);
    if (l == L"c" || l == L"cpp" || l == L"c++" || l == L"cxx" || l == L"h" || l == L"hpp" || l == L"cs" || l == L"csharp" || l == L"java" || l == L"ts" || l == L"typescript") {
        return { L"void",L"bool",L"char",L"short",L"int",L"long",L"float",L"double",L"size_t",L"string",
            L"String",L"wstring",L"vector",L"map",L"set",L"unique_ptr",L"shared_ptr",L"auto",L"byte",
            L"uint8_t",L"uint16_t",L"uint32_t",L"uint64_t",L"int8_t",L"int16_t",L"int32_t",L"int64_t",
            L"HRESULT",L"BOOL",L"DWORD",L"UINT",L"HWND",L"LPCWSTR",L"std",L"Object",L"Boolean",L"Number",
            L"Promise",L"Array",L"Record",L"Partial",L"Readonly" };
    }
    if (l == L"py" || l == L"python" || l == L"python3") {
        return { L"str",L"int",L"float",L"bool",L"list",L"dict",L"set",L"tuple",L"bytes",L"object",
            L"Exception",L"BaseException",L"Optional",L"List",L"Dict",L"Any",L"Union",L"Callable" };
    }
    return {};
}
bool IsMarkupLang(const std::wstring& lang) {
    std::wstring l = ToLower(lang);
    return l == L"html" || l == L"xml" || l == L"xaml" || l == L"svg" || l == L"xhtml";
}
} // namespace

std::vector<Inline> HighlightCode(const std::wstring& code, const std::wstring& lang) {
    std::vector<Inline> out;
    std::wstring l = ToLower(lang);
    auto keywords = KeywordSet(l);
    auto types = TypeSet(l);
    bool markup = IsMarkupLang(l);
    bool pythonLike = (l == L"py" || l == L"python" || l == L"python3" || l == L"sh" ||
                       l == L"bash" || l == L"shell" || l == L"zsh" || l == L"yaml" || l == L"yml" ||
                       l == L"toml" || l == L"ini" || l == L"ps1" || l == L"powershell");
    bool sqlLike = (l == L"sql");

    auto add = [&](const std::wstring& text, InlineRole role) {
        if (text.empty()) return;
        if (!out.empty() && out.back().role == role) { out.back().text += text; return; }
        Inline r;
        r.text = text;
        r.role = role;
        out.push_back(std::move(r));
    };
    auto isIdentStart = [](wchar_t c) { return iswalpha(c) || c == L'_' || c == L'$'; };
    auto isIdent = [](wchar_t c) { return iswalnum(c) || c == L'_' || c == L'$'; };

    int i = 0;
    int n = (int)code.size();
    while (i < n) {
        wchar_t c = code[(size_t)i];
        if (markup) {
            if (c == L'<') {
                size_t close = code.find(L'>', (size_t)i);
                if (close != std::wstring::npos) {
                    std::wstring tag = code.substr((size_t)i, close - (size_t)i + 1);
                    size_t p = 0;
                    while (p < tag.size()) {
                        if (tag[p] == L'"' || tag[p] == L'\'') {
                            wchar_t q = tag[p];
                            size_t e = tag.find(q, p + 1);
                            if (e == std::wstring::npos) e = tag.size() - 1;
                            add(tag.substr(p, e - p + 1), InlineRole::CodeString);
                            p = e + 1;
                        } else if (iswalpha(tag[p]) || tag[p] == L'/' || tag[p] == L'!' || tag[p] == L'?') {
                            size_t e = p + 1;
                            while (e < tag.size() && (iswalpha(tag[e]) || iswdigit(tag[e]) || tag[e] == L'-' || tag[e] == L':' || tag[e] == L'_')) e++;
                            add(tag.substr(p, e - p), InlineRole::CodeKeyword);
                            p = e;
                        } else {
                            add(std::wstring(1, tag[p]), InlineRole::CodePunct);
                            p++;
                        }
                    }
                    i = (int)close + 1;
                    continue;
                }
            }
            add(std::wstring(1, c), InlineRole::Text);
            i++;
            continue;
        }

        if (c == L'/' && i + 1 < n && code[(size_t)i + 1] == L'/') {
            size_t e = code.find(L'\n', (size_t)i);
            if (e == std::wstring::npos) e = n;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeComment);
            i = (int)e;
            continue;
        }
        if (c == L'/' && i + 1 < n && code[(size_t)i + 1] == L'*') {
            size_t e = code.find(L"*/", (size_t)i + 2);
            e = (e == std::wstring::npos) ? n : e + 2;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeComment);
            i = (int)e;
            continue;
        }
        if (c == L'#' && (pythonLike || i == 0 || code[(size_t)i - 1] == L'\n' || iswspace(code[(size_t)i - 1])) && !markup) {
            size_t e = code.find(L'\n', (size_t)i);
            if (e == std::wstring::npos) e = n;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeComment);
            i = (int)e;
            continue;
        }
        if (sqlLike && c == L'-' && i + 1 < n && code[(size_t)i + 1] == L'-') {
            size_t e = code.find(L'\n', (size_t)i);
            if (e == std::wstring::npos) e = n;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeComment);
            i = (int)e;
            continue;
        }
        if (c == L'"' || c == L'\'' || c == L'`') {
            wchar_t q = c;
            size_t e = (size_t)i + 1;
            bool raw = (q == L'`');
            while (e < (size_t)n) {
                if (!raw && code[e] == L'\\' && e + 1 < (size_t)n) { e += 2; continue; }
                if (code[e] == q) {
                    size_t qn = 0;
                    while (e + qn < (size_t)n && code[e + qn] == q) qn++;
                    if (qn >= ((q == L'"' && i + 2 < n && code[(size_t)i + 1] == L'"') ? 3 : 1)) { e += qn; break; }
                }
                if (q != L'`' && code[e] == L'\n') break;
                e++;
            }
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeString);
            i = (int)e;
            continue;
        }
        if (iswdigit(c)) {
            size_t e = (size_t)i;
            while (e < (size_t)n && (iswalnum(code[e]) || code[e] == L'.' || code[e] == L'_' || code[e] == L'x' || code[e] == L'X')) e++;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::CodeNumber);
            i = (int)e;
            continue;
        }
        if (isIdentStart(c)) {
            size_t e = (size_t)i;
            while (e < (size_t)n && isIdent(code[e])) e++;
            std::wstring w = code.substr((size_t)i, e - (size_t)i);
            if (keywords.count(w)) add(w, InlineRole::CodeKeyword);
            else if (types.count(w) || (!w.empty() && iswupper(w[0]) && w.size() > 1 && w.find(L'_') == std::wstring::npos))
                add(w, InlineRole::CodeType);
            else add(w, InlineRole::Text);
            i = (int)e;
            continue;
        }
        if (iswspace(c)) {
            size_t e = (size_t)i;
            while (e < (size_t)n && iswspace(code[e])) e++;
            add(code.substr((size_t)i, e - (size_t)i), InlineRole::Text);
            i = (int)e;
            continue;
        }
        if (wcschr(L"{}[]()<>+-*/%=!&|^~?:;,.\\", c)) {
            add(std::wstring(1, c), InlineRole::CodePunct);
            i++;
            continue;
        }
        add(std::wstring(1, c), InlineRole::Text);
        i++;
    }
    if (out.empty()) {
        Inline r;
        r.text = code;
        out.push_back(std::move(r));
    }
    return out;
}
