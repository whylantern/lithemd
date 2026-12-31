#include "view.h"
#include "view_internal.h"
#include "render.h"
#include "latex.h"
#include "pdf.h"
#include "i18n.h"
#include "platform/win32/ink_fit.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cwctype>
#include <map>
#include <functional>
#include <shellapi.h>
#include <commctrl.h>
#include <windowsx.h>

namespace {
constexpr float kInkPageRefWidth = 1000.0f;
float DistanceToSegment(float px, float py, float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay;
    float len2 = dx * dx + dy * dy;
    if (len2 < 0.0001f) return std::sqrt((px - ax) * (px - ax) + (py - ay) * (py - ay));
    float t = Clampf(((px - ax) * dx + (py - ay) * dy) / len2, 0.0f, 1.0f);
    float qx = ax + dx * t, qy = ay + dy * t;
    return std::sqrt((px - qx) * (px - qx) + (py - qy) * (py - qy));
}

bool ShiftHeld() {
    return (GetKeyState(VK_SHIFT) & 0x8000) != 0;
}

LRESULT CALLBACK InkEditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                     UINT_PTR, DWORD_PTR) {
    bool multiline = (GetWindowLongW(hwnd, GWL_STYLE) & ES_MULTILINE) != 0;
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            PostMessageW(GetParent(hwnd), WM_INK_CANCEL, 0, 0);
            return 0;
        }
        if (wp == VK_RETURN) {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
                        (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (!multiline || ctrl) {
                PostMessageW(GetParent(hwnd), WM_INK_COMMIT, 0, 0);
                return 0;
            }
        }
    }
    if (msg == WM_CHAR) {
        if (wp == 27) return 0;
        if (!multiline && (wp == L'\r' || wp == L'\n')) return 0;
    }
    if (msg == WM_KILLFOCUS) PostMessageW(GetParent(hwnd), WM_INK_COMMIT, 0, 0);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, InkEditSubclassProc, 1);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CommentEditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                          UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) {
            PostMessageW(GetParent(hwnd), WM_COMMENT_CANCEL, 0, 0);
            return 0;
        }
        if (wp == VK_RETURN) {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
                        (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl) {
                PostMessageW(GetParent(hwnd), WM_COMMENT_COMMIT, 0, 0);
                return 0;
            }
        }
    }
    if (msg == WM_CHAR && wp == 27) return 0;
    if (msg == WM_KILLFOCUS) PostMessageW(GetParent(hwnd), WM_COMMENT_COMMIT, 0, 0);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, CommentEditSubclassProc, 2);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool PointInPolygon(const std::vector<InkPoint>& poly, float x, float y) {
    if (poly.size() < 3) return false;
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        float xi = poly[i].x, yi = poly[i].y;
        float xj = poly[j].x, yj = poly[j].y;
        if (((yi > y) != (yj > y)) &&
            (x < (xj - xi) * (y - yi) / (yj - yi + 1e-20f) + xi))
            inside = !inside;
    }
    return inside;
}
} // namespace

// ---------------------------------------------------------------- ink
namespace {

JNode NoteNumber(double value) {
    JNode n;
    n.kind = JKind::Number;
    n.number = value;
    wchar_t buf[40];
    swprintf(buf, 40, L"%.3f", value);
    n.raw = buf;
    return n;
}

JNode NoteInt(int value) {
    JNode n;
    n.kind = JKind::Number;
    n.number = value;
    n.raw = std::to_wstring(value);
    return n;
}

JNode NoteBool(bool value) {
    JNode n;
    n.kind = JKind::Bool;
    n.boolean = value;
    return n;
}

JNode NoteString(const std::wstring& value) {
    JNode n;
    n.kind = JKind::String;
    n.str = value;
    return n;
}

JNode NoteArray() {
    JNode n;
    n.kind = JKind::Array;
    return n;
}

JNode NoteObject() {
    JNode n;
    n.kind = JKind::Object;
    return n;
}

JNode NotePoint(const InkPoint& p) {
    JNode n = NoteArray();
    n.items.push_back(NoteNumber(p.x));
    n.items.push_back(NoteNumber(p.y));
    return n;
}

JNode NoteColor(const Color& c) {
    JNode n = NoteArray();
    n.items.push_back(NoteNumber(c.r));
    n.items.push_back(NoteNumber(c.g));
    n.items.push_back(NoteNumber(c.b));
    n.items.push_back(NoteNumber(c.a));
    return n;
}

JNode NoteRect(const DRect& r) {
    JNode n = NoteArray();
    n.items.push_back(NoteNumber(r.x));
    n.items.push_back(NoteNumber(r.y));
    n.items.push_back(NoteNumber(r.w));
    n.items.push_back(NoteNumber(r.h));
    return n;
}

bool ReadDouble(const JNode* n, double& out) {
    if (!n) return false;
    if (n->kind == JKind::Number) {
        if (!std::isfinite(n->number)) return false;
        out = n->number;
        return true;
    }
    if (n->kind == JKind::String) {
        wchar_t* end = nullptr;
        double v = wcstod(n->str.c_str(), &end);
        if (end && end != n->str.c_str() && *end == 0 && std::isfinite(v)) {
            out = v;
            return true;
        }
    }
    return false;
}

bool ReadNumber(const JNode* n, float& out) {
    double v = 0;
    if (!ReadDouble(n, v)) return false;
    float f = (float)v;
    if (!std::isfinite(f)) return false;
    out = f;
    return true;
}

bool ReadInt(const JNode* n, int& out) {
    double v = 0;
    if (!ReadDouble(n, v)) return false;
    if (v < (double)INT_MIN + 0.5 || v > (double)INT_MAX - 0.5) return false;
    out = (int)std::lround(v);
    return true;
}

bool ReadPoint(const JNode* n, InkPoint& p) {
    if (!n || n->kind != JKind::Array || n->items.size() < 2) return false;
    return ReadNumber(&n->items[0], p.x) && ReadNumber(&n->items[1], p.y);
}

bool ReadColor(const JNode* n, Color& c) {
    if (!n || n->kind != JKind::Array || n->items.size() < 3) return false;
    float r = 0, g = 0, b = 0, a = 1;
    if (!ReadNumber(&n->items[0], r) || !ReadNumber(&n->items[1], g) ||
        !ReadNumber(&n->items[2], b)) return false;
    if (n->items.size() > 3) ReadNumber(&n->items[3], a);
    c.r = std::clamp(r, 0.0f, 1.0f);
    c.g = std::clamp(g, 0.0f, 1.0f);
    c.b = std::clamp(b, 0.0f, 1.0f);
    c.a = std::clamp(a, 0.0f, 1.0f);
    return true;
}

bool ReadRect(const JNode* n, DRect& r) {
    if (!n || n->kind != JKind::Array || n->items.size() < 4) return false;
    if (!ReadNumber(&n->items[0], r.x) || !ReadNumber(&n->items[1], r.y) ||
        !ReadNumber(&n->items[2], r.w) || !ReadNumber(&n->items[3], r.h)) return false;
    return r.w >= 0 && r.h >= 0;
}

} // namespace

bool DocView::CanAnnotate() const {
    return doc_ && !previewMode_ && !editor_ && errorMessage_.empty();
}

bool DocView::AnnotationsVisible() const {
    if (!settings_) return true;
    if (settings_->showAnnotations) return true;
    return inkMode_ && !exporting_;
}

std::wstring DocView::NotesPath() const {
    if (!doc_ || doc_->path.empty()) return L"";
    std::wstring cfg = (settings_ && !settings_->configPath.empty())
        ? settings_->configPath : Settings::ResolveConfigPath();
    std::wstring normalized = ToLower(AbsolutePath(doc_->path));
    uint64_t hash = 1469598103934665603ull;
    for (wchar_t c : normalized) {
        hash ^= (uint64_t)c;
        hash *= 1099511628211ull;
    }
    wchar_t name[40];
    swprintf(name, 40, L"%016llX.json", (unsigned long long)hash);
    std::wstring dir = PathDir(cfg);
    std::wstring fresh = PathJoin(dir, L"lithemd-notes");
    std::wstring legacy = PathJoin(dir, L"openmd-notes");
    if (DirExists(legacy) && !DirExists(fresh)) return PathJoin(legacy, name);
    return PathJoin(fresh, name);
}

void DocView::ClearAnnotations() {
    if (inkEdit_) InkCommitText();
    ReadSelClear();
    if (commentEdit_) InkCloseCommentEditor();
    hoverCommentKind_ = 0;
    hoverCommentId_ = 0;
    commentIcons_.clear();
    inkLayers_.clear();
    hasPendingLegacyPagedInk_ = false;
    pendingLegacyPagedInk_ = InkLayer{};
    inkActivePage_ = -1;
    inkSelectionPage_ = -1;
    inkEditPage_ = -1;
    pageHighlights_.clear();
    textHighlights_.clear();
    textHighlightPending_.clear();
    textHighlighting_ = false;
    inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
    inkCurrentShape_ = InkShape{};
    inkDrawing_ = false;
    inkFreehandActive_ = false;
    inkShapeDrawing_ = false;
    inkErasePushed_ = false;
    inkSelection_.clear();
    inkLassoing_ = false;
    inkLasso_.clear();
    pageHighlighting_ = false;
    inkDrawing_ = false;
    inkFreehandActive_ = false;
    DiscardNotesDraft();
    notesDirty_ = false;
    notesError_.clear();
    InvalidateAll();
    if (events_.statusChanged) events_.statusChanged();
}

std::wstring DocView::NotesDraftPath() const {
    std::wstring path = NotesPath();
    return path.empty() ? L"" : path + L".draft";
}

void DocView::CancelNotesDraft() {
    if (hwnd_) KillTimer(hwnd_, 5);
}

void DocView::DiscardNotesDraft() {
    CancelNotesDraft();
    std::wstring draft = NotesDraftPath();
    if (!draft.empty() && FileExists(draft)) DeleteFileW(draft.c_str());
    notesDraftRestored_ = false;
}

void DocView::ScheduleNotesDraft() {
    if (!hwnd_ || !CanSaveNotes()) return;
    KillTimer(hwnd_, 5);
    SetTimer(hwnd_, 5, 1200, nullptr);
}

void DocView::MarkNotesDirty() {
    if (!notesDirty_) {
        notesDirty_ = true;
        if (events_.statusChanged) events_.statusChanged();
    }
    ScheduleNotesDraft();
}

bool DocView::SaveNotesDraft() {
    if (!notesDirty_ || !CanSaveNotes()) return false;
    if (inkEdit_ || inkDrawing_ || inkFreehandActive_ || inkShapeDrawing_ || textHighlighting_) {
        if (hwnd_) SetTimer(hwnd_, 5, 600, nullptr);
        return false;
    }
    std::wstring path = NotesDraftPath();
    if (path.empty()) return false;
    EnsureDir(PathDir(path));
    return WriteTextFile(path, BuildNotesJson());
}

std::wstring DocView::BuildNotesJson() {
    auto buildLayerNode = [&](const DocView::InkLayer& layer, float posX, float posY,
                              float sizeScale) -> JNode {
        JNode layerNode = NoteObject();
        JNode strokes = NoteArray();
        for (auto& s : layer.strokes) {
            JNode n = NoteObject();
            JNode points = NoteArray();
            for (auto& p : s.points) points.items.push_back(NotePoint({ p.x * posX, p.y * posY }));
            n.members.emplace_back(L"points", points);
            n.members.emplace_back(L"color", NoteColor(s.color));
            n.members.emplace_back(L"width", NoteNumber(s.width * sizeScale));
            n.members.emplace_back(L"group", NoteInt(s.group));
            if (s.highlighter) n.members.emplace_back(L"highlighter", NoteBool(true));
            strokes.items.push_back(std::move(n));
        }
        JNode shapes = NoteArray();
        for (auto& s : layer.shapes) {
            JNode n = NoteObject();
            n.members.emplace_back(L"kind", NoteInt(s.kind));
            n.members.emplace_back(L"a", NotePoint({ s.a.x * posX, s.a.y * posY }));
            n.members.emplace_back(L"b", NotePoint({ s.b.x * posX, s.b.y * posY }));
            n.members.emplace_back(L"color", NoteColor(s.color));
            n.members.emplace_back(L"width", NoteNumber(s.width * sizeScale));
            n.members.emplace_back(L"rotation", NoteNumber(s.rotation));
            n.members.emplace_back(L"group", NoteInt(s.group));
            shapes.items.push_back(std::move(n));
        }
        JNode texts = NoteArray();
        for (auto& t : layer.texts) {
            JNode n = NoteObject();
            n.members.emplace_back(L"at", NotePoint({ t.at.x * posX, t.at.y * posY }));
            n.members.emplace_back(L"text", NoteString(t.text));
            n.members.emplace_back(L"color", NoteColor(t.color));
            n.members.emplace_back(L"size", NoteNumber(t.size * sizeScale));
            n.members.emplace_back(L"rotation", NoteNumber(t.rotation));
            n.members.emplace_back(L"group", NoteInt(t.group));
            if (t.width > 0.001f) n.members.emplace_back(L"width", NoteNumber(t.width * sizeScale));
            if (!t.font.empty()) n.members.emplace_back(L"font", NoteString(t.font));
            if (t.bold) n.members.emplace_back(L"bold", NoteBool(true));
            if (t.italic) n.members.emplace_back(L"italic", NoteBool(true));
            if (t.underline) n.members.emplace_back(L"underline", NoteBool(true));
            if (t.align) n.members.emplace_back(L"align", NoteInt(t.align));
            if (t.bgAlpha > 0.001f) n.members.emplace_back(L"bgAlpha", NoteNumber(t.bgAlpha));
            if (t.border) n.members.emplace_back(L"border", NoteBool(true));
            texts.items.push_back(std::move(n));
        }
        layerNode.members.emplace_back(L"strokes", std::move(strokes));
        layerNode.members.emplace_back(L"shapes", std::move(shapes));
        layerNode.members.emplace_back(L"texts", std::move(texts));
        return layerNode;
    };

    JNode root = NoteObject();
    root.members.emplace_back(L"version", NoteInt(2));
    root.members.emplace_back(L"document", NoteString(AbsolutePath(doc_->path)));

    JNode layers = NoteObject();
    JNode pagedInk = NoteObject();
    for (auto& entry : inkLayers_) {
        auto& layer = entry.second;
        if (layer.strokes.empty() && layer.shapes.empty() && layer.texts.empty()) continue;
        if (entry.first < 0) {
            int page = -entry.first - 1;
            float refH = PageInkRefHeight(page);
            if (refH <= 0.001f) refH = kInkPageRefWidth;
            JNode layerNode = buildLayerNode(layer, 1.0f / kInkPageRefWidth, 1.0f / refH,
                                            1.0f / kInkPageRefWidth);
            pagedInk.members.emplace_back(std::to_wstring(page), std::move(layerNode));
        } else {
            JNode layerNode = buildLayerNode(layer, 1.0f, 1.0f, 1.0f);
            layers.members.emplace_back(std::to_wstring(entry.first), std::move(layerNode));
        }
    }
    root.members.emplace_back(L"layers", std::move(layers));
    root.members.emplace_back(L"pagedInk", std::move(pagedInk));

    JNode highlights = NoteObject();
    for (auto& entry : pageHighlights_) {
        if (entry.second.empty()) continue;
        JNode page = NoteArray();
        for (auto& h : entry.second) {
            JNode item = NoteObject();
            item.members.emplace_back(L"color", NoteColor(h.color));
            if (h.id > 0) item.members.emplace_back(L"id", NoteInt(h.id));
            if (!h.quote.empty()) item.members.emplace_back(L"quote", NoteString(h.quote));
            if (!h.note.empty()) item.members.emplace_back(L"note", NoteString(h.note));
            JNode rects = NoteArray();
            for (auto& r : h.rects) rects.items.push_back(NoteRect(r));
            item.members.emplace_back(L"rects", rects);
            page.items.push_back(std::move(item));
        }
        highlights.members.emplace_back(std::to_wstring(entry.first), std::move(page));
    }
    root.members.emplace_back(L"pdfHighlights", std::move(highlights));

    JNode textHl = NoteArray();
    for (auto& h : textHighlights_) {
        JNode item = NoteObject();
        item.members.emplace_back(L"block", NoteInt(h.block));
        item.members.emplace_back(L"start", NoteInt(h.start));
        item.members.emplace_back(L"length", NoteInt(h.length));
        item.members.emplace_back(L"color", NoteColor(h.color));
        if (h.id > 0) item.members.emplace_back(L"id", NoteInt(h.id));
        if (!h.quote.empty()) item.members.emplace_back(L"quote", NoteString(h.quote));
        if (!h.note.empty()) item.members.emplace_back(L"note", NoteString(h.note));
        textHl.items.push_back(std::move(item));
    }
    root.members.emplace_back(L"textHighlights", std::move(textHl));

    return PrettyJson(root) + L"\n";
}

bool DocView::SaveNotes(std::wstring* error) {
    if (error) error->clear();
    if (!doc_ || doc_->path.empty()) {
        if (error) *error = L"当前没有可保存的文档";
        return false;
    }
    if (inkEdit_) InkCommitText();
    if (inkDrawing_ || inkFreehandActive_ || inkShapeDrawing_ || textHighlighting_) InkEnd();
    std::wstring path = NotesPath();
    if (path.empty()) {
        if (error) *error = L"无法确定笔记文件位置";
        return false;
    }
    std::wstring text = BuildNotesJson();
    EnsureDir(PathDir(path));
    if (!WriteTextFile(path, text)) {
        if (error) *error = L"无法写入笔记文件";
        SaveNotesDraft();
        return false;
    }
    DiscardNotesDraft();
    notesDirty_ = false;
    notesError_.clear();
    if (events_.statusChanged) events_.statusChanged();
    return true;
}

