#include "gui.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <thread>

#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>  // for the queue of input events

#include "charts.hpp"
#include "element_source.hpp"
#include "map_view.hpp"
#include "png.hpp"
#include "theme.hpp"

namespace iss {

namespace {

void soft_text(const std::string& text)
{
    ImGui::TextDisabled("%s", text.c_str());
}

// The first line of a panel: what it shows, and details in a softer colour.
void title(const std::string& name, const std::string& details = "")
{
    ImGui::TextUnformatted(name.c_str());
    if (!details.empty()) {
        ImGui::SameLine(0.0f, 12.0f * unit());
        soft_text(details);
    }
}

class Gui {
public:
    explicit Gui(const Options& options)
        : options_(options), zone_(options.zone), min_elevation_(static_cast<float>(options.min_elevation)),
          time_shift_(options.start ? *options.start - now_utc() : 0.0)
    {
        if (!options.snapshot.empty())
            frozen_ = now();
        if (options.place) {
            observer_.emplace(*options.place);
            std::snprintf(latitude_, sizeof latitude_, "%.8g", options.place->latitude);
            std::snprintf(longitude_, sizeof longitude_, "%.8g", options.place->longitude);
            std::snprintf(altitude_, sizeof altitude_, "%.6g m", options.place->altitude * 1000.0);
        }
        start_loading();
    }

    bool loading() const { return loading_.valid(); }
    bool quit() const { return quit_; }

    // Takes over the orbital elements once they have arrived, and fetches new ones when it is time.
    void update_elements()
    {
        if (loading_.valid()) {
            if (loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            try {
                source_ = loading_.get();
                orbit_.emplace(source_->elements);
                load_error_.clear();
                passes_valid_until_ = 0.0;
            } catch (const std::exception& error) {
                load_error_ = error.what();
            }
        } else if (options_.elements_file.empty() && orbit_ && now_utc() - load_time_ > kRefreshInterval) {
            start_loading();
        }
    }

    // Lays out and draws the whole window.
    void draw()
    {
        keys();
        if (now() > passes_valid_until_)
            update_passes();
        pointed_at_.reset();

        const float         u    = unit(), gap = 10.0f * u;
        const ImGuiViewport* view = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(view->Pos);
        ImGui::SetNextWindowSize(view->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("isscore", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar(2);

        const float width = view->Size.x, height = view->Size.y;
        const float top = 50.0f * u, bottom = height - 28.0f * u, body = bottom - top;
        const float right_width = std::clamp(0.27f * width, 380.0f * u, 620.0f * u);
        const float left_width  = width - right_width - 3.0f * gap;
        const float right       = left_width + 2.0f * gap;
        const float world       = std::min(0.40f * left_width + 48.0f * u, 0.58f * body);
        const float place       = 0.58f * body;

        header(gap, width - 2.0f * gap, top);
        panel("world", gap, top, left_width, world, [&] { world_panel(); });
        const float lower = top + world + gap, lower_height = bottom - lower;
        const float list_width = 474.0f * u;
        panel("passes", gap, lower, list_width, lower_height, [&] { passes_panel(); });
        panel("tuning", gap + list_width + gap, lower, left_width - list_width - gap, lower_height, [&] { tuning_panel(); });
        panel("place", right, top, right_width, place, [&] { place_panel(); });
        panel("sky", right, top + place + gap, right_width, body - place - gap, [&] { sky_panel(); });
        status_bar(gap, bottom + 6.0f * u);
        ImGui::End();
        cursor_ = pointed_at_;
    }

private:
    double now() const { return frozen_ ? *frozen_ : now_utc() + time_shift_; }

    const Pass* selected_pass() const { return selected_ < passes_.size() ? &passes_[selected_] : nullptr; }

    static bool during(const Pass& pass, double time) { return time >= pass.aos.time && time <= pass.los.time; }

    ChartInput chart_input() const
    {
        return {orbit_ ? &*orbit_ : nullptr, observer_ ? &*observer_ : nullptr, selected_pass(), options_.radio, now(), zone_, cursor_};
    }
    MapInput map_input() const
    {
        return {orbit_ ? &*orbit_ : nullptr, observer_ ? &*observer_ : nullptr, selected_pass(), static_cast<int>(selected_) + 1,
                now(), zone_, cursor_};
    }

    std::string clock(double time, const char* format = "%H:%M:%S") const { return format_time(time, zone_, format); }

    void start_loading()
    {
        load_time_ = now_utc();
        std::packaged_task<LoadedElements()> task([file = options_.elements_file] {
            return file.empty() ? load_current_elements() : load_elements_file(file);
        });
        loading_ = task.get_future();
        std::thread(std::move(task)).detach();  // closing the window must not wait for the network
    }

    void update_passes()
    {
        // Keep the selected pass selected while the list moves on. The first place in the list
        // always means the next pass.
        const double selected_time = selected_ > 0 && selected_pass() ? selected_pass()->peak.time : 0.0;
        passes_.clear();
        selected_           = 0;
        passes_valid_until_ = now() + 3600.0;
        if (!orbit_ || !observer_)
            return;
        passes_ = find_passes(*orbit_, *observer_, now(), options_.passes, min_elevation_);
        for (size_t i = 0; i < passes_.size(); ++i)
            if (std::abs(passes_[i].peak.time - selected_time) < 600.0)
                selected_ = i;
        if (!passes_.empty())
            passes_valid_until_ = passes_.front().los.time;
    }

    // Reads the three position fields.
    void apply_place()
    {
        try {
            const Geodetic place{parse_latitude(latitude_), parse_longitude(longitude_),
                                 *altitude_ ? parse_altitude(altitude_) : 0.0};
            observer_.emplace(place);
            place_error_.clear();
            passes_valid_until_ = 0.0;
        } catch (const std::invalid_argument& error) {
            place_error_ = *latitude_ && *longitude_ ? error.what() : "";  // not while one is still empty
        }
    }

    void keys()
    {
        if (ImGui::GetIO().WantTextInput)
            return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false))
            quit_ = true;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && selected_ + 1 < passes_.size())
            ++selected_;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && selected_ > 0)
            --selected_;
        if (ImGui::IsKeyPressed(ImGuiKey_U, false))
            zone_ = zone_ == Zone::Utc ? Zone::Local : Zone::Utc;
    }

