#include "check.hpp"
#include "options.hpp"

#include <stdexcept>

using namespace iss;

namespace {

// The message of the error that `f` throws, or "" if it throws none.
template <typename F>
std::string error_of(const F& f)
{
    try {
        f();
        return "";
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
}

bool rejected(std::vector<std::string> args)
{
    return !error_of([&] { parse_options(args); }).empty();
}

}  // namespace

TEST(positions_are_parsed)
{
    CHECK_NEAR(parse_latitude("29.5593"), 29.5593, 0.0);
    CHECK_NEAR(parse_latitude("33.87S"), -33.87, 0.0);
    CHECK_NEAR(parse_latitude(" 33.87 n "), 33.87, 0.0);
    CHECK_NEAR(parse_longitude("-95.09"), -95.09, 0.0);
    CHECK_NEAR(parse_longitude("95.09W"), -95.09, 0.0);
    CHECK_NEAR(parse_longitude("264.91"), -95.09, 1e-12);
    CHECK_NEAR(parse_altitude("14"), 0.014, 1e-15);
    CHECK_NEAR(parse_altitude("14 m"), 0.014, 1e-15);
    CHECK_NEAR(parse_altitude("100ft"), 0.03048, 1e-15);
}

TEST(bad_positions_are_rejected)
{
    for (const char* text : {"", "north", "91", "-90.1", "29 33", "29.5W", "-29.5S", "nan", "inf", "29d33m"})
        CHECK(!error_of([&] { parse_latitude(text); }).empty());
    for (const char* text : {"", "-181", "361", "95N", "-95W"})
        CHECK(!error_of([&] { parse_longitude(text); }).empty());
    for (const char* text : {"", "high", "14km", "100000"})
        CHECK(!error_of([&] { parse_altitude(text); }).empty());
}

TEST(the_command_line_is_parsed)
{
    const Options o = parse_options({"--lat", "-33.87", "--lon", "151.21", "--alt", "58", "--passes", "5",
                                     "--min-elevation", "10", "--utc", "--tx", "145.99", "--rx", "437.8", "--time",
                                     "2026-12-24T18:00", "--no-gui", "--pass", "7", "--step", "10"});
    CHECK(o.place.has_value());
    CHECK_NEAR(o.place->latitude, -33.87, 0.0);
    CHECK_NEAR(o.place->longitude, 151.21, 0.0);
    CHECK_NEAR(o.place->altitude, 0.058, 1e-15);
    CHECK(o.passes == 7);  // enough to include the one asked for
    CHECK(o.pass == 7);
    CHECK_NEAR(o.min_elevation, 10.0, 0.0);
    CHECK(o.zone == Zone::Utc);
    CHECK_NEAR(o.radio.uplink, 145.99, 0.0);
    CHECK_NEAR(o.radio.downlink, 437.8, 0.0);
    CHECK(o.start.has_value());
    CHECK(o.text_only);
    CHECK_NEAR(o.step, 10.0, 0.0);
}

TEST(defaults_are_the_crew_voice_frequencies)
{
    const Options o = parse_options({"--lat", "1", "--lon", "2"});
    CHECK_NEAR(o.radio.uplink, 144.490, 0.0);
    CHECK_NEAR(o.radio.downlink, 145.800, 0.0);
    CHECK_NEAR(o.place->altitude, 0.0, 0.0);
    CHECK(!o.start.has_value());
    CHECK(!parse_options({}).place.has_value());  // the window asks for the place then
}

TEST(a_bad_command_line_is_rejected)
{
    CHECK(rejected({"--lat", "29"}));                             // no longitude
    CHECK(rejected({"--alt", "29"}));                             // no position
    CHECK(rejected({"--lat"}));                                   // no value
    CHECK(rejected({"--no-gui"}));                                // nowhere to predict for
    CHECK(rejected({"--lat", "1", "--lon", "2", "--frobnicate"}));
    CHECK(rejected({"--passes", "0"}));
    CHECK(rejected({"--passes", "2.5"}));
    CHECK(rejected({"--min-elevation", "90"}));
    CHECK(rejected({"--time", "tomorrow"}));
    CHECK(rejected({"--size", "100x100"}));
    CHECK(rejected({"--size", "1600x900x2"}));
    // The message names the option that is wrong.
    CHECK(error_of([] { parse_options({"--lat", "95"}); }) == "--lat: latitude must be between -90 and 90");
}
