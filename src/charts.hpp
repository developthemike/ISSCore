// The charts of one pass: its path across the sky, and the Doppler correction during it.
#pragma once

#include <optional>

#include <imgui.h>

#include "passes.hpp"
#include "report.hpp"

namespace iss {

struct ChartInput {
    const Sgp4*           orbit    = nullptr;
    const Observer*       observer = nullptr;
    const Pass*           pass     = nullptr;
    Radio                 radio;
    double                now  = 0.0;
    Zone                  zone = Zone::Local;
    std::optional<double> cursor;  // a time to mark
};

// Both fill the rectangle of `size` at the cursor and return the time the mouse points at, if
// it is on the chart.
std::optional<double> draw_sky_chart(const ChartInput& in, ImVec2 size);
std::optional<double> draw_doppler_chart(const ChartInput& in, ImVec2 size);

}  // namespace iss