bool DocView::LoadNotes(std::wstring* error) {
    if (error) error->clear();
    notesError_.clear();
    notesDraftRestored_ = false;
    CancelNotesDraft();
    if (!doc_ || doc_->path.empty()) return true;
    std::wstring mainPath = NotesPath();
    if (mainPath.empty()) return true;
    std::wstring draftPath = NotesDraftPath();
    JNode root;
    bool fromDraft = false;
    bool loaded = false;
    auto loadNodeFrom = [&](const std::wstring& path, bool reportError) -> bool {
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
            uint64_t noteSize = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
            if (noteSize > 64ull * 1024 * 1024) {
                if (reportError) {
                    notesError_ = L"笔记文件超过 64 MB，已跳过加载";
                    if (error) *error = notesError_;
                }
                return false;
            }
        }
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(path, bytes)) {
            if (reportError) {
                notesError_ = L"无法读取笔记文件";
                if (error) *error = notesError_;
            }
            return false;
        }
        std::wstring enc, text = DecodeBytes(bytes, enc);
        JNode parsed;
        if (!ParseJson(text, parsed) || parsed.kind != JKind::Object) {
            if (reportError) {
                notesError_ = L"笔记文件格式无效";
                if (error) *error = notesError_;
            }
            return false;
        }
        std::wstring stored;
        if (auto* docNode = parsed.Get(L"document"); docNode && docNode->kind == JKind::String)
            stored = docNode->str;
        if (!stored.empty() && _wcsicmp(stored.c_str(), AbsolutePath(doc_->path).c_str()) != 0) {
            if (reportError) {
                notesError_ = L"笔记文件属于其他文档";
                if (error) *error = notesError_;
            }
            return false;
        }
        root = std::move(parsed);
        return true;
    };
    if (!draftPath.empty() && FileExists(draftPath)) {
        if (loadNodeFrom(draftPath, false)) {
            fromDraft = true;
            loaded = true;
        } else {
            DeleteFileW(draftPath.c_str());
        }
    }
    if (!loaded) {
        if (!FileExists(mainPath)) return true;
        if (!loadNodeFrom(mainPath, true)) return false;
    }

    constexpr size_t kMaxInkItems = 200000;
    constexpr size_t kMaxInkPoints = 2000000;
    constexpr size_t kMaxHighlights = 50000;
    constexpr int kMaxInkGroup = 1000000;
    size_t inkItems = 0;
    size_t inkPoints = 0;
    size_t highlightItems = 0;
    bool notesTruncated = false;
    auto takeInkItem = [&]() -> bool {
        if (inkItems >= kMaxInkItems) {
            notesTruncated = true;
            return false;
        }
        inkItems++;
        return true;
    };
    auto parseLayerNode = [&](const JNode& node, float posX, float posY,
                              float sizeScale) -> InkLayer {
        InkLayer layer;
        if (auto* strokes = node.Get(L"strokes"); strokes && strokes->kind == JKind::Array) {
            for (auto& sn : strokes->items) {
                if (sn.kind != JKind::Object) continue;
                if (!takeInkItem()) break;
                InkStroke s;
                if (auto* points = sn.Get(L"points"); points && points->kind == JKind::Array) {
                    for (auto& pn : points->items) {
                        if (inkPoints >= kMaxInkPoints) {
                            notesTruncated = true;
                            break;
                        }
                        InkPoint p;
                        if (ReadPoint(&pn, p)) {
                            p.x *= posX;
                            p.y *= posY;
                            if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
                            s.points.push_back(p);
                            inkPoints++;
                        }
                    }
                }
                if (s.points.empty()) continue;
                if (auto* c = sn.Get(L"color")) ReadColor(c, s.color);
                if (auto* w = sn.Get(L"width")) ReadNumber(w, s.width);
                if (auto* g = sn.Get(L"group")) ReadInt(g, s.group);
                if (auto* h = sn.Get(L"highlighter"); h && h->kind == JKind::Bool)
                    s.highlighter = h->boolean;
                s.width = std::clamp(s.width * sizeScale, 0.05f, 2000.0f);
                s.group = std::clamp(s.group, 0, kMaxInkGroup);
                layer.groupSeq = std::max(layer.groupSeq, s.group + 1);
                layer.strokes.push_back(std::move(s));
            }
        }
        if (auto* shapes = node.Get(L"shapes"); shapes && shapes->kind == JKind::Array) {
            for (auto& sn : shapes->items) {
                if (sn.kind != JKind::Object) continue;
                if (!takeInkItem()) break;
                InkShape s;
                if (auto* k = sn.Get(L"kind")) ReadInt(k, s.kind);
                if (auto* a = sn.Get(L"a")) {
                    if (ReadPoint(a, s.a)) { s.a.x *= posX; s.a.y *= posY; }
                }
                if (auto* b = sn.Get(L"b")) {
                    if (ReadPoint(b, s.b)) { s.b.x *= posX; s.b.y *= posY; }
                }
                if (auto* c = sn.Get(L"color")) ReadColor(c, s.color);
                if (auto* w = sn.Get(L"width")) ReadNumber(w, s.width);
                if (auto* r = sn.Get(L"rotation")) ReadNumber(r, s.rotation);
                if (auto* g = sn.Get(L"group")) ReadInt(g, s.group);
                s.width = std::clamp(s.width * sizeScale, 0.05f, 2000.0f);
                s.group = std::clamp(s.group, 0, kMaxInkGroup);
                layer.groupSeq = std::max(layer.groupSeq, s.group + 1);
                layer.shapes.push_back(std::move(s));
            }
        }
        if (auto* texts = node.Get(L"texts"); texts && texts->kind == JKind::Array) {
            for (auto& tn : texts->items) {
                if (tn.kind != JKind::Object) continue;
                if (!takeInkItem()) break;
                InkText t;
                if (auto* a = tn.Get(L"at")) {
                    if (ReadPoint(a, t.at)) { t.at.x *= posX; t.at.y *= posY; }
                }
                if (auto* v = tn.Get(L"text"); v && v->kind == JKind::String) t.text = v->str;
                if (auto* c = tn.Get(L"color")) ReadColor(c, t.color);
                if (auto* sz = tn.Get(L"size")) ReadNumber(sz, t.size);
                if (auto* r = tn.Get(L"rotation")) ReadNumber(r, t.rotation);
                if (auto* g = tn.Get(L"group")) ReadInt(g, t.group);
                if (auto* w = tn.Get(L"width")) ReadNumber(w, t.width);
                if (auto* f = tn.Get(L"font"); f && f->kind == JKind::String) t.font = f->str;
                if (auto* b = tn.Get(L"bold"); b && b->kind == JKind::Bool) t.bold = b->boolean;
                if (auto* i = tn.Get(L"italic"); i && i->kind == JKind::Bool) t.italic = i->boolean;
                if (auto* u = tn.Get(L"underline"); u && u->kind == JKind::Bool) t.underline = u->boolean;
                if (auto* a = tn.Get(L"align")) ReadInt(a, t.align);
                if (auto* bg = tn.Get(L"bgAlpha")) ReadNumber(bg, t.bgAlpha);
                if (auto* br = tn.Get(L"border"); br && br->kind == JKind::Bool) t.border = br->boolean;
                t.size = std::clamp(t.size * sizeScale, 1.0f, 10000.0f);
                if (t.width > 0.001f) t.width *= sizeScale;
                t.align = std::clamp(t.align, 0, 2);
                t.width = std::max(0.0f, t.width);
                t.bgAlpha = Clampf(t.bgAlpha, 0.0f, 0.6f);
                t.group = std::clamp(t.group, 0, kMaxInkGroup);
                if (t.text.empty()) continue;
                layer.groupSeq = std::max(layer.groupSeq, t.group + 1);
                layer.texts.push_back(std::move(t));
            }
        }
        return layer;
    };

    inkLayers_.clear();
    hasPendingLegacyPagedInk_ = false;
    pendingLegacyPagedInk_ = InkLayer{};
    inkActivePage_ = -1;
    inkSelectionPage_ = -1;
    inkEditPage_ = -1;
    pageHighlights_.clear();
    textHighlights_.clear();
    inkSelection_.clear();
    nextHighlightId_ = 1;
    if (auto* pagedInk = root.Get(L"pagedInk"); pagedInk && pagedInk->kind == JKind::Object && paged_) {
        for (auto& entry : pagedInk->members) {
            wchar_t* end = nullptr;
            long page = wcstol(entry.first.c_str(), &end, 10);
            if (!end || end == entry.first.c_str() || *end != 0) continue;
            if (page < 0 || page >= paged_->PageCount()) continue;
            float refH = PageInkRefHeight((int)page);
            if (refH <= 0.001f) refH = kInkPageRefWidth;
            InkLayer layer = parseLayerNode(entry.second, kInkPageRefWidth, refH,
                                            kInkPageRefWidth);
            inkLayers_[PagedInkKey((int)page)] = std::move(layer);
        }
    }
    if (auto* layers = root.Get(L"layers"); layers && layers->kind == JKind::Object) {
        for (auto& entry : layers->members) {
            wchar_t* end = nullptr;
            long key = wcstol(entry.first.c_str(), &end, 10);
            if (!end || end == entry.first.c_str() || *end != 0) continue;
            if (key < 0 || key > 1000000) continue;
            InkLayer layer = parseLayerNode(entry.second, 1.0f, 1.0f, 1.0f);
            if (paged_ && key == 4) {
                // Legacy v1 paged ink used layout-dependent content coordinates.
                // Defer migration until the view has its real client width.
                pendingLegacyPagedInk_ = std::move(layer);
                hasPendingLegacyPagedInk_ = true;
            } else {
                inkLayers_[(int)key] = std::move(layer);
            }
        }
    }
    if (auto* highlights = root.Get(L"pdfHighlights"); highlights && highlights->kind == JKind::Object) {
        for (auto& entry : highlights->members) {
            wchar_t* end = nullptr;
            long page = wcstol(entry.first.c_str(), &end, 10);
            if (!end || end == entry.first.c_str() || *end != 0 ||
                entry.second.kind != JKind::Array || !paged_ ||
                page < 0 || page >= paged_->PageCount()) continue;
            std::vector<PageHighlight> list;
            for (auto& hn : entry.second.items) {
                if (hn.kind != JKind::Object) continue;
                if (highlightItems >= kMaxHighlights) {
                    notesTruncated = true;
                    break;
                }
                highlightItems++;
                PageHighlight h;
                if (auto* color = hn.Get(L"color")) ReadColor(color, h.color);
                if (auto* id = hn.Get(L"id")) ReadInt(id, h.id);
                if (auto* q = hn.Get(L"quote"); q && q->kind == JKind::String) h.quote = q->str;
                if (auto* note = hn.Get(L"note"); note && note->kind == JKind::String) h.note = note->str;
                if (h.id <= 0 || h.id > 100000000) h.id = nextHighlightId_++;
                nextHighlightId_ = std::max(nextHighlightId_, h.id + 1);
                if (auto* rects = hn.Get(L"rects"); rects && rects->kind == JKind::Array) {
                    for (auto& rn : rects->items) {
                        DRect r;
                        if (ReadRect(&rn, r)) h.rects.push_back(r);
                    }
                }
                if (!h.rects.empty()) list.push_back(std::move(h));
            }
            if (!list.empty()) pageHighlights_[(int)page] = std::move(list);
        }
    }
    if (auto* textHl = root.Get(L"textHighlights"); textHl && textHl->kind == JKind::Array) {
        textHighlights_.clear();
        for (auto& hn : textHl->items) {
            if (hn.kind != JKind::Object) continue;
            if (highlightItems >= kMaxHighlights) {
                notesTruncated = true;
                break;
            }
            highlightItems++;
            TextHighlight h;
            if (auto* b = hn.Get(L"block")) ReadInt(b, h.block);
            if (auto* s = hn.Get(L"start")) ReadInt(s, h.start);
            if (auto* l = hn.Get(L"length")) ReadInt(l, h.length);
            if (auto* c = hn.Get(L"color")) ReadColor(c, h.color);
            if (auto* id = hn.Get(L"id")) ReadInt(id, h.id);
            if (auto* q = hn.Get(L"quote"); q && q->kind == JKind::String) h.quote = q->str;
            if (auto* note = hn.Get(L"note"); note && note->kind == JKind::String) h.note = note->str;
            if (h.id <= 0 || h.id > 100000000) h.id = nextHighlightId_++;
            nextHighlightId_ = std::max(nextHighlightId_, h.id + 1);
            if (h.block >= 0 && h.start >= 0 && h.length > 0) textHighlights_.push_back(h);
        }
    }
    if (notesTruncated) {
        notesError_ = L"笔记内容过多，已跳过超出部分";
        if (error) *error = notesError_;
    }
    notesDirty_ = fromDraft;
    notesDraftRestored_ = fromDraft;
    if (events_.statusChanged) events_.statusChanged();
    InvalidateAll();
    return true;
}

bool DocView::MigrateLegacyPagedInk() {
    if (!hasPendingLegacyPagedInk_) return false;
    if (!paged_ || !doc_ || !pagedState_.error.empty()) return false;
    float viewW = PageWidth();
    if (viewW < 320.0f) return false;
    PagedGeometry g = ComputePagedGeometry(viewW);
    if (!g.valid || g.pages.empty()) return false;
    InkLayer layer = std::move(pendingLegacyPagedInk_);
    pendingLegacyPagedInk_ = InkLayer{};
    hasPendingLegacyPagedInk_ = false;
    auto closestPage = [&](float x, float y) {
        int best = -1;
        float bestD = 1e18f;
        for (int i = 0; i < (int)g.pages.size(); i++) {
            const DRect& r = g.pages[(size_t)i].rect;
            float dx = std::max({ r.x - x, 0.0f, x - (r.x + r.w) });
            float dy = std::max({ r.y - y, 0.0f, y - (r.y + r.h) });
            float d = dx * dx + dy * dy;
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    };
    auto mapPoint = [&](int page, float x, float y, InkPoint& out) {
        const DRect& r = g.pages[(size_t)page].rect;
        float refH = PageInkRefHeight(page);
        if (refH <= 0.001f) refH = kInkPageRefWidth;
        out.x = Clampf((x - r.x) / std::max(1.0f, r.w) * kInkPageRefWidth,
                       0.0f, kInkPageRefWidth);
        out.y = Clampf((y - r.y) / std::max(1.0f, r.h) * refH,
                       0.0f, refH);
    };
    auto pageSizeScale = [&](int page) {
        const DRect& r = g.pages[(size_t)page].rect;
        return kInkPageRefWidth / std::max(1.0f, r.w);
    };
    auto targetLayer = [&](int page) -> InkLayer& {
        return inkLayers_[PagedInkKey(page)];
    };
    bool migrated = false;
    for (auto& s : layer.strokes) {
        if (s.points.empty()) continue;
        float cx = 0, cy = 0;
        for (auto& p : s.points) { cx += p.x; cy += p.y; }
        cx /= (float)s.points.size();
        cy /= (float)s.points.size();
        int page = closestPage(cx, cy);
        if (page < 0) continue;
        InkStroke copy = s;
        float scale = pageSizeScale(page);
        copy.width *= scale;
        copy.inkFitReady = false;
        copy.inkFitSourceCount = 0;
        copy.inkFitPoints.clear();
        for (auto& p : copy.points) mapPoint(page, p.x, p.y, p);
        auto& target = targetLayer(page);
        target.groupSeq = std::max(target.groupSeq, copy.group + 1);
        target.strokes.push_back(std::move(copy));
        migrated = true;
    }
    for (auto& s : layer.shapes) {
        int page = closestPage((s.a.x + s.b.x) * 0.5f, (s.a.y + s.b.y) * 0.5f);
        if (page < 0) continue;
        InkShape copy = s;
        float scale = pageSizeScale(page);
        copy.width *= scale;
        mapPoint(page, copy.a.x, copy.a.y, copy.a);
        mapPoint(page, copy.b.x, copy.b.y, copy.b);
        auto& target = targetLayer(page);
        target.groupSeq = std::max(target.groupSeq, copy.group + 1);
        target.shapes.push_back(std::move(copy));
        migrated = true;
    }
    for (auto& t : layer.texts) {
        int page = closestPage(t.at.x, t.at.y);
        if (page < 0) continue;
        InkText copy = t;
        float scale = pageSizeScale(page);
        copy.size *= scale;
        if (copy.width > 0.001f) copy.width *= scale;
        mapPoint(page, copy.at.x, copy.at.y, copy.at);
        auto& target = targetLayer(page);
        target.groupSeq = std::max(target.groupSeq, copy.group + 1);
        target.texts.push_back(std::move(copy));
        migrated = true;
    }
    if (migrated) {
        std::wstring saveError;
        SaveNotes(&saveError);
        if (events_.statusChanged) events_.statusChanged();
    }
    return migrated;
}

bool DocView::PageRect(int index, float& x, float& y, float& w, float& h) const {
    if (!paged_ || index < 0 || index >= paged_->PageCount()) return false;
    PagedGeometry g = ComputePagedGeometry(PageWidth());
    if (!g.valid || index >= (int)g.pages.size()) return false;
    const auto& entry = g.pages[(size_t)index];
    x = entry.rect.x - scrollX_;
    y = entry.rect.y - scrollY_;
    w = entry.rect.w;
    h = entry.rect.h;
    return true;
}

void DocView::LoadPageText(int page) {
    if (!paged_ || page < 0 || page >= paged_->PageCount()) return;
    if (pageTextCache_.find(page) != pageTextCache_.end()) return;
    std::vector<PagedChar> raw;
    if (!paged_->PageText(page, raw)) {
        pageTextCache_[page] = {};
        return;
    }
    float pw = 1, ph = 1;
    paged_->PageSize(page, pw, ph);
    if (pw <= 1 || ph <= 1) { pageTextCache_[page] = {}; return; }
    std::vector<PagedChar> normalized;
    normalized.reserve(raw.size());
    for (auto& c : raw) {
        PagedChar n;
        n.left = c.left / pw;
        n.right = c.right / pw;
        float a = 1.0f - c.top / ph;
        float b = 1.0f - c.bottom / ph;
        n.top = std::min(a, b);
        n.bottom = std::max(a, b);
        n.ch = c.ch;
        normalized.push_back(n);
    }
    pageTextCache_[page] = std::move(normalized);
}

void DocView::FinishPageHighlight(float sx0, float sy0, float sx1, float sy1) {
    bool active = pageHighlighting_;
    pageHighlighting_ = false;
    pageHighlightDragRect_ = DRect{};
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (!active || pageHighlightPage_ < 0 || !paged_) { InvalidateAll(); return; }
    float px = 0, py = 0, pw = 0, ph = 0;
    if (!PageRect(pageHighlightPage_, px, py, pw, ph) || pw <= 1 || ph <= 1) {
        InvalidateAll();
        return;
    }
    float x0 = std::min(sx0, sx1), x1 = std::max(sx0, sx1);
    float y0 = std::min(sy0, sy1), y1 = std::max(sy0, sy1);
    x0 = Clampf(x0, px, px + pw);
    x1 = Clampf(x1, px, px + pw);
    y0 = Clampf(y0, py, py + ph);
    y1 = Clampf(y1, py, py + ph);
    if (x1 - x0 < 2 || y1 - y0 < 2) { InvalidateAll(); return; }
    DRect sel{ (x0 - px) / pw, (y0 - py) / ph, (x1 - x0) / pw, (y1 - y0) / ph };
    LoadPageText(pageHighlightPage_);
    auto& chars = pageTextCache_[pageHighlightPage_];
    struct LineBox { float top, bottom, left, right; };
    std::vector<LineBox> lines;
    for (auto& c : chars) {
        if (iswspace((wint_t)c.ch)) continue;
        if (c.right <= sel.x || c.left >= sel.x + sel.w ||
            c.bottom <= sel.y || c.top >= sel.y + sel.h) continue;
        bool merged = false;
        for (auto& line : lines) {
            float overlap = std::min(line.bottom, c.bottom) - std::max(line.top, c.top);
            if (overlap > std::min(line.bottom - line.top, c.bottom - c.top) * 0.45f) {
                line.top = std::min(line.top, c.top);
                line.bottom = std::max(line.bottom, c.bottom);
                line.left = std::min(line.left, c.left);
                line.right = std::max(line.right, c.right);
                merged = true;
                break;
            }
        }
        if (!merged) lines.push_back({ c.top, c.bottom, c.left, c.right });
    }
    PageHighlight h;
    h.id = nextHighlightId_++;
    h.color = CurrentInkColor();
    h.color.a = 0.34f;
    for (auto& line : lines) {
        float padY = std::max(0.001f, (line.bottom - line.top) * 0.12f);
        h.rects.push_back({ line.left, line.top - padY,
                            std::max(0.001f, line.right - line.left),
                            (line.bottom - line.top) + padY * 2 });
    }
    for (auto& c : chars) {
        if (h.rects.empty()) break;
        float cx = (c.left + c.right) / 2.0f, cy = (c.top + c.bottom) / 2.0f;
        for (auto& r : h.rects) {
            if (cx >= r.x && cx <= r.x + r.w && cy >= r.y && cy <= r.y + r.h) {
                h.quote.push_back(c.ch);
                break;
            }
        }
    }
    if (h.rects.empty()) {
        // No text layer (e.g. scanned PDF): use a freehand highlighter stroke,
        // exactly like the pen fallback used by other non-text formats.
        InkPushUndo();
        InkStroke stroke;
        stroke.color = InkPalette().empty() ? HexColor(L"#FFD84D") : InkPalette()[(size_t)inkColor_];
        stroke.color.a = 1.0f;
        float hlScale = paged_ ? std::max(0.05f, PageInkScale(pageHighlightPage_)) : 1.0f;
        stroke.width = std::max(12.0f, inkWidth_ * 4.0f) / hlScale;
        stroke.highlighter = true;
        if (pageHighlightPath_.size() < 2)
            pageHighlightPath_ = { { sx0, sy0 }, { sx1, sy1 } };
        for (auto& p : pageHighlightPath_) {
            float cx = 0, cy = 0;
            if (InkScreenToContent(p.x, p.y, cx, cy)) stroke.points.push_back({ cx, cy });
        }
        if (stroke.points.size() >= 2) Ink().strokes.push_back(std::move(stroke));
        pageHighlightPath_.clear();
        MarkNotesDirty();
        InvalidateAll();
        return;
    }
    InkPushUndo();
    pageHighlights_[pageHighlightPage_].push_back(std::move(h));
    pageHighlightPath_.clear();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::PaintPageHighlights(Canvas& c, int page, float x, float y, float w, float h) {
    if (!AnnotationsVisible()) return;
    auto it = pageHighlights_.find(page);
    if (it != pageHighlights_.end()) {
        for (auto& hl : it->second) {
            for (auto& r : hl.rects)
                c.FillRect(x + r.x * w, y + r.y * h, r.w * w, r.h * h, hl.color);
        }
    }
    if (pageHighlighting_ && pageHighlightPage_ == page) {
        float x0 = std::min(pageHighlightDragRect_.x, pageHighlightDragRect_.x + pageHighlightDragRect_.w);
        float x1 = std::max(pageHighlightDragRect_.x, pageHighlightDragRect_.x + pageHighlightDragRect_.w);
        float y0 = std::min(pageHighlightDragRect_.y, pageHighlightDragRect_.y + pageHighlightDragRect_.h);
        float y1 = std::max(pageHighlightDragRect_.y, pageHighlightDragRect_.y + pageHighlightDragRect_.h);
        x0 = Clampf(x0, x, x + w); x1 = Clampf(x1, x, x + w);
        y0 = Clampf(y0, y, y + h); y1 = Clampf(y1, y, y + h);
        if (x1 > x0 && y1 > y0)
            c.FillRect(x0, y0, x1 - x0, y1 - y0, Color(CurrentInkColor().r, CurrentInkColor().g,
                                                        CurrentInkColor().b, 0.22f));
    }
}

int DocView::PagedInkKey(int page) const {
    return -(page + 1);
}

int DocView::ActiveInkPage() const {
    if (!SupportsPagedReading()) return -1;
    if (inkActivePage_ >= 0 && inkActivePage_ < paged_->PageCount()) return inkActivePage_;
    int current = CurrentPageIndex();
    return current >= 0 ? current : 0;
}

int DocView::PageAtScreen(float sx, float sy) const {
    if (!SupportsPagedReading()) return -1;
    for (int i = 0; i < paged_->PageCount(); i++) {
        float px = 0, py = 0, pw = 0, ph = 0;
        if (!PageRect(i, px, py, pw, ph)) continue;
        if (sx >= px && sx <= px + pw && sy >= py && sy <= py + ph) return i;
    }
    return -1;
}

float DocView::PageInkRefHeight(int page) const {
    if (page >= 0 && page < (int)pagedState_.pageSizes.size()) {
        float pw = pagedState_.pageSizes[(size_t)page].first;
        float ph = pagedState_.pageSizes[(size_t)page].second;
        if (pw > 0.001f && ph > 0.001f) return kInkPageRefWidth * ph / pw;
    }
    return kInkPageRefWidth;
}

float DocView::PageInkScale(int page) const {
    if (page < 0 || !paged_) return 1.0f;
    float px = 0, py = 0, pw = 0, ph = 0;
    if (!PageRect(page, px, py, pw, ph) || pw <= 0.001f) return 1.0f;
    return pw / kInkPageRefWidth;
}

bool DocView::PagedInkToScreen(int page, float cx, float cy, float& sx, float& sy) const {
    if (!SupportsPagedReading() || page < 0 || page >= paged_->PageCount()) return false;
    float px = 0, py = 0, pw = 0, ph = 0;
    if (!PageRect(page, px, py, pw, ph) || pw <= 0.001f || ph <= 0.001f) return false;
    float refH = PageInkRefHeight(page);
    sx = px + cx / kInkPageRefWidth * pw;
    sy = py + cy / refH * ph;
    return true;
}

bool DocView::PagedInkFromScreen(int page, float sx, float sy, float& cx, float& cy,
                                 bool requireInside) const {
    if (!SupportsPagedReading() || page < 0 || page >= paged_->PageCount()) return false;
    float px = 0, py = 0, pw = 0, ph = 0;
    if (!PageRect(page, px, py, pw, ph) || pw <= 0.001f || ph <= 0.001f) return false;
    if (requireInside && (sx < px || sy < py || sx > px + pw || sy > py + ph)) return false;
    float refH = PageInkRefHeight(page);
    cx = (sx - px) / pw * kInkPageRefWidth;
    cy = (sy - py) / ph * refH;
    return true;
}

int DocView::InkKey() const {
    if (!doc_) return 0;
    if (sourceMode_) return 2;
    if (doc_->kind == DocKind::Json) return 3;
    if (doc_->kind == DocKind::Csv || doc_->kind == DocKind::Xlsx || doc_->kind == DocKind::Xls)
        return 100 + grid_.sheet;
    if (paged_) {
        int page = ActiveInkPage();
        return PagedInkKey(page >= 0 ? page : 0);
    }
    if (doc_->kind == DocKind::Image) return 5;
    return 1;
}

DocView::InkLayer& DocView::InkForPage(int page) {
    return inkLayers_[PagedInkKey(page)];
}

DocView::InkLayer& DocView::Ink() {
    if (paged_) return InkForPage(ActiveInkPage() >= 0 ? ActiveInkPage() : 0);
    return inkLayers_[InkKey()];
}

bool DocView::InkImageSpace() const {
    return doc_ && doc_->kind == DocKind::Image && !sourceMode_;
}

bool DocView::InkScreenToContent(float sx, float sy, float& cx, float& cy) const {
    if (!doc_) return false;
    if (paged_) return PagedInkFromScreen(ActiveInkPage(), sx, sy, cx, cy, true);
    if (InkImageSpace()) {
        float x = 0, y = 0, w = 0, h = 0;
        if (!ImageDisplayRect(x, y, w, h)) return false;
        if (sx < x || sy < y || sx > x + w || sy > y + h) return false;
        cx = (sx - x) / w;
        cy = (sy - y) / h;
        return true;
    }
    if (sx < 0 || sy < 0 || sx > PageWidth() || sy > ViewHeightDip()) return false;
    cx = sx + scrollX_;
    cy = sy + scrollY_;
    return true;
}

void DocView::InkContentToScreen(float cx, float cy, float& sx, float& sy) const {
    if (paged_) {
        if (PagedInkToScreen(ActiveInkPage(), cx, cy, sx, sy)) return;
    }
    if (InkImageSpace()) {
        float x = 0, y = 0, w = 0, h = 0;
        if (ImageDisplayRect(x, y, w, h)) {
            sx = x + cx * w;
            sy = y + cy * h;
            return;
        }
    }
    sx = cx - scrollX_;
    sy = cy - scrollY_;
}

int DocView::InkGroupOf(const InkItemRef& ref) const {
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) return 0;
    auto& layer = it->second;
    if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size())
        return layer.strokes[(size_t)ref.index].group;
    if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size())
        return layer.shapes[(size_t)ref.index].group;
    if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size())
        return layer.texts[(size_t)ref.index].group;
    return 0;
}

