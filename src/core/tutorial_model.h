// Declarative tutorial model. Pure C++ (uses the existing JSON DOM).
#pragma once

#include <string>
#include <vector>

#include "json.h"

namespace lithemd::core {

struct TutorialAction {
    std::wstring kind;   // next / prev / skip / openSettings / openUrl / command
    std::wstring label;
    std::wstring value;  // section / url / command id
};

struct TutorialStep {
    std::wstring id;
    std::wstring title;
    std::wstring content;
    std::wstring target;    // UiIds target, empty = centered
    std::wstring placement; // top / bottom / left / right / center
    bool highlight = true;
    bool modal = false;
    std::vector<TutorialAction> actions;
};

struct Tutorial {
    std::wstring id;
    std::wstring title;
    std::wstring description;
    int version = 1;
    std::vector<TutorialStep> steps;
    bool empty() const { return id.empty() || steps.empty(); }
};

// Returns false only when the payload is not valid JSON or has no steps.
// Missing optional fields use defaults; malformed entries are skipped.
bool ParseTutorial(const std::wstring& json, Tutorial& out, std::wstring* error = nullptr);

}  // namespace lithemd::core
