// Dates, times and the Earth's rotation angle.
//
// Everywhere in this program a time is a double: seconds since 1970-01-01 00:00 UTC (Unix time),
// which resolves to better than a microsecond.
#pragma once

#include <string>

namespace iss {

inline constexpr double kSecondsPerDay = 86400.0;

// The time now, from the system clock.
double now_utc();

// Seconds since 1970 of a UTC date. `day` may have a fraction and may run past the end of the
// month, so (2026, 1, 354.5) is noon on day 354 of 2026, the way element sets count days.
double utc_from_date(int year, int month, double day);

// Parses "2026-12-20", "2026-12-20T18:34" or "2026-12-20 18:34:45.5", with or without a final
// "Z". Always UTC. Returns false if the text is not a valid date and time.
bool parse_utc(const std::string& text, double& time);

enum class Zone { Utc, Local };

// strftime() in UTC or in the computer's time zone. Rounds to the nearest second.
std::string format_time(double time, Zone zone, const char* format);

// The zone's abbreviation at that time: "UTC", "EST", "CEST". For zones that Windows has none for
// it is like "GMT+2" there.
std::string zone_name(double time, Zone zone);

// "8.6 h" or "12.3 days"
std::string format_age(double seconds);

// "1:02:03" or "04:05" (hours are left out when zero)
std::string format_countdown(double seconds);

// Greenwich mean sidereal time (IAU 1982) in radians, 0 to 2 pi: the angle the Earth has turned
// through relative to the frame SGP4 works in. UTC stands in for UT1; they are kept within
// 0.9 s of each other, and are currently much closer.
double sidereal_angle(double time);

}  // namespace iss
