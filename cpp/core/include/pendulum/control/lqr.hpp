#pragma once
// Linearisation at the upright and LQR seeding of the multi-loop PID gains (control/lqr_tuning.py).
#include <vector>

#include <Eigen/Dense>

#include "pendulum/control/multiloop.hpp"
#include "pendulum/physics/params.hpp"

namespace pendulum {

struct LQRWeights {
    double cart_position = 10.0;
    double angle = 100.0;
    double cart_velocity = 1.0;
    double angular_velocity = 1.0;
    double effort = 0.1;
};

struct Linearization {
    Eigen::MatrixXd A;           ///< ṡ ≈ A s + B u, cart states removed for a fixed base
    Eigen::MatrixXd B;           ///< column vector
    std::vector<int> kept;       ///< rows of A → indices in the full state
};

/// Central differences of the reference derivative at the upright (eps as in Python).
Linearization linearize(const PlantParams& plant, double eps = 1e-6);

struct LQRGain {
    Eigen::VectorXd K;           ///< u = −K s_kept
    std::vector<int> kept;
};
LQRGain lqrGain(const PlantParams& plant, const LQRWeights& weights = {});

/// How the controller is implemented: it samples every `sample_s`, holds its command for that long
/// (zero-order hold) and the actuator follows it with a first-order lag of `lag_s` (0 = ideal).
struct SeedTiming {
    double sample_s = 0.002;
    double lag_s = 0.005;
    /// Timing of a configuration: the controller rate and the actuator's time constant.
    static SeedTiming of(const ControllerConfig& controller, const ActuatorParams& actuator);
};

/// The gain K (u = −K s) must keep the sampled loop stable with this much more gain.
inline constexpr double kRequiredGainMargin = 1.6;

/// Largest factor g ≤ `cap` (grid steps of 5 %) for which the sampled loop with the gain g·K is
/// still stable together with every smaller factor down to 1; 1 when K itself is unstable.
/// Models the zero-order hold of the controller and the actuator lag (continuous-time LQR
/// ignores both, so its high gains can oscillate at the sample rate).
double sampledGainMargin(const Linearization& lin, const Eigen::VectorXd& K, const SeedTiming& timing,
                         double cap = 4.0);

struct RobustGain {
    LQRGain gain;
    double effort_scale = 1.0;   ///< the effort weight was multiplied by this (1 = design unchanged)
    double margin = 0.0;         ///< sampledGainMargin of the result
};
/// LQR gain whose sampled loop has at least `kRequiredGainMargin`: the effort weight is raised in steps
/// of 1.25 until it has (so a design that is fine as it is stays exactly the continuous LQR).
RobustGain robustLqrGain(const PlantParams& plant, const LQRWeights& weights, const SeedTiming& timing);

/// Multi-loop controller whose PD gains reproduce the LQR design: Kp = −σ K_pos, Kd = −σ K_vel
/// (σ = +1 direct, −1 reverse). Non-gain settings and Ki come from `base` when given.
ControllerConfig lqrController(const PlantParams& plant, const LQRWeights& weights = {},
                               const ControllerConfig* base = nullptr);

/// The same, designed for the implementation in `timing` (see robustLqrGain); nullptr = timing of
/// `base` / the default controller rate with the plant's actuator lag. `report` receives the margin
/// and how much the effort weight had to be raised.
ControllerConfig robustLqrController(const PlantParams& plant, const LQRWeights& weights = {},
                                     const ControllerConfig* base = nullptr, RobustGain* report = nullptr);

/// Direct action for a cart (drive towards the lean), reverse for a base motor.
ControlAction defaultAction(const PlantParams& plant);

}  // namespace pendulum
