#include "core/tutorial_model.h"

#include <algorithm>

namespace lithemd::core {
namespace {

std::wstring TextOf(const JNode* node) {
    if (!node) return L"";
    if (node->kind == JKind::String) return node->str;
    return node->Text();
}

int IntOf(const JNode* node, int fallback) {
    if (!node || node->kind != JKind::Number) return fallback;
    return static_cast<int>(node->number);
}

bool BoolOf(const JNode* node, bool fallback) {
    if (!node || node->kind != JKind::Bool) return fallback;
    return node->boolean;
}

}  // namespace

bool ParseTutorial(const std::wstring& json, Tutorial& out, std::wstring* error) {
    out = Tutorial{};
    if (error) error->clear();

    JNode root;
    std::wstring parseError;
    if (!ParseJson(json, root, &parseError) || root.kind != JKind::Object) {
        if (error) *error = parseError.empty() ? L"invalid tutorial json" : parseError;
        return false;
    }

    out.id = TextOf(root.Get(L"id"));
    out.title = TextOf(root.Get(L"title"));
    out.description = TextOf(root.Get(L"description"));
    out.version = IntOf(root.Get(L"version"), 1);

    const JNode* steps = root.Get(L"steps");
    if (!steps || steps->kind != JKind::Array) {
        if (error) *error = L"tutorial has no steps";
        return false;
    }

    for (const JNode& node : steps->items) {
        if (node.kind != JKind::Object) continue;
        TutorialStep step;
        step.id = TextOf(node.Get(L"id"));
        step.title = TextOf(node.Get(L"title"));
        step.content = TextOf(node.Get(L"content"));
        step.target = TextOf(node.Get(L"target"));
        step.placement = TextOf(node.Get(L"placement"));
        if (step.placement.empty()) step.placement = L"bottom";
        step.highlight = BoolOf(node.Get(L"highlight"), true);
        step.modal = BoolOf(node.Get(L"modal"), false);

        const JNode* actions = node.Get(L"actions");
        if (actions && actions->kind == JKind::Array) {
            for (const JNode& actionNode : actions->items) {
                if (actionNode.kind != JKind::Object) continue;
                TutorialAction action;
                action.kind = TextOf(actionNode.Get(L"kind"));
                action.label = TextOf(actionNode.Get(L"label"));
                action.value = TextOf(actionNode.Get(L"value"));
                if (action.value.empty()) action.value = TextOf(actionNode.Get(L"section"));
                if (action.value.empty()) action.value = TextOf(actionNode.Get(L"url"));
                if (action.value.empty()) action.value = TextOf(actionNode.Get(L"command"));
                if (!action.kind.empty()) step.actions.push_back(std::move(action));
            }
        }
        if (step.actions.empty()) {
            step.actions.push_back({ L"next", L"下一步", L"" });
        }
        out.steps.push_back(std::move(step));
    }

    if (out.steps.empty()) {
        if (error) *error = L"tutorial has no usable steps";
        return false;
    }
    if (out.id.empty()) out.id = L"tutorial";
    return true;
}

}  // namespace lithemd::core
