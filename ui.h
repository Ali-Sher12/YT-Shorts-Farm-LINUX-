#pragma once
// ---------------------------------------------------------------------------
// ui.h -- small reusable Dear ImGui widgets used by the settings panels.
// Each returns true when the user changed the value, so callers can react.
// ---------------------------------------------------------------------------
#include "imgui.h"
#include "imgui-SFML.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ui {

// A little "(?)" that shows an explanation when you hover over it.
inline void Help(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", text);
}

inline bool Float(const char* label, float* v, float lo, float hi, const char* help = nullptr,
                  const char* fmt = "%.3f") {
    bool c = ImGui::SliderFloat(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    if (help) Help(help);
    return c;
}

inline bool Int(const char* label, int* v, int lo, int hi, const char* help = nullptr) {
    bool c = ImGui::SliderInt(label, v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
    if (help) Help(help);
    return c;
}

// A number of frames, with the equivalent in seconds shown beside it.
inline bool Frames(const char* label, int* v, int lo, int hi, int fps, const char* help = nullptr) {
    bool c = ImGui::SliderInt(label, v, lo, hi, "%d frames", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    ImGui::TextDisabled("= %.2f s", (double)*v / std::max(1, fps));
    if (help) Help(help);
    return c;
}

inline bool Check(const char* label, bool* v, const char* help = nullptr) {
    bool c = ImGui::Checkbox(label, v);
    if (help) Help(help);
    return c;
}

// A value that can be "auto" (stored as -1) or a number you choose.
// `autoValue` is shown (greyed out) while the box is ticked.
inline bool Optional(const char* label, float* v, float autoValue, float lo, float hi,
                     const char* fmt = "%.2f", const char* help = nullptr) {
    bool changed = false;
    ImGui::PushID(label);
    bool isAuto = *v < 0.f;
    if (ImGui::Checkbox("auto", &isAuto)) {
        *v = isAuto ? -1.f : std::clamp(autoValue, lo, hi);
        changed = true;
    }
    ImGui::SameLine();
    if (isAuto) {
        float shown = autoValue;
        ImGui::BeginDisabled();
        ImGui::SliderFloat(label, &shown, lo, hi, fmt);
        ImGui::EndDisabled();
    } else {
        changed |= ImGui::SliderFloat(label, v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    }
    if (help) Help(help);
    ImGui::PopID();
    return changed;
}

// Combo box over a list of strings.
inline bool Combo(const char* label, int* idx, const std::vector<std::string>& items) {
    bool changed = false;
    const char* preview = (*idx >= 0 && *idx < (int)items.size()) ? items[*idx].c_str() : "";
    if (ImGui::BeginCombo(label, preview)) {
        for (int i = 0; i < (int)items.size(); ++i) {
            const bool sel = (i == *idx);
            if (ImGui::Selectable(items[i].c_str(), sel)) { *idx = i; changed = true; }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

inline void Warn(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.55f, 0.35f, 1.f));
    ImGui::TextWrapped("! %s", text.c_str());
    ImGui::PopStyleColor();
}

inline void ApplyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 6.f;
    s.ChildRounding = 6.f;
    s.FrameRounding = 5.f;
    s.GrabRounding = 5.f;
    s.TabRounding = 5.f;
    s.PopupRounding = 5.f;
    s.FramePadding = ImVec2(8.f, 5.f);
    s.ItemSpacing = ImVec2(8.f, 7.f);
    s.WindowPadding = ImVec2(12.f, 10.f);
    s.ScrollbarSize = 13.f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.075f, 0.080f, 0.105f, 1.f);
    c[ImGuiCol_ChildBg] = ImVec4(0.095f, 0.100f, 0.130f, 1.f);
    c[ImGuiCol_FrameBg] = ImVec4(0.150f, 0.160f, 0.210f, 1.f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.200f, 0.215f, 0.280f, 1.f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.240f, 0.260f, 0.340f, 1.f);
    c[ImGuiCol_Header] = ImVec4(0.180f, 0.200f, 0.300f, 1.f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.240f, 0.280f, 0.420f, 1.f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.280f, 0.330f, 0.500f, 1.f);
    c[ImGuiCol_Button] = ImVec4(0.200f, 0.260f, 0.450f, 1.f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.260f, 0.340f, 0.600f, 1.f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.300f, 0.400f, 0.700f, 1.f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.420f, 0.560f, 1.000f, 1.f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.550f, 0.680f, 1.000f, 1.f);
    c[ImGuiCol_CheckMark] = ImVec4(0.500f, 0.700f, 1.000f, 1.f);
    c[ImGuiCol_Tab] = ImVec4(0.130f, 0.140f, 0.200f, 1.f);
    c[ImGuiCol_TabHovered] = ImVec4(0.280f, 0.340f, 0.560f, 1.f);
    c[ImGuiCol_TabSelected] = ImVec4(0.220f, 0.290f, 0.520f, 1.f);
}

}  // namespace ui
