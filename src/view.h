#pragma once
#include "common.h"
#include "document.h"
#include "pdf.h"
#include "core/text_search.h"
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <set>

class Canvas;
class PdfDocument;
struct JsonRow;

namespace lithemd::ui { class EditorPane; }

struct DRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool Contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct JsonRow {
    const JNode* node = nullptr;
    std::wstring key;
    std::wstring value;
    int depth = 0;
    int valueType = 0;       // 0 null, 1 bool, 2 number, 3 string, 4 object, 5 array
    bool container = false;
    bool expanded = false;
    bool closing = false;
    bool hasComma = false;
};

struct DocViewEvents {
    std::function<void()> openFile;
    std::function<void()> openMenu;
    std::function<void()> openFolder;
    std::function<void(const std::wstring&)> openPath;
    std::function<void(const std::wstring&)> openWorkspace;
    std::function<void()> clearWorkspaces;
    std::function<void(const std::wstring&)> removeRecent;
    std::function<void()> clearRecent;
    std::function<void()> reload;
    std::function<void()> statusChanged;
    std::function<void()> outlineChanged;
    std::function<void()> sourceModeChanged;
    std::function<void(int)> requestZoom;   // +1 / -1 steps, 0 reset
    std::function<void(int)> openColorPicker; // -1 current color, otherwise preset index
    std::function<void()> requestFullscreenInk;
    std::function<void()> editToggleRequested;
    std::function<void()> editSaveRequested;
    std::function<void(uint64_t)> documentSaved;
    std::function<void()> editStateChanged;
    std::function<void(int, int)> editCaretChanged;
    std::function<void()> focused;
    std::function<void()> activated;
};

struct InkPoint {
    float x = 0, y = 0;
};

// Shared ink model. The document view stores these in document coordinates;
// the desktop overlay uses the same types with screen coordinates.
struct InkStroke {
    std::vector<InkPoint> points;
    Color color;
    float width = 3.0f;
    int group = 0;
    bool highlighter = false;
    // Lazy Windows Ink Bezier fit (3*N+1 control points in content space).
    // Kept out of serialization; rebuilt when the source point count changes.
    std::vector<InkPoint> inkFitPoints;
    size_t inkFitSourceCount = 0;
    bool inkFitReady = false;
    void ResetInkFit() {
        inkFitPoints.clear();
        inkFitSourceCount = 0;
        inkFitReady = false;
    }
};

struct InkShape {
    int kind = 0; // 0 line, 1 arrow, 2 rectangle, 3 ellipse
    InkPoint a;
    InkPoint b;
    Color color;
    float width = 3.0f;
    float rotation = 0.0f;
    int group = 0;
};

struct InkText {
    InkPoint at;
    std::wstring text;
    Color color;
    float size = 20.0f;
    float rotation = 0.0f;
    int group = 0;
    float width = 0.0f; // wrap width in content DIP; 0 = auto
    std::wstring font;  // empty = built-in body font
    bool bold = false;
    bool italic = false;
    bool underline = false;
    int align = 0;      // 0 leading, 1 center, 2 trailing
    float bgAlpha = 0.0f;
    bool border = false;
};

class DocView {
public:
    ~DocView();
    static void Register(HINSTANCE inst);
    bool Create(HWND parent, int id);
    HWND hwnd() const { return hwnd_; }

    void SetEvents(DocViewEvents events) { events_ = std::move(events); }
    void SetSettings(Settings* settings);
    void ApplyTheme(const std::wstring& theme);
    void SetZoom(double zoom);
    void SetZoomAt(double zoom, float sx, float sy);
    void SetFontScale(double scale);
    void SetContentWidth(int width);
    void SetWheelStep(int step);
    void SetRecent(const std::vector<std::wstring>& recent);
    void SetWorkspaceHistory(const std::vector<std::wstring>& history);
    void SetBackground(const std::wstring& path, int opacity, int fit, int anchor);
    // Embedded preview panes already sit inside a padded canvas card; skip
    // the outer page gutter so the paper aligns with the sibling editor card.
    void SetEmbedded(bool embedded);

