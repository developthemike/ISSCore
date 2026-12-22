#include "time_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <numbers>
#include <stdexcept>

namespace iss {

double now_utc()
{
    const auto since_1970 = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration<double>(since_1970).count();
}

double utc_from_date(int year, int month, double day)
{
    using namespace std::chrono;
    const sys_days first = std::chrono::year{year} / month / 1;
    return (static_cast<double>(first.time_since_epoch().count()) + (day - 1.0)) * kSecondsPerDay;
}

bool parse_utc(const std::string& text, double& time)
{
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, used = 0;
    double second = 0.0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2d%n", &year, &month, &day, &used) != 3)
        return false;

    const char* rest = text.c_str() + used;
    if (*rest == 'T' || *rest == ' ') {
        if (std::sscanf(++rest, "%2d:%2d%n", &hour, &minute, &used) != 2)
            return false;
        rest += used;
        if (*rest == ':') {
            char* end = nullptr;
            second = std::strtod(rest + 1, &end);
            if (end == rest + 1)
                return false;
            rest = end;
        }
    }
    if (*rest == 'Z')
        ++rest;
    if (*rest != '\0')
        return false;

    const std::chrono::year_month_day date{std::chrono::year{year},
                                           std::chrono::month{static_cast<unsigned>(month)},
                                           std::chrono::day{static_cast<unsigned>(day)}};
    if (!date.ok() || hour < 0 || hour > 23 || minute < 0 || minute > 59 || !(second >= 0.0 && second < 61.0))
        return false;
    time = utc_from_date(year, month, day) + hour * 3600.0 + minute * 60.0 + second;
    return true;
}

namespace {

std::tm broken_down(double time, Zone zone)
{
    const auto whole = static_cast<std::time_t>(std::floor(time + 0.5));
    std::tm result{};
#ifdef _WIN32
    (zone == Zone::Utc ? gmtime_s : localtime_s)(&result, &whole);
#else
    (zone == Zone::Utc ? gmtime_r : localtime_r)(&whole, &result);
#endif
    return result;
}

}  // namespace

std::string format_time(double time, Zone zone, const char* format)
{
    const std::tm parts = broken_down(time, zone);
    char buffer[96];
    return std::string(buffer, std::strftime(buffer, sizeof buffer, format, &parts));
}

std::string zone_name(double time, Zone zone)
{
    if (zone == Zone::Utc)
        return "UTC";
#ifdef _MSC_VER
    // Here %Z is the zone's full name, such as "Eastern Standard Time". The time zone database
    // that comes with Windows 10 1903 and later has the abbreviation.
    try {
        const std::chrono::sys_seconds second{std::chrono::seconds{std::llround(time)}};
        return std::chrono::current_zone()->get_info(second).abbrev;
    } catch (const std::runtime_error&) {
        // The full name will have to do.
    }
#endif
    return format_time(time, zone, "%Z");
}

std::string format_age(double seconds)
{
    char buffer[32];
    if (std::abs(seconds) < 2.0 * kSecondsPerDay)
        std::snprintf(buffer, sizeof buffer, "%.1f h", seconds / 3600.0);
    else
        std::snprintf(buffer, sizeof buffer, "%.1f days", seconds / kSecondsPerDay);
    return buffer;
}

std::string format_countdown(double seconds)
{
    const long total = std::lround(std::max(0.0, seconds));
    char buffer[32];
    if (total >= 3600)
        std::snprintf(buffer, sizeof buffer, "%ld:%02ld:%02ld", total / 3600, total / 60 % 60, total % 60);
    else
        std::snprintf(buffer, sizeof buffer, "%02ld:%02ld", total / 60, total % 60);
    return buffer;
}

double sidereal_angle(double time)
{
    const double days      = time / kSecondsPerDay - 10957.5;  // since 2000-01-01 12:00
    const double centuries = days / 36525.0;
    const double seconds   = 67310.54841 + (876600.0 * 3600.0 + 8640184.812866) * centuries +
                           (0.093104 - 6.2e-6 * centuries) * centuries * centuries;
    const double turns = seconds / kSecondsPerDay;
    return (turns - std::floor(turns)) * 2.0 * std::numbers::pi;
}

}  // namespace iss
