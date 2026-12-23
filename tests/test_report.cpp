#include "check.hpp"
#include "iss_sample.hpp"
#include "report.hpp"

#include <sstream>

using namespace iss;

namespace {

const double kStart = utc_from_date(2026, 12, 20.0) + 18 * 3600 + 34 * 60 + 45;

struct Fixture {
    LoadedElements    source{parse_iss_elements(sample::kCsv), "CelesTrak", ""};
    Sgp4              orbit{source.elements};
    Observer          observer{Geodetic{29.5593, -95.0900, 0.014}};
    std::vector<Pass> passes = find_passes(orbit, observer, kStart, 3);
};

std::vector<std::string> lines_of(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream       stream(text);
    for (std::string line; std::getline(stream, line);)
        lines.push_back(line);
    return lines;
}

}  // namespace

TEST(the_pass_list_has_one_line_per_pass)
{
    const Fixture                  f;
    const std::vector<std::string> lines = lines_of(pass_list(f.passes, Zone::Utc));
    CHECK(lines.size() == 4);
    CHECK(lines.at(1) == "  1  Mon 21 Dec  07:41:50  203  07:47:03  129  30  07:52:17   55   10:26");
    for (const std::string& line : lines)
        CHECK(line.size() <= 80);
}

TEST(the_tuning_table_covers_the_pass)
{
    const Fixture                  f;
    const Radio                    repeater{145.990, 437.800};
    const std::string              text  = tuning_table(f.passes.at(0), 1, f.orbit, f.observer, repeater, 60.0, Zone::Utc);
    const std::vector<std::string> lines = lines_of(text);
    // A title, a blank line, the header, AOS, the 11 whole minutes 07:42 to 07:52, the peak, LOS.
    CHECK(lines.size() == 17);
    CHECK(lines.at(3) == "  07:41:50  203   0      2349      145.9868   -3.2     437.8097   +9.7  AOS");
    CHECK(lines.back() == "  07:52:17   55   0      2355      145.9932   +3.2     437.7903   -9.7  LOS");
    CHECK(text.find("highest") != std::string::npos);
    CHECK(text.find("-0.0") == std::string::npos);
}

TEST(a_pass_is_exported_as_json)
{
    const Fixture                  f;
    const std::vector<std::string> lines = lines_of(tuning_json(f.passes.at(0), f.orbit, f.observer, {145.990, 437.800}, 60.0));
    // 7 lines before the points and 2 after them; the points are the 14 rows of the tuning table.
    CHECK(lines.size() == 23);
    CHECK(lines.at(1) == "  \"latitude_deg\": 29.559300,");
    CHECK(lines.at(5) == "  \"downlink_mhz\": 437.8000,");
    CHECK(lines.at(7) == "    {\"time\": \"2026-12-21T07:41:50Z\", \"az_deg\": 202.9, \"el_deg\": 0.0, "
                         "\"transmit_mhz\": 145.9868, \"receive_mhz\": 437.8097},");
    CHECK(lines.at(20).back() == '}');  // no comma after the last point
    CHECK(lines.back() == "}");
}

TEST(tuning_moments_are_in_order_and_inside_the_pass)
{
    const Fixture               f;
    const Pass&                 pass = f.passes.at(0);
    const std::vector<Sighting> all  = tuning_moments(pass, f.orbit, f.observer, 30.0);
    CHECK(all.front().time == pass.aos.time);
    CHECK(all.back().time == pass.los.time);
    for (size_t i = 1; i < all.size(); ++i)
        CHECK(all[i].time > all[i - 1].time && all[i].time - all[i - 1].time <= 30.0);
}

TEST(the_status_shows_place_and_age)
{
    const Fixture     f;
    const std::string text = status_report(f.source, f.orbit, f.observer, kStart, Zone::Utc);
    CHECK(text.find("29.5593 N, 95.0900 W, 14 m") != std::string::npos);
    CHECK(text.find("EL29kn") != std::string::npos);
    CHECK(text.find("17.2 S, 77.4 W, 419 km") != std::string::npos);  // Skyfield: 17.1628 S, 77.3744 W, 418.542 km
    CHECK(text.find("below your horizon") != std::string::npos);
    CHECK(text.find("8.6 h old") != std::string::npos);
}
