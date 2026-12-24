#include "speech_reader.h"
#include <sapi.h>
#include <algorithm>

SpeechReader::~SpeechReader() {
    Stop();
    ReleaseVoice();
}

bool SpeechReader::EnsureVoice(std::wstring* error) {
    if (voice_) return true;
    ISpVoice* voice = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr,
                                  CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER,
                                  IID_ISpVoice, (void**)&voice);
    if (FAILED(hr) || !voice) {
        if (error) *error = L"无法初始化 Windows 离线语音合成。请确认系统已安装语音组件。";
        return false;
    }
    voice_ = voice;
    voice_->SetRate(rate_);
    voice_->SetVolume(100);
    return true;
}

void SpeechReader::ReleaseVoice() {
    if (!voice_) return;
    voice_->Release();
    voice_ = nullptr;
}

bool SpeechReader::Speak(const std::wstring& text, std::wstring* error) {
    Stop();
    if (text.empty()) {
        if (error) *error = L"当前文档没有可朗读的文本。";
        return false;
    }
    if (!EnsureVoice(error)) return false;
    ULONG stream = 0;
    DWORD flags = SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML;
    HRESULT hr = voice_->Speak(text.c_str(), flags, &stream);
    if (FAILED(hr)) {
        if (error) *error = L"朗读启动失败，请检查系统语音输出设备。";
        return false;
    }
    speaking_ = true;
    paused_ = false;
    return true;
}

void SpeechReader::Stop() {
    if (voice_ && speaking_) {
        voice_->Resume();
        voice_->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    }
    speaking_ = false;
    paused_ = false;
}

void SpeechReader::Pause() {
    if (!voice_ || !speaking_ || paused_) return;
    voice_->Pause();
    paused_ = true;
}

void SpeechReader::Resume() {
    if (!voice_ || !speaking_ || !paused_) return;
    voice_->Resume();
    paused_ = false;
}

void SpeechReader::Poll() {
    if (!voice_ || !speaking_ || paused_) return;
    HRESULT hr = voice_->WaitUntilDone(0);
    if (hr == S_OK || FAILED(hr)) {
        speaking_ = false;
        paused_ = false;
    }
}

void SpeechReader::AdjustRate(int delta) {
    rate_ = std::max(-10, std::min(10, rate_ + delta));
    if (voice_) voice_->SetRate(rate_);
}
