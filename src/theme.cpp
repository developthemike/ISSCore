#include "theme.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace iss {

ImU32 fade(ImU32 color, float alpha)
{
    const float a = static_cast<float>(color >> IM_COL32_A_SHIFT & 255) * alpha;
    return (color & ~IM_COL32_A_MASK) | static_cast<ImU32>(std::lround(a)) << IM_COL32_A_SHIFT;
}

ImVec4 label_box(ImVec2 at, ImVec2 anchor, const std::string& text, float size)
{
    const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * size, FLT_MAX, 0.0f, text.c_str());
    const float  x = std::round(at.x - extent.x * anchor.x), y = std::round(at.y - extent.y * anchor.y);
    return {x, y, x + extent.x, y + extent.y};
}

ImVec4 label(ImDrawList* draw, ImVec2 at, ImVec2 anchor, ImU32 color, const std::string& text, float size, bool halo)
{
    const ImVec4 box    = label_box(at, anchor, text, size);
    const float  height = ImGui::GetFontSize() * size;
    if (halo) {
        const ImU32 shade = fade(IM_COL32(5, 8, 12, 255), 0.75f * static_cast<float>(color >> IM_COL32_A_SHIFT) / 255.0f);
        for (const ImVec2 d : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
            draw->AddText(ImGui::GetFont(), height, {box.x + d.x * unit(), box.y + d.y * unit()}, shade, text.c_str());
    }
    draw->AddText(ImGui::GetFont(), height, {box.x, box.y}, color, text.c_str());
    return box;
}

void marker(ImDrawList* draw, ImVec2 at, float radius, ImU32 color)
{
    draw->AddCircleFilled(at, radius + 2.0f * unit(), kPanel);
    draw->AddCircleFilled(at, radius, color);
}

namespace {

bool overlaps_any(const ImVec4& box, const std::vector<ImVec4>& others)
{
    return std::any_of(others.begin(), others.end(), [&](const ImVec4& other) {
        return box.x < other.z && other.x < box.z && box.y < other.w && other.y < box.w;
    });
}

}  // namespace

bool LabelSpace::is_free(const ImVec4& box) const
{
    return box.x >= bounds_.x && box.y >= bounds_.y && box.z <= bounds_.z && box.w <= bounds_.w && !overlaps_any(box, taken_);
}

bool LabelSpace::put(ImVec2 at, ImVec2 anchor, ImU32 color, const std::string& text, float size)
{
    const ImVec4 box = label_box(at, anchor, text, size);
    if (!is_free(box))
        return false;
    reserve(box);
    label(draw_, at, anchor, color, text, size, true);
    return true;
}

bool LabelSpace::put_beside(ImVec2 p, float gap, ImU32 color, const std::string& text, float size)
{
    struct Spot {
        ImVec2 at, anchor;
    };
    const Spot spots[] = {{{p.x + gap, p.y}, {0.0f, 0.5f}}, {{p.x - gap, p.y}, {1.0f, 0.5f}},
                          {{p.x, p.y - gap}, {0.5f, 1.0f}}, {{p.x, p.y + gap}, {0.5f, 0.0f}}};
    for (const bool strict : {true, false})
        for (const Spot& s : spots)
            if (!(strict && overlaps_any(label_box(s.at, s.anchor, text, size), avoided_)) && put(s.at, s.anchor, color, text, size))
                return true;
    return false;
}

std::string text_of(const char* format, ...)
{
    char    buffer[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return buffer;
}

void apply_theme(float scale)
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style      = ImGui::GetStyle();
    style.ChildRounding    = 4.0f;
    style.FrameRounding    = 4.0f;
    style.GrabRounding     = 4.0f;
    style.PopupRounding    = 4.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding    = ImVec2(12.0f, 10.0f);
    style.FramePadding     = ImVec2(7.0f, 4.0f);
    style.ItemSpacing      = ImVec2(8.0f, 6.0f);
    style.CellPadding      = ImVec2(5.0f, 2.0f);
    style.ScrollbarSize    = 10.0f;

    const ImVec4 accent(0.18f, 0.62f, 0.86f, 1.0f);
    const auto   with_alpha = [&](float a) { return ImVec4(accent.x, accent.y, accent.z, a); };
    ImVec4*      c          = style.Colors;
    c[ImGuiCol_WindowBg]         = ImGui::ColorConvertU32ToFloat4(kBackground);
    c[ImGuiCol_ChildBg]          = ImGui::ColorConvertU32ToFloat4(kPanel);
    c[ImGuiCol_PopupBg]          = ImVec4(0.070f, 0.080f, 0.105f, 0.97f);
    c[ImGuiCol_Border]           = ImVec4(1.0f, 1.0f, 1.0f, 0.10f);
    c[ImGuiCol_FrameBg]          = ImVec4(1.0f, 1.0f, 1.0f, 0.065f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(1.0f, 1.0f, 1.0f, 0.11f);
    c[ImGuiCol_FrameBgActive]    = with_alpha(0.35f);
    c[ImGuiCol_Header]           = with_alpha(0.28f);
    c[ImGuiCol_HeaderHovered]    = with_alpha(0.20f);
    c[ImGuiCol_HeaderActive]     = with_alpha(0.45f);
    c[ImGuiCol_Button]           = ImVec4(1.0f, 1.0f, 1.0f, 0.085f);
    c[ImGuiCol_ButtonHovered]    = with_alpha(0.45f);
    c[ImGuiCol_ButtonActive]     = with_alpha(0.70f);
    c[ImGuiCol_SliderGrab]       = with_alpha(0.85f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.35f, 0.76f, 0.97f, 1.0f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.35f, 0.76f, 0.97f, 1.0f);
    c[ImGuiCol_TableHeaderBg]    = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_Text]             = ImGui::ColorConvertU32ToFloat4(kText);
    c[ImGuiCol_TextDisabled]     = ImGui::ColorConvertU32ToFloat4(kSoftText);

    style.ScaleAllSizes(scale);
    style.FontSizeBase = 15.0f;
    style.FontScaleDpi = scale;
}

}  // namespace iss
