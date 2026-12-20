#include "sgp4.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace iss {

namespace {

// WGS-72, the gravity model element sets are made with. (Positions relative to the ground use
// WGS-84 instead: see geodesy.cpp.)
constexpr double kMu          = 398600.8;  // km^3/s^2
constexpr double kEarthRadius = 6378.135;  // km
constexpr double kJ2          = 0.001082616;
constexpr double kJ3          = -0.00000253881;
constexpr double kJ4          = -0.00000165597;
constexpr double kJ3OverJ2    = kJ3 / kJ2;

constexpr double kPi      = std::numbers::pi;
constexpr double kTwoPi   = 2.0 * kPi;
constexpr double kRadians = kPi / 180.0;

// Square root of mu in Earth radii^1.5 per minute.
const double kXke = 60.0 / std::sqrt(kEarthRadius * kEarthRadius * kEarthRadius / kMu);

constexpr double sq(double x) { return x * x; }
constexpr double cube(double x) { return x * x * x; }

}  // namespace

Sgp4::Sgp4(const Elements& elements)
    : elements_(elements),
      inclination_(elements.inclination * kRadians),
      raan_(elements.raan * kRadians),
      arg_perigee_(elements.arg_perigee * kRadians),
      mean_anomaly_(elements.mean_anomaly * kRadians)
{
    const double e           = elements.eccentricity;
    const double bstar       = elements.bstar;
    const double kozai       = elements.mean_motion * kTwoPi / 1440.0;  // radians per minute
    const double cos_i       = std::cos(inclination_);
    const double sin_i       = std::sin(inclination_);
    const double cos_i2      = sq(cos_i);
    const double cos_i4      = sq(cos_i2);
    const double beta2       = 1.0 - sq(e);
    const double beta        = std::sqrt(beta2);

    // The published mean motion follows Kozai's definition; the model uses Brouwer's.
    const double a1    = std::pow(kXke / kozai, 2.0 / 3.0);
    const double d1    = 0.75 * kJ2 * (3.0 * cos_i2 - 1.0) / (beta * beta2);
    double       delta = d1 / sq(a1);
    const double a2    = a1 * (1.0 - sq(delta) - delta * (1.0 / 3.0 + 134.0 * sq(delta) / 81.0));
    delta              = d1 / sq(a2);
    mean_motion_       = kozai / (1.0 + delta);
    if (kTwoPi / mean_motion_ >= 225.0)
        throw std::runtime_error("orbits with a period of 225 minutes or more are not supported");

    const double a       = std::pow(kXke / mean_motion_, 2.0 / 3.0);  // Earth radii
    const double p       = a * beta2;
    const double con42   = 1.0 - 5.0 * cos_i2;
    con41_               = -con42 - 2.0 * cos_i2;
    x1mth2_              = 1.0 - cos_i2;
    x7thm1_              = 7.0 * cos_i2 - 1.0;

    // Atmospheric density parameters, adjusted for a low perigee.
    const double perigee = (a * (1.0 - e) - 1.0) * kEarthRadius;  // height in km
    simple_drag_         = perigee < 220.0;
    double s_height      = 78.0;
    if (perigee < 156.0)
        s_height = perigee < 98.0 ? 20.0 : perigee - 78.0;
    const double qoms24 = sq(sq((120.0 - s_height) / kEarthRadius));
    const double s      = s_height / kEarthRadius + 1.0;

    const double tsi    = 1.0 / (a - s);
    eta_                = a * e * tsi;
    const double eta2   = sq(eta_);
    const double eeta   = e * eta_;
    const double psi2   = std::abs(1.0 - eta2);
    const double coef   = qoms24 * sq(sq(tsi));
    const double coef1  = coef / std::pow(psi2, 3.5);
    const double c2     = coef1 * mean_motion_ *
                      (a * (1.0 + 1.5 * eta2 + eeta * (4.0 + eta2)) +
                       0.375 * kJ2 * tsi / psi2 * con41_ * (8.0 + 3.0 * eta2 * (8.0 + eta2)));
    c1_                 = bstar * c2;
    const double c3     = e > 1.0e-4 ? -2.0 * coef * tsi * kJ3OverJ2 * mean_motion_ * sin_i / e : 0.0;
    c4_ = 2.0 * mean_motion_ * coef1 * a * beta2 *
          (eta_ * (2.0 + 0.5 * eta2) + e * (0.5 + 2.0 * eta2) -
           kJ2 * tsi / (a * psi2) *
               (-3.0 * con41_ * (1.0 - 2.0 * eeta + eta2 * (1.5 - 0.5 * eeta)) +
                0.75 * x1mth2_ * (2.0 * eta2 - eeta * (1.0 + eta2)) * std::cos(2.0 * arg_perigee_)));

    // Secular rates due to the Earth's oblateness.
    const double t1 = 1.5 * kJ2 / sq(p) * mean_motion_;
    const double t2 = 0.5 * t1 * kJ2 / sq(p);
    const double t3 = -0.46875 * kJ4 / sq(sq(p)) * mean_motion_;
    m_dot_ = mean_motion_ + 0.5 * t1 * beta * con41_ +
             0.0625 * t2 * beta * (13.0 - 78.0 * cos_i2 + 137.0 * cos_i4);
    arg_perigee_dot_ = -0.5 * t1 * con42 + 0.0625 * t2 * (7.0 - 114.0 * cos_i2 + 395.0 * cos_i4) +
                       t3 * (3.0 - 36.0 * cos_i2 + 49.0 * cos_i4);
    const double node1 = -t1 * cos_i;
    node_dot_  = node1 + (0.5 * t2 * (4.0 - 19.0 * cos_i2) + 2.0 * t3 * (3.0 - 7.0 * cos_i2)) * cos_i;
    node_drag_ = 3.5 * beta2 * node1 * c1_;
    t2_        = 1.5 * c1_;

    // Long-period periodic terms. The divisor is kept away from zero for an inclination of 180.
    const double one_plus_cos = std::abs(1.0 + cos_i) > 1.5e-12 ? 1.0 + cos_i : 1.5e-12;
    xl_periodic_              = -0.25 * kJ3OverJ2 * sin_i * (3.0 + 5.0 * cos_i) / one_plus_cos;
    ay_periodic_              = -0.5 * kJ3OverJ2 * sin_i;

    if (simple_drag_)
        return;

    c5_         = 2.0 * coef1 * a * beta2 * (1.0 + 2.75 * (eta2 + eeta) + eeta * eta2);
    omega_drag_ = bstar * c3 * std::cos(arg_perigee_);
    m_drag_     = e > 1.0e-4 ? -2.0 / 3.0 * coef * bstar / eeta : 0.0;
    delta_m0_   = cube(1.0 + eta_ * std::cos(mean_anomaly_));
    sin_m0_     = std::sin(mean_anomaly_);

    const double c1_2 = sq(c1_);
    d2_               = 4.0 * a * tsi * c1_2;
    const double t    = d2_ * tsi * c1_ / 3.0;
    d3_               = (17.0 * a + s) * t;
    d4_               = 0.5 * t * a * tsi * (221.0 * a + 31.0 * s) * c1_;
    t3_               = d2_ + 2.0 * c1_2;
    t4_               = 0.25 * (3.0 * d3_ + c1_ * (12.0 * d2_ + 10.0 * c1_2));
    t5_ = 0.2 * (3.0 * d4_ + 12.0 * c1_ * d3_ + 6.0 * sq(d2_) + 15.0 * c1_2 * (2.0 * d2_ + c1_2));
}