    template <typename Content>
    void panel(const char* name, float x, float y, float width, float height, const Content& content)
    {
        ImGui::SetCursorPos({x, y});
        if (ImGui::BeginChild(name, {width, height}, ImGuiChildFlags_AlwaysUseWindowPadding,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
            content();
        ImGui::EndChild();
    }

    // The next pass on the left, the clocks on the right. The clocks also choose the time zone.
    void header(float x, float width, float height)
    {
        const float  u    = unit();
        ImDrawList*  draw = ImGui::GetWindowDrawList();
        const ImVec2 left(ImGui::GetWindowPos().x + x + 2.0f * u, ImGui::GetWindowPos().y + height / 2.0f);

        const double time = now();
        if (!orbit_) {
            if (loading()) {
                label(draw, left, {0.0f, 0.5f}, kText, "Getting the orbital elements...", 1.2f);
            } else {
                const ImVec4 box = label(draw, {left.x, left.y + 1.0f * u}, {0.0f, 1.0f}, kWarning, "Cannot get the orbital elements");
                label(draw, {left.x, left.y + 4.0f * u}, {0.0f, 0.0f}, kSoftText, load_error_, 0.87f);
                ImGui::SetCursorScreenPos({box.z + 14.0f * u, box.y - 4.0f * u});
                if (ImGui::Button("Try again"))
                    start_loading();
            }
        } else if (!observer_) {
            label(draw, left, {0.0f, 0.5f}, kText, "Enter a place on the right to see when the ISS passes over it.", 1.2f);
        } else if (passes_.empty()) {
            label(draw, left, {0.0f, 0.5f}, kText,
                  !orbit_->propagate(time) ? "These orbital elements cannot predict that far from their epoch."
                  : min_elevation_ > 0.0f  ? text_of("The ISS does not get above %.0f\u00b0 here in the next 10 days.", min_elevation_)
                                           : "The ISS does not come into view here in the next 10 days.", 1.2f);
        } else {
            const Pass& next = passes_.front();
            const bool  up   = during(next, time);
            float       start = left.x;
            if (up) {
                draw->AddCircleFilled({start + 7.0f * u, left.y}, 6.0f * u, kInView);
                start += 22.0f * u;
            }
            const std::string main = up ? "ISS in view, sets in " + format_countdown(next.los.time - time)
                                        : "Next pass in " + format_countdown(next.aos.time - time);
            const ImVec4 box = label(draw, {start, left.y}, {0.0f, 0.5f}, kText, main, 1.6f);
            label(draw, {box.z + 16.0f * u, left.y}, {0.0f, 0.5f}, kSoftText,
                  clock(next.aos.time, "%a %d %b %H:%M:%S") + " to " + clock(next.los.time) + " " + zone_name(time, zone_) +
                      text_of(", up to %.0f\u00b0 in the %s", next.peak.look.elevation, compass_point(next.peak.look.azimuth)));
        }

        const std::string local = format_time(time, Zone::Local, "%H:%M:%S ") + zone_name(time, Zone::Local);
        const std::string utc   = format_time(time, Zone::Utc, "%H:%M:%S UTC");
        const ImGuiStyle& style = ImGui::GetStyle();
        const auto  width_of    = [&](const std::string& s) {
            return ImGui::CalcTextSize(s.c_str()).x + ImGui::GetFrameHeight() + style.ItemInnerSpacing.x;
        };
        ImGui::SetCursorPos({x + width - width_of(local) - width_of(utc) - 16.0f * u, (height - ImGui::GetFrameHeight()) / 2.0f});
        // The label changes every second, the identity after ### does not.
        if (ImGui::RadioButton((local + "###local").c_str(), zone_ == Zone::Local))
            zone_ = Zone::Local;
        ImGui::SetItemTooltip("Show times in the time zone of this computer");
        ImGui::SameLine(0.0f, 16.0f * u);
        if (ImGui::RadioButton((utc + "###utc").c_str(), zone_ == Zone::Utc))
            zone_ = Zone::Utc;
        ImGui::SetItemTooltip("Show times in UTC");
    }

    void world_panel()
    {
        std::string details;
        if (orbit_) {
            if (const std::optional<Geodetic> place = place_at(*orbit_, now()))
                details = "over " + format_position(*place, 1) + text_of(", %.0f km up", place->altitude);
            if (observer_)
                if (const std::optional<Look> look = look_at(*orbit_, *observer_, now()))
                    details += text_of(".  From you: %.0f km, azimuth %.0f\u00b0 (%s), %.0f\u00b0 %s the horizon", look->range,
                                       look->azimuth, compass_point(look->azimuth), std::abs(look->elevation),
                                       look->elevation > 0.0 ? "above" : "below");
        }
        title("ISS now", details);
        draw_world_map(world_map_, map_input(), ImGui::GetContentRegionAvail());
    }

    void place_panel()
    {
        const float u = unit();
        title("Your place", observer_ ? format_position(observer_->place(), 3) + ", grid " + grid_locator(observer_->place()) : "");

        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const float  gap    = ImGui::GetStyle().ItemSpacing.x, name_height = ImGui::GetTextLineHeight() + 2.0f * u;
        const float  width  = (ImGui::GetContentRegionAvail().x - 2.0f * gap) / 3.0f;
        const auto   field  = [&](int column, const char* name, const char* hint, char (&text)[32]) {
            const float x = corner.x + static_cast<float>(column) * (width + gap);
            label(ImGui::GetWindowDrawList(), {x, corner.y}, {0, 0}, kSoftText, name);
            ImGui::SetCursorScreenPos({x, corner.y + name_height});
            ImGui::SetNextItemWidth(width);
            if (ImGui::InputTextWithHint((std::string("##") + name).c_str(), hint, text, sizeof text,
                                         ImGuiInputTextFlags_EnterReturnsTrue) ||
                ImGui::IsItemDeactivatedAfterEdit())
                apply_place();
        };
        field(0, "Latitude", "e.g. 29.56N", latitude_);
        field(1, "Longitude", "e.g. 95.09W", longitude_);
        field(2, "Altitude", "e.g. 14 m", altitude_);
        if (!place_error_.empty())
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kWarning), "%s", place_error_.c_str());
        ImGui::Dummy({0.0f, 1.0f * u});
        draw_local_map(local_map_, map_input(), ImGui::GetContentRegionAvail(), radius_);
    }

