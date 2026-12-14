#pragma once
#include "core/tutorial_model.h"
#include "render.h"
#include "view.h"

#include <functional>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace lithemd::ui {

// Small, self-contained onboarding card. v1 dims the owner window with a
// click-through scrim and shows a centered step card.
class TutorialOverlay {
public:
    TutorialOverlay() = default;
    ~TutorialOverlay();

    static void Register(HINSTANCE inst);

    bool Start(HWND owner, const core::Tutorial& tutorial, const std::wstring& theme,
               int startStep, std::function<void(int)> progress,
               std::function<void()> closed);
    void Close();
    void SyncToOwner();
    void SetVisible(bool visible);
    bool active() const { return hwnd_ != nullptr; }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK ScrimProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK FrameProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void ScrimPaint(HWND hwnd);
    void FramePaint(HWND hwnd);
    void AnimateCard();

    void Paint();
    void Layout();
    void ApplyStep();
    void Next();
    void Prev();
    void Finish(bool skipped);
    void UpdateHover(int x, int y);
    float Scale() const;

    HWND owner_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND scrim_[4] = { nullptr, nullptr, nullptr, nullptr };
    HWND frame_[4] = { nullptr, nullptr, nullptr, nullptr };
    core::Tutorial tutorial_;
    std::wstring theme_ = L"blue";
    int step_ = 0;
    int hover_ = 0;  // 1 prev, 2 next, 3 skip, 4 close
    RECT target_{};
    bool hasTarget_ = false;
    std::function<void(int)> progress_;
    std::function<void()> closed_;
    Canvas canvas_;
    DRect prevRect_, nextRect_, skipRect_, closeRect_;
    bool finished_ = false;
    bool visible_ = false;
    bool animateCard_ = false;
    int cardTargetX_ = 0;
    int cardTargetY_ = 0;
    UINT_PTR cardTimer_ = 0;
    ULONGLONG cardLastTick_ = 0;
};

}  // namespace lithemd::ui