    void SetDocument(std::unique_ptr<Document> doc, bool preserveScroll = false,
                     bool preserveInk = false);
    void SetError(const std::wstring& message, const std::wstring& path, const std::wstring& sourceText);
    void ClearDocument();
    void ClearAnnotations();
    void SetSource(bool source);
    bool IsSource() const { return sourceMode_; }
    bool CanSource() const;
    bool CanOutline() const;
    void SetPreviewMode(bool on);
    bool PreviewMode() const { return previewMode_; }
    bool CanEdit() const;
    bool BeginEdit(std::wstring* error = nullptr);
    bool SaveEdit(std::wstring* error = nullptr);
    void CancelEdit();
    bool IsEditing() const { return editor_ != nullptr; }
    bool EditDirty() const;
    bool EditPreviewVisible() const;
    void FocusEdit();
    void SetEditPreviewVisible(bool visible);
    void ToggleEditPreview();
    void SetEditSplitRatio(float ratio);
    Document* Doc() const { return doc_.get(); }
    bool HasDocument() const { return doc_ != nullptr; }
    bool CanAnnotate() const;
    bool AnnotationsVisible() const;
    bool InkMode() const { return inkMode_; }
    void SetInkMode(bool on);
    void UndoInk();

    void ScrollToBlock(int index);
    void ScrollToTop();
    int VisibleHeadingBlock() const;
    double ScrollFraction() const;
    void RestoreScrollFraction(double fraction);
    void CopySelection();
    bool HasTextSelection() const;
    std::wstring SelectedText() const;
    void SelectAllText();
    bool CanReadText() const;
    std::wstring SpeechText();
    void ScrollBy(float dx, float dy);
    void ScrollPage(int dir);
    void ScrollHome();
    void ScrollEnd();
    void RedoInk();
    bool HasUnsavedNotes() const { return notesDirty_; }
    bool NotesDraftRestored() const { return notesDraftRestored_; }
    void DiscardNotesDraft();
    Color CurrentInkColor() const;
    int CurrentInkColorIndex() const { return inkColor_; }
    void SelectInkColor(int index);
    float ViewWidthDip() const { return PageWidth(); }
    float ViewHeightDip() const { return heightDip(); }
    bool ExportPng(float scale, std::vector<uint8_t>& png, std::wstring* error,
                   int* outW = nullptr, int* outH = nullptr);
    bool ExportPngPage(float scale, float offsetY, float pageHeight,
                       std::vector<uint8_t>& png, std::wstring* error,
                       int* outW = nullptr, int* outH = nullptr);
    float ContentHeightDip();
    const std::wstring& NotesError() const { return notesError_; }
    bool CanSaveNotes() const { return doc_ && !previewMode_ && !doc_->path.empty(); }
    bool SaveNotes(std::wstring* error = nullptr);
    bool LoadNotes(std::wstring* error = nullptr);
    void CopyInkSelection();
    void PasteInkSelection();
    void DeleteInkSelection();
    void GroupInkSelection(bool group);
    void SetPageHighlighter();
    bool CanHighlightPage() const { return paged_ && doc_ && !sourceMode_; }
    void ExpandJson(bool expand);
    void FocusView();
    void RefreshLayout();

