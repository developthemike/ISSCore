// Colours and small drawing helpers shared by the panels of the window.
#pragma once

#include <string>
#include <vector>

#include <imgui.h>

namespace iss {

constexpr ImU32 rgb(unsigned hex, int alpha = 255)
{
    return IM_COL32(hex >> 16 & 255, hex >> 8 & 255, hex & 255, alpha);
}

inline constexpr ImU32 kBackground = rgb(0x0b0e12);
inline constexpr ImU32 kPanel      = rgb(0x12161d);
inline constexpr ImU32 kText       = rgb(0xe6eaf2);
inline constexpr ImU32 kSoftText   = rgb(0x9aa3b2);
inline constexpr ImU32 kGridLine   = rgb(0x262c36);
inline constexpr ImU32 kAxisLine   = rgb(0x4a5361);
inline constexpr ImU32 kWarning    = rgb(0xfbb315);
inline constexpr ImU32 kInView     = rgb(0x0aac23);

// One colour per thing, everywhere. These three stay distinguishable with the common forms of
// colour blindness and have at least 3:1 contrast with kPanel.
inline constexpr ImU32 kReceive  = rgb(0x338ced);
inline constexpr ImU32 kTransmit = rgb(0xe76624);
inline constexpr ImU32 kIss      = rgb(0x00a888);

// The same colour with its opacity multiplied by `alpha`.
ImU32 fade(ImU32 color, float alpha);

// Size of one layout unit: 1 on an ordinary display, more on a high-density one.
inline float unit() { return ImGui::GetStyle().FontScaleDpi; }

// Text placed by an anchor: (0, 0) puts its top left corner at `at`, (1, 1) its bottom right one
// and (0.5, 0.5) its middle. `size` is relative to the normal font. `halo` darkens the surroundings
// to keep text readable on a map. Returns the rectangle the text takes up.
ImVec4 label(ImDrawList* draw, ImVec2 at, ImVec2 anchor, ImU32 color, const std::string& text, float size = 1.0f,
             bool halo = false);

// The rectangle label() would use: left, top, right, bottom.
ImVec4 label_box(ImVec2 at, ImVec2 anchor, const std::string& text, float size = 1.0f);

// A dot with a ring in the background colour, so that it stands out from lines it is on.
void marker(ImDrawList* draw, ImVec2 at, float radius, ImU32 color);

// Draws labels only where they cover neither each other nor anything else that was reserved.
// They have a halo, see label().
class LabelSpace {
public:
    LabelSpace(ImDrawList* draw, ImVec4 bounds) : draw_(draw), bounds_(bounds) {}

    void reserve(const ImVec4& box) { taken_.push_back(box); }
    void reserve(ImVec2 dot, float radius) { reserve({dot.x - radius, dot.y - radius, dot.x + radius, dot.y + radius}); }
    bool is_free(const ImVec4& box) const;
    // For lines: put_beside() covers these dots only if there is no other room.
    void avoid(ImVec2 dot, float radius) { avoided_.push_back({dot.x - radius, dot.y - radius, dot.x + radius, dot.y + radius}); }

    // Places the text like label(). Returns false, without drawing it, if there is no room.
    bool put(ImVec2 at, ImVec2 anchor, ImU32 color, const std::string& text, float size = 1.0f);
    // Places it beside a point: to the right if there is room, otherwise to the left, above or below.
    bool put_beside(ImVec2 point, float gap, ImU32 color, const std::string& text, float size = 1.0f);

private:
    ImDrawList*         draw_;
    ImVec4              bounds_;
    std::vector<ImVec4> taken_, avoided_;
};

// SpectraCore's style.
void apply_theme(float scale);

// printf() into a std::string.
std::string text_of(const char* format, ...) IM_FMTARGS(1);

}  // namespace iss