    void passes_panel()
    {
        const float u = unit();
        title("Next passes", "times in " + zone_name(now(), zone_));

        // Only passes that get above this elevation, and only the part of them that is above it.
        const float slider = 92.0f * u;
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - slider -
                        ImGui::CalcTextSize("in view above").x - 8.0f * u);
        soft_text("in view above");
        ImGui::SameLine(0.0f, 8.0f * u);
        ImGui::SetNextItemWidth(slider);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * u, 1.0f * u));
        if (ImGui::SliderFloat("##min", &min_elevation_, 0.0f, 60.0f, "%.0f\u00b0", ImGuiSliderFlags_AlwaysClamp)) {
            min_elevation_      = std::round(min_elevation_);
            passes_valid_until_ = 0.0;
        }
        ImGui::PopStyleVar();

        if (!begin_table("passes", {"Date", "AOS", "Az", "Highest", "LOS", "Az##los", "Length"},
                         {0, -ImGui::GetFrameHeightWithSpacing()}))
            return;
        for (size_t i = 0; i < passes_.size(); ++i) {
            const Pass& p = passes_[i];
            ImGui::TableNextRow(ImGuiTableRowFlags_None, 23.0f * u);
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(clock(p.aos.time, "%a %d %b").c_str(), i == selected_, ImGuiSelectableFlags_SpanAllColumns))
                selected_ = i;
            ImGui::PopID();
            cell(clock(p.aos.time), kText);
            cell(degrees(p.aos.look.azimuth), kSoftText);
            // The higher the better, so this one gets a bar to compare at a glance.
            cell(text_of("%2.0f\u00b0", p.peak.look.elevation), kText);
            ImGui::SameLine(0.0f, 6.0f * u);
            const ImVec2 at(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + ImGui::GetTextLineHeight() / 2.0f);
            const float  full = 34.0f * u, part = full * static_cast<float>(p.peak.look.elevation / 90.0);
            ImDrawList*  draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled({at.x, at.y - 2.0f * u}, {at.x + full, at.y + 2.0f * u}, fade(kIss, 0.22f), 2.0f * u);
            draw->AddRectFilled({at.x, at.y - 2.0f * u}, {at.x + std::max(part, 2.0f * u), at.y + 2.0f * u}, kIss, 2.0f * u);
            cell(clock(p.los.time), kText);
            cell(degrees(p.los.look.azimuth), kSoftText);
            cell(format_countdown(p.duration()), kSoftText);
        }
        ImGui::EndTable();

        if (!selected_pass())
            return;
        // The label changes with the pass, the identity after ### does not.
        if (ImGui::Button(text_of("Export pass %zu to JSON###export", selected_ + 1).c_str()))
            export_pass(*selected_pass());
        ImGui::SetItemTooltip("Save its times, directions and frequencies in the current folder");
        if (!export_note_.empty()) {
            ImGui::SameLine();
            ImGui::PushFont(nullptr, 0.87f * ImGui::GetStyle().FontSizeBase);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(export_failed_ ? kWarning : kSoftText), "%s", export_note_.c_str());
            ImGui::PopFont();
            ImGui::SetItemTooltip("%s", export_path_.c_str());
        }
    }

    // Writes the rows of the tuning table to a file named after the start of the pass.
    void export_pass(const Pass& pass)
    {
        const std::string name = "iss-" + format_time(pass.aos.time, Zone::Utc, "%Y%m%d-%H%M%SZ") + ".json";
        std::ofstream     file(name, std::ios::binary);
        file << tuning_json(pass, *orbit_, *observer_, options_.radio, options_.step);
        export_failed_ = !file.flush();
        export_note_   = export_failed_ ? "Cannot write the file" : "Saved " + name;
        std::error_code error;
        export_path_ = std::filesystem::absolute(name, error).string();
    }

    void tuning_panel()
    {
        const float  u    = unit();
        const Pass*  pass = selected_pass();
        if (!pass) {
            title("Tuning");
            return;
        }
        // The moment the large figures are for: the one pointed at, else now, else the start.
        const bool   pointed = cursor_ && during(*pass, *cursor_), live = !pointed && during(*pass, now());
        const double time    = pointed ? *cursor_ : live ? now() : pass->aos.time;
        const std::optional<Look> look = look_at(*orbit_, *observer_, time);
        if (!look)
            return;
        title(text_of("Tuning for pass %zu", selected_ + 1),
              (live ? "now, " : time == pass->aos.time ? "at AOS, " : "at ") + clock(time));

        const ImVec2 area = ImGui::GetContentRegionAvail(), origin = ImGui::GetCursorScreenPos();
        const float  table_width = 314.0f * u, chart_width = area.x - table_width - 14.0f * u;
        const bool   with_chart  = chart_width > 195.0f * u;
        const bool   tall_table  = chart_width > 292.0f * u;  // the figures fit beside it
        const float  left_width  = tall_table ? chart_width : area.x;

        const auto figure = [&](float x, ImU32 color, const char* name, double frequency, double nominal, const std::string& note) {
            ImDrawList*  draw = ImGui::GetWindowDrawList();
            const ImVec2 p(origin.x + x, origin.y + 4.0f * u);
            draw->AddLine({p.x, p.y + 8.0f * u}, {p.x + 14.0f * u, p.y + 8.0f * u}, color, 3.0f * u);
            label(draw, {p.x + 20.0f * u, p.y}, {0, 0}, kSoftText, name);
            const ImVec4 box = label(draw, {p.x, p.y + 18.0f * u}, {0, 0}, kText, text_of("%.4f", frequency), 1.75f);
            label(draw, {box.z + 5.0f * u, box.w - 3.0f * u}, {0, 1}, kSoftText, "MHz");
            label(draw, {p.x, p.y + 47.0f * u}, {0, 0}, kSoftText, text_of("%+.1f kHz", shift_khz(frequency, nominal)) + note, 0.87f);
        };
        const Radio& radio = options_.radio;
        figure(0.0f, kTransmit, "Transmit", transmit_frequency(radio.uplink, look->range_rate), radio.uplink,
               radio.uplink == kRepeaterUplink ? ", 67 Hz tone" : "");
        figure(std::max(left_width / 2.0f, 146.0f * u), kReceive, "Receive", receive_frequency(radio.downlink, look->range_rate),
               radio.downlink, "");
        const float figures = 72.0f * u;

        if (with_chart) {
            ImGui::SetCursorScreenPos({origin.x, origin.y + figures});
            if (const std::optional<double> t = draw_doppler_chart(chart_input(), {chart_width, area.y - figures})) {
                pointed_at_ = t;
                ImGui::SetTooltip("%s\nelevation %.0f\u00b0\ntransmit %.4f MHz\nreceive  %.4f MHz", clock(time).c_str(),
                                  std::abs(look->elevation), transmit_frequency(radio.uplink, look->range_rate),
                                  receive_frequency(radio.downlink, look->range_rate));
            }
        }
        const float table_x = with_chart ? area.x - table_width : 0.0f, table_y = tall_table ? -22.0f * u : figures;
        ImGui::SetCursorScreenPos({origin.x + table_x, origin.y + table_y});
        tuning_table(*pass, {area.x - table_x, area.y - table_y});
    }

    void tuning_table(const Pass& pass, ImVec2 size)
    {
        if (!begin_table("tuning", {"Time", "Az", "El", "Transmit", "Receive"}, size))
            return;

        const std::vector<Sighting> rows = tuning_moments(pass, *orbit_, *observer_, options_.step);
        for (size_t i = 0; i < rows.size(); ++i) {
            const Sighting& s       = rows[i];
            const bool      current = now() >= s.time && i + 1 < rows.size() && now() < rows[i + 1].time;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));
            ImGui::Selectable(clock(s.time).c_str(), current, ImGuiSelectableFlags_SpanAllColumns);
            if (ImGui::IsItemHovered())
                pointed_at_ = s.time;
            if (current && current_row_ != s.time) {  // keep up with the pass, but only when it moves on
                ImGui::SetScrollHereY();
                current_row_ = s.time;
            }
            ImGui::PopID();
            cell(degrees(s.look.azimuth), kSoftText);
            cell(s.time == pass.aos.time   ? "AOS"
                 : s.time == pass.los.time ? "LOS"
                                           : text_of("%2.0f\u00b0", s.look.elevation),
                 s.time == pass.peak.time ? kText : kSoftText);
            cell(text_of("%.4f", transmit_frequency(options_.radio.uplink, s.look.range_rate)), kText);
            cell(text_of("%.4f", receive_frequency(options_.radio.downlink, s.look.range_rate)), kText);
        }
        ImGui::EndTable();
    }

    void sky_panel()
    {
        const Pass* pass = selected_pass();
        title("Sky", pass ? text_of("pass %zu as seen from your place", selected_ + 1) : "");
        if (const std::optional<double> t = draw_sky_chart(chart_input(), ImGui::GetContentRegionAvail()))
            pointed_at_ = t;
    }

    void status_bar(float x, float y)
    {
        const ImVec2 at(ImGui::GetWindowPos().x + x + 2.0f * unit(), ImGui::GetWindowPos().y + y);
        ImDrawList*  draw = ImGui::GetWindowDrawList();
        std::string  text;
        bool         warning = false;
        if (source_) {
            const double      age  = now() - source_->elements.epoch;
            const std::string days = format_age(std::abs(age));
            warning = !source_->warning.empty() || std::abs(age) > kStaleAge;
            text    = !source_->warning.empty() ? source_->warning
                      : warning ? "The orbital elements are " + days + " away from this time: pass times may be off by minutes."
                                : "Orbital elements: " + source_->origin + ", epoch " +
                                      format_time(source_->elements.epoch, Zone::Utc, "%d %b %Y %H:%M UTC") + " (" + days +
                                      (age >= 0.0 ? " old)" : " ahead)");
        }
        const ImVec4 used = label(draw, at, {0, 0}, warning ? kWarning : kSoftText, text, 0.87f);

        const std::string keys = "Up/Down: choose pass    Wheel: zoom place map    U: UTC    Esc: quit";
        const ImVec2      corner(ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - x, at.y);
        if (label_box(corner, {1, 0}, keys, 0.87f).x > used.z + 20.0f * unit())  // a warning can need the space
            label(draw, corner, {1, 0}, kSoftText, keys, 0.87f);
    }

    static std::string degrees(double azimuth) { return text_of("%3ld\u00b0", std::lround(azimuth) % 360); }

    // A table that scrolls under its header, with columns as wide as their contents.
    static bool begin_table(const char* id, std::initializer_list<const char*> columns, ImVec2 size)
    {
        if (!ImGui::BeginTable(id, static_cast<int>(columns.size()),
                               ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX, size))
            return false;
        ImGui::TableSetupScrollFreeze(0, 1);
        for (const char* name : columns)
            ImGui::TableSetupColumn(name);
        ImGui::PushStyleColor(ImGuiCol_Text, kSoftText);
        ImGui::TableHeadersRow();
        ImGui::PopStyleColor();
        return true;
    }
    static void cell(const std::string& text, ImU32 color)
    {
        ImGui::TableNextColumn();
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopStyleColor();
    }

    Options options_;
    Zone    zone_;
    float   min_elevation_;
    double  time_shift_;             // added to the real time, for --time
    std::optional<double> frozen_;   // the time in a snapshot

    std::future<LoadedElements>   loading_;
    double                        load_time_ = 0.0;  // when loading last started, real time
    std::string                   load_error_;
    std::optional<LoadedElements> source_;
    std::optional<Sgp4>           orbit_;

    std::optional<Observer> observer_;
    char                    latitude_[32] = "", longitude_[32] = "", altitude_[32] = "";
    std::string             place_error_;
    double                  radius_ = 250.0;  // of the place map, km

    std::vector<Pass> passes_;
    double            passes_valid_until_ = 0.0;
    size_t            selected_           = 0;
    std::string       export_note_, export_path_;  // the result of the last export, and its file
    bool              export_failed_ = false;

    std::optional<double> cursor_, pointed_at_;  // the time under the mouse, in this and the next frame
    double                current_row_ = 0.0;
    MapCanvas             world_map_, local_map_;
    bool                  quit_ = false;
};