std::vector<DocView::InkItemRef> DocView::InkGroupMembers(int group) const {
    std::vector<InkItemRef> refs;
    if (!group) return refs;
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) return refs;
    auto& layer = it->second;
    for (int i = 0; i < (int)layer.strokes.size(); i++)
        if (layer.strokes[(size_t)i].group == group) refs.push_back({ 0, i });
    for (int i = 0; i < (int)layer.shapes.size(); i++)
        if (layer.shapes[(size_t)i].group == group) refs.push_back({ 1, i });
    for (int i = 0; i < (int)layer.texts.size(); i++)
        if (layer.texts[(size_t)i].group == group) refs.push_back({ 2, i });
    return refs;
}

DocView::TextHighlight* DocView::FindTextHighlight(int id, int* index) {
    for (int i = 0; i < (int)textHighlights_.size(); i++) {
        if (textHighlights_[(size_t)i].id == id) {
            if (index) *index = i;
            return &textHighlights_[(size_t)i];
        }
    }
    return nullptr;
}

DocView::PageHighlight* DocView::FindPageHighlight(int id, int* page, int* index) {
    for (auto& entry : pageHighlights_) {
        for (int i = 0; i < (int)entry.second.size(); i++) {
            if (entry.second[(size_t)i].id == id) {
                if (page) *page = entry.first;
                if (index) *index = i;
                return &entry.second[(size_t)i];
            }
        }
    }
    return nullptr;
}

bool DocView::SelectionHasVector() const {
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) return false;
    auto& layer = it->second;
    for (auto& ref : inkSelection_) {
        if (ref.index < 0) continue;
        if ((ref.kind == 0 && ref.index < (int)layer.strokes.size()) ||
            (ref.kind == 1 && ref.index < (int)layer.shapes.size()) ||
            (ref.kind == 2 && ref.index < (int)layer.texts.size()))
            return true;
    }
    return false;
}

void DocView::ApplySelectedColor(const Color& color) {
    if (inkSelection_.empty()) return;
    auto& layer = Ink();
    InkPushUndo();
    for (auto& ref : inkSelection_) {
        if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size()) {
            layer.strokes[(size_t)ref.index].color = color;
            layer.strokes[(size_t)ref.index].color.a = 1.0f;
        } else if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size()) {
            layer.shapes[(size_t)ref.index].color = color;
            layer.shapes[(size_t)ref.index].color.a = 1.0f;
        } else if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size()) {
            layer.texts[(size_t)ref.index].color = color;
            layer.texts[(size_t)ref.index].color.a = 1.0f;
        } else if (ref.kind == 3) {
            if (auto* h = FindTextHighlight(ref.index)) {
                h->color = color;
                h->color.a = 0.34f;
            }
        } else if (ref.kind == 4) {
            if (auto* h = FindPageHighlight(ref.index)) {
                h->color = color;
                h->color.a = 0.34f;
            }
        }
    }
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::InkNormalizeSelection() {
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) {
        std::vector<InkItemRef> highlights;
        for (auto& ref : inkSelection_) {
            if (ref.index < 0) continue;
            if ((ref.kind == 3 && FindTextHighlight(ref.index)) ||
                (ref.kind == 4 && FindPageHighlight(ref.index)))
                highlights.push_back(ref);
        }
        inkSelection_ = std::move(highlights);
        return;
    }
    auto& layer = it->second;
    std::set<int> groups;
    for (auto& ref : inkSelection_) {
        int group = InkGroupOf(ref);
        if (group) groups.insert(group);
    }
    std::vector<InkItemRef> normalized;
    auto add = [&](int kind, int index) {
        for (auto& r : normalized)
            if (r.kind == kind && r.index == index) return;
        normalized.push_back({ kind, index });
    };
    for (auto& ref : inkSelection_) {
        if (ref.index < 0) continue;
        if ((ref.kind == 0 && ref.index < (int)layer.strokes.size()) ||
            (ref.kind == 1 && ref.index < (int)layer.shapes.size()) ||
            (ref.kind == 2 && ref.index < (int)layer.texts.size()) ||
            (ref.kind == 3 && FindTextHighlight(ref.index)) ||
            (ref.kind == 4 && FindPageHighlight(ref.index)))
            add(ref.kind, ref.index);
    }
    for (int group : groups) {
        for (int i = 0; i < (int)layer.strokes.size(); i++)
            if (layer.strokes[(size_t)i].group == group) add(0, i);
        for (int i = 0; i < (int)layer.shapes.size(); i++)
            if (layer.shapes[(size_t)i].group == group) add(1, i);
        for (int i = 0; i < (int)layer.texts.size(); i++)
            if (layer.texts[(size_t)i].group == group) add(2, i);
    }
    inkSelection_ = std::move(normalized);
}

void DocView::InkSelectionBounds(float& x0, float& y0, float& x1, float& y1) const {
    x0 = y0 = 1e9f;
    x1 = y1 = -1e9f;
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) return;
    auto& layer = it->second;
    auto include = [&](float x, float y) {
        x0 = std::min(x0, x); y0 = std::min(y0, y);
        x1 = std::max(x1, x); y1 = std::max(y1, y);
    };
    for (auto& ref : inkSelection_) {
        if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size()) {
            auto& s = layer.strokes[(size_t)ref.index];
            for (auto& p : s.points) include(p.x, p.y);
        } else if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size()) {
            auto& s = layer.shapes[(size_t)ref.index];
            float cx = (s.a.x + s.b.x) / 2, cy = (s.a.y + s.b.y) / 2;
            float hw = std::abs(s.b.x - s.a.x) / 2, hh = std::abs(s.b.y - s.a.y) / 2;
            if (std::abs(s.rotation) < 0.0001f) {
                include(std::min(s.a.x, s.b.x), std::min(s.a.y, s.b.y));
                include(std::max(s.a.x, s.b.x), std::max(s.a.y, s.b.y));
            } else {
                for (int k = 0; k < 4; k++) {
                    float px = (k == 0 || k == 3) ? cx - hw : cx + hw;
                    float py = (k < 2) ? cy - hh : cy + hh;
                    float rx = cx + (px - cx) * std::cos(s.rotation) - (py - cy) * std::sin(s.rotation);
                    float ry = cy + (px - cx) * std::sin(s.rotation) + (py - cy) * std::cos(s.rotation);
                    include(rx, ry);
                }
            }
        } else if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size()) {
            auto& t = layer.texts[(size_t)ref.index];
            float w = 0, h = 0;
            InkTextBoxSize(t, w, h);
            for (int k = 0; k < 4; k++) {
                float px = t.at.x + ((k == 0 || k == 3) ? 0 : w);
                float py = t.at.y + (k < 2 ? 0 : h);
                float rx = t.at.x + (px - t.at.x) * std::cos(t.rotation) - (py - t.at.y) * std::sin(t.rotation);
                float ry = t.at.y + (px - t.at.x) * std::sin(t.rotation) + (py - t.at.y) * std::cos(t.rotation);
                include(rx, ry);
            }
        } else if (ref.kind == 3 || ref.kind == 4) {
            float hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0;
            if (HighlightBoundsScreen(ref.kind, ref.index, hx0, hy0, hx1, hy1)) {
                if (paged_) {
                    float lx0 = 0, ly0 = 0, lx1 = 0, ly1 = 0;
                    int page = ActiveInkPage();
                    if (PagedInkFromScreen(page, hx0, hy0, lx0, ly0, false) &&
                        PagedInkFromScreen(page, hx1, hy1, lx1, ly1, false)) {
                        include(lx0, ly0);
                        include(lx1, ly1);
                    }
                } else {
                    include(hx0 + scrollX_, hy0 + scrollY_);
                    include(hx1 + scrollX_, hy1 + scrollY_);
                }
            }
        }
    }
    if (x1 < x0) return;
    float pad = InkImageSpace() ? 0.006f : 8.0f;
    if (paged_) pad = 8.0f / std::max(0.05f, PageInkScale(ActiveInkPage()));
    x0 -= pad; y0 -= pad; x1 += pad; y1 += pad;
}

