#pragma once

// On-Axis Application Adapter — the single boundary between the pure camera
// math/state layer (camera_core) and the game's installer hook.
//
// ARCHITECTURAL RULE (enforced here, not just documented):
//   camera_core (CameraController / DualRayAim / math_types) computes desired
//   framing, orbit/shoulder intent, damping and collision. It never touches game
//   memory. The installer stub accepts displacement ONLY along the engine's fixed
//   view axis; any off-axis delta causes an access violation (0xC0000005, observed
//   live on build 0.5.5h). All projection, validation, clamping and fail-safe
//   decisions happen in THIS file, and its output is the sole legal input to the
//   installer:
//
//       on_axis::ValidatedDelta d =
//           on_axis::ProjectAndValidate(desired, axis, params, tick_id, previous);
//       if (d.valid) installer_stub_set_delta(d.xyz());  // the ONLY memory write
//       else         /* fail safe: emit zero delta, never write */;
//
// This header includes <cmath> and <cstdint> only — no OS, game or engine-core
// dependency.

#include <cmath>
#include <cstdint>

namespace on_axis {

struct Vec3f {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

// Everything the adapter needs about the engine's installer boundary.
struct AdapterParams {
    Vec3f axis;                   // engine fixed view axis (unit length)
    float native_distance;        // engine camera distance at delta = 0 (e.g. 150)
    float max_delta;              // |delta| ceiling for |axis_delta|
    float min_step;               // minimum |delta| change per tick (0 = instant)
    float max_step_per_tick;      // |delta| change rate cap, world units per second
    float stale_ticks;            // delta_time age after which state is stale
    float axis_unit_tolerance;    // |1 - |axis|| accepted for the axis vector
};

// What the pure math layer hands over. tick_id identifies the producing tick;
// delta_time is the core's frame delta. Validity of the state itself is
// re-checked by the adapter — the core is trusted for math, never for safety.
struct DesiredCameraState {
    Vec3f player_pos;             // character/anchor position (must be finite)
    Vec3f camera_pos;             // damped desired camera position (must be finite)
    float desired_distance = 0.0F;  // signed axis offset; negative pulls back
                                    // (engine convention: delta = offset * axis)
    float delta_time = 0.0F;       // seconds since the previous call
    std::uint64_t tick_id = 0;     // strictly increasing; duplicates rejected
};

// Why the adapter refused. Any nonzero value means the delta is (0,0,0,0)
// and the installer slot keeps / returns to the native camera.
enum class InvalidReason : std::uint32_t {
    Ok = 0,
    NullAxis,             // axis pointer null / axis vector all-zero
    AxisNotUnit,          // axis not unit length within tolerance
    NonFiniteDesired,     // NaN/Inf in player_pos / camera_pos / distance / dt
    StateStale,           // tick_id not advanced, or delta_time exceeds stale_ticks
    OutOfBounds,          // desired axis delta outside [0, max_delta]
    StepRateExceeded,     // clamp engaged but change rate still illegal
};

// The result passed onward to the installer stub. valid == false implies the
// zero delta; the zero delta is ALWAYS safe (native camera).
struct ValidatedDelta {
    float dx = 0.0F;
    float dy = 0.0F;
    float dz = 0.0F;
    InvalidReason reason = InvalidReason::NullAxis;
    bool valid = false;

    void xyz(float out[3]) const {
        out[0] = dx;
        out[1] = dy;
        out[2] = dz;
    }
};

// Pure projection (no clamping/failsafe): signed axis delta for a desired boom
// length. delta < 0 pulls the camera back along the view axis, matching the
// installer's engine-native convention (delta = -distance * axis).
ValidatedDelta ProjectAxisDelta(const DesiredCameraState& desired, const AdapterParams& p);

// The boundary function. Runs every gate in order (fail safe on first failure),
// then rate-limits the delta. Returns the validated delta; on any failure
// returns zero delta with the reason set. `previous` is the last delta handed
// to the installer (for step-rate limiting); pass the zero delta for the first
// call after install.
ValidatedDelta ProjectAndValidate(const DesiredCameraState& desired,
                                  const Vec3f& axis,
                                  const AdapterParams& p,
                                  std::uint64_t tick_id,
                                  const ValidatedDelta& previous);

} // namespace on_axis
