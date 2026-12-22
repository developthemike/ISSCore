#include "check.hpp"
#include "time_utils.hpp"

#include <numbers>

using namespace iss;

TEST(dates_convert_to_unix_time)
{
    CHECK_NEAR(utc_from_date(1970, 1, 1.0), 0.0, 0.0);
    CHECK_NEAR(utc_from_date(2000, 1, 1.5), 946728000.0, 0.0);
    CHECK_NEAR(utc_from_date(2026, 1, 354.5), utc_from_date(2026, 12, 20.5), 0.0);  // day of the year
    CHECK_NEAR(utc_from_date(2028, 1, 366.0), utc_from_date(2028, 12, 31.0), 0.0);  // leap year
}

TEST(utc_text_is_parsed)
{
    const double noon = utc_from_date(2026, 12, 24.5);
    double       t    = 0.0;
    CHECK(parse_utc("2026-12-24T12:00", t) && t == noon);
    CHECK(parse_utc("2026-12-24 12:00:00Z", t) && t == noon);
    CHECK(parse_utc("2026-12-24", t) && t == noon - 43200.0);
    CHECK(parse_utc("2026-12-20T09:58:30.321408", t));
    CHECK_NEAR(t, 1797760710.321408, 1e-6);
}

TEST(bad_utc_text_is_rejected)
{
    double t = 0.0;
    for (const char* text : {"", "now", "2026-13-01", "2026-02-29", "2026-12-24T24:00", "2026-12-24T12:60",
                             "2026-12-24T12", "2026-12-24T12:00:99", "2026-12-24T12:00 EST", "2026-12-24x"})
        CHECK(!parse_utc(text, t));
}

TEST(times_are_formatted)
{
    const double t = utc_from_date(2026, 12, 20.0) + 18 * 3600 + 34 * 60 + 45.4;
    CHECK(format_time(t, Zone::Utc, "%a %d %b %Y %H:%M:%S") == "Sun 20 Dec 2026 18:34:45");
    CHECK(format_time(t + 0.2, Zone::Utc, "%H:%M:%S") == "18:34:46");  // rounds
    CHECK(zone_name(t, Zone::Utc) == "UTC");
    CHECK(format_countdown(65.0) == "01:05");
    CHECK(format_countdown(3723.0) == "1:02:03");
    CHECK(format_countdown(-5.0) == "00:00");
    CHECK(format_age(8.6 * 3600.0) == "8.6 h");
    CHECK(format_age(12.3 * 86400.0) == "12.3 days");
}

TEST(the_local_zone_has_a_short_name)
{
    // Which one depends on the computer, but it must fit into the window: not "Eastern Standard Time".
    for (const int month : {1, 7}) {
        const std::string name = zone_name(utc_from_date(2026, month, 1.0), Zone::Local);
        CHECK(!name.empty() && name.size() <= 12);
    }
}

TEST(sidereal_angle_matches_references)
{
    const double degrees = 180.0 / std::numbers::pi;
    // Vallado, Fundamentals of Astrodynamics, example 3-5; and Skyfield.
    CHECK_NEAR(sidereal_angle(utc_from_date(1992, 8, 20.0) + 12 * 3600 + 14 * 60) * degrees, 152.578788, 2e-6);
    CHECK_NEAR(sidereal_angle(utc_from_date(2026, 12, 20.0) + 18 * 3600 + 34 * 60 + 45) * degrees, 8.044902, 2e-6);
}
