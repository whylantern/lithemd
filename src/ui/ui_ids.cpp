#include "ui/ui_ids.h"

#include <map>

namespace lithemd::ui {
namespace {
std::map<std::wstring, RECT>& Targets() {
    static std::map<std::wstring, RECT> targets;
    return targets;
}
}  // namespace

void SetUiTarget(const std::wstring& id, const RECT& screenRect) {
    if (id.empty()) return;
    Targets()[id] = screenRect;
}

bool GetUiTarget(const std::wstring& id, RECT& out) {
    auto it = Targets().find(id);
    if (it == Targets().end()) return false;
    out = it->second;
    return out.right > out.left && out.bottom > out.top;
}

void ClearUiTargets() {
    Targets().clear();
}

}  // namespace lithemd::ui
