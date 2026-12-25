// Stage 1 test: can a mod draw through the game's own ImGui? Needed to port the
// original HUD and Journal. Shows a small pill on the pause Map page.
#ifdef REDEMAKE_IMGUI
#include <imgui.h>
#endif

extern "C" void RM_ImGuiProbeDraw(float width, float height) {
#ifdef REDEMAKE_IMGUI
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const char* text = "ImGui OK";
    float size = height * 0.04f;
    ImVec2 ts = font->CalcTextSizeA(size, width, 0.0f, text);
    ImVec2 at((width - ts.x) * 0.5f, height * 0.93f);

    list->AddRectFilled(ImVec2(at.x - size, at.y - size * 0.3f), ImVec2(at.x + ts.x + size, at.y + ts.y + size * 0.3f),
                        IM_COL32(16, 16, 16, 220), size);
    list->AddText(font, size, at, IM_COL32(255, 255, 255, 255), text);
#else
    (void)width;
    (void)height;
#endif
}
