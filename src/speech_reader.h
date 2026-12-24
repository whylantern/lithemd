#pragma once
#include <windows.h>
#include <string>

// Thin offline wrapper around Windows SAPI ISpVoice. No online service or
// extra runtime is required; speech uses the voices installed with Windows.
class SpeechReader {
public:
    ~SpeechReader();

    bool Speak(const std::wstring& text, std::wstring* error = nullptr);
    void Stop();
    void Pause();
    void Resume();
    void Poll();

    bool Speaking() const { return speaking_; }
    bool Paused() const { return paused_; }
    int Rate() const { return rate_; }
    void AdjustRate(int delta);

private:
    bool EnsureVoice(std::wstring* error = nullptr);
    void ReleaseVoice();

    struct ISpVoice* voice_ = nullptr;
    bool speaking_ = false;
    bool paused_ = false;
    int rate_ = 0;
};