    // Generic paged-reading capabilities. Every paged format enters through
    // PagedDocument, so non-paged formats such as Markdown simply report false.
    bool SupportsPagedReading() const;
    bool CanSearchText() const;
    int PageCount() const { return paged_ ? paged_->PageCount() : 0; }
    int CurrentPageNumber() const;
    bool ScrollToPage(int index);
    enum class PageFitMode { Free, Width, Height, Page };
    PageFitMode PageFit() const { return pageFitMode_; }
    bool PageFitWidth() const { return pageFitMode_ == PageFitMode::Width; }
    bool PageFitHeight() const { return pageFitMode_ == PageFitMode::Height; }
    bool PageFitWholePage() const { return pageFitMode_ == PageFitMode::Page; }
    bool TwoPage() const { return twoPage_; }
    void SetPageFit(PageFitMode mode);
    void SetPageFitWidth(bool on);
    void SetTwoPage(bool on);
    void OpenFindBar();
    void CloseFindBar();
    bool FindVisible() const { return findVisible_; }
    void FindNext(int dir);
    void FindQueryChanged();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);

    HWND hwnd_ = nullptr;
    HWND parent_ = nullptr;
    std::unique_ptr<Canvas> canvas_;
    Settings* settings_ = nullptr;
    DocViewEvents events_;
    std::unique_ptr<Document> doc_;
    std::shared_ptr<PdfDocument> paged_;
    std::wstring errorMessage_;
    std::wstring errorPath_;
    std::wstring errorSource_;

    bool dark_ = false;
    std::wstring theme_ = L"blue";
    std::wstring backgroundPath_;
    float backgroundOpacity_ = 0.15f;
    int backgroundFit_ = 0;
    int backgroundAnchor_ = 4;
    bool sourceMode_ = false;
    bool previewMode_ = false;
    bool editSourceBefore_ = false;
    std::unique_ptr<lithemd::ui::EditorPane> editor_;
    float editScrollFraction_ = 0;
    double zoom_ = 1.0;
    double fontScale_ = 1.0;
    int contentWidth_ = 1040;
    int wheelStep_ = 3;
    float scrollX_ = 0;
    float scrollY_ = 0;
    std::vector<std::wstring> recent_;
    bool middlePan_ = false;
    bool panTimerResolution_ = false;
    POINT panAnchor_{};
    POINT panCurrent_{};
    float panVelocityX_ = 0;
    float panVelocityY_ = 0;
    ULONGLONG panLastTick_ = 0;
    UINT_PTR panTimer_ = 0;
    float scrollMaxX_ = 0;
    float scrollMaxY_ = 0;
    bool scrollMetricsValid_ = false;
    ULONGLONG lastScrollStatusTick_ = 0;

    struct Layout;
    std::shared_ptr<Layout> layout_;
    bool layoutDirty_ = true;
    bool rebuilding_ = false;
    bool updatingScrollbars_ = false;
    bool vertScrollShown_ = true;
    bool horzScrollShown_ = true;
    float lastWidth_ = 0;
    float lastContentHeight_ = 0;
    float pendingScrollFrac_ = -1;
    // Edge-style reading paper card (Markdown/Text document mode).
    bool embedded_ = false;
    bool paperVisible_ = false;
    float paperX_ = 0;
    float paperW_ = 0;
    float paperH_ = 0;
    // Touch / precision touchpad gesture state (WM_GESTURE).
    bool gesturePanning_ = false;
    POINT gestureLast_{};
    ULONGLONG gestureZoomStart_ = 0;
    double gestureZoomBase_ = 1.0;
    bool gestureInertia_ = false;
    float gestureVelX_ = 0;
    float gestureVelY_ = 0;
    ULONGLONG gestureLastTick_ = 0;
    UINT_PTR gestureTimer_ = 0;
    void AdvanceGestureInertia();
    void StopGestureInertia();
    float heightDip() const;

    int hoverCellRow_ = -1;
    int hoverCellCol_ = -1;
    int hoverGridColSep_ = -1;
    int hoverGridRowSep_ = -1;
    int hoverJsonRow_ = -1;
    int hoverWelcome_ = -1;
    int hoverWorkspace_ = -1;
    int hoverLinkBlock_ = -1;
    std::wstring hoverLink_;
    struct WelcomeMetrics {
        float contentW = 0, viewX = 0;
        float heroTop = 0, heroBottom = 0, cardsTop = 0;
        bool twoCol = false;
        bool compactHero = false;
        float recentX = 0, recentW = 0, workspaceX = 0, workspaceW = 0;
        float recentH = 0, workspaceH = 0, contentH = 0;
    };
    WelcomeMetrics ComputeWelcomeMetrics(float viewW, float viewH) const;
    DRect welcomeOpenRect_;
    DRect welcomeFolderRect_;
    DRect welcomeClearRect_;
    DRect welcomeMoreRect_;
    std::vector<DRect> welcomeRecentRects_;
    std::vector<DRect> welcomeRecentDeleteRects_;
    std::vector<std::wstring> welcomeRecentPaths_;
    std::vector<int> welcomeRecentRowIndices_;
    std::vector<std::wstring> workspaces_;
    std::vector<DRect> welcomeWorkspaceRects_;
    std::vector<std::wstring> welcomeWorkspacePaths_;
    DRect welcomeWorkspaceClearRect_;
    DRect welcomeRecentView_;
    DRect welcomeWorkspaceView_;
    DRect welcomeRecentCard_;
    DRect welcomeWorkspaceCard_;
    float welcomeRecentScroll_ = 0;
    float welcomeWorkspaceScroll_ = 0;
    float welcomeRecentContentH_ = 0;
    float welcomeWorkspaceContentH_ = 0;
    int welcomeRecentShown_ = 0;
    DRect errorOpenRect_, errorSourceRect_, errorExternalRect_;
    struct CopyTarget {
        bool active = false;
        DRect rect;
        int kind = 0; // 1 code block, 2 table cell, 3 grid cell
        const Block* block = nullptr;
        int cellIndex = -1;
        int row = -1;
        int col = -1;
    } copyHover_;
    bool copyPressed_ = false;
    bool copyDone_ = false;
    UINT_PTR copyTimer_ = 0;

    struct TextHighlight {
        int block = 0;
        int start = 0;
        int length = 0;
        Color color = Color(1.0f, 0.82f, 0.18f, 0.34f);
        int id = 0;
        std::wstring quote;
        std::wstring note;
    };
    struct PageHighlight {
        std::vector<DRect> rects; // normalized page coordinates, y down
        Color color = Color(1.0f, 0.82f, 0.18f, 0.34f);
        int id = 0;
        std::wstring quote;
        std::wstring note;
    };
    struct InkSnapshot {
        std::vector<InkStroke> strokes;
        std::vector<InkShape> shapes;
        std::vector<InkText> texts;
        std::vector<TextHighlight> textHighlights;
        std::map<int, std::vector<PageHighlight>> pdfHighlights;
    };
    struct InkLayer {
        std::vector<InkStroke> strokes;
        std::vector<InkShape> shapes;
        std::vector<InkText> texts;
        std::vector<InkSnapshot> undo;
        std::vector<InkSnapshot> redo;
        int groupSeq = 1;
    };
    struct InkItemRef {
        int kind = 0; // 0 stroke, 1 shape, 2 text, 3 text highlight id, 4 pdf highlight id
        int index = -1;
    };
    struct InkButton {
        DRect rect;
        int action = 0;
    };
    bool inkMode_ = false;
    bool annotationsVisible_ = true;
    int inkTool_ = 0; // 0 pen, 1 eraser, 2 line, 3 arrow, 4 rectangle, 5 ellipse, 6 text, 7 select, 8 PDF highlighter
    bool inkDrawing_ = false;
    bool inkFreehandActive_ = false;
    bool inkErasing_ = false;
    bool inkCurveFitted_ = false;
    UINT_PTR inkAutoShapeTimer_ = 0;
    bool inkErasePushed_ = false;
    bool inkShapeDrawing_ = false;
    int inkColor_ = 0;
    float inkWidth_ = 3.0f;
    InkStroke inkCurrent_;
    InkShape inkCurrentShape_;
    std::map<int, InkLayer> inkLayers_;
    bool hasPendingLegacyPagedInk_ = false;
    InkLayer pendingLegacyPagedInk_;
    std::vector<InkButton> inkButtons_;
    std::vector<Color> inkColors_;
    DRect inkBarRect_;
    DRect inkMorePanel_;
    bool inkMoreOpen_ = false;
    int inkHover_ = 0;
    std::map<int, float> hoverFades_;
    UINT_PTR hoverTimer_ = 0;
    ULONGLONG hoverLast_ = 0;
    HWND inkEdit_ = nullptr;
    HFONT inkEditFont_ = nullptr;
    HBRUSH inkEditBrush_ = nullptr;
    InkPoint inkTextAnchor_;
    float inkTextSize_ = 20.0f;
    InkText inkEditTemplate_;
    int inkEditIndex_ = -1;
    ULONGLONG inkLastClickTick_ = 0;
    InkPoint inkLastClickPos_;
    int inkLastClickKind_ = -1;
    int inkLastClickIndex_ = -1;
    int nextHighlightId_ = 1;
    std::vector<InkItemRef> inkSelection_;
    int inkActivePage_ = -1;
    int inkSelectionPage_ = -1;
    int inkEditPage_ = -1;
    bool inkLassoing_ = false;
    bool inkLassoMoved_ = false;
    bool inkLassoAdd_ = false;
    InkPoint inkLassoStart_;
    std::vector<InkPoint> inkLasso_;
    InkSnapshot inkClipboard_;
    bool inkClipboardValid_ = false;
    int inkPasteSerial_ = 0;
    int inkDragMode_ = 0; // 1 move, 2 scale, 3 rotate
    bool inkDragMoved_ = false;
    InkPoint inkDragStart_;
    InkPoint inkDragPivot_;
    float inkDragStartDist_ = 1.0f;
    float inkDragStartAngle_ = 0.0f;
    InkSnapshot inkDragBase_;
    DRect inkSelectionBarRect_;
    std::map<int, std::vector<PageHighlight>> pageHighlights_;
    std::vector<TextHighlight> textHighlights_;
    struct CommentIcon {
        DRect rect;
        int kind = 0;
        int id = 0;
    };
    struct ReadSelState {
        bool active = false;
        bool dragging = false;
        bool moved = false;
        bool paged = false;
        int linear = 0; // 0 rich/paged, 1 source, 2 json tree, 3 grid
        int ab = 0, ap = 0, fb = 0, fp = 0;
        int apage = -1, achar = 0, fpage = -1, fchar = 0;
        float downX = 0, downY = 0;
    };
    struct ReadBarButton {
        DRect rect;
        int action = 0;
    };
    ReadSelState readSel_;
    DRect readBarRect_;
    std::vector<ReadBarButton> readBarButtons_;
    std::vector<CommentIcon> commentIcons_;
    int hoverCommentKind_ = 0;
    int hoverCommentId_ = 0;
    HWND commentEdit_ = nullptr;
    HFONT commentEditFont_ = nullptr;
    HBRUSH commentEditBrush_ = nullptr;
    int commentKind_ = 0;
    int commentId_ = 0;
    std::wstring commentTemplate_;
    std::vector<TextHighlight> textHighlightPending_;
    bool textHighlighting_ = false;
    int textHighlightStartBlock_ = 0;
    int textHighlightStartPos_ = 0;
    int textHighlightEndBlock_ = 0;
    int textHighlightEndPos_ = 0;
    std::map<int, std::vector<PagedChar>> pageTextCache_;
    bool pageHighlighting_ = false;
    int pageHighlightPage_ = -1;
    DRect pageHighlightPageRect_;
    DRect pageHighlightDragRect_;
    std::vector<InkPoint> pageHighlightPath_;
    bool notesDirty_ = false;
    bool notesDraftRestored_ = false;
    std::wstring notesError_;
    int dragging_ = 0;        // 1 column, 2 row
    int dragIndex_ = -1;
    float dragStart_ = 0;
    float dragValue_ = 0;
    bool mouseDown_ = false;
    bool pdfRendering_ = false;
    bool exporting_ = false;
    int selectedRow_ = -1;
    int selectedCol_ = -1;

    struct GridState {
        int sheet = 0;
        std::vector<std::vector<float>> colWidths;
        std::vector<std::vector<float>> rowHeights;
        float scrollY = 0;
        float scrollX = 0;
    } grid_;

    struct JsonState {
        std::vector<JsonRow> rows;
        std::set<const JNode*> collapsed;
        float scrollX = 0;
        float scrollY = 0;
        float contentWidth = 0;
        bool built = false;
    } json_;

    struct SourceState {
        std::vector<std::wstring> lines;
        std::vector<std::wstring> rows;   // wrapped display rows
        std::vector<int> rowLines;        // logical line for each display row
        float scrollX = 0;
        float scrollY = 0;
        float contentWidth = 0;
        float wrapWidth = -1.0f;
        float wrapZoom = -1.0f;
        bool built = false;
    } source_;

    struct PagedGeometry {
        struct Entry {
            DRect rect;
            float pageW = 0;
            float pageH = 0;
        };
        std::vector<Entry> pages;
        float contentW = 0;
        float contentH = 0;
        bool valid = false;
    };
    PagedGeometry ComputePagedGeometry(float viewW) const;
    int CurrentPageIndex() const;
    void ScrollToFindMatch(const lithemd::core::TextSearchMatch& match);
    void ResetFindState();
    void EnsureFindIndex();
    void RunFindSearch(bool scrollToFirst);
    void PaintFindBar(class Canvas& c);
    void PaintPageSearchHighlights(class Canvas& c, int page, float x, float y, float w, float h);
    void UpdateFindRects(float viewW);
    bool HandleFindClick(float x, float y);
    void CreateFindEdit();
    HWND findEdit_ = nullptr;
    HFONT findEditFont_ = nullptr;
    HBRUSH findEditBrush_ = nullptr;
    bool findVisible_ = false;
    std::wstring findQuery_;
    std::vector<lithemd::core::TextSearchMatch> findMatches_;
    int findCurrent_ = -1;
    std::unique_ptr<lithemd::core::TextSearchIndex> findIndex_;
    bool findIndexReady_ = false;
    DRect findBarRect_{};
    DRect findEditRect_{};
    DRect findPrevRect_{};
    DRect findNextRect_{};
    DRect findCloseRect_{};
    PageFitMode pageFitMode_ = PageFitMode::Free;
    bool twoPage_ = false;
    bool twoPageAutoFit_ = false;

    struct PagedState {
        std::vector<std::shared_ptr<ImageRef>> pages;
        std::vector<int> renderedWidth;
        std::vector<std::pair<float, float>> pageSizes;
        float scrollY = 0;
        float scrollX = 0;
        float contentWidth = 0;
        bool loaded = false;
        std::wstring error;
    } pagedState_;

    std::wstring BuildNotesJson();
    std::wstring NotesDraftPath() const;
    bool SaveNotesDraft();
    void ScheduleNotesDraft();
    void CancelNotesDraft();
    void BuildSource();
    void BuildJson();
    void RelayoutIfNeeded();
    void UpdateScrollBars();
    void UpdateScrollPosition();
    void Paint();
    void PaintWelcome(class Canvas& c);
    void PaintError(class Canvas& c);
    void PaintDocument(class Canvas& c);
    void PaintSource(class Canvas& c);
    void PaintJson(class Canvas& c);
    void PaintGrid(class Canvas& c);
    void PaintPaged(class Canvas& c);
    void PaintImage(class Canvas& c);
    void RebuildGridWidths();
    void ImageDisplaySize(float viewW, float viewH, float& outW, float& outH) const;
    void BeginMiddlePan(int px, int py);
    void UpdateMiddlePan(int px, int py);
    void AdvanceMiddlePan();
    void EndMiddlePan();
    void UpdateCopyHover(float x, float y);
    void DrawCopyButton(class Canvas& c);
    void ClearCopyFeedback();
    void WelcomeScrollRecent(int delta);
    void WelcomeScrollWorkspace(int delta);
    void WelcomeResetRecentPaging();
    DRect CopyHitRect() const {
        if (!copyHover_.active) return {};
        const float pad = 4.0f;
        return { copyHover_.rect.x - pad, copyHover_.rect.y - pad,
                 copyHover_.rect.w + pad * 2, copyHover_.rect.h + pad * 2 };
    }

    bool ImageDisplayRect(float& x, float& y, float& w, float& h) const;
    int InkKey() const;
    int ActiveInkPage() const;
    int PageAtScreen(float sx, float sy) const;
    int PagedInkKey(int page) const;
    float PageInkRefHeight(int page) const;
    float PageInkScale(int page) const;
    bool PagedInkToScreen(int page, float cx, float cy, float& sx, float& sy) const;
    bool PagedInkFromScreen(int page, float sx, float sy, float& cx, float& cy, bool requireInside) const;
    InkLayer& Ink();
    InkLayer& InkForPage(int page);
    bool InkImageSpace() const;
    bool InkScreenToContent(float sx, float sy, float& cx, float& cy) const;
    void InkContentToScreen(float cx, float cy, float& sx, float& sy) const;
    void InkPushUndo();
    void InkUndo();
    void InkRedo();
    void MarkNotesDirty();
    std::wstring NotesPath() const;
    void InkSelectionBounds(float& x0, float& y0, float& x1, float& y1) const;
    int InkGroupOf(const InkItemRef& ref) const;
    std::vector<InkItemRef> InkGroupMembers(int group) const;
    void InkNormalizeSelection();
    bool InkHitItem(float sx, float sy, InkItemRef& ref) const;
    bool InkSelectAt(float sx, float sy, bool add);
    void InkSelectLasso(bool add);
    void InkPaintLasso(class Canvas& c);
    void InkSelectBeginDrag(float sx, float sy, int mode);
    void InkSelectMoveDrag(float sx, float sy);
    void InkSelectEndDrag();
    void InkApplySelectionTransform(int mode, float dx, float dy, float scale, float angle);
    void InkPaintSelection(class Canvas& c);
    bool PageRect(int index, float& x, float& y, float& w, float& h) const;
    void LoadPageText(int page);
    void FinishPageHighlight(float sx0, float sy0, float sx1, float sy1);
    bool BeginTextHighlight(float sx, float sy);
    void UpdateTextHighlight(float sx, float sy);
    void FinishTextHighlight();
    void PaintTextHighlights(class Canvas& c);
    void CollectTextHighlightHits(float sx, float sy, float radius, std::vector<int>& hits) const;
    void PaintPageHighlights(class Canvas& c, int page, float x, float y, float w, float h);
    void InkClear();
    void CancelInkAutoShape();
    void ScheduleInkAutoShape();
    void RecognizeInkShape();
    void FinalizeInkSegment();
    void InkScaleForZoom(float factor);
    void InkDrawStroke(class Canvas& c, InkStroke& stroke, int page = -1);
    void InkDrawShape(class Canvas& c, const InkShape& shape, int page = -1);
    void InkDrawTextItem(class Canvas& c, const InkText& text, int page = -1);
    float InkTextWidth(const std::wstring& text, float size) const;
    void InkTextBoxSize(const InkText& text, float& w, float& h, float scale = 1.0f) const;
    void InkApplyTextStyle(int action);
    TextHighlight* FindTextHighlight(int id, int* index = nullptr);
    PageHighlight* FindPageHighlight(int id, int* page = nullptr, int* index = nullptr);
    bool HighlightBoundsScreen(int kind, int id, float& x0, float& y0, float& x1, float& y1) const;
    bool SelectionHasVector() const;
    void ApplySelectedColor(const Color& color);
    void CopySelectedHighlightQuote();
    void PaintComments(class Canvas& c);
    void InkOpenComment(int kind, int id, float sx, float sy);
    void InkCommitComment();
    void InkCancelComment();
    void InkCloseCommentEditor();
    void OpenCommentForSelection();
    bool ReadSelDocHit(float sx, float sy, int& block, int& pos, float& cx, float& cy) const;
    bool ReadSelPageHit(float sx, float sy, int& page, int& ch, float& cx, float& cy);
    bool ReadSelLinearHit(float sx, float sy, int& row, int& col);
    bool ReadSelLinearRects(std::vector<DRect>& rects) const;
    std::wstring ReadSelLinearText() const;
    std::wstring JsonRowText(int row) const;
    void SelectAllRichText();
    bool ReadSelDocRects(std::vector<DRect>& rects) const;
    bool ReadSelPageRects(int page, std::vector<DRect>& rects);
    bool ReadSelBounds(DRect& bounds);
    std::wstring ReadSelText() const;
    void ReadSelClear();
    void ReadSelBegin(float sx, float sy);
    void ReadSelUpdate(float sx, float sy);
    void ReadSelFinish();
    void ReadSelAction(int action);
    void ReadSelApplyHighlight(bool comment);
    void PaintReadSelection(class Canvas& c);
    bool InkOpenTextEditorAt(int index, float sx = -1.0f, float sy = -1.0f);
    const std::vector<Color>& InkPalette() const { return inkColors_; }
    bool MigrateLegacyPagedInk();
    void PaintInk(class Canvas& c, bool exportOnly = false);
    void PaintContent(class Canvas& c, bool exportOnly = false);
    void PaintBackground(class Canvas& c);
    void PaintInkToolbar(class Canvas& c);
    bool InkHitButton(float x, float y, int& action) const;
    void InkAction(int action);
    void InkBegin(float x, float y);
    void InkMove(float x, float y);
    void InkEnd();
    void BuildSourceRows(float width);
    void InkEraseAt(float x, float y);
    void InkOpenTextEditor(float x, float y, int editIndex = -1);
    void InkCommitText();
    void InkCancelText();
    void InkCloseTextEditor();

    void OnMouseDown(int x, int y, bool ctrl);
    void OnMouseUp(int x, int y);
    void OnMouseMove(int x, int y);
    bool HoverIsOn(int key) const;
    float HoverLevel(int key) const;
    void SyncHoverAnim();
    void AdvanceHoverAnim();
    void ClearHoverAnim();
    void OnMouseWheel(int delta, bool ctrl, bool shift, float x, float y);
    void OnKeyDown(WPARAM key);
    void OnCopy();
    void OpenLink(const std::wstring& url);

    int HitBlock(float x, float y) const;
    void ToggleBlock(int index);
    float PageWidth() const;
    void InvalidateAll();
};

class OutlineView {
public:
    static void Register(HINSTANCE inst);
    bool Create(HWND parent, int id);
    HWND hwnd() const { return hwnd_; }
    void SetItems(const std::vector<Heading>& items);
    void SetActive(int block);
    void ApplyTheme(const std::wstring& theme);
    void SetCallback(std::function<void(int)> cb) { callback_ = std::move(cb); }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void Paint();
    void UpdateScroll();
    void EnsureRowVisible(int row);
    void ActivateRow(int row);
    HWND hwnd_ = nullptr;
    std::vector<Heading> items_;
    int active_ = -1;
    int hover_ = -1;
    int scroll_ = 0;
    bool focused_ = false;
    bool dark_ = false;
    std::wstring theme_ = L"blue";
    std::function<void(int)> callback_;
};
