#pragma once

#include "camera_memory_model.h"

#include <cstddef>
#include <cstdint>

namespace poe2tpc
{
// The game's own description of its camera, read from WorldData — ported from the
// PoEformance workbench (imm0r/PoEformance2), whose schema (schema/poe2.offsets.json,
// 0.5.5 re-based 2026-09-11) settled the block by measurement across nineteen
// recordings from five launches:
//
//   FrustumCorners  +0xAC   eight vec3 in WORLD units: the corners of the view volume
//   FrustumPlanes   +0x10C  six planes at stride 0x10 — a unit INWARD normal (3 floats)
//                           then the plane's distance; a point is inside when
//                           n.p + d >= 0 for all six. Planes 4 and 5 are the near and
//                           far pair; plane 4's normal is the view direction, which
//                           reads the same in every recording: the game's camera is
//                           fixed in orientation.
//   W2SMatrix       +0x1A0  world-to-screen, column-major: clip.i is the dot of
//                           (x, y, z, 1) with column i — x from {0,4,8,12},
//                           y from {1,5,9,13}, w from {3,7,11,15}.
//
// The game rewrites the whole block every frame (the workbench's frustum recording:
// 669 stored reads, 669 distinct values, changing exactly as the matrix does).
//
// WHY A WITNESS: this runtime's camera logic is built on ONE description of the
// camera — the config-named fields the scanner finds and the rig writes. The
// workbench proved a second, independent one: eight corners that fit six planes to
// the float, and a matrix that sends those same corners to the edges of normalised
// device space. Two descriptions of one camera, read from two places, agreeing to
// the float is a drift alarm no value window can be — a matrix that has moved four
// bytes does not agree at all. The block costs one contiguous read and four cheap
// invariants, once per camera generation.
//
// The runtime reaches WorldData through the same pinned GameState chain the rig
// camera resolves through (module+RVA -> GameState -> +0x18 -> -0x10 -> InGameState
// -> +0x368 -> WorldData), so the witness needs no second chain and no new pin.

inline constexpr std::size_t witness_plane_count = 6;
inline constexpr std::size_t witness_corner_count = 8;
inline constexpr std::size_t witness_matrix_floats = 16;

// Measured tolerances, ported from the workbench (CameraFrustum.cs and its tests):
inline constexpr float witness_unit_normal_epsilon = 1e-3F;  // |‖n‖ − 1| the read gate allows
inline constexpr float witness_on_plane_epsilon = 1.0F;      // world units within which a corner "lies on" a plane
inline constexpr int witness_min_planes_on_corner = 3;       // a corner of the view volume fits exactly three faces
inline constexpr double witness_agreement_tolerance = 0.5;   // the measured gap: honest median 8.5e-6 (worst 6.4e-2,
                                                             // which is read-to-read tearing), most forgiving wrong
                                                             // reading 52.3 — anything between ~0.1 and 10 separates

// The block's offsets inside WorldData. Valid when every offset is non-zero and
// 4-byte aligned, ordered corners < planes < matrix, the six planes fit before the
// matrix, and matrix + 64 stays inside the guard window (the same sanity bound
// CameraLayout uses for the camera object).
struct WorldWitnessLayout
{
    std::uintptr_t corners{0xAC};
    std::uintptr_t planes{0x10C};
    std::uintptr_t plane_stride{0x10};
    std::uintptr_t matrix{0x1A0};
    std::uintptr_t guard_max{0x4000};

    [[nodiscard]] bool valid() const noexcept
    {
        if (corners == 0 || planes == 0 || plane_stride == 0 || matrix == 0)
        {
            return false;
        }
        if ((corners & 0x3) != 0 || (planes & 0x3) != 0 || (plane_stride & 0x3) != 0 || (matrix & 0x3) != 0)
        {
            return false;
        }
        if (plane_stride < 16 || corners >= planes || planes >= matrix)
        {
            return false;
        }
        if (planes + (witness_plane_count - 1) * plane_stride + 16 > matrix)
        {
            return false; // the six planes must fit before the matrix
        }
        return matrix + 64 <= guard_max;
    }
};

enum class WitnessVerdict : std::uint32_t
{
    never = 0,      // not run this session
    agree = 1,      // every tested invariant passed: frustum and matrix are one camera
    disagree = 2,   // the block was read but an invariant failed — the drift alarm
    unreadable = 3, // a read faulted (dead pointer / SEH); retry later
    invalid = 4     // layout or argument validation failed; nothing was read
};

[[nodiscard]] const char* witness_verdict_name(WitnessVerdict verdict) noexcept;

struct WitnessReport
{
    WitnessVerdict verdict{WitnessVerdict::never};
    bool unit_normals{};       // every plane normal is unit within 1e-3 (the read gate)
    bool corners_on_planes{};  // every corner lies on >= 3 planes within 1 world unit
    bool player_inside{};      // the followed point's margin over all six planes is >= 0
    bool corners_at_edges{};   // worst corner off-edge < agreement tolerance
    bool player_tested{};      // false when no player position was given (or was non-finite)
    double worst_off_edge{};   // measured; +inf when a corner lands behind the camera (cw <= 1e-6)
    float view_direction[3]{}; // plane 4's normal — the game's look direction
    float depth{};             // d[4] + d[5]: the view volume's depth in world units
    float aspect{16.0F / 9.0F};// screen aspect from the matrix's column lengths
    float player_margin{};     // worst plane distance at the player (>= 0 when inside)
};

// The four invariants as pure arithmetic, so tests and the runtime share one
// implementation. Each mirrors the workbench's own numbers.

// n.p + d for one plane (A,B,C normal, D distance). Inward normals: >= 0 is inside.
[[nodiscard]] float witness_plane_distance(const float plane[4], float x, float y, float z) noexcept;

// The signed distance to the NEAREST of the six planes (stride 0x10): >= 0 inside.
[[nodiscard]] float witness_margin(const float planes[witness_plane_count * 4],
    float x, float y, float z) noexcept;

// How far the eight corners land from the edge of normalised device space when
// projected through the matrix — 0 when frustum and matrix describe the same
// camera. A corner behind the camera (w <= 1e-6) is itself a disagreement: +inf.
[[nodiscard]] double witness_worst_off_edge(const float corners[witness_corner_count * 3],
    const float matrix[witness_matrix_floats]) noexcept;

// The screen's width over its height, read off the matrix itself: a perspective
// stretches clip x by the focal length over the aspect and clip y by the focal
// length alone, so the two columns' lengths divide to the aspect. Degenerate
// columns fall back to 16/9 (the workbench's CameraShot.Aspect).
[[nodiscard]] float witness_aspect(const float matrix[witness_matrix_floats]) noexcept;

// Decodes a block already read relative to `layout.corners` and runs the four
// invariants. Exposed so tests can evaluate synthetic blocks without memory.
[[nodiscard]] WitnessReport world_witness_eval(const WorldWitnessLayout& layout,
    const float* block, std::size_t block_floats, const float* player) noexcept;

// Reads the whole block (corners .. matrix+64) in ONE contiguous access — the
// workbench reads it in two and its worst honest off-edge (6.4e-2) is tearing
// between them, so one read removes that failure mode — then evaluates. `player`
// is the world position the camera follows (the rig's follow point); nullptr (or
// a non-finite triplet) skips the inside test and reports it untested.
WitnessReport world_witness_read(CameraMemoryAccess& access, void* world_data,
    const WorldWitnessLayout& layout, const float* player) noexcept;
} // namespace poe2tpc