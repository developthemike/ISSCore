// The predictions as plain text, for terminals and files.
#pragma once

#include <string>
#include <vector>

#include "element_source.hpp"
#include "passes.hpp"
#include "time_utils.hpp"

namespace iss {

// The two frequencies in MHz as the ISS uses them, before any Doppler correction. The defaults
// are for voice contacts with the crew from the Americas, the Pacific and southern Asia.
struct Radio {
    double uplink   = 144.490;  // the ISS listens here
    double downlink = 145.800;  // and transmits here
};

// Where the ISS's FM repeater listens. It only opens for signals with a 67 Hz tone.
inline constexpr double kRepeaterUplink = 145.990;

// The elements this far from their epoch, in seconds, no longer give good pass times.
inline constexpr double kStaleAge = 7.0 * kSecondsPerDay;

// How far a corrected frequency is from the nominal one, in kHz and rounded to 0.1 for display.
double shift_khz(double corrected_mhz, double nominal_mhz);

// Where the observer and the ISS are now, and how old the orbital elements are.
std::string status_report(const LoadedElements& source, const Sgp4& orbit, const Observer& observer, double now,
                          Zone zone);

// One line per pass.
std::string pass_list(const std::vector<Pass>& passes, Zone zone);

// The frequencies to use through a pass, every `step` seconds and at its three main moments.
std::string tuning_table(const Pass& pass, int number, const Sgp4& orbit, const Observer& observer,
                         const Radio& radio, double step, Zone zone);

// The same moments and frequencies as JSON, for other programs. Times are UTC.
std::string tuning_json(const Pass& pass, const Sgp4& orbit, const Observer& observer, const Radio& radio, double step);

// The moments a tuning table lists: AOS, whole multiples of `step` after midnight UTC, the peak
// and LOS.
std::vector<Sighting> tuning_moments(const Pass& pass, const Sgp4& orbit, const Observer& observer, double step);

}  // namespace iss
