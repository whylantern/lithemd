// Reading session persistence (tabs, active tab, split view and per-view anchors).
#pragma once
#include <string>
#include <vector>

struct SessionViewState {
    double scroll = 0.0;
    int fit = 0;
    bool twoPage = false;
    bool source = false;
};

struct SessionTabState {
    std::wstring path;
    SessionViewState view;
};

struct SessionState {
    bool valid = false;
    std::vector<SessionTabState> tabs;
    int active = -1;
    bool split = false;
    bool splitPinned = false;
    std::wstring splitPath;
    SessionViewState splitView;

    static SessionState Load(const std::wstring& filePath);
    bool Save(const std::wstring& filePath) const;
    static constexpr size_t MaxTabs = 64;
};
