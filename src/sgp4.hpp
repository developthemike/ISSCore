// The SGP4 orbit model: where a satellite is at a given time, from its mean elements.
//
// GP element sets only make sense together with this exact model, because they are fitted to it.
// This follows Vallado, Crawford, Hujsak and Kelso, "Revisiting Spacetrack Report #3" (AIAA
// 2006-6753), for satellites with a period below 225 minutes. That covers the ISS (93 minutes).
// Higher orbits need the deep-space terms, which are left out.
#pragma once

#include <optional>

#include "elements.hpp"
#include "vec3.hpp"

namespace iss {

class Sgp4 {
public:
    // Throws std::runtime_error if the orbital period is 225 minutes or more.
    explicit Sgp4(const Elements& elements);

    // State at `time` (UTC, seconds since 1970) in the TEME frame: z along the Earth's axis, x
    // towards the mean equinox. Empty if the model breaks down, which for the ISS only happens
    // far from the epoch, when the predicted orbit has decayed.
    std::optional<State> propagate(double time) const;

    const Elements& elements() const { return elements_; }

private:
    Elements elements_;

    // Epoch elements in radians, and radians per minute.
    double inclination_, raan_, arg_perigee_, mean_anomaly_, mean_motion_;

    // Constants of this orbit, with the names they have in the report's equations.
    bool   simple_drag_ = false;  // perigee below 220 km: drop the higher-order drag terms
    double con41_, x1mth2_, x7thm1_;
    double m_dot_, arg_perigee_dot_, node_dot_, node_drag_;
    double c1_, c4_, c5_ = 0.0, d2_ = 0.0, d3_ = 0.0, d4_ = 0.0;
    double t2_, t3_ = 0.0, t4_ = 0.0, t5_ = 0.0;
    double eta_, omega_drag_ = 0.0, m_drag_ = 0.0, delta_m0_ = 0.0, sin_m0_ = 0.0;
    double xl_periodic_, ay_periodic_;
};

}  // namespace iss
