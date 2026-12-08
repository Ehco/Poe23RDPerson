// On-Axis Application Adapter — see on_axis_adapter.hpp for the contract.
// This file performs no OS calls, owns no memory, and touches no game state.
// It is the ONLY place where desired camera framing becomes installer input.

#include "on_axis_adapter.hpp"

namespace on_axis {
namespace {

constexpr float kEps = 1e-6F;

bool all_finite(const Vec3f& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool valid_axis(const Vec3f& axis, float tolerance) {
    const float norm = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
    if (!std::isfinite(norm) || norm < kEps) {
        return false; // zero/null axis: nothing to project onto
    }
    return std::fabs(norm - 1.0F) <= tolerance;
}

ValidatedDelta fail(InvalidReason reason) {
    ValidatedDelta out; // zero delta by construction
    out.reason = reason;
    out.valid = false;
    return out;
}

} // namespace

ValidatedDelta ProjectAxisDelta(const DesiredCameraState& desired, const AdapterParams& p) {
    ValidatedDelta out;
    const float axis_delta = desired.desired_distance; // signed offset along p.axis
    out.dx = axis_delta * p.axis.x;
    out.dy = axis_delta * p.axis.y;
    out.dz = axis_delta * p.axis.z;
    if (!std::isfinite(out.dx) || !std::isfinite(out.dy) || !std::isfinite(out.dz)) {
        return fail(InvalidReason::NonFiniteDesired);
    }
    out.reason = InvalidReason::Ok;
    out.valid = true;
    return out;
}

ValidatedDelta ProjectAndValidate(const DesiredCameraState& desired,
                                  const Vec3f& axis,
                                  const AdapterParams& p,
                                  std::uint64_t tick_id,
                                  const ValidatedDelta& previous) {
    // Gate 1: axis sanity — the projection itself is illegal without it.
    if (!valid_axis(axis, p.axis_unit_tolerance)) {
        return fail(InvalidReason::NullAxis);
    }
    // Gate 2: NaN/Inf anywhere in the desired state. Checked first so unsafe
    // data is refused before any bookkeeping (tick tracking) happens.
    if (!all_finite(desired.player_pos) || !all_finite(desired.camera_pos) ||
        !std::isfinite(desired.desired_distance) || !std::isfinite(desired.delta_time)) {
        return fail(InvalidReason::NonFiniteDesired);
    }
    // Gate 3: no stale or replayed state. The tick ledger updates BEFORE any
    // freshness decision so a rejected frame cannot be replayed next tick.
    static std::uint64_t last_tick_id = 0;
    const bool replayed = tick_id != 0 && tick_id <= last_tick_id;
    if (tick_id != 0) {
        last_tick_id = tick_id;
    }
    if (replayed) {
        return fail(InvalidReason::StateStale); // duplicate or replayed tick
    }
    if (desired.delta_time <= 0.0F || desired.delta_time > p.stale_ticks) {
        return fail(InvalidReason::StateStale);
    }
    // Gate 4: bounds. The signed axis delta is the desired axis offset; the
    // installer's native camera sits at offset 0, so |delta| > max_delta or
    // any negative-magnitude interpretation outside [0, max_delta] is refused.
    const float delta_mag = std::fabs(desired.desired_distance);
    if (!std::isfinite(delta_mag) || delta_mag > p.max_delta) {
        return fail(InvalidReason::OutOfBounds);
    }
    // Gate 5: projection strictly along the axis (this also re-checks the
    // projected vector itself for finiteness).
    ValidatedDelta projected = ProjectAxisDelta(desired, p);
    if (!projected.valid) {
        return projected;
    }
    // Step limiting: ramp the delta magnitude toward the desired magnitude.
    const float prev_mag = std::sqrt(previous.dx * previous.dx + previous.dy * previous.dy +
                                     previous.dz * previous.dz);
    const float target_mag = delta_mag;
    const float step_budget = p.max_step_per_tick * desired.delta_time;
    if (step_budget <= 0.0F) {
        return fail(InvalidReason::StepRateExceeded);
    }
    float applied_mag;
    const float change = target_mag - prev_mag;
    if (std::fabs(change) < p.min_step) {
        applied_mag = target_mag; // small intent: snap to target (sub-min-step)
    } else if (std::fabs(change) > step_budget) {
        applied_mag = prev_mag + (change > 0.0F ? step_budget : -step_budget);
    } else {
        applied_mag = target_mag;
    }
    if (applied_mag < 0.0F) {
        applied_mag = 0.0F; // magnitude can never go negative
    }
    // Re-derive the delta strictly on-axis from the clamped magnitude, preserving
    // the sign of the requested offset (negative = pull back, engine convention).
    const float sign = desired.desired_distance < 0.0F ? -1.0F : 1.0F;
    ValidatedDelta out;
    out.dx = sign * applied_mag * p.axis.x;
    out.dy = sign * applied_mag * p.axis.y;
    out.dz = sign * applied_mag * p.axis.z;
    if (!std::isfinite(out.dx) || !std::isfinite(out.dy) || !std::isfinite(out.dz)) {
        return fail(InvalidReason::NonFiniteDesired);
    }
    out.reason = InvalidReason::Ok;
    out.valid = true;
    return out;
}

} // namespace on_axis