bool DocView::InkHitItem(float sx, float sy, InkItemRef& ref) const {
    int hitPage = paged_ ? PageAtScreen(sx, sy) : -1;
    int layerKey = paged_ ? PagedInkKey(hitPage >= 0 ? hitPage : ActiveInkPage()) : InkKey();
    auto it = inkLayers_.find(layerKey);
    bool vectorHit = true;
    if (paged_ && hitPage < 0) vectorHit = false;
    if (it == inkLayers_.end()) vectorHit = false;
    const InkLayer* layerPtr = it == inkLayers_.end() ? nullptr : &it->second;
    auto toScreen = [&](float cx, float cy, float& ox, float& oy) {
        if (paged_) {
            if (hitPage >= 0 && PagedInkToScreen(hitPage, cx, cy, ox, oy)) return;
        }
        InkContentToScreen(cx, cy, ox, oy);
    };
    const float pageScale = (paged_ && hitPage >= 0) ? PageInkScale(hitPage) : 1.0f;
    auto rotateBack = [](float& x, float& y, float cx, float cy, float a) {
        float dx = x - cx, dy = y - cy;
        x = cx + dx * std::cos(-a) - dy * std::sin(-a);
        y = cy + dx * std::sin(-a) + dy * std::cos(-a);
    };
    if (vectorHit && layerPtr) {
        auto& layer = *layerPtr;
        for (int i = (int)layer.texts.size() - 1; i >= 0; i--) {
            auto& t = layer.texts[(size_t)i];
            float tx = 0, ty = 0;
            toScreen(t.at.x, t.at.y, tx, ty);
            float px = sx, py = sy;
            if (std::abs(t.rotation) > 0.0001f) rotateBack(px, py, tx, ty, t.rotation);
            float w = 0, h = 0;
            InkTextBoxSize(t, w, h, pageScale);
            if (px >= tx - 3 && px <= tx + w + 3 && py >= ty - 3 && py <= ty + h + 3) {
                ref = { 2, i };
                return true;
            }
        }
        for (int i = (int)layer.shapes.size() - 1; i >= 0; i--) {
            auto& s = layer.shapes[(size_t)i];
            float ax = 0, ay = 0, bx = 0, by = 0;
            toScreen(s.a.x, s.a.y, ax, ay);
            toScreen(s.b.x, s.b.y, bx, by);
        float px = sx, py = sy;
        float cx = (ax + bx) / 2, cy = (ay + by) / 2;
        if (std::abs(s.rotation) > 0.0001f) rotateBack(px, py, cx, cy, s.rotation);
        bool hit = false;
        if (s.kind == INK_SHAPE_LINE || s.kind == INK_SHAPE_ARROW) {
            hit = DistanceToSegment(px, py, ax, ay, bx, by) <= 7.0f;
        } else if (s.kind == INK_SHAPE_RECT) {
            float x0 = std::min(ax, bx), y0 = std::min(ay, by);
            float x1 = std::max(ax, bx), y1 = std::max(ay, by);
            hit = (px >= x0 - 7 && px <= x1 + 7 && py >= y0 - 7 && py <= y1 + 7) &&
                  !(px > x0 + 7 && px < x1 - 7 && py > y0 + 7 && py < y1 - 7);
        } else {
            float rx = std::abs(bx - ax) / 2, ry = std::abs(by - ay) / 2;
            float nx = (px - cx) / std::max(1.0f, rx), ny = (py - cy) / std::max(1.0f, ry);
            hit = std::abs(nx * nx + ny * ny - 1.0f) < 0.18f;
        }
            if (hit) { ref = { 1, i }; return true; }
        }
        for (int i = (int)layer.strokes.size() - 1; i >= 0; i--) {
            auto& s = layer.strokes[(size_t)i];
            if (s.points.empty()) continue;
            float ax = 0, ay = 0;
            toScreen(s.points[0].x, s.points[0].y, ax, ay);
            if (s.points.size() == 1) {
                float dx = sx - ax, dy = sy - ay;
                if (dx * dx + dy * dy <= 64.0f) { ref = { 0, i }; return true; }
                continue;
            }
            for (size_t k = 1; k < s.points.size(); k++) {
                float bx = 0, by = 0;
                toScreen(s.points[k].x, s.points[k].y, bx, by);
                if (DistanceToSegment(sx, sy, ax, ay, bx, by) <=
                    std::max(6.0f, s.width * pageScale * 1.5f)) {
                    ref = { 0, i };
                    return true;
                }
                ax = bx; ay = by;
            }
        }
    }
    // Highlights are selectable as first-class objects after vector items.
    {
        std::vector<int> textHits;
        CollectTextHighlightHits(sx, sy, 0.0f, textHits);
        for (auto it = textHits.rbegin(); it != textHits.rend(); ++it) {
            if (*it >= 0 && *it < (int)textHighlights_.size() && textHighlights_[(size_t)*it].id > 0) {
                ref = { 3, textHighlights_[(size_t)*it].id };
                return true;
            }
        }
        for (auto& entry : pageHighlights_) {
            float px = 0, py = 0, pw = 0, ph = 0;
            if (!PageRect(entry.first, px, py, pw, ph)) continue;
            for (int i = (int)entry.second.size() - 1; i >= 0; i--) {
                auto& h = entry.second[(size_t)i];
                for (auto& r : h.rects) {
                    float rx = px + r.x * pw, ry = py + r.y * ph;
                    if (sx >= rx && sx <= rx + r.w * pw && sy >= ry && sy <= ry + r.h * ph) {
                        ref = { 4, h.id };
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

bool DocView::InkSelectAt(float sx, float sy, bool add) {
    CancelInkAutoShape();
    auto it = inkLayers_.find(InkKey());
    if (it == inkLayers_.end()) return false;
    auto& layer = it->second;
    InkItemRef hit;
    if (!InkHitItem(sx, sy, hit)) {
        if (!add) inkSelection_.clear();
        InvalidateAll();
        return false;
    }
    std::vector<InkItemRef> picked;
    int group = InkGroupOf(hit);
    if (group != 0) {
        picked = InkGroupMembers(group);
    } else {
        picked.push_back(hit);
    }
    if (!add) {
        inkSelection_ = std::move(picked);
    } else {
        bool wasSelected = false;
        for (auto& p : picked) {
            for (auto& s : inkSelection_) if (s.kind == p.kind && s.index == p.index) { wasSelected = true; break; }
        }
        if (wasSelected) {
            for (auto& p : picked) {
                inkSelection_.erase(std::remove_if(inkSelection_.begin(), inkSelection_.end(),
                    [&](const InkItemRef& s) { return s.kind == p.kind && s.index == p.index; }),
                    inkSelection_.end());
            }
        } else {
            inkSelection_.insert(inkSelection_.end(), picked.begin(), picked.end());
        }
    }
    InkNormalizeSelection();
    InvalidateAll();
    return true;
}

void DocView::InkSelectLasso(bool add) {
    if (inkLasso_.size() < 3) return;
    auto& layer = Ink();
    std::vector<InkItemRef> picked;
    auto already = [&](const InkItemRef& r) {
        for (auto& p : picked) if (p.kind == r.kind && p.index == r.index) return true;
        return false;
    };
    auto include = [&](int kind, int index) {
        InkItemRef r{ kind, index };
        if (!already(r)) picked.push_back(r);
    };
    auto inside = [&](float x, float y) { return PointInPolygon(inkLasso_, x, y); };

    for (int i = 0; i < (int)layer.strokes.size(); i++) {
        auto& s = layer.strokes[(size_t)i];
        if (s.points.empty()) continue;
        bool all = true;
        for (auto& p : s.points) {
            float sx = 0, sy = 0;
            InkContentToScreen(p.x, p.y, sx, sy);
            if (!inside(sx, sy)) { all = false; break; }
        }
        if (all) include(0, i);
    }
    for (int i = 0; i < (int)layer.shapes.size(); i++) {
        auto& s = layer.shapes[(size_t)i];
        float ax = 0, ay = 0, bx = 0, by = 0;
        InkContentToScreen(s.a.x, s.a.y, ax, ay);
        InkContentToScreen(s.b.x, s.b.y, bx, by);
        float cx = (ax + bx) / 2, cy = (ay + by) / 2;
        bool all = true;
        if (s.kind == INK_SHAPE_LINE || s.kind == INK_SHAPE_ARROW) {
            all = inside(ax, ay) && inside(bx, by);
        } else {
            for (int k = 0; k < 4 && all; k++) {
                float px = (k == 0 || k == 3) ? ax : bx;
                float py = (k < 2) ? ay : by;
                if (std::abs(s.rotation) > 0.0001f) {
                    float dx = px - cx, dy = py - cy;
                    px = cx + dx * std::cos(s.rotation) - dy * std::sin(s.rotation);
                    py = cy + dx * std::sin(s.rotation) + dy * std::cos(s.rotation);
                }
                all = inside(px, py);
            }
        }
        if (all) include(1, i);
    }
    const float lassoScale = paged_ ? PageInkScale(ActiveInkPage()) : 1.0f;
    for (int i = 0; i < (int)layer.texts.size(); i++) {
        auto& t = layer.texts[(size_t)i];
        float sx = 0, sy = 0;
        InkContentToScreen(t.at.x, t.at.y, sx, sy);
        float w = 0, h = 0;
        InkTextBoxSize(t, w, h, lassoScale);
        bool all = true;
        for (int k = 0; k < 4 && all; k++) {
            float px = sx + ((k == 0 || k == 3) ? 0 : w);
            float py = sy + (k < 2 ? 0 : h);
            if (std::abs(t.rotation) > 0.0001f) {
                float dx = px - sx, dy = py - sy;
                px = sx + dx * std::cos(t.rotation) - dy * std::sin(t.rotation);
                py = sy + dx * std::sin(t.rotation) + dy * std::cos(t.rotation);
            }
            all = inside(px, py);
        }
        if (all) include(2, i);
    }

    // A group is one logical object: if any member is fully enclosed, the
    // whole group joins the selection even if another member sits outside.
    std::set<int> groups;
    for (auto& r : picked) {
        int g = 0;
        if (r.kind == 0) g = layer.strokes[(size_t)r.index].group;
        else if (r.kind == 1) g = layer.shapes[(size_t)r.index].group;
        else g = layer.texts[(size_t)r.index].group;
        if (g) groups.insert(g);
    }
    if (!groups.empty()) {
        for (int i = 0; i < (int)layer.strokes.size(); i++)
            if (groups.count(layer.strokes[(size_t)i].group)) include(0, i);
        for (int i = 0; i < (int)layer.shapes.size(); i++)
            if (groups.count(layer.shapes[(size_t)i].group)) include(1, i);
        for (int i = 0; i < (int)layer.texts.size(); i++)
            if (groups.count(layer.texts[(size_t)i].group)) include(2, i);
    }

    if (!add) {
        inkSelection_ = std::move(picked);
    } else {
        for (auto& r : picked) {
            bool exists = false;
            for (auto& s : inkSelection_)
                if (s.kind == r.kind && s.index == r.index) { exists = true; break; }
            if (!exists) inkSelection_.push_back(r);
        }
    }
    InkNormalizeSelection();
    InvalidateAll();
}

void DocView::InkPaintLasso(Canvas& c) {
    if (!inkLassoing_ || inkLasso_.size() < 2) return;
    Color color = c.palette().accent;
    color.a = 0.9f;
    auto dash = [&](float x1, float y1, float x2, float y2) {
        float dx = x2 - x1, dy = y2 - y1;
        float len = std::hypot(dx, dy);
        if (len < 0.5f) return;
        const float dashLen = 6.0f, gapLen = 4.0f;
        float pos = 0;
        while (pos < len) {
            float end = std::min(len, pos + dashLen);
            float ax = x1 + dx * (pos / len), ay = y1 + dy * (pos / len);
            float bx = x1 + dx * (end / len), by = y1 + dy * (end / len);
            c.DrawLine(ax, ay, bx, by, color, 1.3f);
            pos = end + gapLen;
        }
    };
    for (size_t i = 1; i < inkLasso_.size(); i++)
        dash(inkLasso_[i - 1].x, inkLasso_[i - 1].y, inkLasso_[i].x, inkLasso_[i].y);
}

void DocView::InkSelectBeginDrag(float sx, float sy, int mode) {
    CancelInkAutoShape();
    InkNormalizeSelection();
    float x0, y0, x1, y1;
    InkSelectionBounds(x0, y0, x1, y1);
    if (x1 < x0) return;
    inkDragMode_ = mode;
    inkDragMoved_ = false;
    inkDragStart_ = { sx, sy };
    float pcx = (x0 + x1) / 2, pcy = (y0 + y1) / 2;
    InkContentToScreen(pcx, pcy, inkDragPivot_.x, inkDragPivot_.y);
    inkDragStartDist_ = std::max(1.0f, std::hypot(sx - inkDragPivot_.x, sy - inkDragPivot_.y));
    inkDragStartAngle_ = std::atan2(sy - inkDragPivot_.y, sx - inkDragPivot_.x);
    auto& layer = Ink();
    inkDragBase_.strokes = layer.strokes;
    inkDragBase_.shapes = layer.shapes;
    inkDragBase_.texts = layer.texts;
    SetCapture(hwnd_);
}

void DocView::InkSelectMoveDrag(float sx, float sy) {
    if (!inkDragMode_) return;
    float dx = sx - inkDragStart_.x, dy = sy - inkDragStart_.y;
    if (!inkDragMoved_) {
        if (dx * dx + dy * dy < 4.0f) return;
        InkPushUndo();
        inkDragMoved_ = true;
    }
    float scale = 1.0f, angle = 0.0f;
    if (inkDragMode_ == 2) {
        float d = std::hypot(sx - inkDragPivot_.x, sy - inkDragPivot_.y);
        scale = Clampf(d / inkDragStartDist_, 0.1f, 10.0f);
    } else if (inkDragMode_ == 3) {
        const float kPi = 3.14159265358979323846f;
        angle = std::atan2(sy - inkDragPivot_.y, sx - inkDragPivot_.x) - inkDragStartAngle_;
        while (angle > kPi) angle -= 2.0f * kPi;
        while (angle < -kPi) angle += 2.0f * kPi;
    }
    InkApplySelectionTransform(inkDragMode_, dx, dy, scale, angle);
    InvalidateAll();
}

void DocView::InkSelectEndDrag() {
    if (!inkDragMode_) return;
    inkDragMode_ = 0;
    if (inkDragMoved_) {
        MarkNotesDirty();
        inkDragMoved_ = false;
    }
    if (GetCapture() == hwnd_) ReleaseCapture();
    InvalidateAll();
}

void DocView::InkApplySelectionTransform(int mode, float dx, float dy, float scale, float angle) {
    InkNormalizeSelection();
    auto& layer = Ink();
    layer.strokes = inkDragBase_.strokes;
    layer.shapes = inkDragBase_.shapes;
    layer.texts = inkDragBase_.texts;
    const float kPi = 3.14159265358979323846f;
    auto wrapAngle = [&](float a) {
        while (a > kPi) a -= 2.0f * kPi;
        while (a < -kPi) a += 2.0f * kPi;
        return a;
    };

    // Work in screen space: image annotations use normalized content
    // coordinates, so adding a screen-space drag delta directly to content
    // coordinates would throw them off the image (or make them disappear).
    auto toContent = [&](float sx, float sy, InkPoint& p) {
        if (paged_) {
            PagedInkFromScreen(ActiveInkPage(), sx, sy, p.x, p.y, false);
            return;
        }
        if (InkImageSpace()) {
            float x = 0, y = 0, w = 0, h = 0;
            if (ImageDisplayRect(x, y, w, h) && w > 0 && h > 0) {
                p.x = (sx - x) / w;
                p.y = (sy - y) / h;
                return;
            }
        }
        p.x = sx + scrollX_;
        p.y = sy + scrollY_;
    };
    auto movePoint = [&](InkPoint& p) {
        float sx = 0, sy = 0;
        InkContentToScreen(p.x, p.y, sx, sy);
        if (mode == 1) {
            sx += dx;
            sy += dy;
        } else if (mode == 2) {
            sx = inkDragPivot_.x + (sx - inkDragPivot_.x) * scale;
            sy = inkDragPivot_.y + (sy - inkDragPivot_.y) * scale;
        } else if (mode == 3) {
            float qx = sx - inkDragPivot_.x, qy = sy - inkDragPivot_.y;
            sx = inkDragPivot_.x + qx * std::cos(angle) - qy * std::sin(angle);
            sy = inkDragPivot_.y + qx * std::sin(angle) + qy * std::cos(angle);
        }
        toContent(sx, sy, p);
    };
    for (auto& ref : inkSelection_) {
        if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size()) {
            auto& s = layer.strokes[(size_t)ref.index];
            for (auto& p : s.points) movePoint(p);
            for (auto& p : s.inkFitPoints) movePoint(p);
            if (mode == 2) s.width *= scale;
        } else if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size()) {
            auto& s = layer.shapes[(size_t)ref.index];
            if (mode == 3 && (s.kind == INK_SHAPE_RECT || s.kind == INK_SHAPE_ELLIPSE)) {
                InkPoint c{ (s.a.x + s.b.x) / 2, (s.a.y + s.b.y) / 2 };
                InkPoint half{ (s.b.x - s.a.x) / 2, (s.b.y - s.a.y) / 2 };
                movePoint(c);
                s.a = { c.x - half.x, c.y - half.y };
                s.b = { c.x + half.x, c.y + half.y };
                s.rotation = wrapAngle(s.rotation + angle);
            } else {
                movePoint(s.a);
                movePoint(s.b);
                if (mode == 2) s.width *= scale;
            }
        } else if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size()) {
            auto& t = layer.texts[(size_t)ref.index];
            movePoint(t.at);
            if (mode == 2) {
                t.size = Clampf(t.size * scale, 8.0f, 160.0f);
                if (t.width > 0.0f) t.width = Clampf(t.width * scale, 60.0f, 1440.0f);
            }
            if (mode == 3) t.rotation = wrapAngle(t.rotation + angle);
        }
    }
}

void DocView::InkPaintSelection(Canvas& c) {
    if (inkTool_ != INK_TOOL_SELECT || inkSelection_.empty()) return;
    auto& p = c.palette();
    if (!SelectionHasVector()) {
        float hx0 = 1e9f, hy0 = 1e9f, hx1 = -1e9f, hy1 = -1e9f;
        for (auto& ref : inkSelection_) {
            if (ref.kind != 3 && ref.kind != 4) continue;
            float ax = 0, ay = 0, bx = 0, by = 0;
            if (HighlightBoundsScreen(ref.kind, ref.index, ax, ay, bx, by)) {
                hx0 = std::min(hx0, ax); hy0 = std::min(hy0, ay);
                hx1 = std::max(hx1, bx); hy1 = std::max(hy1, by);
            }
        }
        if (hx1 <= hx0 || hy1 <= hy0) return;
        Color outline = p.accent;
        outline.a = 0.72f;
        c.StrokeRect(hx0 - 2, hy0 - 2, hx1 - hx0 + 4, hy1 - hy0 + 4, outline, 1.25f);
        return;
    }
    float x0, y0, x1, y1;
    InkSelectionBounds(x0, y0, x1, y1);
    if (x1 <= x0 || y1 <= y0) return;
    float sx0, sy0, sx1, sy1;
    InkContentToScreen(x0, y0, sx0, sy0);
    InkContentToScreen(x1, y1, sx1, sy1);
    c.StrokeRect(sx0, sy0, sx1 - sx0, sy1 - sy0, p.accent, 1.5f);
    float hs = 5;
    float xs[4] = { sx0, sx1, sx0, sx1 };
    float ys[4] = { sy0, sy0, sy1, sy1 };
    for (int i = 0; i < 4; i++) c.FillRect(xs[i] - hs, ys[i] - hs, hs * 2, hs * 2, p.accent);
    float cx = (sx0 + sx1) / 2;
    c.DrawLine(cx, sy0, cx, sy0 - 22, p.accent, 1.2f);
    c.FillCircle(cx, sy0 - 22, 5, p.accent);
}

void DocView::CopyInkSelection() {
    CancelInkAutoShape();
    InkNormalizeSelection();
    auto& layer = Ink();
    inkClipboard_ = InkSnapshot{};
    for (auto& ref : inkSelection_) {
        if (ref.kind == 0 && ref.index < (int)layer.strokes.size())
            inkClipboard_.strokes.push_back(layer.strokes[(size_t)ref.index]);
        else if (ref.kind == 1 && ref.index < (int)layer.shapes.size())
            inkClipboard_.shapes.push_back(layer.shapes[(size_t)ref.index]);
        else if (ref.kind == 2 && ref.index < (int)layer.texts.size())
            inkClipboard_.texts.push_back(layer.texts[(size_t)ref.index]);
    }
    inkClipboardValid_ = !inkClipboard_.strokes.empty() || !inkClipboard_.shapes.empty() ||
                         !inkClipboard_.texts.empty();
    inkPasteSerial_ = 0;
    InvalidateAll();
}

void DocView::PasteInkSelection() {
    if (!inkMode_ || !inkClipboardValid_) return;
    CancelInkAutoShape();
    auto& layer = Ink();
    InkPushUndo();
    inkSelection_.clear();
    inkTool_ = INK_TOOL_SELECT;
    inkMoreOpen_ = false;
    inkLassoing_ = false;
    inkLasso_.clear();
    inkPasteSerial_++;
    float offsetPx = 24.0f * (float)inkPasteSerial_;
    float ox = offsetPx, oy = offsetPx;
    if (paged_) {
        float localOffset = offsetPx / std::max(0.05f, PageInkScale(ActiveInkPage()));
        ox = oy = localOffset;
    } else if (InkImageSpace()) {
        float ix = 0, iy = 0, iw = 0, ih = 0;
        if (ImageDisplayRect(ix, iy, iw, ih) && iw > 0 && ih > 0) {
            ox = offsetPx / iw;
            oy = offsetPx / ih;
        } else {
            ox = oy = 0.02f * (float)inkPasteSerial_;
        }
    }
    std::map<int, int> groupMap;
    auto remapGroup = [&](int oldGroup) {
        if (!oldGroup) return 0;
        auto it = groupMap.find(oldGroup);
        if (it != groupMap.end()) return it->second;
        int gid = layer.groupSeq++;
        groupMap[oldGroup] = gid;
        return gid;
    };
    for (auto& s : inkClipboard_.strokes) {
        InkStroke copy = s;
        for (auto& p : copy.points) { p.x += ox; p.y += oy; }
        for (auto& p : copy.inkFitPoints) { p.x += ox; p.y += oy; }
        copy.group = remapGroup(copy.group);
        layer.strokes.push_back(std::move(copy));
        inkSelection_.push_back({ 0, (int)layer.strokes.size() - 1 });
    }
    for (auto& s : inkClipboard_.shapes) {
        InkShape copy = s;
        copy.a.x += ox; copy.a.y += oy; copy.b.x += ox; copy.b.y += oy;
        copy.group = remapGroup(copy.group);
        layer.shapes.push_back(std::move(copy));
        inkSelection_.push_back({ 1, (int)layer.shapes.size() - 1 });
    }
    for (auto& t : inkClipboard_.texts) {
        InkText copy = t;
        copy.at.x += ox; copy.at.y += oy;
        copy.group = remapGroup(copy.group);
        layer.texts.push_back(std::move(copy));
        inkSelection_.push_back({ 2, (int)layer.texts.size() - 1 });
    }
    InkNormalizeSelection();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::DeleteInkSelection() {
    if (!inkMode_ || inkSelection_.empty()) return;
    CancelInkAutoShape();
    InkNormalizeSelection();
    auto& layer = Ink();
    InkPushUndo();
    std::vector<InkItemRef> refs = inkSelection_;
    std::sort(refs.begin(), refs.end(), [](const InkItemRef& a, const InkItemRef& b) {
        if (a.kind != b.kind) return a.kind > b.kind;
        return a.index > b.index;
    });
    for (auto& ref : refs) {
        if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size())
            layer.strokes.erase(layer.strokes.begin() + ref.index);
        else if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size())
            layer.shapes.erase(layer.shapes.begin() + ref.index);
        else if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size())
            layer.texts.erase(layer.texts.begin() + ref.index);
        else if (ref.kind == 3) {
            int idx = -1;
            if (FindTextHighlight(ref.index, &idx) && idx >= 0)
                textHighlights_.erase(textHighlights_.begin() + idx);
        } else if (ref.kind == 4) {
            int page = -1, idx = -1;
            if (FindPageHighlight(ref.index, &page, &idx) && page >= 0 && idx >= 0) {
                auto hit = pageHighlights_.find(page);
                if (hit != pageHighlights_.end()) {
                    hit->second.erase(hit->second.begin() + idx);
                    if (hit->second.empty()) pageHighlights_.erase(hit);
                }
            }
        }
    }
    inkSelection_.clear();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::GroupInkSelection(bool group) {
    if (!inkMode_) return;
    InkNormalizeSelection();
    if (inkSelection_.empty()) return;
    auto& layer = Ink();
    if (group && inkSelection_.size() < 2) return;
    InkPushUndo();
    if (group) {
        int gid = layer.groupSeq++;
        for (auto& ref : inkSelection_) {
            if (ref.kind == 0 && ref.index < (int)layer.strokes.size()) layer.strokes[(size_t)ref.index].group = gid;
            else if (ref.kind == 1 && ref.index < (int)layer.shapes.size()) layer.shapes[(size_t)ref.index].group = gid;
            else if (ref.kind == 2 && ref.index < (int)layer.texts.size()) layer.texts[(size_t)ref.index].group = gid;
        }
    } else {
        std::set<int> groups;
        for (auto& ref : inkSelection_) {
            int g = InkGroupOf(ref);
            if (g) groups.insert(g);
        }
        for (int i = 0; i < (int)layer.strokes.size(); i++)
            if (groups.count(layer.strokes[(size_t)i].group)) layer.strokes[(size_t)i].group = 0;
        for (int i = 0; i < (int)layer.shapes.size(); i++)
            if (groups.count(layer.shapes[(size_t)i].group)) layer.shapes[(size_t)i].group = 0;
        for (int i = 0; i < (int)layer.texts.size(); i++)
            if (groups.count(layer.texts[(size_t)i].group)) layer.texts[(size_t)i].group = 0;
    }
    InkNormalizeSelection();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::SetPageHighlighter() {
    if (!CanAnnotate()) return;
    if (!inkMode_) SetInkMode(true);
    inkTool_ = INK_TOOL_HIGHLIGHT;
    inkSelection_.clear();
    inkLassoing_ = false;
    inkLasso_.clear();
    inkMoreOpen_ = false;
    InvalidateAll();
}

void DocView::InkPushUndo() {
    auto& layer = Ink();
    InkSnapshot snap;
    snap.strokes = layer.strokes;
    snap.shapes = layer.shapes;
    snap.texts = layer.texts;
    snap.textHighlights = textHighlights_;
    snap.pdfHighlights = pageHighlights_;
    layer.undo.push_back(std::move(snap));
    if (layer.undo.size() > 60) layer.undo.erase(layer.undo.begin());
    layer.redo.clear();
    MarkNotesDirty();
}

void DocView::InkUndo() {
    CancelInkAutoShape();
    auto& layer = Ink();
    if (layer.undo.empty()) return;
    InkSnapshot current;
    current.strokes = layer.strokes;
    current.shapes = layer.shapes;
    current.texts = layer.texts;
    current.textHighlights = textHighlights_;
    current.pdfHighlights = pageHighlights_;
    layer.redo.push_back(std::move(current));
    if (layer.redo.size() > 60) layer.redo.erase(layer.redo.begin());
    InkSnapshot snap = std::move(layer.undo.back());
    layer.undo.pop_back();
    layer.strokes = std::move(snap.strokes);
    layer.shapes = std::move(snap.shapes);
    layer.texts = std::move(snap.texts);
    textHighlights_ = std::move(snap.textHighlights);
    pageHighlights_ = std::move(snap.pdfHighlights);
    inkSelection_.clear();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::InkRedo() {
    CancelInkAutoShape();
    auto& layer = Ink();
    if (layer.redo.empty()) return;
    InkSnapshot current;
    current.strokes = layer.strokes;
    current.shapes = layer.shapes;
    current.texts = layer.texts;
    current.textHighlights = textHighlights_;
    current.pdfHighlights = pageHighlights_;
    layer.undo.push_back(std::move(current));
    if (layer.undo.size() > 60) layer.undo.erase(layer.undo.begin());
    InkSnapshot snap = std::move(layer.redo.back());
    layer.redo.pop_back();
    layer.strokes = std::move(snap.strokes);
    layer.shapes = std::move(snap.shapes);
    layer.texts = std::move(snap.texts);
    textHighlights_ = std::move(snap.textHighlights);
    pageHighlights_ = std::move(snap.pdfHighlights);
    inkSelection_.clear();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::FinalizeInkSegment() {
    if (!inkDrawing_) return;
    CancelInkAutoShape();
    // Shift turns the freehand pen into a straight line between the first
    // point and the current point. The raw samples are kept while dragging so
    // releasing Shift can restore the freehand curve without losing input.
    if (inkTool_ == INK_TOOL_PEN && ShiftHeld() && inkCurrent_.points.size() > 2) {
        InkPoint first = inkCurrent_.points.front();
        InkPoint last = inkCurrent_.points.back();
        inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
        inkCurrent_.points.push_back(first);
        inkCurrent_.points.push_back(last);
    }
    if (!inkCurrent_.points.empty()) {
        Ink().strokes.push_back(inkCurrent_);
        MarkNotesDirty();
    }
    inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
    inkDrawing_ = false;
}

void DocView::CancelInkAutoShape() {
    if (inkAutoShapeTimer_) {
        KillTimer(hwnd_, 3);
        inkAutoShapeTimer_ = 0;
    }
}

void DocView::ScheduleInkAutoShape() {
    if (!hwnd_ || !inkFreehandActive_ || !inkDrawing_) return;
    // Reset the one-second hold timer on every pointer move. Recognition only
    // runs while the mouse button is still held and the pointer has stopped.
    inkAutoShapeTimer_ = SetTimer(hwnd_, 3, 1000, nullptr);
}

void DocView::RecognizeInkShape() {
    inkAutoShapeTimer_ = 0;
    if (!inkFreehandActive_ || !inkDrawing_ || inkCurrent_.points.size() < 4) return;
    if (inkCurveFitted_) return;
    const InkStroke stroke = inkCurrent_;
    if (stroke.highlighter) return;

    auto fitCurve = [&]() {
        // Freehand smoothing is handled at render time by the Windows Ink
        // Bezier fit; the hold-to-recognize path no longer edits raw samples.
        inkCurveFitted_ = true;
        InvalidateAll();
    };

    std::vector<D2D1_POINT_2F> pts;
    pts.reserve(stroke.points.size());
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (auto& p : stroke.points) {
        float sx = 0, sy = 0;
        InkContentToScreen(p.x, p.y, sx, sy);
        pts.push_back(D2D1::Point2F(sx, sy));
        minX = std::min(minX, sx); minY = std::min(minY, sy);
        maxX = std::max(maxX, sx); maxY = std::max(maxY, sy);
    }
    float w = maxX - minX, h = maxY - minY;
    if (w < 18.0f && h < 18.0f) return;
    float closeDist = std::hypot(pts.front().x - pts.back().x, pts.front().y - pts.back().y);
    bool closed = closeDist <= std::max(12.0f, std::min(w, h) * 0.25f);
    float lineLen = std::hypot(pts.front().x - pts.back().x, pts.front().y - pts.back().y);
    if (lineLen > 20.0f) {
        float maxDev = 0.0f;
        for (auto& p : pts) {
            float nx = -(pts.back().y - pts.front().y);
            float ny = pts.back().x - pts.front().x;
            float n = std::hypot(nx, ny);
            if (n < 0.001f) continue;
            float dev = std::abs((p.x - pts.front().x) * nx + (p.y - pts.front().y) * ny) / n;
            maxDev = std::max(maxDev, dev);
        }
        if (maxDev <= std::max(4.0f, lineLen * 0.035f)) {
            InkShape shape;
            shape.kind = INK_SHAPE_LINE;
            shape.color = stroke.color;
            shape.width = stroke.width;
            shape.group = stroke.group;
            float ax = 0, ay = 0, bx = 0, by = 0;
            InkScreenToContent(pts.front().x, pts.front().y, ax, ay);
            InkScreenToContent(pts.back().x, pts.back().y, bx, by);
            shape.a = { ax, ay };
            shape.b = { bx, by };
            Ink().shapes.push_back(shape);
            inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
            inkDrawing_ = false;
            inkFreehandActive_ = false;
            inkShapeDrawing_ = false;
            inkSelection_.clear();
            MarkNotesDirty();
            InvalidateAll();
            return;
        }
    }
    if (!closed || w < 24.0f || h < 24.0f) {
        fitCurve();
        return;
    }

    auto makeShape = [&](int kind) {
        InkShape shape;
        shape.kind = kind;
        shape.color = stroke.color;
        shape.width = stroke.width;
        shape.group = stroke.group;
        float ax = 0, ay = 0, bx = 0, by = 0;
        InkScreenToContent(minX, minY, ax, ay);
        InkScreenToContent(maxX, maxY, bx, by);
        shape.a = { ax, ay };
        shape.b = { bx, by };
        Ink().shapes.push_back(shape);
        inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
        inkDrawing_ = false;
        inkFreehandActive_ = false;
        inkShapeDrawing_ = false;
        inkSelection_.clear();
        MarkNotesDirty();
        InvalidateAll();
    };

    float tol = std::max(6.0f, std::min(w, h) * 0.14f);
    int nearEdge = 0;
    for (auto& p : pts) {
        float d = std::min(std::min(std::abs(p.x - minX), std::abs(p.x - maxX)),
                           std::min(std::abs(p.y - minY), std::abs(p.y - maxY)));
        if (d <= tol) nearEdge++;
    }
    // A circle also hugs all four sides of its bounding box near the tangent
    // points, so "near an edge" alone classifies circles as rectangles. The
    // enclosed-area ratio separates them: a rectangle fills nearly the whole
    // box, while a circle only covers pi/4 of it.
    double twiceArea = 0.0;
    for (size_t i = 0; i < pts.size(); i++) {
        auto& p = pts[i];
        auto& q = pts[(i + 1) % pts.size()];
        twiceArea += (double)p.x * q.y - (double)q.x * p.y;
    }
    float areaRatio = w > 0 && h > 0
                          ? (float)(std::abs(twiceArea) * 0.5) / (w * h)
                          : 0.0f;
    if ((float)nearEdge >= (float)pts.size() * 0.88f && areaRatio >= 0.86f) {
        makeShape(INK_SHAPE_RECT);
        return;
    }
    float cx = (minX + maxX) / 2, cy = (minY + maxY) / 2;
    float rx = std::max(1.0f, w / 2), ry = std::max(1.0f, h / 2);
    int radial = 0;
    for (auto& p : pts) {
        float nx = (p.x - cx) / rx, ny = (p.y - cy) / ry;
        if (std::abs(std::hypot(nx, ny) - 1.0f) <= 0.18f) radial++;
    }
    if ((float)radial >= (float)pts.size() * 0.86f) makeShape(INK_SHAPE_ELLIPSE);
    else fitCurve();
}

void DocView::InkClear() {
    CancelInkAutoShape();
    auto& layer = Ink();
    bool hasLayer = !layer.strokes.empty() || !layer.shapes.empty() || !layer.texts.empty();
    bool hasHighlights = !textHighlights_.empty() || !textHighlightPending_.empty() ||
                         !pageHighlights_.empty();
    if (!hasLayer && !hasHighlights && inkCurrent_.points.empty() && !inkShapeDrawing_) return;
    InkPushUndo();
    layer.strokes.clear();
    layer.shapes.clear();
    layer.texts.clear();
    textHighlights_.clear();
    textHighlightPending_.clear();
    textHighlighting_ = false;
    pageHighlights_.clear();
    pageHighlighting_ = false;
    inkSelection_.clear();
    inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
    inkCurrentShape_ = InkShape{};
    inkShapeDrawing_ = false;
    inkDrawing_ = false;
    inkFreehandActive_ = false;
    inkCurveFitted_ = false;
    if (inkEdit_) InkCancelText();
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::InkScaleForZoom(float factor) {
    if (std::abs(factor - 1.0f) < 0.001f) return;
    auto scalePoint = [factor](InkPoint& p) { p.x *= factor; p.y *= factor; };
    auto scaleStrokes = [&](std::vector<InkStroke>& strokes) {
        for (auto& s : strokes) {
            for (auto& p : s.points) scalePoint(p);
            for (auto& p : s.inkFitPoints) scalePoint(p);
        }
    };
    auto scaleShapes = [&](std::vector<InkShape>& shapes) {
        for (auto& s : shapes) { scalePoint(s.a); scalePoint(s.b); }
    };
    auto scaleTexts = [&](std::vector<InkText>& texts) {
        for (auto& t : texts) scalePoint(t.at);
    };
    for (auto& entry : inkLayers_) {
        if (entry.first == 5) continue; // image annotations are normalized
        if (entry.first < 0) continue; // paged annotations use page-normalized space
        scaleStrokes(entry.second.strokes);
        scaleShapes(entry.second.shapes);
        scaleTexts(entry.second.texts);
        auto scaleSnapshot = [&](InkSnapshot& snapshot) {
            scaleStrokes(snapshot.strokes);
            scaleShapes(snapshot.shapes);
            scaleTexts(snapshot.texts);
        };
        for (auto& snapshot : entry.second.undo) scaleSnapshot(snapshot);
        for (auto& snapshot : entry.second.redo) scaleSnapshot(snapshot);
    }
    if (!InkImageSpace() && !paged_) {
        for (auto& p : inkCurrent_.points) scalePoint(p);
        scalePoint(inkCurrentShape_.a);
        scalePoint(inkCurrentShape_.b);
        scalePoint(inkTextAnchor_);
    }
}

Color DocView::CurrentInkColor() const {
    if (inkColors_.empty()) return Color(0, 0, 0, 1);
    int i = std::clamp(inkColor_, 0, (int)inkColors_.size() - 1);
    return inkColors_[(size_t)i];
}

void DocView::SelectInkColor(int index) {
    if (inkColors_.empty()) return;
    inkColor_ = std::clamp(index, 0, (int)inkColors_.size() - 1);
    InvalidateAll();
}

void DocView::InkDrawStroke(Canvas& c, InkStroke& stroke, int page) {
    if (stroke.points.empty()) return;
    const bool pagedPage = page >= 0 && paged_;
    const float pageScale = pagedPage ? PageInkScale(page) : 1.0f;
    auto toScreen = [&](float cx, float cy, float& sx, float& sy) {
        if (pagedPage && PagedInkToScreen(page, cx, cy, sx, sy)) return;
        InkContentToScreen(cx, cy, sx, sy);
    };
    Color color = stroke.color;
    float width = std::max(1.0f, stroke.width) * pageScale;
    if (stroke.highlighter) {
        color.a = std::clamp(0.38f * stroke.color.a, 0.0f, 1.0f);
        width = std::max(8.0f, width);
    } else {
        color.a = std::clamp(stroke.color.a, 0.0f, 1.0f);
    }
    std::vector<D2D1_POINT_2F> points;
    points.reserve(stroke.points.size());
    for (auto& point : stroke.points) {
        float x = 0, y = 0;
        toScreen(point.x, point.y, x, y);
        points.push_back(D2D1::Point2F(x, y));
    }
    if (points.size() == 1) {
        c.DrawStrokePath(points.data(), points.size(), color, width);
        return;
    }
    // Prefer the Windows Ink Bezier approximation. It is cached on the stroke
    // and refreshed only when the source sample count changes (e.g. while the
    // stroke is still being drawn or after Shift collapses it to a line).
    if (!stroke.inkFitReady || stroke.inkFitSourceCount != stroke.points.size() ||
        stroke.inkFitPoints.size() < 4) {
        std::vector<inkfit::Point> source;
        source.reserve(stroke.points.size());
        for (auto& p : stroke.points) source.push_back({ p.x, p.y });
        std::vector<inkfit::Point> fitted;
        if (inkfit::FitCubicChain(source, fitted) && fitted.size() >= 4) {
            stroke.inkFitPoints.clear();
            stroke.inkFitPoints.reserve(fitted.size());
            for (auto& p : fitted) stroke.inkFitPoints.push_back({ p.x, p.y });
            stroke.inkFitSourceCount = stroke.points.size();
            stroke.inkFitReady = true;
        } else {
            stroke.inkFitPoints.clear();
            stroke.inkFitSourceCount = 0;
            stroke.inkFitReady = false;
        }
    }
    if (stroke.inkFitReady && stroke.inkFitPoints.size() >= 4) {
        std::vector<D2D1_POINT_2F> control;
        control.reserve(stroke.inkFitPoints.size());
        for (auto& point : stroke.inkFitPoints) {
            float x = 0, y = 0;
            toScreen(point.x, point.y, x, y);
            control.push_back(D2D1::Point2F(x, y));
        }
        c.DrawStrokeCurve(control.data(), control.size(), color, width);
        return;
    }
    // Fallback when the Ink component is unavailable (e.g. Wine): draw the
    // Catmull-Rom interpolation of the raw samples as before.
    if (points.size() > 2) {
        std::vector<D2D1_POINT_2F> smooth;
        smooth.reserve(points.size() * 4);
        smooth.push_back(points.front());
        for (size_t i = 1; i + 1 < points.size(); i++) {
            const D2D1_POINT_2F& p0 = points[i - 1];
            const D2D1_POINT_2F& p1 = points[i];
            const D2D1_POINT_2F& p2 = points[i + 1];
            const D2D1_POINT_2F& p3 = points[std::min(i + 2, points.size() - 1)];
            for (int step = 1; step <= 4; step++) {
                float t = step / 4.0f;
                float t2 = t * t;
                float t3 = t2 * t;
                float x = 0.5f * (2 * p1.x + (-p0.x + p2.x) * t +
                                  (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 +
                                  (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3);
                float y = 0.5f * (2 * p1.y + (-p0.y + p2.y) * t +
                                  (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 +
                                  (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3);
                smooth.push_back(D2D1::Point2F(x, y));
            }
        }
        smooth.push_back(points.back());
        c.DrawStrokePath(smooth.data(), smooth.size(), color, width);
    } else {
        c.DrawStrokePath(points.data(), points.size(), color, width);
    }
}

float DocView::InkTextWidth(const std::wstring& text, float size) const {
    float w = 0;
    for (wchar_t ch : text) w += (ch > 0x7F ? 1.0f : 0.56f) * size;
    return std::max(size, w);
}

void DocView::InkTextBoxSize(const InkText& text, float& w, float& h, float scale) const {
    if (scale <= 0.001f) scale = 1.0f;
    float fs = std::max(8.0f, text.size) * scale;
    float lineH = fs * 1.38f;
    float wrapW = text.width > 1.0f ? text.width * scale : 0.0f;
    auto charW = [fs](wchar_t ch) {
        return (ch > 0x7F ? 1.0f : 0.56f) * fs;
    };
    int lines = 1;
    float cur = 0.0f, maxLine = 0.0f;
    for (size_t i = 0; i < text.text.size(); i++) {
        wchar_t ch = text.text[i];
        if (ch == L'\r') continue;
        if (ch == L'\n') {
            maxLine = std::max(maxLine, cur);
            cur = 0.0f;
            lines++;
            continue;
        }
        float cw = charW(ch);
        float limit = wrapW > 0.0f ? wrapW : 480.0f * scale;
        if (cur > 0.0f && cur + cw > limit) {
            maxLine = std::max(maxLine, cur);
            cur = 0.0f;
            lines++;
        }
        cur += cw;
    }
    maxLine = std::max(maxLine, cur);
    w = wrapW > 0.0f ? wrapW : std::clamp(maxLine + fs * 0.5f, fs * 2.0f, 480.0f * scale);
    h = std::max(lineH, lines * lineH + fs * 0.25f);
}

void DocView::InkDrawTextItem(Canvas& c, const InkText& text, int page) {
    if (text.text.empty()) return;
    const bool pagedPage = page >= 0 && paged_;
    const float pageScale = pagedPage ? PageInkScale(page) : 1.0f;
    float sx = 0, sy = 0;
    if (!(pagedPage && PagedInkToScreen(page, text.at.x, text.at.y, sx, sy)))
        InkContentToScreen(text.at.x, text.at.y, sx, sy);
    Color color = text.color;
    color.a = std::clamp(text.color.a, 0.0f, 1.0f);
    float fs = std::max(8.0f, text.size) * pageScale;
    float w = 0, h = 0;
    InkTextBoxSize(text, w, h, pageScale);
    bool rotated = std::abs(text.rotation) > 0.0001f;
    if (rotated)
        c.target()->SetTransform(D2D1::Matrix3x2F::Rotation(
            text.rotation * 57.2957795f, D2D1::Point2F(sx, sy)));
    if (text.bgAlpha > 0.01f) {
        Color bg = color;
        bg.a = Clampf(text.bgAlpha, 0.0f, 0.6f);
        c.FillRound(sx, sy, w, h, 4.0f, bg);
    }
    if (text.border) {
        Color border = color;
        border.a = 0.45f;
        c.StrokeRound(sx, sy, w, h, 4.0f, border, 1.0f);
    }
    c.DrawTextBox(text.text, sx, sy, w, h, fs, color, text.bold, text.italic,
                  text.underline, text.font, text.align, true);
    if (rotated) c.ResetTransform();
}

void DocView::InkDrawShape(Canvas& c, const InkShape& shape, int page) {
    const bool pagedPage = page >= 0 && paged_;
    const float pageScale = pagedPage ? PageInkScale(page) : 1.0f;
    float ax = 0, ay = 0, bx = 0, by = 0;
    if (!(pagedPage && PagedInkToScreen(page, shape.a.x, shape.a.y, ax, ay)))
        InkContentToScreen(shape.a.x, shape.a.y, ax, ay);
    if (!(pagedPage && PagedInkToScreen(page, shape.b.x, shape.b.y, bx, by)))
        InkContentToScreen(shape.b.x, shape.b.y, bx, by);
    Color color = shape.color;
    color.a = std::clamp(shape.color.a, 0.0f, 1.0f);
    float width = std::max(1.0f, shape.width) * pageScale;
    bool rotated = std::abs(shape.rotation) > 0.0001f;
    if (rotated)
        c.target()->SetTransform(D2D1::Matrix3x2F::Rotation(
            shape.rotation * 57.2957795f, D2D1::Point2F((ax + bx) / 2, (ay + by) / 2)));
    if (shape.kind == INK_SHAPE_LINE) {
        c.DrawLine(ax, ay, bx, by, color, width);
    } else if (shape.kind == INK_SHAPE_ARROW) {
        c.DrawLine(ax, ay, bx, by, color, width);
        float len = std::max(8.0f, width * 4.0f);
        float ang = std::atan2(by - ay, bx - ax);
        c.DrawLine(bx, by, bx - len * std::cos(ang - 0.45f), by - len * std::sin(ang - 0.45f), color, width);
        c.DrawLine(bx, by, bx - len * std::cos(ang + 0.45f), by - len * std::sin(ang + 0.45f), color, width);
    } else if (shape.kind == INK_SHAPE_RECT) {
        float x = std::min(ax, bx), y = std::min(ay, by);
        c.StrokeRect(x, y, std::abs(bx - ax), std::abs(by - ay), color, width);
    } else if (shape.kind == INK_SHAPE_ELLIPSE) {
        float cx = (ax + bx) / 2, cy = (ay + by) / 2;
        c.DrawEllipse(cx, cy, std::abs(bx - ax) / 2, std::abs(by - ay) / 2, color, width);
    }
    if (rotated) c.ResetTransform();
}

void DocView::PaintInk(Canvas& c, bool exportOnly) {
    if (!exportOnly && !CanAnnotate()) return;
    if (!AnnotationsVisible()) return;
    c.PushClip(0, 0, c.widthDip(), c.heightDip());
    if (paged_) {
        bool any = !inkSelection_.empty() || inkLassoing_ || inkDrawing_ || inkShapeDrawing_;
        for (auto& entry : inkLayers_) {
            if (entry.first >= 0) continue;
            auto& layer = entry.second;
            if (!layer.strokes.empty() || !layer.shapes.empty() || !layer.texts.empty()) {
                any = true;
                break;
            }
        }
        if (!any) {
            c.PopClip();
            return;
        }
        for (auto& entry : inkLayers_) {
            if (entry.first >= 0) continue;
            int page = -entry.first - 1;
            if (!paged_ || page < 0 || page >= paged_->PageCount()) continue;
            float px = 0, py = 0, pw = 0, ph = 0;
            if (!PageRect(page, px, py, pw, ph) || pw <= 0.001f || ph <= 0.001f) continue;
            if (px + pw < 0 || py + ph < 0 || px > c.widthDip() || py > c.heightDip()) continue;
            auto& layer = entry.second;
            if (layer.strokes.empty() && layer.shapes.empty() && layer.texts.empty()) continue;
            c.PushClip(px, py, pw, ph);
            for (auto& stroke : layer.strokes) InkDrawStroke(c, stroke, page);
            for (auto& shape : layer.shapes) InkDrawShape(c, shape, page);
            for (auto& text : layer.texts) InkDrawTextItem(c, text, page);
            c.PopClip();
        }
        int activePage = ActiveInkPage();
        float px = 0, py = 0, pw = 0, ph = 0;
        bool havePage = activePage >= 0 && PageRect(activePage, px, py, pw, ph);
        if (havePage && (inkDrawing_ || inkShapeDrawing_)) {
            c.PushClip(px, py, pw, ph);
            if (inkDrawing_) {
                if (inkTool_ == INK_TOOL_PEN && ShiftHeld() && inkCurrent_.points.size() > 2) {
                    InkStroke line;
                    line.color = inkCurrent_.color;
                    line.width = inkCurrent_.width;
                    line.highlighter = inkCurrent_.highlighter;
                    line.points.push_back(inkCurrent_.points.front());
                    line.points.push_back(inkCurrent_.points.back());
                    InkDrawStroke(c, line, activePage);
                } else {
                    InkDrawStroke(c, inkCurrent_, activePage);
                }
            }
            if (inkShapeDrawing_) InkDrawShape(c, inkCurrentShape_, activePage);
            c.PopClip();
        }
        if (!exportOnly && inkMode_ && inkTool_ == INK_TOOL_SELECT) InkPaintSelection(c);
        if (!exportOnly && inkLassoing_) InkPaintLasso(c);
        c.PopClip();
        return;
    }
    auto& layer = Ink();
    if (layer.strokes.empty() && layer.shapes.empty() && layer.texts.empty() &&
        inkCurrent_.points.empty() && !inkShapeDrawing_ && inkSelection_.empty() &&
        !inkLassoing_) {
        c.PopClip();
        return;
    }
    bool imageClip = false;
    if (InkImageSpace()) {
        float x = 0, y = 0, w = 0, h = 0;
        if (ImageDisplayRect(x, y, w, h)) {
            c.PushClip(x, y, w, h);
            imageClip = true;
        }
    }
    for (auto& stroke : layer.strokes) InkDrawStroke(c, stroke);
    for (auto& shape : layer.shapes) InkDrawShape(c, shape);
    for (auto& text : layer.texts) InkDrawTextItem(c, text);
    if (inkDrawing_) {
        // Match the pen's Shift preview with FinalizeInkSegment's commit.
        if (inkTool_ == INK_TOOL_PEN && ShiftHeld() && inkCurrent_.points.size() > 2) {
            InkStroke line;
            line.color = inkCurrent_.color;
            line.width = inkCurrent_.width;
            line.highlighter = inkCurrent_.highlighter;
            line.points.push_back(inkCurrent_.points.front());
            line.points.push_back(inkCurrent_.points.back());
            InkDrawStroke(c, line);
        } else {
            InkDrawStroke(c, inkCurrent_);
        }
    }
    if (inkShapeDrawing_) InkDrawShape(c, inkCurrentShape_);
    if (imageClip) c.PopClip();
    if (!exportOnly && inkMode_ && inkTool_ == INK_TOOL_SELECT) InkPaintSelection(c);
    if (!exportOnly && inkLassoing_) InkPaintLasso(c);
    c.PopClip();
}

namespace {

enum InkGlyph {
    IG_SELECT = 0,
    IG_PEN,
    IG_ERASER,
    IG_HIGHLIGHT,
    IG_LINE,
    IG_ARROW,
    IG_RECT,
    IG_ELLIPSE,
    IG_TEXT,
    IG_MORE
};

float InkLuminance(const Color& c) {
    return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
}

int InkGlyphForTool(int tool) {
    switch (tool) {
    case 0: return IG_PEN;
    case 1: return IG_ERASER;
    case 2: return IG_LINE;
    case 3: return IG_ARROW;
    case 4: return IG_RECT;
    case 5: return IG_ELLIPSE;
    case 6: return IG_TEXT;
    default: return IG_SELECT;
    }
}

// Small 18x18 vector icons, drawn with primitives so they stay crisp and do
// not depend on any icon font being installed on the machine.
void DrawInkGlyph(Canvas& c, int glyph, float x, float y, const Color& fg,
                  const Color& cardBg, const Color& swatch) {
    auto X = [x](float v) { return x + v; };
    auto Y = [y](float v) { return y + v; };
    switch (glyph) {
    case IG_SELECT: {
        D2D1_POINT_2F pts[] = {
            { X(3.5f), Y(2.2f) }, { X(3.5f), Y(15.2f) }, { X(7.3f), Y(11.7f) },
            { X(10.4f), Y(16.8f) }, { X(12.4f), Y(15.6f) }, { X(9.3f), Y(10.4f) },
            { X(14.3f), Y(10.4f) }
        };
        c.FillPolygon(pts, 7, fg);
        break;
    }
    case IG_PEN: {
        D2D1_POINT_2F body[] = {
            { X(6.0f), Y(11.6f) }, { X(11.8f), Y(5.8f) },
            { X(14.6f), Y(8.6f) }, { X(8.8f), Y(14.4f) }
        };
        c.FillPolygon(body, 4, fg);
        D2D1_POINT_2F tip[] = {
            { X(5.5f), Y(15.8f) }, { X(6.7f), Y(11.3f) }, { X(10.2f), Y(14.2f) }
        };
        c.FillPolygon(tip, 3, fg);
        break;
    }
    case IG_ERASER: {
        D2D1_POINT_2F body[] = {
            { X(2.6f), Y(12.8f) }, { X(8.0f), Y(4.4f) },
            { X(15.6f), Y(9.4f) }, { X(10.2f), Y(17.0f) }
        };
        c.FillPolygon(body, 4, fg);
        c.DrawLine(X(7.0f), Y(9.7f), X(11.2f), Y(12.7f), cardBg, 1.6f);
        break;
    }
    case IG_HIGHLIGHT: {
        D2D1_POINT_2F body[] = {
            { X(8.8f), Y(2.8f) }, { X(13.1f), Y(4.8f) },
            { X(8.3f), Y(12.5f) }, { X(4.1f), Y(11.1f) }
        };
        c.FillPolygon(body, 4, fg);
        D2D1_POINT_2F tip[] = {
            { X(4.1f), Y(11.1f) }, { X(8.3f), Y(12.5f) },
            { X(5.5f), Y(16.2f) }, { X(3.6f), Y(14.8f) }
        };
        c.FillPolygon(tip, 4, fg);
        Color bar = swatch;
        bar.a = 0.9f;
        if (InkLuminance(swatch) > 0.82f) {
            bar = fg;
            bar.a = 0.38f;
        }
        c.DrawLine(X(4.5f), Y(16.4f), X(15.0f), Y(16.4f), bar, 2.2f);
        break;
    }
    case IG_LINE: {
        c.DrawLine(X(3.2f), Y(14.6f), X(14.8f), Y(3.4f), fg, 1.8f);
        c.FillCircle(X(3.2f), Y(14.6f), 1.5f, fg);
        c.FillCircle(X(14.8f), Y(3.4f), 1.5f, fg);
        break;
    }
    case IG_ARROW: {
        c.DrawLine(X(3.2f), Y(14.8f), X(14.8f), Y(3.4f), fg, 1.7f);
        c.DrawLine(X(14.8f), Y(3.4f), X(8.9f), Y(3.8f), fg, 1.7f);
        c.DrawLine(X(14.8f), Y(3.4f), X(14.4f), Y(9.2f), fg, 1.7f);
        break;
    }
    case IG_RECT:
        c.StrokeRound(X(3.0f), Y(4.0f), 12.0f, 10.0f, 2.0f, fg, 1.7f);
        break;
    case IG_ELLIPSE:
        c.DrawEllipse(X(9.0f), Y(9.0f), 6.5f, 5.0f, fg, 1.7f);
        break;
    case IG_TEXT:
        c.DrawText(L"T", x, y - 1.0f, 18.0f, 18.0f, 15.5f, fg, true, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        break;
    case IG_MORE:
        c.FillCircle(X(4.0f), Y(9.0f), 1.3f, fg);
        c.FillCircle(X(9.0f), Y(9.0f), 1.3f, fg);
        c.FillCircle(X(14.0f), Y(9.0f), 1.3f, fg);
        break;
    default:
        break;
    }
}

} // namespace

void DocView::PaintInkToolbar(Canvas& c) {
    if (!inkMode_ || !CanAnnotate()) return;
    c.SetTranslateUi(true);
    const auto& p = c.palette();

    const float margin = 12.0f;
    const float padX = 11.0f, padY = 6.0f, chipH = 44.0f, chipGap = 3.0f;
    const float rowGap = 6.0f, sepSpace = 5.0f, sepTotal = sepSpace * 2.0f + 1.0f;
    const float barY = 10.0f;
    const float viewW = c.widthDip();
    const float maxCardW = std::max(240.0f, viewW - margin * 2.0f);

    int mask = (settings_ ? settings_->inkToolsVisible : Settings::DefaultInkTools) & 0x7F;
    int hiddenCount = 0;
    for (int i = 0; i < 7; i++) {
        if (i == 1) continue; // eraser is pinned and never hideable
        if (!(mask & (1 << i))) hiddenCount++;
    }
    if (hiddenCount == 0) inkMoreOpen_ = false;

    const wchar_t* toolLabels[] = { L"画笔", L"橡皮", L"直线", L"箭头", L"矩形", L"椭圆", L"文本" };

    struct ChipSpec {
        int action = 0;
        std::wstring label;
        int glyph = -1;
    };
    struct InkUiItem {
        int kind = 0;   // 0 chip, 1 colour swatch, 2 stroke preview, 3 text label
        int action = 0;
        int glyph = -1;
        std::wstring label;
        DRect rect{};
        bool active = false;
        bool enabled = true;
        bool primary = false;
        bool danger = false;
        bool bold = false;
        bool vertical = false;
        bool menuCaret = false;
        float fontSize = 11.5f;
        Color color{};
    };

    auto toolWidth = [&](const std::wstring& label) {
        float tw = c.MeasureText(label, 10.5f, false, false, 1000.0f, false);
        return std::max(34.0f, std::ceil(tw + 8.0f));
    };
    auto textWidth = [&](const std::wstring& label, bool bold, float fontSize) {
        float tw = c.MeasureText(label, fontSize, bold, false, 1000.0f, false);
        return std::max(36.0f, std::ceil(tw + 14.0f));
    };
    auto makeTool = [&](int action, const std::wstring& label, int glyph, bool active) {
        InkUiItem it;
        it.kind = 0;
        it.action = action;
        it.glyph = glyph;
        it.label = label;
        it.active = active;
        it.bold = active;
        it.vertical = true;
        it.fontSize = 10.5f;
        it.rect.w = toolWidth(label);
        it.rect.h = chipH;
        return it;
    };
    auto makeChip = [&](int action, const std::wstring& label, int glyph, bool active,
                        bool enabled, bool primary = false, bool danger = false,
                        float fontSize = 11.5f, bool bold = false) {
        InkUiItem it;
        it.kind = 0;
        it.action = action;
        it.glyph = glyph;
        it.label = label;
        it.active = active;
        it.enabled = enabled;
        it.primary = primary;
        it.danger = danger;
        it.fontSize = fontSize;
        it.bold = bold || active;
        it.rect.w = textWidth(label, it.bold, fontSize);
        it.rect.h = chipH;
        return it;
    };

    // ---- groups: primary tools, shapes, overflow, colours, width, history ----
    std::vector<std::vector<InkUiItem>> groups;
    {
        std::vector<InkUiItem> primary;
        primary.push_back(makeTool(INK_SELECT, L"选择", IG_SELECT, inkTool_ == INK_TOOL_SELECT));
        if (mask & (1 << 0))
            primary.push_back(makeTool(INK_PEN, L"画笔", IG_PEN, inkTool_ == INK_TOOL_PEN));
        primary.push_back(makeTool(INK_ERASER, L"橡皮", IG_ERASER, inkTool_ == INK_TOOL_ERASER));
        primary.push_back(makeTool(INK_HIGHLIGHT, L"荧光笔", IG_HIGHLIGHT,
                                   inkTool_ == INK_TOOL_HIGHLIGHT));
        groups.push_back(primary);

        std::vector<InkUiItem> shapes;
        for (int i = 2; i <= 6; i++) {
            if (!(mask & (1 << i))) continue;
            shapes.push_back(makeTool(INK_PEN + i, toolLabels[i], InkGlyphForTool(i),
                                      inkTool_ == i));
        }
        if (hiddenCount > 0) {
            bool hiddenCurrent = inkTool_ >= 0 && inkTool_ <= 6 && inkTool_ != 1 &&
                                 !(mask & (1 << inkTool_));
            int moreGlyph = IG_MORE;
            std::wstring moreLabel = L"更多";
            bool caret = false;
            if (hiddenCurrent) {
                moreGlyph = InkGlyphForTool(inkTool_);
                moreLabel = toolLabels[inkTool_];
                caret = true;
            }
            InkUiItem more = makeTool(INK_MORE, moreLabel, moreGlyph,
                                      inkMoreOpen_ || hiddenCurrent);
            if (caret) {
                more.menuCaret = true;
                float tw = c.MeasureText(moreLabel, 10.5f, false, false, 1000.0f, false);
                more.rect.w = std::max(34.0f, std::ceil(tw + 15.0f));
            }
            shapes.push_back(more);
        }
        if (!shapes.empty()) groups.push_back(shapes);
    }
    {
        std::vector<InkUiItem> colors;
        for (int i = 0; i < (int)InkPalette().size(); i++) {
            InkUiItem sw;
            sw.kind = 1;
            sw.action = INK_COLOR + i;
            sw.color = InkPalette()[(size_t)i];
            sw.active = (i == inkColor_);
            sw.rect.w = 30.0f;
            sw.rect.h = chipH;
            colors.push_back(sw);
        }
        colors.push_back(makeChip(INK_PALETTE, L"调色", -1, false, true));
        groups.push_back(colors);
    }
    {
        std::vector<InkUiItem> width;
        InkUiItem minus = makeChip(INK_WIDTH_DOWN, L"−", -1, false, true, false, false, 17.0f);
        minus.rect.w = 30.0f;
        width.push_back(minus);
        InkUiItem preview;
        preview.kind = 2;
        preview.rect.w = 40.0f;
        preview.rect.h = chipH;
        width.push_back(preview);
        InkUiItem plus = makeChip(INK_WIDTH_UP, L"+", -1, false, true, false, false, 17.0f);
        plus.rect.w = 30.0f;
        width.push_back(plus);
        groups.push_back(width);
    }
    {
        bool hasContent = !Ink().strokes.empty() || !Ink().shapes.empty() || !Ink().texts.empty() ||
                          !textHighlights_.empty() || !textHighlightPending_.empty() ||
                          !pageHighlights_.empty();
        bool canUndo = !Ink().undo.empty();
        bool canRedo = !Ink().redo.empty();
        std::vector<InkUiItem> actions;
        actions.push_back(makeChip(INK_UNDO, L"撤销", -1, false, canUndo));
        actions.push_back(makeChip(INK_REDO, L"重做", -1, false, canRedo));
        actions.push_back(makeChip(INK_CLEAR, L"清空", -1, false, hasContent, false, true));
        InkUiItem done = makeChip(INK_DONE, L"完成", -1, false, true, true, false, 12.0f, true);
        done.bold = true;
        actions.push_back(done);
        groups.push_back(actions);
    }

    auto groupNaturalW = [&](const std::vector<InkUiItem>& g) {
        float w = 0;
        for (size_t i = 0; i < g.size(); i++) {
            w += g[i].rect.w;
            if (i + 1 < g.size()) w += chipGap;
        }
        return w;
    };
    float natural = 0;
    for (size_t gi = 0; gi < groups.size(); gi++) {
        if (gi > 0) natural += sepTotal;
        natural += groupNaturalW(groups[gi]);
    }
    float cardW = std::min(maxCardW, natural + padX * 2.0f);
    cardW = std::max(cardW, std::min(maxCardW, 260.0f));
    float barX = std::max(margin, (viewW - cardW) / 2.0f);
    if (barX + cardW > viewW - margin) barX = std::max(0.0f, viewW - margin - cardW);
    const float rowStart = barX + padX;
    const float rowEnd = barX + cardW - padX;
    const float contentW = std::max(80.0f, rowEnd - rowStart);

    inkButtons_.clear();
    inkMorePanel_ = DRect{};
    inkSelectionBarRect_ = DRect{};

    std::vector<InkUiItem> mainItems;
    std::vector<DRect> vSeps;
    DRect moreRect{};
    float xx = rowStart;
    float yy = barY + padY;
    auto lineBreak = [&] {
        xx = rowStart;
        yy += chipH + rowGap;
    };

    // Single-row Edge-style bar when it fits; groups wrap cleanly otherwise.
    for (const auto& g : groups) {
        if (g.empty()) continue;
        if (xx > rowStart + 0.5f) {
            if (xx + sepTotal + g[0].rect.w > rowEnd + 0.5f) {
                lineBreak();
            } else {
                vSeps.push_back({ xx + sepSpace, yy, 1.0f, chipH });
                xx += sepTotal;
            }
        }
        for (const auto& orig : g) {
            InkUiItem it = orig;
            float w = it.rect.w;
            if (xx > rowStart + 0.5f && xx + w > rowEnd + 0.5f) lineBreak();
            it.rect.x = xx;
            it.rect.y = yy;
            it.rect.h = chipH;
            if (it.action == INK_MORE) moreRect = it.rect;
            mainItems.push_back(it);
            if (it.action) inkButtons_.push_back({ it.rect, it.action });
            xx += w + chipGap;
        }
        if (xx > rowStart + 0.5f) xx -= chipGap;
    }
    float barH = (yy - barY) + chipH + padY;
    inkBarRect_ = { barX, barY, cardW, barH };

    Color cardBg = p.paperBg;
    cardBg.a = 0.99f;
    auto drawCard = [&](const DRect& r, float radius) {
        Color shadow = p.paperShadow;
        Color soft = shadow;
        soft.a *= 0.45f;
        c.FillRound(r.x - 1.0f, r.y + 1.0f, r.w + 2.0f, r.h + 2.0f, radius + 1.0f, soft);
        c.FillRound(r.x, r.y + 2.0f, r.w, r.h, radius, shadow);
        c.FillRound(r.x, r.y, r.w, r.h, radius, cardBg);
        c.StrokeRound(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, radius,
                      p.paperBorder, 1.0f);
    };
    auto paintItem = [&](const InkUiItem& it) {
        const DRect& r = it.rect;
        if (it.kind == 3) {
            c.DrawText(it.label, r.x, r.y, r.w + 2.0f, r.h, 10.5f, p.muted, false, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            return;
        }
        if (it.kind == 2) {
            c.FillRound(r.x, r.y + 3.0f, r.w, r.h - 6.0f, 7.0f, p.surface);
            float cy = r.y + r.h / 2.0f;
            Color stroke = InkPalette().empty() || inkColor_ < 0 ||
                                   inkColor_ >= (int)InkPalette().size()
                               ? p.fg : InkPalette()[(size_t)inkColor_];
            float th = Clampf(inkWidth_, 1.0f, 10.0f);
            if (InkLuminance(stroke) > 0.82f)
                c.DrawLine(r.x + 6.0f, cy, r.x + r.w - 6.0f, cy, p.border, th + 2.0f);
            c.DrawLine(r.x + 6.0f, cy, r.x + r.w - 6.0f, cy, stroke, th);
            return;
        }
        float hoverAmount = it.enabled ? HoverLevel(it.action) : 0.0f;
        bool hover = hoverAmount > 0.01f;
        Color hoverBg = p.hover;
        hoverBg.a *= hoverAmount;
        if (it.kind == 1) {
            float cx = r.x + r.w / 2.0f;
            float cy = r.y + r.h / 2.0f;
            if (hover) c.FillCircle(cx, cy, 14.0f, hoverBg);
            if (it.active) {
                c.FillCircle(cx, cy, 12.0f, p.accentSoft);
                c.DrawEllipse(cx, cy, 11.0f, 11.0f, p.accent, 2.0f);
            }
            if (InkLuminance(it.color) > 0.86f) {
                c.FillCircle(cx, cy, 8.0f, p.paperBg);
                c.FillCircle(cx, cy, 7.5f, it.color);
                c.DrawEllipse(cx, cy, 7.5f, 7.5f, p.border, 1.0f);
            } else {
                c.FillCircle(cx, cy, 7.5f, it.color);
                if (p.dark && InkLuminance(it.color) < 0.22f)
                    c.DrawEllipse(cx, cy, 7.5f, 7.5f, Color(1.0f, 1.0f, 1.0f, 0.22f), 1.0f);
            }
            return;
        }
        // Chip button.
        if (it.primary) {
            c.FillRound(r.x, r.y + 2.0f, r.w, r.h - 4.0f, 8.0f, p.accent);
            if (hover)
                c.FillRound(r.x, r.y + 2.0f, r.w, r.h - 4.0f, 8.0f,
                            Color(1.0f, 1.0f, 1.0f, 0.14f * hoverAmount));
            c.DrawText(it.label, r.x, r.y, r.w, r.h, it.fontSize, Color(1, 1, 1, 1),
                       true, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                       DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            return;
        }
        if (it.enabled && it.active)
            c.FillRound(r.x, r.y + 2.0f, r.w, r.h - 4.0f, 8.0f, p.accentSoft);
        else if (hover) {
            Color target = it.danger ? p.dangerSoft : p.hover;
            target.a *= hoverAmount;
            c.FillRound(r.x, r.y + 2.0f, r.w, r.h - 4.0f, 8.0f, target);
        }
        Color fg = !it.enabled ? p.muted : (it.active ? p.accent : p.fg);
        if (it.enabled && !it.active && it.danger && hover)
            fg = MixColor(fg, p.danger, hoverAmount);
        if (!it.enabled) fg.a = 0.42f;
        if (it.vertical) {
            float ix = r.x + (r.w - 18.0f) / 2.0f;
            DrawInkGlyph(c, it.glyph, ix, r.y + 4.0f, fg, cardBg, it.color);
            if (it.menuCaret) {
                c.DrawText(it.label, r.x, r.y + 24.0f, r.w - 7.0f, 16.0f, 10.5f, fg,
                           it.bold, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                           DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
                float cx = r.x + r.w - 7.0f;
                float cy = r.y + 29.5f;
                c.DrawLine(cx - 2.2f, cy, cx, cy + 2.2f, fg, 1.3f);
                c.DrawLine(cx, cy + 2.2f, cx + 2.2f, cy, fg, 1.3f);
            } else {
                c.DrawText(it.label, r.x, r.y + 24.0f, r.w, 16.0f, 10.5f, fg,
                           it.bold, false, DWRITE_TEXT_ALIGNMENT_CENTER,
                           DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            }
            return;
        }
        c.DrawText(it.label, r.x, r.y, r.w, r.h, it.fontSize, fg, it.bold, false,
                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    };

    drawCard(inkBarRect_, 12.0f);
    for (const auto& s : vSeps) c.FillRect(s.x, s.y + 9.0f, 1.0f, s.h - 18.0f, p.paperBorder);
    for (const auto& it : mainItems) paintItem(it);

    // ---- contextual selection actions ----
    if (inkTool_ == INK_TOOL_SELECT && (!inkSelection_.empty() || inkClipboardValid_)) {
        struct SelSpec {
            int action;
            std::wstring label;
            bool enabled;
            bool danger;
            bool active;
        };
        bool hasGroup = false;
        int selVector = 0, selText = 0, selHl = 0;
        auto& layer = Ink();
        InkText* firstText = nullptr;
        for (auto& ref : inkSelection_) {
            if (InkGroupOf(ref) != 0) hasGroup = true;
            if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size()) {
                selVector++; selText++;
                if (!firstText) firstText = &layer.texts[(size_t)ref.index];
            } else if (ref.kind == 0 && ref.index >= 0 && ref.index < (int)layer.strokes.size()) {
                selVector++;
            } else if (ref.kind == 1 && ref.index >= 0 && ref.index < (int)layer.shapes.size()) {
                selVector++;
            } else if (ref.kind == 3 || ref.kind == 4) {
                selHl++;
            }
        }
        bool hasSel = !inkSelection_.empty();
        bool onlyText = hasSel && selText > 0 && selVector == selText && selHl == 0;
        bool onlyHl = hasSel && selHl > 0 && selVector == 0;
        std::vector<SelSpec> specs;
        if (onlyText && firstText) {
            static const std::vector<std::pair<std::wstring, std::wstring>> fontNames = {
                { L"", L"雅黑" }, { L"Segoe UI", L"Segoe" }, { L"SimSun", L"宋体" },
                { L"KaiTi", L"楷体" }, { L"Consolas", L"等宽" }
            };
            std::wstring fontLabel = L"字体";
            for (auto& fn : fontNames)
                if (_wcsicmp(fn.first.c_str(), firstText->font.c_str()) == 0) { fontLabel = fn.second; break; }
            specs.push_back({ INK_TEXT_SMALLER, L"A-", true, false, false });
            specs.push_back({ INK_TEXT_BIGGER, L"A+", true, false, false });
            specs.push_back({ INK_TEXT_BOLD, L"粗", true, false, firstText->bold });
            specs.push_back({ INK_TEXT_ITALIC, L"斜", true, false, firstText->italic });
            specs.push_back({ INK_TEXT_UNDERLINE, L"下划", true, false, firstText->underline });
            specs.push_back({ INK_TEXT_ALIGN, L"对齐", true, false, false });
            specs.push_back({ INK_TEXT_FONT, fontLabel, true, false, false });
            specs.push_back({ INK_TEXT_BG, L"底色", true, false, firstText->bgAlpha > 0.01f });
            specs.push_back({ INK_DELETE, L"删除", true, true, false });
        } else if (onlyHl) {
            specs.push_back({ INK_COMMENT, L"评论", true, false, false });
            specs.push_back({ INK_COPY_QUOTE, L"复制引用", true, false, false });
            specs.push_back({ INK_DELETE, L"删除", true, true, false });
        } else {
            specs.push_back({ INK_COPY, L"复制", hasSel, false, false });
            specs.push_back({ INK_PASTE, L"粘贴", inkClipboardValid_, false, false });
            specs.push_back({ INK_GROUP, L"组合", inkSelection_.size() >= 2, false, false });
            specs.push_back({ INK_UNGROUP, L"拆组", hasGroup, false, false });
            specs.push_back({ INK_ROTATE, L"旋转", hasSel && selVector > 0, false, false });
            specs.push_back({ INK_DELETE, L"删除", hasSel, true, false });
        }
        std::wstring countLabel = L"已选 " + std::to_wstring(inkSelection_.size()) + L" 项";
        float countW = hasSel ? c.MeasureText(countLabel, 12.0f, false, false, 1000.0f, false) : 0.0f;
        const float sPadX = 10.0f, sPadY = 5.0f, sChipH = 36.0f, sGap = 5.0f;
        float avail = std::max(240.0f, std::min(720.0f, viewW - margin * 2.0f));
        float n = (float)specs.size();
        float fixedW = sPadX * 2.0f + (hasSel ? countW + 12.0f + 1.0f + 10.0f : 0.0f) +
                       std::max(0.0f, n - 1.0f) * sGap;
        float btnW = onlyText ? 44.0f : 52.0f;
        if (fixedW + n * btnW > avail) btnW = std::max(32.0f, (avail - fixedW) / std::max(1.0f, n));
        float selW = std::min(fixedW + n * btnW, std::max(120.0f, viewW - margin * 2.0f));
        float bx = std::max(margin, (viewW - selW) / 2.0f);
        float by = inkBarRect_.y + inkBarRect_.h + 8.0f;
        float selH = sChipH + sPadY * 2.0f;
        inkSelectionBarRect_ = { bx, by, selW, selH };
        drawCard(inkSelectionBarRect_, 10.0f);
        float cx = bx + sPadX;
        float cy = by + sPadY;
        if (hasSel) {
            c.DrawText(countLabel, cx, cy, countW + 2.0f, sChipH, 12.0f, p.muted, false, false,
                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
            cx += countW + 12.0f;
            c.FillRect(cx, cy + 8.0f, 1.0f, sChipH - 16.0f, p.paperBorder);
            cx += 1.0f + 10.0f;
        }
        for (auto& spec : specs) {
            InkUiItem it;
            it.kind = 0;
            it.action = spec.action;
            it.label = spec.label;
            it.enabled = spec.enabled;
            it.danger = spec.danger;
            it.active = spec.active;
            it.fontSize = onlyText ? 11.5f : 12.0f;
            it.rect = { cx, cy, btnW, sChipH };
            if (it.enabled) inkButtons_.push_back({ it.rect, it.action });
            paintItem(it);
            cx += btnW + sGap;
        }
    }

    // ---- overflow panel for tools hidden from the main row ----
    if (inkMoreOpen_ && hiddenCount > 0) {
        struct HiddenTool {
            int action;
            std::wstring label;
            int glyph;
            bool active;
        };
        std::vector<HiddenTool> hidden;
        for (int i = 0; i < 7; i++) {
            if (i == 1 || (mask & (1 << i))) continue;
            hidden.push_back({ INK_PEN + i, toolLabels[i], InkGlyphForTool(i), inkTool_ == i });
        }
        std::vector<float> widths(hidden.size());
        for (size_t i = 0; i < hidden.size(); i++) widths[i] = toolWidth(hidden[i].label);
        const float panelPad = 12.0f, capH = 18.0f, pGap = chipGap, pRowGap = 6.0f;
        float maxPanelW = std::max(220.0f, viewW - margin * 2.0f);
        float rowLimit = std::min(560.0f, maxPanelW - panelPad * 2.0f);
        std::vector<std::vector<int>> rows;
        std::vector<int> cur;
        float curW = 0;
        for (size_t i = 0; i < hidden.size(); i++) {
            if (!cur.empty() && curW + pGap + widths[i] > rowLimit) {
                rows.push_back(cur);
                cur.clear();
                curW = 0;
            }
            if (!cur.empty()) curW += pGap;
            cur.push_back((int)i);
            curW += widths[i];
        }
        if (!cur.empty()) rows.push_back(cur);
        float maxRowW = 0;
        for (const auto& row : rows) {
            float rw = 0;
            for (size_t i = 0; i < row.size(); i++) {
                if (i > 0) rw += pGap;
                rw += widths[(size_t)row[i]];
            }
            maxRowW = std::max(maxRowW, rw);
        }
        float panelW = std::min(maxPanelW, maxRowW + panelPad * 2.0f);
        float panelH = panelPad + capH + 6.0f + rows.size() * chipH +
                       (rows.size() > 1 ? (rows.size() - 1) * pRowGap : 0.0f) + panelPad;
        float px = moreRect.w > 0 ? moreRect.x + (moreRect.w - panelW) / 2.0f : margin;
        px = std::clamp(px, margin, std::max(margin, viewW - margin - panelW));
        float py = inkBarRect_.y + inkBarRect_.h + 8.0f;
        if (py + panelH > c.heightDip() - 8.0f)
            py = std::max(8.0f, inkBarRect_.y - panelH - 8.0f);
        inkMorePanel_ = { px, py, panelW, panelH };
        drawCard(inkMorePanel_, 12.0f);
        c.DrawText(L"更多工具", px + panelPad, py + panelPad, panelW - panelPad * 2.0f, capH,
                   10.5f, p.muted, true, false, DWRITE_TEXT_ALIGNMENT_LEADING,
                   DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        float cy = py + panelPad + capH + 6.0f;
        for (const auto& row : rows) {
            float cx = px + panelPad;
            for (int idx : row) {
                const HiddenTool& h = hidden[(size_t)idx];
                InkUiItem it = makeTool(h.action, h.label, h.glyph, h.active);
                it.rect = { cx, cy, widths[(size_t)idx], chipH };
                inkButtons_.push_back({ it.rect, it.action });
                paintItem(it);
                cx += widths[(size_t)idx] + pGap;
            }
            cy += chipH + pRowGap;
        }
    }
}

bool DocView::InkHitButton(float x, float y, int& action) const {
    for (auto& b : inkButtons_) {
        if (b.rect.Contains(x, y)) {
            action = b.action;
            return true;
        }
    }
    return false;
}

void DocView::InkAction(int action) {
    CancelInkAutoShape();
    if (action >= INK_COLOR) {
        inkColor_ = std::min(action - INK_COLOR, (int)InkPalette().size() - 1);
        if (inkTool_ == INK_TOOL_SELECT && !inkSelection_.empty())
            ApplySelectedColor(InkPalette()[(size_t)inkColor_]);
    } else if (action == INK_MORE) {
        inkMoreOpen_ = !inkMoreOpen_;
    } else if (action == INK_SELECT) {
        if (inkEdit_) InkCommitText();
        inkTool_ = INK_TOOL_SELECT;
        inkMoreOpen_ = false;
    } else if (action == INK_HIGHLIGHT) {
        if (inkEdit_) InkCommitText();
        inkTool_ = INK_TOOL_HIGHLIGHT;
        inkLassoing_ = false;
        inkLasso_.clear();
        inkMoreOpen_ = false;
    } else if (action == INK_PALETTE) {
        if (events_.openColorPicker) events_.openColorPicker(-1);
    } else if (action == INK_COPY) {
        CopyInkSelection();
    } else if (action == INK_PASTE) {
        PasteInkSelection();
    } else if (action == INK_GROUP) {
        GroupInkSelection(true);
    } else if (action == INK_UNGROUP) {
        GroupInkSelection(false);
    } else if (action == INK_ROTATE) {
        if (inkSelection_.empty()) return;
        InkNormalizeSelection();
        float x0, y0, x1, y1;
        InkSelectionBounds(x0, y0, x1, y1);
        if (x1 > x0) {
            InkPushUndo();
            auto& layer = Ink();
            inkDragBase_.strokes = layer.strokes;
            inkDragBase_.shapes = layer.shapes;
            inkDragBase_.texts = layer.texts;
            float scx = 0, scy = 0;
            InkContentToScreen((x0 + x1) / 2, (y0 + y1) / 2, scx, scy);
            inkDragPivot_ = { scx, scy };
            InkApplySelectionTransform(3, 0, 0, 1.0f, 90.0f * 3.14159265f / 180.0f);
            MarkNotesDirty();
            InvalidateAll();
        }
    } else if (action == INK_DELETE) {
        DeleteInkSelection();
    } else if (action == INK_COMMENT) {
        OpenCommentForSelection();
    } else if (action == INK_COPY_QUOTE) {
        CopySelectedHighlightQuote();
    } else if (action == INK_TEXT_SMALLER || action == INK_TEXT_BIGGER ||
               action == INK_TEXT_BOLD || action == INK_TEXT_ITALIC ||
               action == INK_TEXT_UNDERLINE || action == INK_TEXT_ALIGN ||
               action == INK_TEXT_FONT || action == INK_TEXT_BG) {
        InkApplyTextStyle(action);
    } else if (action == INK_SAVE) {
        if (!CanSaveNotes() || !HasUnsavedNotes()) return;
        std::wstring err;
        if (!SaveNotes(&err))
            MessageBoxW(hwnd_, TranslateUi(err.empty() ? L"保存笔记失败" : err).c_str(), L"LitheMD", MB_OK | MB_ICONWARNING);
    } else if (action >= INK_PEN && action <= INK_TEXT) {
        if (inkEdit_) InkCommitText();
        inkTool_ = action - INK_PEN;
        inkSelection_.clear();
        inkLassoing_ = false;
        inkLasso_.clear();
        inkMoreOpen_ = false;
    } else {
        switch (action) {
        case INK_WIDTH_DOWN: inkWidth_ = std::max(1.0f, inkWidth_ - 1.0f); break;
        case INK_WIDTH_UP: inkWidth_ = std::min(12.0f, inkWidth_ + 1.0f); break;
        case INK_UNDO:
            if (inkEdit_) InkCommitText();
            InkUndo();
            break;
        case INK_REDO:
            if (inkEdit_) InkCommitText();
            InkRedo();
            break;
        case INK_CLEAR:
            if (inkEdit_) InkCancelText();
            InkClear();
            break;
        case INK_DONE:
            if (inkEdit_) InkCommitText();
            SetInkMode(false);
            return;
        default: break;
        }
    }
    InvalidateAll();
}

static void ConstrainShapeEnd(int kind, const InkPoint& a, InkPoint& end, bool shift) {
    if (!shift) return;
    float dx = end.x - a.x;
    float dy = end.y - a.y;
    if (kind == INK_SHAPE_LINE || kind == INK_SHAPE_ARROW) {
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.001f) return;
        float angle = std::atan2(dy, dx);
        const float step = 3.14159265358979323846f / 4.0f;
        angle = std::round(angle / step) * step;
        end.x = a.x + std::cos(angle) * len;
        end.y = a.y + std::sin(angle) * len;
    } else if (kind == INK_SHAPE_ELLIPSE || kind == INK_SHAPE_RECT) {
        float radius = std::max(std::abs(dx), std::abs(dy));
        end.x = a.x + (dx < 0 ? -radius : radius);
        end.y = a.y + (dy < 0 ? -radius : radius);
    }
}

void DocView::InkBegin(float x, float y) {
    if (!CanAnnotate()) return;
    CancelInkAutoShape();
    if (inkEdit_) InkCommitText();
    const float beginScale = paged_ ? std::max(0.05f, PageInkScale(ActiveInkPage())) : 1.0f;
    if (inkTool_ == INK_TOOL_ERASER) {
        inkErasing_ = true;
        inkErasePushed_ = false;
        SetCapture(hwnd_);
        InkEraseAt(x, y);
        return;
    }
    float cx = 0, cy = 0;
    if (!InkScreenToContent(x, y, cx, cy)) return;
    if (inkTool_ == INK_TOOL_TEXT) {
        InkItemRef hitRef;
        if (InkHitItem(x, y, hitRef) && hitRef.kind == 2 &&
            InkOpenTextEditorAt(hitRef.index, x, y)) return;
        InkOpenTextEditor(x, y);
        return;
    }
    if (inkTool_ == INK_TOOL_HIGHLIGHT) {
        // Text-aware highlight for rendered text; freehand fallback elsewhere.
        if (CanHighlightPage()) return;
        if (BeginTextHighlight(x, y)) return;
        InkPushUndo();
        inkCurrent_ = InkStroke{};
        inkCurrent_.color = InkPalette()[(size_t)inkColor_];
        inkCurrent_.color.a = 1.0f;
        inkCurrent_.width = std::max(12.0f, inkWidth_ * 4.0f) / beginScale;
        inkCurrent_.highlighter = true;
        inkCurrent_.points.push_back({ cx, cy });
        inkDrawing_ = true;
        inkFreehandActive_ = true;
        SetCapture(hwnd_);
        InvalidateAll();
        return;
    }
    if (inkTool_ == INK_TOOL_PEN) {
        InkPushUndo();
        inkCurrent_ = InkStroke{};
        inkCurveFitted_ = false;
        inkCurrent_.color = InkPalette()[(size_t)inkColor_];
        inkCurrent_.width = inkWidth_ / beginScale;
        inkCurrent_.points.push_back({ cx, cy });
        inkDrawing_ = true;
        inkFreehandActive_ = true;
        SetCapture(hwnd_);
        ScheduleInkAutoShape();
        InvalidateAll();
        return;
    }
    inkCurrentShape_ = InkShape{};
    inkCurrentShape_.kind = inkTool_ == INK_TOOL_LINE ? INK_SHAPE_LINE
                         : inkTool_ == INK_TOOL_ARROW ? INK_SHAPE_ARROW
                         : inkTool_ == INK_TOOL_RECT ? INK_SHAPE_RECT : INK_SHAPE_ELLIPSE;
    inkCurrentShape_.a = { cx, cy };
    inkCurrentShape_.b = { cx, cy };
    inkCurrentShape_.color = InkPalette()[(size_t)inkColor_];
    inkCurrentShape_.width = inkWidth_ / beginScale;
    inkShapeDrawing_ = true;
    SetCapture(hwnd_);
    InvalidateAll();
}

void DocView::InkMove(float x, float y) {
    if (textHighlighting_) {
        UpdateTextHighlight(x, y);
        return;
    }
    if (inkFreehandActive_) {
        float cx = 0, cy = 0;
        if (!InkScreenToContent(x, y, cx, cy)) {
            // Do not connect the last outside point to the next inside point.
            FinalizeInkSegment();
            return;
        }
        if (!inkDrawing_) {
            inkCurrent_.points.clear();
    inkCurrent_.ResetInkFit();
            inkCurrent_.points.push_back({ cx, cy });
            inkDrawing_ = true;
            if (inkTool_ == INK_TOOL_PEN) ScheduleInkAutoShape();
            InvalidateAll();
            return;
        }
        if (!inkCurrent_.points.empty()) {
            auto& last = inkCurrent_.points.back();
            float lx = 0, ly = 0;
            InkContentToScreen(last.x, last.y, lx, ly);
            float dx = x - lx, dy = y - ly;
            if (dx * dx + dy * dy < 1.0f) return;
        }
        inkCurrent_.points.push_back({ cx, cy });
        if (inkTool_ == INK_TOOL_PEN) ScheduleInkAutoShape();
        InvalidateAll();
    } else if (inkErasing_) {
        InkEraseAt(x, y);
    } else if (inkShapeDrawing_) {
        float cx = 0, cy = 0;
        if (!InkScreenToContent(x, y, cx, cy)) return;
        InkPoint end{ cx, cy };
        bool shift = ShiftHeld();
        ConstrainShapeEnd(inkCurrentShape_.kind, inkCurrentShape_.a, end, shift);
        inkCurrentShape_.b = end;
        InvalidateAll();
    }
}

void DocView::InkEraseAt(float x, float y) {
    auto& layer = Ink();
    float radius = std::max(6.0f, inkWidth_ * 2.0f);
    std::set<int> hitGroups;
    std::set<std::pair<int, int>> hitItems;
    std::vector<int> textHits;
    std::vector<std::pair<int, int>> pdfHits;
    auto hit = [&](int kind, int index, int group) {
        if (group) hitGroups.insert(group);
        else hitItems.insert({ kind, index });
    };

    for (int i = 0; i < (int)layer.strokes.size(); i++) {
        auto& s = layer.strokes[(size_t)i];
        bool touched = false;
        if (s.points.size() == 1) {
            float sx = 0, sy = 0;
            InkContentToScreen(s.points[0].x, s.points[0].y, sx, sy);
            touched = (sx - x) * (sx - x) + (sy - y) * (sy - y) <= radius * radius;
        } else if (s.points.size() > 1) {
            float ax = 0, ay = 0;
            InkContentToScreen(s.points[0].x, s.points[0].y, ax, ay);
            for (size_t k = 1; k < s.points.size(); k++) {
                float bx = 0, by = 0;
                InkContentToScreen(s.points[k].x, s.points[k].y, bx, by);
                if (DistanceToSegment(x, y, ax, ay, bx, by) <= radius) { touched = true; break; }
                ax = bx;
                ay = by;
            }
        }
        if (touched) hit(0, i, s.group);
    }

    for (int i = 0; i < (int)layer.shapes.size(); i++) {
        auto& s = layer.shapes[(size_t)i];
        float ax = 0, ay = 0, bx = 0, by = 0;
        InkContentToScreen(s.a.x, s.a.y, ax, ay);
        InkContentToScreen(s.b.x, s.b.y, bx, by);
        bool touched = false;
        if (s.kind == INK_SHAPE_LINE || s.kind == INK_SHAPE_ARROW) {
            touched = DistanceToSegment(x, y, ax, ay, bx, by) <= radius;
        } else if (s.kind == INK_SHAPE_RECT) {
            float x0 = std::min(ax, bx), y0 = std::min(ay, by);
            float x1 = std::max(ax, bx), y1 = std::max(ay, by);
            touched = DistanceToSegment(x, y, x0, y0, x1, y0) <= radius ||
                      DistanceToSegment(x, y, x1, y0, x1, y1) <= radius ||
                      DistanceToSegment(x, y, x1, y1, x0, y1) <= radius ||
                      DistanceToSegment(x, y, x0, y1, x0, y0) <= radius;
        } else {
            float cx = (ax + bx) / 2, cy = (ay + by) / 2;
            float rx = std::abs(bx - ax) / 2, ry = std::abs(by - ay) / 2;
            for (int k = 0; k < 48 && !touched; k++) {
                float a0 = (float)k / 48 * 6.2831853f;
                float a1 = (float)(k + 1) / 48 * 6.2831853f;
                float p0x = cx + rx * std::cos(a0), p0y = cy + ry * std::sin(a0);
                float p1x = cx + rx * std::cos(a1), p1y = cy + ry * std::sin(a1);
                touched = DistanceToSegment(x, y, p0x, p0y, p1x, p1y) <= radius;
            }
        }
        if (touched) hit(1, i, s.group);
    }

    const float eraseScale = paged_ ? std::max(0.05f, PageInkScale(ActiveInkPage())) : 1.0f;
    for (int i = 0; i < (int)layer.texts.size(); i++) {
        auto& t = layer.texts[(size_t)i];
        float sx = 0, sy = 0;
        InkContentToScreen(t.at.x, t.at.y, sx, sy);
        float w = 0, h = 0;
        InkTextBoxSize(t, w, h, eraseScale);
        if (x >= sx - radius && x <= sx + w + radius &&
            y >= sy - radius && y <= sy + h + radius) hit(2, i, t.group);
    }

    // Text highlights are not ink strokes; hit-test their actual DWrite ranges.
    CollectTextHighlightHits(x, y, radius, textHits);
    if (!pageHighlights_.empty()) {
        for (auto& entry : pageHighlights_) {
            float px = 0, py = 0, pw = 0, ph = 0;
            if (!PageRect(entry.first, px, py, pw, ph)) continue;
            for (int i = 0; i < (int)entry.second.size(); i++) {
                for (auto& r : entry.second[(size_t)i].rects) {
                    float rx = px + r.x * pw, ry = py + r.y * ph;
                    float rw = r.w * pw, rh = r.h * ph;
                    if (x >= rx - radius && x <= rx + rw + radius &&
                        y >= ry - radius && y <= ry + rh + radius) {
                        pdfHits.push_back({ entry.first, i });
                        break;
                    }
                }
            }
        }
    }

    if (hitGroups.empty() && hitItems.empty() && textHits.empty() && pdfHits.empty()) return;
    if (!inkErasePushed_) {
        InkPushUndo();
        inkErasePushed_ = true;
    }
    if (!textHits.empty()) {
        std::sort(textHits.rbegin(), textHits.rend());
        for (int index : textHits)
            if (index >= 0 && index < (int)textHighlights_.size())
                textHighlights_.erase(textHighlights_.begin() + index);
        MarkNotesDirty();
    }
    if (!pdfHits.empty()) {
        std::sort(pdfHits.begin(), pdfHits.end(), [](auto& a, auto& b) {
            return a.first != b.first ? a.first < b.first : a.second > b.second;
        });
        for (auto& hit : pdfHits) {
            auto it = pageHighlights_.find(hit.first);
            if (it == pageHighlights_.end()) continue;
            if (hit.second >= 0 && hit.second < (int)it->second.size())
                it->second.erase(it->second.begin() + hit.second);
            if (it->second.empty()) pageHighlights_.erase(it);
        }
        MarkNotesDirty();
    }
    auto remove = [&](int kind, int index, int group) {
        return (group && hitGroups.count(group)) || hitItems.count({ kind, index });
    };
    std::vector<InkStroke> keepStrokes;
    keepStrokes.reserve(layer.strokes.size());
    for (size_t i = 0; i < layer.strokes.size(); i++)
        if (!remove(0, (int)i, layer.strokes[i].group)) keepStrokes.push_back(layer.strokes[i]);
    std::vector<InkShape> keepShapes;
    keepShapes.reserve(layer.shapes.size());
    for (size_t i = 0; i < layer.shapes.size(); i++)
        if (!remove(1, (int)i, layer.shapes[i].group)) keepShapes.push_back(layer.shapes[i]);
    std::vector<InkText> keepTexts;
    keepTexts.reserve(layer.texts.size());
    for (size_t i = 0; i < layer.texts.size(); i++)
        if (!remove(2, (int)i, layer.texts[i].group)) keepTexts.push_back(layer.texts[i]);
    layer.strokes = std::move(keepStrokes);
    layer.shapes = std::move(keepShapes);
    layer.texts = std::move(keepTexts);
    inkSelection_.clear();
    InvalidateAll();
}

void DocView::InkEnd() {
    CancelInkAutoShape();
    if (textHighlighting_) {
        FinishTextHighlight();
        return;
    }
    if (inkFreehandActive_) {
        FinalizeInkSegment();
        inkFreehandActive_ = false;
    }
    if (inkShapeDrawing_) {
        bool shift = ShiftHeld();
        ConstrainShapeEnd(inkCurrentShape_.kind, inkCurrentShape_.a, inkCurrentShape_.b, shift);
        float ax = 0, ay = 0, bx = 0, by = 0;
        InkContentToScreen(inkCurrentShape_.a.x, inkCurrentShape_.a.y, ax, ay);
        InkContentToScreen(inkCurrentShape_.b.x, inkCurrentShape_.b.y, bx, by);
        if ((bx - ax) * (bx - ax) + (by - ay) * (by - ay) >= 9.0f) {
            InkPushUndo();
            Ink().shapes.push_back(inkCurrentShape_);
            MarkNotesDirty();
        }
        inkCurrentShape_ = InkShape{};
        inkShapeDrawing_ = false;
    }
    inkErasing_ = false;
    inkErasePushed_ = false;
    inkCurveFitted_ = false;
    if (GetCapture() == hwnd_) ReleaseCapture();
    InvalidateAll();
}

void DocView::InkOpenTextEditor(float x, float y, int editIndex) {
    if (!CanAnnotate()) return;
    if (inkEdit_) InkCommitText();
    InkOpenTextEditorAt(editIndex, x, y);
}

bool DocView::InkOpenTextEditorAt(int index, float sx, float sy) {
    if (!CanAnnotate()) return false;
    if (inkEdit_) InkCommitText();
    inkEditPage_ = ActiveInkPage();
    const float editScale = paged_ ? std::max(0.05f, PageInkScale(inkEditPage_)) : 1.0f;
    auto& layer = Ink();
    bool existing = index >= 0 && index < (int)layer.texts.size();
    if (existing) {
        inkEditIndex_ = index;
        inkEditTemplate_ = layer.texts[(size_t)index];
        if (sx < 0 || sy < 0)
            InkContentToScreen(inkEditTemplate_.at.x, inkEditTemplate_.at.y, sx, sy);
        inkTextAnchor_ = inkEditTemplate_.at;
        inkTextSize_ = inkEditTemplate_.size;
    } else {
        float cx = 0, cy = 0;
        if (!InkScreenToContent(sx, sy, cx, cy)) return false;
        inkEditIndex_ = -1;
        inkEditTemplate_ = InkText{};
        inkEditTemplate_.at = { cx, cy };
        float desiredSize = Clampf(14.0f + inkWidth_ * 2.0f, 16.0f, 34.0f);
        inkEditTemplate_.size = desiredSize / editScale;
        inkEditTemplate_.color = InkPalette()[(size_t)inkColor_];
        inkEditTemplate_.color.a = 1.0f;
        inkEditTemplate_.width = paged_ ? 300.0f / editScale : 300.0f;
        inkTextAnchor_ = { cx, cy };
        inkTextSize_ = inkEditTemplate_.size;
    }

    UINT dpi = GetDpiForWindow(hwnd_);
    if (!dpi) dpi = 96;
    float sc = dpi / 96.0f;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float editWDip = inkEditTemplate_.width > 1.0f ? inkEditTemplate_.width * editScale : 320.0f;
    editWDip = Clampf(editWDip + 16.0f, 240.0f, 640.0f);
    float editHDip = 150.0f;
    int w = (int)std::lround(editWDip * sc);
    int h = (int)std::lround(editHDip * sc);
    int px = (int)std::lround(sx * sc);
    int py = (int)std::lround(sy * sc);
    if (px + w > rc.right - 6) px = std::max(4, (int)rc.right - w - 6);
    if (py + h > rc.bottom - 6) py = std::max(4, (int)rc.bottom - h - 6);

    HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(hwnd_, GWLP_HINSTANCE);
    inkEdit_ = CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL |
                               ES_WANTRETURN | WS_VSCROLL | WS_BORDER,
                               px, py, w, h, hwnd_, (HMENU)9001, inst, nullptr);
    if (!inkEdit_) return false;

    std::wstring family = inkEditTemplate_.font.empty() ? L"Microsoft YaHei UI" : inkEditTemplate_.font;
    inkEditFont_ = CreateFontW(-MulDiv((int)std::lround(inkTextSize_ * editScale), (int)dpi, 96), 0, 0, 0,
                               inkEditTemplate_.bold ? FW_BOLD : FW_NORMAL,
                               (BYTE)(inkEditTemplate_.italic ? TRUE : FALSE),
                               (BYTE)(inkEditTemplate_.underline ? TRUE : FALSE), FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family.c_str());
    if (inkEditFont_) SendMessageW(inkEdit_, WM_SETFONT, (WPARAM)inkEditFont_, TRUE);
    SendMessageW(inkEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(6, 6));
    if (!inkEditTemplate_.text.empty()) {
        SetWindowTextW(inkEdit_, inkEditTemplate_.text.c_str());
        SendMessageW(inkEdit_, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    }
    SetWindowSubclass(inkEdit_, InkEditSubclassProc, 1, 0);
    SetFocus(inkEdit_);
    InvalidateAll();
    return true;
}

void DocView::InkCommitText() {
    if (!inkEdit_) return;
    int len = GetWindowTextLengthW(inkEdit_);
    std::wstring text;
    if (len > 0) {
        std::wstring buffer((size_t)len + 1, L'\0');
        int got = (int)SendMessageW(inkEdit_, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM)buffer.data());
        text.assign(buffer.data(), got > 0 ? (size_t)got : 0);
    }
    std::wstring normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') continue;
            normalized.push_back(L'\n');
        } else {
            normalized.push_back(text[i]);
        }
    }
    text = std::move(normalized);
    int editIndex = inkEditIndex_;
    int editPage = inkEditPage_;
    InkText item = inkEditTemplate_;
    InkCloseTextEditor();
    if (paged_ && editPage >= 0 && editPage < paged_->PageCount()) inkActivePage_ = editPage;
    auto& layer = Ink();
    if (editIndex >= 0 && editIndex < (int)layer.texts.size()) {
        InkPushUndo();
        if (text.empty()) {
            layer.texts.erase(layer.texts.begin() + editIndex);
            inkSelection_.clear();
        } else {
            item.text = text;
            item.at = inkEditTemplate_.at;
            layer.texts[(size_t)editIndex] = std::move(item);
        }
        MarkNotesDirty();
    } else if (!text.empty()) {
        InkPushUndo();
        item.text = text;
        layer.texts.push_back(std::move(item));
        MarkNotesDirty();
    }
    InvalidateAll();
}

void DocView::InkApplyTextStyle(int action) {
    auto& layer = Ink();
    std::vector<InkText*> texts;
    for (auto& ref : inkSelection_) {
        if (ref.kind == 2 && ref.index >= 0 && ref.index < (int)layer.texts.size())
            texts.push_back(&layer.texts[(size_t)ref.index]);
    }
    if (texts.empty()) return;
    InkText* first = texts[0];
    InkPushUndo();
    float sizeStep = paged_ ? 2.0f / std::max(0.05f, PageInkScale(ActiveInkPage())) : 2.0f;
    static const std::vector<std::wstring> fonts = {
        L"", L"Segoe UI", L"SimSun", L"KaiTi", L"Consolas"
    };
    for (InkText* t : texts) {
        if (action == INK_TEXT_SMALLER) {
            t->size = std::max(10.0f, t->size - sizeStep);
        } else if (action == INK_TEXT_BIGGER) {
            t->size = std::min(96.0f, t->size + sizeStep);
        } else if (action == INK_TEXT_BOLD) {
            t->bold = !first->bold;
        } else if (action == INK_TEXT_ITALIC) {
            t->italic = !first->italic;
        } else if (action == INK_TEXT_UNDERLINE) {
            t->underline = !first->underline;
        } else if (action == INK_TEXT_ALIGN) {
            t->align = (first->align + 1) % 3;
        } else if (action == INK_TEXT_FONT) {
            size_t idx = 0;
            for (size_t i = 0; i < fonts.size(); i++) {
                if (_wcsicmp(fonts[i].c_str(), first->font.c_str()) == 0) { idx = i; break; }
            }
            t->font = fonts[(idx + 1) % fonts.size()];
        } else if (action == INK_TEXT_BG) {
            bool on = first->bgAlpha > 0.01f;
            t->bgAlpha = on ? 0.0f : 0.16f;
            t->border = !on;
        }
    }
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::InkCancelText() {
    if (!inkEdit_) return;
    InkCloseTextEditor();
    InvalidateAll();
}

void DocView::InkCloseTextEditor() {
    if (inkEdit_) {
        DestroyWindow(inkEdit_);
        inkEdit_ = nullptr;
    }
    if (inkEditFont_) {
        DeleteObject(inkEditFont_);
        inkEditFont_ = nullptr;
    }
    inkEditIndex_ = -1;
    inkEditPage_ = -1;
    if (hwnd_ && GetFocus() != hwnd_) SetFocus(hwnd_);
}

void DocView::SetInkMode(bool on) {
    if (on && !CanAnnotate()) return;
    if (on) {
        ReadSelClear();
        if (commentEdit_) InkCommitComment();
    }
    if (inkMode_ == on) return;
    if (!on) {
        if (inkEdit_) InkCommitText();
        if (inkDrawing_ || inkFreehandActive_ || inkErasing_ || inkShapeDrawing_ ||
            textHighlighting_) InkEnd();
        inkDragMode_ = 0;
        inkLassoing_ = false;
        inkLasso_.clear();
        pageHighlighting_ = false;
        inkSelection_.clear();
        if (GetCapture() == hwnd_) ReleaseCapture();
    }
    inkMode_ = on;
    if (on) {
        inkActivePage_ = paged_ ? CurrentPageIndex() : -1;
        inkSelectionPage_ = -1;
    }
    inkMoreOpen_ = false;
    inkMorePanel_ = DRect{};
    inkSelectionBarRect_ = DRect{};
    inkHover_ = 0;
    ClearHoverAnim();
    copyHover_.active = false;
    ClearCopyFeedback();
    SetCursor(LoadCursorW(nullptr, on ? IDC_CROSS : IDC_ARROW));
    if (events_.statusChanged) events_.statusChanged();
    InvalidateAll();
}

void DocView::UndoInk() {
    if (!inkMode_) return;
    InkUndo();
}

void DocView::RedoInk() {
    if (!inkMode_) return;
    InkRedo();
}



void DocView::OpenCommentForSelection() {
    for (auto& ref : inkSelection_) {
        if (ref.kind != 3 && ref.kind != 4) continue;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (!HighlightBoundsScreen(ref.kind, ref.index, x0, y0, x1, y1)) continue;
        InkOpenComment(ref.kind, ref.index, x1, y0);
        return;
    }
}

void DocView::InkOpenComment(int kind, int id, float sx, float sy) {
    if (!CanAnnotate()) return;
    if (inkEdit_) InkCommitText();
    if (commentEdit_) InkCommitComment();
    std::wstring note, quote;
    float x0 = sx, y0 = sy, x1 = sx, y1 = sy;
    if (kind == 3) {
        TextHighlight* h = FindTextHighlight(id);
        if (!h) return;
        note = h->note;
        quote = h->quote;
    } else if (kind == 4) {
        PageHighlight* h = FindPageHighlight(id);
        if (!h) return;
        note = h->note;
        quote = h->quote;
    } else {
        return;
    }
    HighlightBoundsScreen(kind, id, x0, y0, x1, y1);
    UINT dpi = GetDpiForWindow(hwnd_);
    if (!dpi) dpi = 96;
    float sc = dpi / 96.0f;
    float viewW = ViewWidthDip();
    float viewH = ViewHeightDip();
    float wDip = 300.0f, hDip = 124.0f;
    float pxDip = x1 + 8.0f;
    if (pxDip + wDip > viewW - 8.0f) pxDip = std::max(8.0f, x0 - wDip - 8.0f);
    float pyDip = std::clamp(y0 - 6.0f, 8.0f, std::max(8.0f, viewH - hDip - 8.0f));
    int px = (int)std::lround(pxDip * sc), py = (int)std::lround(pyDip * sc);
    int w = (int)std::lround(wDip * sc), h = (int)std::lround(hDip * sc);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    commentEdit_ = CreateWindowExW(exStyle, L"EDIT", note.c_str(),
                                   WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL |
                                   ES_WANTRETURN | WS_VSCROLL | WS_BORDER,
                                   px, py, w, h, hwnd_, (HMENU)9002, inst, nullptr);
    if (!commentEdit_) return;
    commentKind_ = kind;
    commentId_ = id;
    commentTemplate_ = note;
    commentEditFont_ = CreateFontW(-MulDiv(13, (int)dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (commentEditFont_) SendMessageW(commentEdit_, WM_SETFONT, (WPARAM)commentEditFont_, TRUE);
    SendMessageW(commentEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(8, 8));
    SendMessageW(commentEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"写下评论，Ctrl+Enter 保存，Esc 取消");
    if (!note.empty()) SendMessageW(commentEdit_, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SetWindowSubclass(commentEdit_, CommentEditSubclassProc, 2, 0);
    SetFocus(commentEdit_);
    InvalidateAll();
}

void DocView::InkCommitComment() {
    if (!commentEdit_) return;
    int len = GetWindowTextLengthW(commentEdit_);
    std::wstring text;
    if (len > 0) {
        std::wstring buffer((size_t)len + 1, L'\0');
        int got = (int)SendMessageW(commentEdit_, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM)buffer.data());
        text.assign(buffer.data(), got > 0 ? (size_t)got : 0);
    }
    std::wstring normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') continue;
            normalized.push_back(L'\n');
        } else {
            normalized.push_back(text[i]);
        }
    }
    text = std::move(normalized);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r'))
        text.pop_back();
    int kind = commentKind_, id = commentId_;
    InkCloseCommentEditor();
    if (text == commentTemplate_) return;
    if (kind == 3) {
        TextHighlight* h = FindTextHighlight(id);
        if (!h) return;
        InkPushUndo();
        h->note = text;
    } else if (kind == 4) {
        PageHighlight* h = FindPageHighlight(id);
        if (!h) return;
        InkPushUndo();
        h->note = text;
    } else {
        return;
    }
    MarkNotesDirty();
    InvalidateAll();
}

void DocView::InkCancelComment() {
    if (!commentEdit_) return;
    InkCloseCommentEditor();
    InvalidateAll();
}

void DocView::InkCloseCommentEditor() {
    if (commentEdit_) {
        HWND w = commentEdit_;
        commentEdit_ = nullptr;
        DestroyWindow(w);
    }
    if (commentEditFont_) {
        DeleteObject(commentEditFont_);
        commentEditFont_ = nullptr;
    }
    commentKind_ = 0;
    commentId_ = 0;
    if (hwnd_ && GetFocus() != hwnd_) SetFocus(hwnd_);
}

void DocView::PaintComments(Canvas& c) {
    commentIcons_.clear();
    if (!doc_ || exporting_ || !AnnotationsVisible()) return;
    auto& p = c.palette();
    struct Item {
        int kind = 0, id = 0;
        std::wstring note, quote;
    };
    std::vector<Item> items;
    for (auto& h : textHighlights_)
        if (!h.note.empty()) items.push_back({ 3, h.id, h.note, h.quote });
    for (auto& entry : pageHighlights_)
        for (auto& h : entry.second)
            if (!h.note.empty()) items.push_back({ 4, h.id, h.note, h.quote });
    const float viewW = c.widthDip(), viewH = c.heightDip();
    const float iconSize = 22.0f;
    for (auto& item : items) {
        float x0, y0, x1, y1;
        if (!HighlightBoundsScreen(item.kind, item.id, x0, y0, x1, y1)) continue;
        if (y1 < -iconSize || y0 > viewH + iconSize) continue;
        float ix = std::clamp(x1 + 4.0f, 4.0f, std::max(4.0f, viewW - iconSize - 4.0f));
        float iy = std::clamp(y0 - 4.0f, 4.0f, std::max(4.0f, viewH - iconSize - 4.0f));
        DRect r{ ix - 2.0f, iy - 2.0f, iconSize + 4.0f, iconSize + 4.0f };
        bool hover = commentKind_ == item.kind && commentId_ == item.id && commentEdit_ != nullptr;
        bool active = hoverCommentKind_ == item.kind && hoverCommentId_ == item.id;
        if (active && !hover) hover = true;
        Color fill = hover ? p.accent : p.surface;
        Color border = hover ? p.accent : p.paperBorder;
        Color ink = hover ? Color(1, 1, 1, 1) : p.accent;
        float cx = ix + iconSize * 0.5f, cy = iy + iconSize * 0.5f;
        c.FillCircle(cx + 0.5f, cy + 1.0f, iconSize * 0.5f, HexColor(L"#000000", 0.12f));
        c.FillCircle(cx, cy, iconSize * 0.5f, fill);
        c.DrawEllipse(cx, cy, iconSize * 0.5f, iconSize * 0.5f, border, 1.0f);
        c.DrawLine(cx - 5.0f, cy - 3.0f, cx + 5.0f, cy - 3.0f, ink, 1.5f);
        c.DrawLine(cx - 5.0f, cy + 0.5f, cx + 5.0f, cy + 0.5f, ink, 1.5f);
        c.DrawLine(cx - 5.0f, cy + 4.0f, cx + 2.0f, cy + 4.0f, ink, 1.5f);
        commentIcons_.push_back({ r, item.kind, item.id });
    }
    // Hover preview card
    const Item* hov = nullptr;
    for (auto& item : items)
        if (item.kind == hoverCommentKind_ && item.id == hoverCommentId_) { hov = &item; break; }
    if (!hov || !hoverCommentKind_) return;
    float x0, y0, x1, y1;
    if (!HighlightBoundsScreen(hov->kind, hov->id, x0, y0, x1, y1)) return;
    const float cardW = std::min(300.0f, viewW - 16.0f);
    const float pad = 10.0f, fontSize = 12.5f, lineH = 18.0f;
    auto wrap = [&](const std::wstring& text, float maxW, int maxLines) {
        std::vector<std::wstring> lines;
        std::wstring cur;
        for (size_t i = 0; i < text.size(); i++) {
            wchar_t ch = text[i];
            if (ch == L'\r') continue;
            if (ch == L'\n') {
                lines.push_back(cur);
                cur.clear();
                continue;
            }
            std::wstring trial = cur;
            trial.push_back(ch);
            if (!cur.empty() && c.MeasureText(trial, fontSize, false, false, 1000.0f, false) > maxW) {
                lines.push_back(cur);
                cur.clear();
                if (ch != L' ') cur.push_back(ch);
            } else {
                cur = std::move(trial);
            }
        }
        if (!cur.empty()) lines.push_back(cur);
        if (lines.empty()) lines.push_back(L"");
        if ((int)lines.size() > maxLines) {
            lines.resize((size_t)maxLines);
            lines.back() += L"…";
        }
        return lines;
    };
    auto quoteLines = hov->quote.empty() ? std::vector<std::wstring>{}
                                         : wrap(hov->quote, cardW - pad * 2.0f, 2);
    auto noteLines = wrap(hov->note, cardW - pad * 2.0f, 9);
    float cardH = pad * 2.0f + (quoteLines.empty() ? 0.0f : (float)quoteLines.size() * lineH + 6.0f) +
                  (float)noteLines.size() * lineH;
    float cardX = x1 + 30.0f;
    if (cardX + cardW > viewW - 8.0f) cardX = std::max(8.0f, x0 - cardW - 12.0f);
    float cardY = std::clamp(y0 - 6.0f, 8.0f, std::max(8.0f, viewH - cardH - 8.0f));
    DRect card{ cardX, cardY, cardW, cardH };
    c.FillRect(card.x + 1.0f, card.y + 3.0f, card.w, card.h, HexColor(L"#000000", 0.16f));
    c.FillRect(card.x, card.y, card.w, card.h, p.surface);
    c.FillRect(card.x, card.y, card.w, 1.0f, p.border);
    c.FillRect(card.x, card.y + card.h - 1.0f, card.w, 1.0f, p.border);
    c.FillRect(card.x, card.y, 3.0f, card.h, p.accent);
    float ty = cardY + pad;
    for (auto& line : quoteLines) {
        c.DrawText(line, cardX + pad, ty, cardW - pad * 2.0f, lineH, fontSize, p.muted, false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        ty += lineH;
    }
    if (!quoteLines.empty()) ty += 6.0f;
    for (auto& line : noteLines) {
        c.DrawText(line, cardX + pad, ty, cardW - pad * 2.0f, lineH, fontSize, p.fg, false, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        ty += lineH;
    }
}
