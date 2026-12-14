#pragma once
#include "core/tutorial_model.h"

#include <string>
#include <vector>

namespace lithemd::ui {

struct TutorialEntry {
    core::Tutorial tutorial;
    std::wstring source;  // builtin / file path
    bool builtin = false;
};

// Loads the built-in tutorial plus *.json files from:
//   <config.json 所在目录>\tutorials
// The directory is created there if missing; never next to the exe.
// Invalid or duplicate ids are skipped. The built-in tutorial is always first.
std::vector<TutorialEntry> LoadTutorialCatalog(const std::wstring& configDir);

}  // namespace lithemd::ui