std::optional<State> Sgp4::propagate(double time) const
{
    const double t  = (time - elements_.epoch) / 60.0;  // minutes since the epoch
    const double t2 = t * t;

    // Secular effects of gravity and drag.
    const double m_gravity  = mean_anomaly_ + m_dot_ * t;
    const double om_gravity = arg_perigee_ + arg_perigee_dot_ * t;
    const double node       = raan_ + node_dot_ * t + node_drag_ * t2;
    double m      = m_gravity;
    double omega  = om_gravity;
    double a_drag = 1.0 - c1_ * t;
    double e_drag = elements_.bstar * c4_ * t;
    double l_drag = t2_ * t2;
    if (!simple_drag_) {
        const double shift = omega_drag_ * t + m_drag_ * (cube(1.0 + eta_ * std::cos(m_gravity)) - delta_m0_);
        m      = m_gravity + shift;
        omega  = om_gravity - shift;
        a_drag -= t2 * (d2_ + t * (d3_ + t * d4_));
        e_drag += elements_.bstar * c5_ * (std::sin(m) - sin_m0_);
        l_drag += t2 * t * (t3_ + t * (t4_ + t * t5_));
    }

    const double a = std::pow(kXke / mean_motion_, 2.0 / 3.0) * sq(a_drag);
    const double n = kXke / std::pow(a, 1.5);
    double       e = elements_.eccentricity - e_drag;
    if (!(e < 1.0) || e < -0.001 || !(a_drag > 0.0))
        return std::nullopt;
    e = std::max(e, 1.0e-6);
    const double m_l = m + mean_motion_ * l_drag;

    // Long-period periodics.
    const double axn = e * std::cos(omega);
    const double r   = 1.0 / (a * (1.0 - sq(e)));
    const double ayn = e * std::sin(omega) + r * ay_periodic_;
    const double u0  = std::fmod(m_l + omega + r * xl_periodic_ * axn, kTwoPi);

    // Kepler's equation, by Newton's method.
    double ep = u0, sin_ep = 0.0, cos_ep = 0.0;
    for (int i = 0; i < 10; ++i) {
        sin_ep = std::sin(ep);
        cos_ep = std::cos(ep);
        double step = (u0 - ayn * cos_ep + axn * sin_ep - ep) / (1.0 - cos_ep * axn - sin_ep * ayn);
        step        = std::clamp(step, -0.95, 0.95);
        ep += step;
        if (std::abs(step) < 1.0e-12)
            break;
    }

    // Short-period periodics.
    const double e_cos = axn * cos_ep + ayn * sin_ep;
    const double e_sin = axn * sin_ep - ayn * cos_ep;
    const double el2   = sq(axn) + sq(ayn);
    const double pl    = a * (1.0 - el2);
    if (!(pl > 0.0))
        return std::nullopt;
    const double radius  = a * (1.0 - e_cos);
    const double r_dot   = std::sqrt(a) * e_sin / radius;
    const double rv_dot  = std::sqrt(pl) / radius;
    const double beta_l  = std::sqrt(1.0 - el2);
    const double w       = e_sin / (1.0 + beta_l);
    const double sin_u   = a / radius * (sin_ep - ayn - axn * w);
    const double cos_u   = a / radius * (cos_ep - axn + ayn * w);
    const double sin_2u  = 2.0 * cos_u * sin_u;
    const double cos_2u  = 1.0 - 2.0 * sq(sin_u);
    const double k1      = 0.5 * kJ2 / pl;
    const double k2      = k1 / pl;
    const double cos_i   = std::cos(inclination_);
    const double sin_i   = std::sin(inclination_);

    const double r_k     = radius * (1.0 - 1.5 * k2 * beta_l * con41_) + 0.5 * k1 * x1mth2_ * cos_2u;
    const double u_k     = std::atan2(sin_u, cos_u) - 0.25 * k2 * x7thm1_ * sin_2u;
    const double node_k  = node + 1.5 * k2 * cos_i * sin_2u;
    const double i_k     = inclination_ + 1.5 * k2 * cos_i * sin_i * cos_2u;
    const double r_dot_k = r_dot - n * k1 * x1mth2_ * sin_2u / kXke;
    const double rv_dot_k = rv_dot + n * k1 * (x1mth2_ * cos_2u + 1.5 * con41_) / kXke;
    if (r_k < 1.0)
        return std::nullopt;  // below the ground: decayed

    const double su = std::sin(u_k), cu = std::cos(u_k);
    const double sn = std::sin(node_k), cn = std::cos(node_k);
    const double si = std::sin(i_k), ci = std::cos(i_k);
    const Vec3 towards{-sn * ci * su + cn * cu, cn * ci * su + sn * cu, si * su};  // radially outwards
    const Vec3 along{-sn * ci * cu - cn * su, cn * ci * cu - sn * su, si * cu};    // direction of motion

    const double km_per_s = kEarthRadius * kXke / 60.0;
    return State{(r_k * kEarthRadius) * towards,
                 km_per_s * (r_dot_k * towards + rv_dot_k * along)};
}

}  // namespace iss
