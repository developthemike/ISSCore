// When the ISS is above an observer's horizon, and what the Doppler effect does to its signals.
#pragma once

#include <optional>
#include <vector>

#include "geodesy.hpp"
#include "sgp4.hpp"

namespace iss {

// The satellite's Earth-fixed state, its direction from an observer, and the place it is over
// (with its altitude). Empty when the orbit model cannot tell: see Sgp4::propagate().
std::optional<State>    state_at(const Sgp4& orbit, double time);
std::optional<Look>     look_at(const Sgp4& orbit, const Observer& observer, double time);
std::optional<Geodetic> place_at(const Sgp4& orbit, double time);

struct Sighting {
    double time = 0.0;
    Look   look;
};

// One flight over the observer.
struct Pass {
    Sighting aos;   // acquisition of signal: it rises above the minimum elevation
    Sighting peak;  // highest point
    Sighting los;   // loss of signal: it sinks below the minimum elevation
    double   duration() const { return los.time - aos.time; }
};

// The next `count` passes that end after `from`; the first may already be in progress. Returns
// fewer if there are not that many within 10 days, or none at places the ISS never reaches.
std::vector<Pass> find_passes(const Sgp4& orbit, const Observer& observer, double from, int count,
                              double min_elevation = 0.0);

// Doppler correction, in whatever unit `nominal` has. `range_rate` is Look::range_rate.
//
// transmit_frequency(): what to send, so that it arrives at the ISS as `nominal`.
// receive_frequency():  where to listen for what the ISS sends on `nominal`.
double transmit_frequency(double nominal, double range_rate);
double receive_frequency(double nominal, double range_rate);

}  // namespace iss
