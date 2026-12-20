#pragma once

#ifdef __ANDROID__
#include <algorithm>
#include <imgui.h>

namespace AndroidPopupLayout {
inline float Scale() {
    const ImVec2 size = ImGui::GetMainViewport()->WorkSize;
    return std::clamp(std::min(size.x, size.y) / 460.0f, 1.0f, 3.0f);
}

inline void Prepare() {
    const ImVec2 size = ImGui::GetMainViewport()->WorkSize;
    const float scale = Scale();
    const float width = std::min(size.x * 0.9f, 400.0f * scale);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, size.y * 0.9f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * scale, 12 * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10 * scale, 10 * scale));
}
}
#endif
