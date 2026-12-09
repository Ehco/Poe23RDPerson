#include "world_witness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace poe2tpc
{
namespace
{
// The real block is 77 floats (0xAC..0x1E0); the cap bounds the stack buffer for
// configurable layouts. Anything wider is rejected as invalid rather than heap-allocated.
constexpr std::size_t kMaxBlockFloats = 1024;
} // namespace

const char* witness_verdict_name(WitnessVerdict verdict) noexcept
{
    switch (verdict)
    {
    case WitnessVerdict::agree:
        return "agree";
    case WitnessVerdict::disagree:
        return "disagree";
    case WitnessVerdict::unreadable:
        return "unreadable";
    case WitnessVerdict::invalid:
        return "invalid";
    case WitnessVerdict::never:
        break;
    }
    return "never";
}

float witness_plane_distance(const float plane[4], float x, float y, float z) noexcept
{
    return (plane[0] * x) + (plane[1] * y) + (plane[2] * z) + plane[3];
}

float witness_margin(const float planes[witness_plane_count * 4], float x, float y, float z) noexcept
{
    float worst = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < witness_plane_count; ++i)
    {
        worst = std::fmin(worst, witness_plane_distance(planes + (i * 4), x, y, z));
    }
    return worst;
}

double witness_worst_off_edge(const float corners[witness_corner_count * 3],
    const float matrix[witness_matrix_floats]) noexcept
{
    double worst = 0.0;
    for (std::size_t i = 0; i < witness_corner_count; ++i)
    {
        const float x = corners[(i * 3) + 0];
        const float y = corners[(i * 3) + 1];
        const float z = corners[(i * 3) + 2];
        // Column-major clip: each component is the dot of (x, y, z, 1) with a
        // column of the flat array — the GameHelper2 convention the workbench
        // settled against a 123-entity scene, and the one the schema's matrix
        // drift history (0x1A8 -> 0x1A0 -> the 0x11C plane decoy) rests on.
        const double cx = (static_cast<double>(matrix[0]) * x) + (static_cast<double>(matrix[4]) * y) +
                          (static_cast<double>(matrix[8]) * z) + static_cast<double>(matrix[12]);
        const double cy = (static_cast<double>(matrix[1]) * x) + (static_cast<double>(matrix[5]) * y) +
                          (static_cast<double>(matrix[9]) * z) + static_cast<double>(matrix[13]);
        const double cw = (static_cast<double>(matrix[3]) * x) + (static_cast<double>(matrix[7]) * y) +
                          (static_cast<double>(matrix[11]) * z) + static_cast<double>(matrix[15]);
        if (cw <= 1e-6)
        {
            return std::numeric_limits<double>::infinity(); // behind the camera: a disagreement
        }
        const double ndc_x = cx / cw;
        const double ndc_y = cy / cw;
        // A corner of the view volume IS a corner of the viewport: it must land on
        // an edge, which is |x| = 1 OR |y| = 1 — the min, never the sum.
        const double off_edge =
            std::fmin(std::fabs(std::fabs(ndc_x) - 1.0), std::fabs(std::fabs(ndc_y) - 1.0));
        worst = std::fmax(worst, off_edge);
    }
    return worst;
}

float witness_aspect(const float matrix[witness_matrix_floats]) noexcept
{
    const float x =
        std::sqrt((matrix[0] * matrix[0]) + (matrix[4] * matrix[4]) + (matrix[8] * matrix[8]));
    const float y =
        std::sqrt((matrix[1] * matrix[1]) + (matrix[5] * matrix[5]) + (matrix[9] * matrix[9]));
    if (x > 0.0F && y > 0.0F && std::isfinite(y / x))
    {
        return std::clamp(y / x, 0.5F, 4.0F);
    }
    return 16.0F / 9.0F;
}