// Initialises GLFW, the window and Dear ImGui, and takes them down again.
class Window {
public:
    explicit Window(const Options& options)
    {
        glfwSetErrorCallback([](int, const char* message) { std::fprintf(stderr, "GLFW: %s\n", message); });
        if (!glfwInit())
            throw std::runtime_error("cannot open a window (no display?). Use --no-gui for a text report");
#ifdef __APPLE__
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        const char* glsl = "#version 150";
#else
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
        const char* glsl = "#version 130";
#endif
        const bool snapshot = !options.snapshot.empty();
        if (snapshot)
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

        // Sizes are in layout units. The scale is 1 where the window system does the scaling
        // (Wayland, macOS).
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const float  scale   = monitor ? std::clamp(ImGui_ImplGlfw_GetContentScaleForMonitor(monitor), 1.0f, 4.0f) : 1.0f;
        const auto   pixels  = [&](int units) { return static_cast<int>(static_cast<float>(units) * scale); };
        int          width = pixels(options.width ? options.width : 1600), height = pixels(options.width ? options.height : 940);
        if (monitor && !options.width && !snapshot) {  // leave some of the desktop visible
            int x = 0, y = 0, free_width = 0, free_height = 0;
            glfwGetMonitorWorkarea(monitor, &x, &y, &free_width, &free_height);
            width  = std::clamp(free_width * 19 / 20, pixels(kMinWidth), width);
            height = std::clamp(free_height * 9 / 10, pixels(kMinHeight), height);
        }
        window_ = glfwCreateWindow(width, height, "ISS passes", nullptr, nullptr);
        if (!window_) {
            glfwTerminate();
            throw std::runtime_error("cannot open a window with OpenGL 3. Use --no-gui for a text report");
        }
        glfwMakeContextCurrent(window_);
        // Do not wait for the display when showing a frame. On Wayland that wait lasts as long as the
        // window is hidden, for example behind a lock screen. run_gui() decides when to draw instead.
        glfwSwapInterval(0);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;  // do not leave an imgui.ini behind
        ImGui_ImplGlfw_InitForOpenGL(window_, true);
        ImGui_ImplOpenGL3_Init(glsl);
        apply_theme(scale);
        ImGui::GetIO().Fonts->AddFontDefaultVector();
        glfwSetWindowSizeLimits(window_, pixels(kMinWidth), pixels(kMinHeight), GLFW_DONT_CARE, GLFW_DONT_CARE);
    }
    ~Window()
    {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window_);
        glfwTerminate();
    }
    Window(const Window&)            = delete;
    Window& operator=(const Window&) = delete;

    GLFWwindow* handle() const { return window_; }

    // Draws a frame into the back buffer. Returns false if the window is minimised.
    bool render(Gui& gui)
    {
        int width = 0, height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        if (width <= 0 || height <= 0)
            return false;
        gui.update_elements();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        gui.draw();
        ImGui::Render();
        glViewport(0, 0, width, height);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        return true;
    }

    bool save_picture(const std::string& path)
    {
        int width = 0, height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        const size_t         row = static_cast<size_t>(width) * 3;
        std::vector<uint8_t> pixels(row * static_cast<size_t>(height)), flipped(pixels.size());
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        for (size_t y = 0; y < static_cast<size_t>(height); ++y)  // OpenGL starts at the bottom
            std::copy_n(&pixels[(static_cast<size_t>(height) - 1 - y) * row], row, &flipped[y * row]);
        if (!write_png(path, width, height, flipped))
            return false;
        std::printf("Wrote %s (%dx%d)\n", path.c_str(), width, height);
        return true;
    }

