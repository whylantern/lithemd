#pragma once
#include <windows.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include "common.h"
#include "view.h"

// Pen color window: an Edge-style preset swatch grid (ordered by color family)
// on the left, with custom HSV/RGB/hex editing and toolbar pinning on the right.
class ColorPickerWindow {
public:
    using ChangedFn = std::function<void()>;
    using AppliedFn = std::function<void(int)>;

    ColorPickerWindow(HWND owner, Settings* settings, int presetIndex, Color initial,
                      ChangedFn onChanged, AppliedFn onApplied = {});
    ~ColorPickerWindow();

    bool Create();
    HWND hwnd() const { return hwnd_; }

private:
    enum HoverButton {
        HoverNone = 0,
        HoverAdd,
        HoverReset,
        HoverDelete,
        HoverPin,
        HoverApply,
        HoverCancel
    };

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void Paint();
    void LayoutEdits();
    void SyncEdits();
    void SetChannel(int channel, int value);
    void ParseHexEdit();
    void SetFromHsv();
    void UpdateHsvFromRgb();
    void SelectPreset(int index);
    void NewPreset();
    void DeletePreset();
    void ResetPresets();
    void ReplacePreset(int index);
    void ToggleToolbarPreset(int index);
    void Apply();
    void Close();
    Color Current() const;
    bool ToolbarContains(int index) const;
    int ToolbarCount() const;
    bool CanAddPreset() const;
    static int ButtonKey(int button) { return 100 + button; }
    bool HoverIsOn(int key) const;
    float HoverLevel(int key) const;
    void SyncHoverAnim();
    void AdvanceHoverAnim();

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    Settings* settings_ = nullptr;
    int presetIndex_ = 0;
    int hue_ = 0;          // 0-359
    float sat_ = 1.0f;     // 0-1
    float val_ = 1.0f;     // 0-1
    int r_ = 0, g_ = 0, b_ = 0, a_ = 255;
    bool updating_ = false;
    int drag_ = -1;        // 0 saturation/value, 1 hue, 2 alpha
    ChangedFn onChanged_;
    AppliedFn onApplied_;
    HWND edits_[5]{};      // R,G,B,A,hex
    HBRUSH editBrush_ = nullptr;
    std::unique_ptr<class Canvas> canvas_;

    DRect previewRect_;
    DRect svRect_;
    DRect hueRect_;
    DRect alphaRect_;
    DRect presetRects_[Settings::MaxInkPresets];
    DRect pinToggleRect_;
    DRect newRect_;
    DRect resetRect_;
    DRect deleteRect_;
    DRect applyRect_;
    DRect cancelRect_;
    int hoverPreset_ = -1;
    int hoverButton_ = HoverNone;
    std::map<int, float> hoverFades_;
    UINT_PTR hoverTimer_ = 0;
    ULONGLONG hoverLast_ = 0;
};
