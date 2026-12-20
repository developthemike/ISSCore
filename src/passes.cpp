#include "passes.hpp"

#include "time_utils.hpp"

namespace iss {

namespace {

constexpr double kSpeedOfLight = 299792.458;  // km/s

constexpr double kScanStep    = 30.0;    // seconds
constexpr double kPrecision   = 0.01;    // seconds
constexpr double kLongestPass = 1800.0;  // seconds; those of the ISS last about 11 minutes at most
constexpr double kSearchDays  = 10.0;

// The time of the maximum of `f`, which has exactly one between a and b.
template <typename F>
double find_maximum(const F& f, double a, double b)
{
    constexpr double kGolden = 0.6180339887498949;
    double x1 = b - kGolden * (b - a), x2 = a + kGolden * (b - a);
    double f1 = f(x1), f2 = f(x2);
    while (b - a > kPrecision) {
        if (f1 < f2) {
            a  = x1;
            x1 = x2, f1 = f2;
            x2 = a + kGolden * (b - a), f2 = f(x2);
        } else {
            b  = x2;
            x2 = x1, f2 = f1;
            x1 = b - kGolden * (b - a), f1 = f(x1);
        }
    }
    return 0.5 * (a + b);
}

// Walks from `peak`, where f is above `level`, in steps of `step` until f is below it, and
// returns the time of the crossing.
template <typename F>
double find_crossing(const F& f, double level, double peak, double step)
{
    double above = peak, below = peak + step;
    while (f(below) > level && std::abs(below - peak) < kLongestPass) {
        above = below;
        below += step;
    }
    while (std::abs(above - below) > kPrecision) {
        const double middle = 0.5 * (above + below);
        (f(middle) > level ? above : below) = middle;
    }
    return 0.5 * (above + below);
}

}  // namespace

std::optional<State> state_at(const Sgp4& orbit, double time)
{
    const std::optional<State> teme = orbit.propagate(time);
    if (!teme)
        return std::nullopt;
    return to_earth_fixed(*teme, time);
}

std::optional<Look> look_at(const Sgp4& orbit, const Observer& observer, double time)
{
    const std::optional<State> state = state_at(orbit, time);
    if (!state)
        return std::nullopt;
    return observer.look_at(*state);
}

std::optional<Geodetic> place_at(const Sgp4& orbit, double time)
{
    const std::optional<State> state = state_at(orbit, time);
    if (!state)
        return std::nullopt;
    return to_geodetic(state->position);
}

std::vector<Pass> find_passes(const Sgp4& orbit, const Observer& observer, double from, int count,
                              double min_elevation)
{
    const auto look = [&](double t) { return look_at(orbit, observer, t).value_or(Look{0.0, -90.0, 0.0, 0.0}); };
    const auto elevation = [&](double t) { return look(t).elevation; };

    // The elevation rises to one maximum per orbit. Looking for the maxima, rather than for times
    // when the ISS is up, finds passes that are shorter than the step too.
    std::vector<Pass> passes;
    double t      = from - kLongestPass;  // early enough for a pass already in progress
    double before = elevation(t - kScanStep), here = elevation(t);
    while (t < from + kSearchDays * kSecondsPerDay && static_cast<int>(passes.size()) < count) {
        const double after = elevation(t + kScanStep);
        if (here >= before && here > after) {
            const double peak = find_maximum(elevation, t - kScanStep, t + kScanStep);
            if (elevation(peak) > min_elevation) {
                const double aos = find_crossing(elevation, min_elevation, peak, -kScanStep);
                const double los = find_crossing(elevation, min_elevation, peak, kScanStep);
                if (los > from)
                    passes.push_back({{aos, look(aos)}, {peak, look(peak)}, {los, look(los)}});
            }
        }
        before = here;
        here   = after;
        t += kScanStep;
    }
    return passes;
}

double transmit_frequency(double nominal, double range_rate)
{
    return nominal / (1.0 - range_rate / kSpeedOfLight);
}

double receive_frequency(double nominal, double range_rate)
{
    return nominal / (1.0 + range_rate / kSpeedOfLight);
}

}  // namespace iss