WitnessReport world_witness_eval(const WorldWitnessLayout& layout,
    const float* block, std::size_t block_floats, const float* player) noexcept
{
    WitnessReport report{};
    if (block == nullptr || !layout.valid())
    {
        report.verdict = WitnessVerdict::invalid;
        return report;
    }
    const std::size_t planes_f = (layout.planes - layout.corners) / 4;
    const std::size_t stride_f = layout.plane_stride / 4;
    const std::size_t matrix_f = (layout.matrix - layout.corners) / 4;
    if (block_floats < matrix_f + witness_matrix_floats)
    {
        report.verdict = WitnessVerdict::invalid;
        return report;
    }

    const float* corners = block;
    const float* planes = block + planes_f;
    const float* matrix = block + matrix_f;

    // Invariant 1 — the read gate: unit inward normals. A block whose normals are
    // not unit is not this camera's frustum; the workbench's Read returns null on
    // it and nothing else is evaluated, and the same gate applies here.
    bool unit = true;
    for (std::size_t i = 0; i < witness_plane_count; ++i)
    {
        const float* p = planes + (i * stride_f);
        const float len = std::sqrt((p[0] * p[0]) + (p[1] * p[1]) + (p[2] * p[2]));
        if (std::fabs(len - 1.0F) > witness_unit_normal_epsilon)
        {
            unit = false;
            break;
        }
    }
    report.unit_normals = unit;
    if (!unit)
    {
        report.verdict = WitnessVerdict::disagree;
        return report;
    }

    // The free readings: plane 4's normal is the view direction, and planes 4 and
    // 5 are the near/far pair, so their distances sum to the view volume's depth.
    report.view_direction[0] = planes[(4 * stride_f) + 0];
    report.view_direction[1] = planes[(4 * stride_f) + 1];
    report.view_direction[2] = planes[(4 * stride_f) + 2];
    report.depth = planes[(5 * stride_f) + 3] + planes[(4 * stride_f) + 3];
    report.aspect = witness_aspect(matrix);

    // Invariant 2 — every corner lies on at least three of the six planes. The
    // misalignment control is the reason this is a measurement and not a
    // resemblance: four bytes off, not one corner lies on any plane (across all
    // nineteen of the workbench's recordings the aligned read fits; the shifted
    // one fits nothing).
    bool corners_fit = true;
    for (std::size_t i = 0; i < witness_corner_count && corners_fit; ++i)
    {
        int on = 0;
        for (std::size_t p = 0; p < witness_plane_count; ++p)
        {
            const float d = witness_plane_distance(planes + (p * stride_f),
                corners[(i * 3) + 0], corners[(i * 3) + 1], corners[(i * 3) + 2]);
            if (std::fabs(d) < witness_on_plane_epsilon)
            {
                ++on;
            }
        }
        if (on < witness_min_planes_on_corner)
        {
            corners_fit = false;
        }
    }
    report.corners_on_planes = corners_fit;

    // Invariant 3 — the followed point is inside all six planes: its margin to
    // the nearest is >= 0. The workbench measured the player inside all six in
    // every recording, across world positions six thousand units apart. Only
    // tested when a finite position was given.
    if (player != nullptr && std::isfinite(player[0]) && std::isfinite(player[1]) &&
        std::isfinite(player[2]))
    {
        report.player_tested = true;
        float worst = std::numeric_limits<float>::max();
        for (std::size_t p = 0; p < witness_plane_count; ++p)
        {
            worst = std::fmin(worst, witness_plane_distance(planes + (p * stride_f),
                player[0], player[1], player[2]));
        }
        report.player_margin = worst;
        report.player_inside = worst >= 0.0F;
    }

    // Invariant 4 — the sharp one: two independent descriptions of one camera
    // (the frustum block and the world-to-screen matrix) must agree to the float.
    // The tolerance sits in a measured gap four orders of magnitude wide; a
    // matrix that has drifted by four bytes does not land there.
    report.worst_off_edge = witness_worst_off_edge(corners, matrix);
    report.corners_at_edges = report.worst_off_edge < witness_agreement_tolerance;

    const bool tested = report.corners_on_planes && report.corners_at_edges &&
                        (!report.player_tested || report.player_inside);
    report.verdict = tested ? WitnessVerdict::agree : WitnessVerdict::disagree;
    return report;
}

WitnessReport world_witness_read(CameraMemoryAccess& access, void* world_data,
    const WorldWitnessLayout& layout, const float* player) noexcept
{
    WitnessReport report{};
    if (world_data == nullptr || !layout.valid())
    {
        report.verdict = WitnessVerdict::invalid;
        return report;
    }
    const std::size_t block_bytes = (layout.matrix + 64) - layout.corners;
    const std::size_t block_floats = block_bytes / 4;
    if (block_floats == 0 || block_floats > kMaxBlockFloats)
    {
        report.verdict = WitnessVerdict::invalid;
        return report;
    }
    std::array<float, kMaxBlockFloats> block{};
    if (!access.read(world_data, layout.corners, block.data(), block_bytes))
    {
        report.verdict = WitnessVerdict::unreadable;
        return report;
    }
    return world_witness_eval(layout, block.data(), block_floats, player);
}
} // namespace poe2tpc