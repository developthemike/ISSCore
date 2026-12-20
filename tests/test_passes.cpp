#include "check.hpp"
#include "iss_sample.hpp"
#include "passes.hpp"
#include "time_utils.hpp"

using namespace iss;

namespace {

const double kStart = utc_from_date(2026, 12, 20.0) + 18 * 3600 + 34 * 60 + 45;

Sgp4 sample_orbit() { return Sgp4(parse_iss_elements(sample::kTle)); }

const Geodetic kHouston{29.5593, -95.0900, 0.014};
const Geodetic kWellington{-41.2866, 174.7756, 0.020};
const Geodetic kTromso{69.6492, 18.9553, 0.010};

struct Expected {
    const char* time;
    double      azimuth, elevation, range, range_rate;
};

void check_sighting(const Sighting& s, const Expected& e)
{
    double time = 0.0;
    CHECK(parse_utc(e.time, time));
    CHECK_NEAR(s.time, time, 0.5);
    CHECK_NEAR(s.look.azimuth, e.azimuth, 0.15);  // it turns by up to 1 degree per second at the peak
    CHECK_NEAR(s.look.elevation, e.elevation, 0.02);
    CHECK_NEAR(s.look.range, e.range, 2.0);
    CHECK_NEAR(s.look.range_rate, e.range_rate, 0.01);
}

}  // namespace

// The expected values come from Skyfield 1.55, an independent implementation, for the same
// elements. The tolerance in time covers UT1 - UTC, which Skyfield applies and this program does
// not (0.1 s).
TEST(passes_match_skyfield)
{
    const Sgp4 orbit = sample_orbit();

    const std::vector<Pass> houston = find_passes(orbit, Observer(kHouston), kStart, 4);
    CHECK(houston.size() == 4);
    check_sighting(houston.at(0).aos, {"2026-12-21T07:41:50.30", 202.94, 0.0, 2347.9, -6.6383});
    check_sighting(houston.at(0).peak, {"2026-12-21T07:47:03.05", 128.84, 30.38, 766.7, -0.0004});
    check_sighting(houston.at(0).los, {"2026-12-21T07:52:16.53", 54.85, 0.0, 2354.6, 6.6522});
    check_sighting(houston.at(1).aos, {"2026-12-21T09:18:53.11", 256.47, 0.0, 2352.7, -6.1473});
    check_sighting(houston.at(2).peak, {"2026-12-21T11:01:44.34", 340.03, 1.38, 2204.7, -0.0072});  // grazing
    check_sighting(houston.at(3).los, {"2026-12-21T14:22:10.94", 54.76, 0.0, 2340.6, 3.3118});

    const std::vector<Pass> wellington = find_passes(orbit, Observer(kWellington), kStart, 2);
    CHECK(wellington.size() == 2);
    check_sighting(wellington.at(1).aos, {"2026-12-21T03:56:29.48", 295.19, 0.0, 2365.1, -6.8138});
    check_sighting(wellington.at(1).peak, {"2026-12-21T04:01:56.23", 211.48, 53.27, 529.0, 0.0181});
    check_sighting(wellington.at(1).los, {"2026-12-21T04:07:28.10", 127.59, 0.0, 2399.5, 6.7971});

    const std::vector<Pass> tromso = find_passes(orbit, Observer(kTromso), kStart, 1);  // barely in reach
    CHECK(tromso.size() == 1);
    check_sighting(tromso.at(0).peak, {"2026-12-21T03:20:38.32", 158.14, 0.75, 2275.2, -0.0033});
}

TEST(a_pass_in_progress_comes_first)
{
    const Sgp4     orbit = sample_orbit();
    const Observer observer(kHouston);
    const Pass     pass = find_passes(orbit, observer, kStart, 1).at(0);
    for (const double t : {pass.aos.time + 1.0, pass.peak.time, pass.los.time - 1.0}) {
        const Pass again = find_passes(orbit, observer, t, 1).at(0);
        CHECK_NEAR(again.aos.time, pass.aos.time, 0.05);
        CHECK_NEAR(again.los.time, pass.los.time, 0.05);
    }
    CHECK(find_passes(orbit, observer, pass.los.time + 1.0, 1).at(0).aos.time > pass.los.time);
}

TEST(a_higher_minimum_elevation_shortens_and_drops_passes)
{
    const Sgp4              orbit = sample_orbit();
    const Observer          observer(kHouston);
    const std::vector<Pass> all = find_passes(orbit, observer, kStart, 10);
    std::vector<Pass>       expected;
    for (const Pass& p : all)
        if (p.peak.look.elevation > 15.0)
            expected.push_back(p);
    const std::vector<Pass> high = find_passes(orbit, observer, kStart, static_cast<int>(expected.size()), 15.0);
    CHECK(!expected.empty() && high.size() == expected.size());
    for (size_t i = 0; i < high.size(); ++i) {
        CHECK_NEAR(high[i].peak.time, expected[i].peak.time, 0.1);
        CHECK_NEAR(high[i].aos.look.elevation, 15.0, 0.01);
        CHECK_NEAR(high[i].los.look.elevation, 15.0, 0.01);
        CHECK(high[i].duration() < expected[i].duration());
    }
}

TEST(the_iss_never_rises_near_the_poles)
{
    const Sgp4 orbit = sample_orbit();
    CHECK(find_passes(orbit, Observer({78.22, 15.65, 0.0}), kStart, 1).empty());  // Svalbard
    CHECK(find_passes(orbit, Observer({-90.0, 0.0, 2.8}), kStart, 1).empty());
}

TEST(range_rate_is_the_slope_of_the_range)
{
    const Sgp4     orbit = sample_orbit();
    const Observer observer(kWellington);
    const Pass     pass = find_passes(orbit, observer, kStart, 2).at(1);
    for (double t = pass.aos.time; t < pass.los.time; t += 20.0) {
        const double slope = look_at(orbit, observer, t + 0.05)->range - look_at(orbit, observer, t - 0.05)->range;
        CHECK_NEAR(look_at(orbit, observer, t)->range_rate, slope / 0.1, 1e-4);
    }
}

TEST(doppler_correction_goes_the_right_way)
{
    // Coming closer: the ISS's signal arrives high, and ours must be sent low.
    CHECK(receive_frequency(437.800, -6.8) > 437.800);
    CHECK(transmit_frequency(145.990, -6.8) < 145.990);
    CHECK_NEAR(receive_frequency(437.800, 0.0), 437.800, 0.0);
    CHECK_NEAR(transmit_frequency(145.990, 0.0), 145.990, 0.0);
    // 6.8 km/s is 22.68 millionths of the speed of light.
    CHECK_NEAR((receive_frequency(437.800e6, -6.8) - 437.800e6), 9930.6, 0.5);
    CHECK_NEAR((transmit_frequency(145.990e6, -6.8) - 145.990e6), -3311.3, 0.5);
}

TEST(corrected_frequencies_arrive_as_intended)
{
    // Put the corrected signals through the Doppler effect itself.
    const double c = 299792.458;
    for (const double rate : {-7.2, -3.0, 0.0, 1.5, 7.2}) {
        const double at_the_iss = transmit_frequency(145.990e6, rate) * (1.0 - rate / c);  // moving receiver
        const double here       = 437.800e6 / (1.0 + rate / c);                            // moving source
        CHECK_NEAR(at_the_iss, 145.990e6, 1e-6);
        CHECK_NEAR(receive_frequency(437.800e6, rate), here, 1e-6);
    }
}