private:
    GLFWwindow* window_ = nullptr;
};

}  // namespace

int run_gui(const Options& options)
{
    Window window(options);
    Gui    gui(options);

    if (!options.snapshot.empty()) {
        while (gui.loading()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            gui.update_elements();
        }
        for (int i = 0; i < 4; ++i)  // Dear ImGui needs a few frames to settle the layout
            window.render(gui);
        if (window.save_picture(options.snapshot))
            return 0;
        std::fprintf(stderr, "isscore: cannot write %s\n", options.snapshot.c_str());
        return 1;
    }

    // Some systems block the loop below while the window is being resized; redraw from here then.
    auto redraw = [&] {
        if (window.render(gui))
            glfwSwapBuffers(window.handle());
    };
    glfwSetWindowUserPointer(window.handle(), &redraw);
    glfwSetWindowRefreshCallback(window.handle(), [](GLFWwindow* w) {
        (*static_cast<decltype(redraw)*>(glfwGetWindowUserPointer(w)))();
    });
    // The clocks and the ISS move by themselves: 10 frames a second are enough for them. React
    // faster to the mouse and the keyboard.
    double drawn = 0.0;
    while (!glfwWindowShouldClose(window.handle()) && !gui.quit()) {
        const bool   input = !ImGui::GetCurrentContext()->InputEventsQueue.empty();
        const double wait  = drawn + (input ? 1.0 / 60.0 : 0.1) - glfwGetTime();
        if (wait > 0.0) {
            glfwWaitEventsTimeout(wait);
        } else {
            glfwPollEvents();
            drawn = glfwGetTime();
            redraw();
        }
    }
    if (gui.loading()) {
        // A download is still running in its own thread. Leave without waiting for it.
        glfwHideWindow(window.handle());
        std::fflush(nullptr);
        std::_Exit(0);
    }
    return 0;
}

}  // namespace iss
