#pragma once
#include "core/edit_session.h"

#include <functional>
#include <memory>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

class DocView;
struct Settings;

namespace lithemd::ui {

struct EditorPaneEvents {
    std::function<void()> textChanged;
    std::function<void()> dirtyChanged;
    std::function<void()> saveRequested;
    std::function<void()> exitRequested;
    std::function<void(int line, int column)> caretChanged;
};

class EditorPane {
public:
    EditorPane(Settings* settings, std::wstring path, std::wstring baseDir, bool markdown);
    ~EditorPane();

    static void Register(HINSTANCE inst);

    bool Create(HWND parent);
    void Destroy();

    HWND hwnd() const { return hwnd_; }
    HWND editHwnd() const { return edit_; }
    bool valid() const { return hwnd_ != nullptr; }

    void SetEvents(EditorPaneEvents events) { events_ = std::move(events); }

    void Start(core::EditSession session);
    void MarkSaved(uint64_t writeTime, uint64_t fileBytes);
    bool dirty() const { return session_.dirty(); }
    core::EditSession& session() { return session_; }
    const core::EditSession& session() const { return session_; }

    std::wstring Text() const;
    void SetBounds(int x, int y, int width, int height);
    void Layout();
    void FocusEditor();

    void ApplyTheme(const std::wstring& theme);
    void SetFontScale(double scale);
    void SetPreviewVisible(bool visible);
    bool PreviewVisible() const { return previewVisible_ && preview_ != nullptr; }
    void TogglePreview() { SetPreviewVisible(!PreviewVisible()); }
    void SetSplitRatio(float ratio);
    float SplitRatio() const { return splitRatio_; }
    void RefreshPreview();
    void InvalidatePreview();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK DividerProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);

    void CreateEdit();
    void CreatePreview();
    void CreateDivider();
    void RecreateFont();
    void UpdateEditTheme();
    void OnEditChanged();
    void NotifyCaret();
    void NotifyDirty();
    bool DividerHit(int x, int y) const;
    float Scale() const;
    COLORREF EditBackground() const;
    COLORREF EditForeground() const;

    Settings* settings_ = nullptr;
    std::wstring path_;
    std::wstring baseDir_;
    bool markdown_ = false;
    HWND hwnd_ = nullptr;
    HWND edit_ = nullptr;
    HWND divider_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    std::unique_ptr<DocView> preview_;
    core::EditSession session_;
    EditorPaneEvents events_;
    std::wstring theme_ = L"blue";
    double fontScale_ = 1.0;
    float splitRatio_ = 0.5f;
    bool previewVisible_ = false;
    bool suppressChange_ = false;
    bool draggingDivider_ = false;
    int dividerX_ = 0;
    int dividerW_ = 4;
    int dragLeft_ = 0;
    UINT_PTR previewTimer_ = 0;
    int lastLine_ = -1;
    int lastColumn_ = -1;
};

}  // namespace lithemd::ui
