// Unit tests for the WorldData witness: world_witness.{h,cpp} plus the [witness]
// config section (runtime_config). The synthetic block mirrors the PoEformance
// workbench's measured facts — eight corners that fit six unit-normal inward
// planes exactly, a column-major world-to-screen matrix that sends those corners
// to the edges of normalised device space, and the decoys the workbench named
// (the misaligned corners at +4 bytes, the planes-as-matrix read at plane 1).
//
// Build (MSVC, from src/native):
//   cl /nologo /std:c++20 /EHsc /W3 /O2 /D_CRT_SECURE_NO_WARNINGS
//      test_world_witness.cpp world_witness.cpp runtime_config.cpp
//      camera_memory_model.cpp mouse_look_model.cpp profile_switch_model.cpp
//      camera_collision_model.cpp /Fobuild_obj\test_world_witness.exe
// Build (MinGW/g++, as the other suites):
//   g++ -std=c++20 -Wall -pthread -include tests/win_compat_config.h
//      world_witness.cpp runtime_config.cpp camera_memory_model.cpp
//      mouse_look_model.cpp profile_switch_model.cpp camera_collision_model.cpp
//      tests/test_world_witness.cpp -o test_world_witness.exe

#include "../world_witness.h"

#include "../camera_memory_model.h"
#include "../runtime_config.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace
{
int g_failures = 0;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using poe2tpc::CameraMemoryAccess;
using poe2tpc::RuntimeConfig;
using poe2tpc::WitnessReport;
using poe2tpc::WitnessVerdict;
using poe2tpc::WorldWitnessLayout;

bool near_f(float a, float b, float eps = 1e-3F) noexcept
{
    return std::fabs(a - b) <= eps * (1.0F + std::fabs(b));
}

// ---------------------------------------------------------------- synthetic memory

// Serves one contiguous float array as WorldData: byte offset -> float index.
// Counts reads so the "one contiguous access" design claim is tested, not asserted.
class FlatAccess final : public CameraMemoryAccess
{
public:
    explicit FlatAccess(std::vector<float>& data) noexcept : data_(&data) {}

    [[nodiscard]] bool read(const void*, std::size_t offset, void* destination,
        std::size_t size) noexcept override
    {
        ++reads;
        if ((offset & 0x3) != 0 || (size & 0x3) != 0)
        {
            return false;
        }
        const std::size_t first = offset / 4;
        const std::size_t count = size / 4;
        if (first + count > data_->size())
        {
            return false;
        }
        std::memcpy(destination, data_->data() + first, size);
        return true;
    }

    [[nodiscard]] bool write(void*, std::size_t, const void*, std::size_t) noexcept override
    {
        return false; // the witness never writes
    }

    unsigned reads = 0;

private:
    std::vector<float>* data_;
};

class FaultAccess final : public CameraMemoryAccess
{
public:
    [[nodiscard]] bool read(const void*, std::size_t, void*, std::size_t) noexcept override
    {
        return false; // every read faults, like a dead pointer under SEH
    }
    [[nodiscard]] bool write(void*, std::size_t, const void*, std::size_t) noexcept override
    {
        return false;
    }
};

// ---------------------------------------------------------------- synthetic camera

namespace synth
{
constexpr int kBlockFloats = 77; // 0xAC..0x1E0 = 308 bytes
constexpr float kNear = 10.0F;   // game-scale depths: with near=1 the unit-normal
constexpr float kFar = 1000.0F;  // floats are all < 1 and the misalignment control
                                 // below would land inside the 1-unit epsilon by
                                 // accident. At this scale it cannot.

// Builds the canonical block: corners 0..23, planes 24..47 (stride 0x10), matrix
// 61..76. The camera sits at the origin looking down +z with w = z (the view-axis
// distance the workbench's Clip documents), focal s on y and s/aspect on x — the
// exact stretch the workbench's Aspect reads off the column lengths.
inline void build(float block[kBlockFloats], float aspect = 16.0F / 9.0F, float s = 2.0F) noexcept
{
    for (int i = 0; i < kBlockFloats; ++i)
    {
        block[i] = 0.0F;
    }
    const float a = aspect;
    const float nx = kNear * a / s; // near-quad half extents
    const float ny = kNear / s;
    const float fx = kFar * a / s;
    const float fy = kFar / s;

    // Corners: near quad then far quad (order is free; no invariant depends on it).
    const float cx[8] = {-nx, nx, -nx, nx, -fx, fx, -fx, fx};
    const float cy[8] = {-ny, -ny, ny, ny, -fy, -fy, fy, fy};
    const float cz[8] = {kNear, kNear, kNear, kNear, kFar, kFar, kFar, kFar};
    for (int i = 0; i < 8; ++i)
    {
        block[i * 3 + 0] = cx[i];
        block[i * 3 + 1] = cy[i];
        block[i * 3 + 2] = cz[i];
    }

    // Planes (inward unit normals): left, right, bottom, top are the slanted walls;
    // near and far are the axis pair. Plane 4/5 order matches the game's own.
    const float sl = std::sqrt(1.0F + (a / s) * (a / s)); // |left/right normal|
    const float sm = std::sqrt(1.0F + (1.0F / s) * (1.0F / s)); // |bottom/top normal|
    float planes[6][4] = {
        {1.0F / sl, 0.0F, (a / s) / sl, 0.0F},   // left  (x = -(a/s) z)
        {-1.0F / sl, 0.0F, (a / s) / sl, 0.0F},  // right (x = +(a/s) z)
        {0.0F, 1.0F / sm, (1.0F / s) / sm, 0.0F},// bottom(y = -(1/s) z)
        {0.0F, -1.0F / sm, (1.0F / s) / sm, 0.0F},// top  (y = +(1/s) z)
        {0.0F, 0.0F, 1.0F, -kNear},              // near  (z = near)
        {0.0F, 0.0F, -1.0F, kFar},               // far   (z = far)
    };
    for (int p = 0; p < 6; ++p)
    {
        for (int k = 0; k < 4; ++k)
        {
            block[24 + p * 4 + k] = planes[p][k];
        }
    }

    // Matrix (column-major clip): cx = (s/a) x, cy = s y, cw = z.
    block[61 + 0] = s / a;
    block[61 + 5] = s;
    block[61 + 11] = 1.0F;
}

// The canonical block as a WorldData-sized float array (the block sits at the
// corners offset, exactly as it would inside a real WorldData).
inline std::vector<float> world_data(float aspect = 16.0F / 9.0F, float s = 2.0F) noexcept
{
    std::vector<float> wd(120, 0.0F); // covers WorldData 0x000..0x1E0
    float block[kBlockFloats];
    build(block, aspect, s);
    const std::size_t at = 0xAC / 4;
    for (int i = 0; i < kBlockFloats; ++i)
    {
        wd[at + static_cast<std::size_t>(i)] = block[i];
    }
    return wd;
}
} // namespace synth

WorldWitnessLayout default_layout() noexcept
{
    WorldWitnessLayout layout{};
    return layout;
}

// ---------------------------------------------------------------- 1. the agree case

void test_synth_agree()
{
    std::vector<float> wd = synth::world_data();
    FlatAccess access(wd);
    const float player[3] = {0.0F, 0.0F, 500.0F}; // mid-depth, on the view axis

    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);

    CHECK(r.verdict == WitnessVerdict::agree);
    CHECK(r.unit_normals);
    CHECK(r.corners_on_planes);
    CHECK(r.player_inside);
    CHECK(r.player_tested);
    CHECK(r.corners_at_edges);
    CHECK(r.worst_off_edge < 1e-4);
    CHECK(access.reads == 1); // ONE contiguous access: corners..matrix+64
    CHECK(near_f(r.view_direction[0], 0.0F) && near_f(r.view_direction[1], 0.0F) &&
          near_f(r.view_direction[2], 1.0F));
    CHECK(near_f(r.depth, synth::kFar - synth::kNear));
    CHECK(near_f(r.aspect, 16.0F / 9.0F, 1e-4F));
    CHECK(r.player_margin > 0.0F);
}

// ---------------------------------------------------------------- 2. the misalignment control

void test_synth_corners_misaligned()
{
    // The workbench's control: read the corners four bytes off their offset and
    // the fit dies. Shift the corner section one float EARLIER (the first shifted
    // corner reads the zero WorldData prefix instead of a real corner). At the
    // game-scale depths above, that phantom corner lies on no plane at all.
    std::vector<float> wd = synth::world_data();
    const std::size_t at = 0xAC / 4;
    float shifted[8 * 3];
    for (int i = 0; i < 8 * 3; ++i)
    {
        shifted[i] = wd[at + static_cast<std::size_t>(i) - 1];
    }
    for (int i = 0; i < 8 * 3; ++i)
    {
        wd[at + static_cast<std::size_t>(i)] = shifted[i];
    }
    FlatAccess access(wd);
    const float player[3] = {0.0F, 0.0F, 50.0F};
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);

    CHECK(!r.corners_on_planes);
    CHECK(r.verdict == WitnessVerdict::disagree);
    CHECK(r.unit_normals); // the gate passed; the corners are what failed
}

// ---------------------------------------------------------------- 3. the planes-as-matrix decoy

void test_synth_matrix_decoy()
{
    // The workbench's named decoy: a mat4x4 read at plane 1 (0x12C there, 0x11C
    // before it) takes planes 1..4 as the matrix. The corners then project
    // nowhere near the NDC edges.
    std::vector<float> wd = synth::world_data();
    const std::size_t at = 0xAC / 4;
    for (int k = 0; k < 16; ++k)
    {
        wd[at + 61 + static_cast<std::size_t>(k)] = wd[at + 24 + 4 + static_cast<std::size_t>(k)];
    }
    FlatAccess access(wd);
    const float player[3] = {0.0F, 0.0F, 50.0F};
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);

    CHECK(!r.corners_at_edges);
    CHECK(r.verdict == WitnessVerdict::disagree);
    CHECK(r.corners_on_planes); // the frustum is still right; the matrix is the lie
}

// ---------------------------------------------------------------- 4. the unit-normal gate

void test_synth_non_unit_normals()
{
    std::vector<float> wd = synth::world_data();
    const std::size_t at = 0xAC / 4;
    wd[at + 24 + 8 + 1] *= 1.01F; // bottom plane's normal Y grows 1%: |n| = 1.0076
    FlatAccess access(wd);
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);

    CHECK(!r.unit_normals);
    CHECK(r.verdict == WitnessVerdict::disagree);
    // The gate short-circuits: nothing else is evaluated (the workbench's Read
    // returns null on a non-unit block and no invariant runs).
    CHECK(!r.corners_on_planes);
    CHECK(!r.corners_at_edges);
}

// ---------------------------------------------------------------- 5. the player inside test

void test_synth_player_outside()
{
    std::vector<float> wd = synth::world_data();
    FlatAccess access(wd);
    const float player[3] = {10000.0F, 0.0F, 500.0F}; // far outside the right wall
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);

    CHECK(r.player_tested);
    CHECK(!r.player_inside);
    CHECK(r.player_margin < 0.0F);
    CHECK(r.verdict == WitnessVerdict::disagree);
}

void test_synth_player_untested()
{
    std::vector<float> wd = synth::world_data();
    FlatAccess access(wd);
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);

    CHECK(r.verdict == WitnessVerdict::agree);
    CHECK(!r.player_tested); // honest: the inside test simply did not run
    CHECK(!r.player_inside);
}

void test_synth_player_nonfinite()
{
    std::vector<float> wd = synth::world_data();
    FlatAccess access(wd);
    const float player[3] = {std::numeric_limits<float>::infinity(), 0.0F, 500.0F};
    const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);

    CHECK(!r.player_tested);
    CHECK(r.verdict == WitnessVerdict::agree);
}

// ---------------------------------------------------------------- 6. the agreement tolerance

void test_synth_off_edge_tolerance()
{
    // Stretch both focal columns by (1 + e): every corner lands at |ndc| = 1 + e,
    // so the worst off-edge is e. The workbench measured the gap: honest readings
    // peak at 6.4e-2 (read-to-read tearing), the most forgiving wrong reading is
    // 52.3 — the 0.5 tolerance sits inside that gap. e = 0.3 must still agree;
    // e = 0.7 must not.
    const float e1 = 1.3F;
    {
        std::vector<float> wd = synth::world_data();
        const std::size_t at = 0xAC / 4;
        wd[at + 61 + 0] *= e1;
        wd[at + 61 + 5] *= e1;
        FlatAccess access(wd);
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);
        CHECK(r.corners_at_edges);
        CHECK(r.worst_off_edge > 0.29 && r.worst_off_edge < 0.31);
        CHECK(r.verdict == WitnessVerdict::agree);
    }
    const float e2 = 1.7F;
    {
        std::vector<float> wd = synth::world_data();
        const std::size_t at = 0xAC / 4;
        wd[at + 61 + 0] *= e2;
        wd[at + 61 + 5] *= e2;
        FlatAccess access(wd);
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);
        CHECK(!r.corners_at_edges);
        CHECK(r.worst_off_edge > 0.69 && r.worst_off_edge < 0.71);
        CHECK(r.verdict == WitnessVerdict::disagree);
    }
    // A corner behind the camera (w <= 0) is itself a disagreement: +inf.
    {
        std::vector<float> wd = synth::world_data();
        const std::size_t at = 0xAC / 4;
        wd[at + 61 + 11] = -1.0F; // w = -z: every corner lands behind
        FlatAccess access(wd);
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);
        CHECK(r.worst_off_edge == std::numeric_limits<double>::infinity());
        CHECK(!r.corners_at_edges);
    }
}

// ---------------------------------------------------------------- 7. aspect from the matrix

void test_synth_aspect()
{
    {
        std::vector<float> wd = synth::world_data(4.0F / 3.0F);
        FlatAccess access(wd);
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), nullptr);
        CHECK(near_f(r.aspect, 4.0F / 3.0F, 1e-4F));
    }
    {
        // Degenerate columns fall back to 16/9 (the workbench's clamp guard).
        const float matrix[16] = {};
        CHECK(near_f(poe2tpc::witness_aspect(matrix), 16.0F / 9.0F));
    }
}

// ---------------------------------------------------------------- 8. invalid + unreadable

void test_layout_and_access_failures()
{
    std::vector<float> wd = synth::world_data();
    const float player[3] = {0.0F, 0.0F, 50.0F};

    { // null WorldData
        FlatAccess access(wd);
        const WitnessReport r = poe2tpc::world_witness_read(access, nullptr, default_layout(), player);
        CHECK(r.verdict == WitnessVerdict::invalid);
    }
    { // corners after planes: not the game's order
        FlatAccess access(wd);
        WorldWitnessLayout bad = default_layout();
        bad.corners = 0x10C;
        bad.planes = 0xAC;
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), bad, player);
        CHECK(r.verdict == WitnessVerdict::invalid);
    }
    { // stride below one plane
        FlatAccess access(wd);
        WorldWitnessLayout bad = default_layout();
        bad.plane_stride = 8;
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), bad, player);
        CHECK(r.verdict == WitnessVerdict::invalid);
    }
    { // block past the guard window
        FlatAccess access(wd);
        WorldWitnessLayout bad = default_layout();
        bad.guard_max = 0x100;
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), bad, player);
        CHECK(r.verdict == WitnessVerdict::invalid);
    }
    { // every read faults
        FaultAccess access;
        const WitnessReport r = poe2tpc::world_witness_read(access, wd.data(), default_layout(), player);
        CHECK(r.verdict == WitnessVerdict::unreadable);
    }
    { // verdict names are stable (the trace log prints them)
        CHECK(std::strcmp(poe2tpc::witness_verdict_name(WitnessVerdict::agree), "agree") == 0);
        CHECK(std::strcmp(poe2tpc::witness_verdict_name(WitnessVerdict::disagree), "disagree") == 0);
        CHECK(std::strcmp(poe2tpc::witness_verdict_name(WitnessVerdict::unreadable), "unreadable") == 0);
        CHECK(std::strcmp(poe2tpc::witness_verdict_name(WitnessVerdict::invalid), "invalid") == 0);
        CHECK(std::strcmp(poe2tpc::witness_verdict_name(WitnessVerdict::never), "never") == 0);
    }
}

// ---------------------------------------------------------------- 9. the pure helpers

void test_pure_helpers()
{
    float block[synth::kBlockFloats];
    synth::build(block);
    const float* corners = block;
    const float* planes = block + 24;
    const float* matrix = block + 61;

    { // plane distance: the near plane is z - near
        CHECK(near_f(poe2tpc::witness_plane_distance(planes + 16, 0.0F, 0.0F, synth::kNear), 0.0F));
        CHECK(near_f(poe2tpc::witness_plane_distance(planes + 16, 0.0F, 0.0F, synth::kNear + 1.0F),
            1.0F));
    }
    { // margin: the followed point is inside, a point past the right wall is not
        CHECK(poe2tpc::witness_margin(planes, 0.0F, 0.0F, 500.0F) > 0.0F);
        CHECK(poe2tpc::witness_margin(planes, 10000.0F, 0.0F, 500.0F) < 0.0F);
    }
    { // corners at the edges: the canonical pair agrees to the float
        CHECK(poe2tpc::witness_worst_off_edge(corners, matrix) < 1e-4);
    }
    { // aspect divides the column lengths
        CHECK(near_f(poe2tpc::witness_aspect(matrix), 16.0F / 9.0F, 1e-4F));
    }
}

// ---------------------------------------------------------------- 10. config: defaults, parse, validation

[[nodiscard]] std::wstring temp_path(const std::string& name)
{
    const char* temp = std::getenv("TEMP");
    std::string dir = temp != nullptr ? temp : ".";
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
    {
        dir.push_back('\\');
    }
    std::wstring w;
    for (const char c : dir + name)
    {
        w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    return w;
}

[[nodiscard]] bool write_ini(const std::string& name, const std::string& text)
{
    const std::wstring wpath = temp_path(name);
    std::string utf8;
    for (const wchar_t c : wpath)
    {
        utf8.push_back(static_cast<char>(c));
    }
    std::FILE* f = std::fopen(utf8.c_str(), "wb");
    if (f == nullptr)
    {
        return false;
    }
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return true;
}

// The canonical valid file from the runtime_config suite, as a base to extend.
const char* kBaseIni =
    "[layout]\n"
    "distance=0x10\nyaw=0x14\npitch=0x18\ntarget_x=0x1C\ntarget_y=0x20\ntarget_z=0x24\n"
    "[third_person]\ndistance=18.0\npitch=0.35\nshoulder_offset=0.8\n"
    "[mouse]\nyaw_radians_per_pixel=0.0025\npitch_radians_per_pixel=0.0025\n"
    "pitch_min=0.05\npitch_max=1.2\naim_band_top=0.42\naim_band_bottom=0.58\naim_start=0.5\n"
    "panel_release_frames=3\n"
    "[collision]\nskin_margin=0.5\nextension_rate=12.0\nextend_delay_frames=10\n"
    "[virtual_zoom]\nengine_distance=30.0\nmin=6.0\nmax=30.0\nratio=1.14\n"
    "[discovery]\ndistance_min=1.0\ndistance_max=200.0\npitch_min=-0.5\npitch_max=1.57\n"
    "camera_candidates=0x7FF612340000,0x7FF612348000\n"
    "[features]\nthird_person=1\nmouse_look=1\ncollision=0\ntelemetry=1\nculling_fix=1\n"
    "[culling]\noffset=0x40\ndistance=120.0\n"
    "[hotkeys]\ntoggle=0x77\nshoulder=0x78\n";

// The base config with a valid camera layout filled in (validate_runtime_config
// rejects the all-zero default layout, as the runtime_config suite documents).
[[nodiscard]] RuntimeConfig defaults_with_layout(const RuntimeConfig& in) noexcept
{
    RuntimeConfig config = in;
    config.layout.offsets = {0x10, 0x14, 0x18, 0x1C, 0x20, 0x24};
    config.third_person.distance = 18.0F;
    config.third_person.pitch = 0.35F;
    config.shoulder_offset = 0.8F;
    config.mouse.yaw_radians_per_pixel = 0.0025F;
    config.mouse.pitch_radians_per_pixel = 0.0025F;
    config.mouse.pitch_min = 0.05F;
    config.mouse.pitch_max = 1.2F;
    config.mouse.aim_band_top = 0.42F;
    config.mouse.aim_band_bottom = 0.58F;
    config.mouse.aim_start = 0.5F;
    config.mouse.panel_release_frames = 3;
    config.collision.skin_margin = 0.5F;
    config.collision.extension_rate = 12.0F;
    config.collision.extend_delay_frames = 10;
    config.virtual_zoom_engine_distance = 30.0F;
    config.virtual_zoom_min = 6.0F;
    config.virtual_zoom_max = 30.0F;
    config.zoom_ratio = 1.14F;
    config.orbit_smooth = 0.25F;
    config.camera_candidates = {0x7FF612340000, 0x7FF612348000};
    return config;
}

void test_config_witness()
{
    // Defaults: the workbench's 0.5.5 offsets, on, and the same pinned chain the
    // rig resolves through. An ini without [witness] must keep all of these.
    {
        const RuntimeConfig defaults{};
        CHECK(defaults.witness_enabled);
        CHECK(defaults.witness_chain_game_state_rva == 0x45EF380);
        CHECK(defaults.witness_worlddata_offset == 0x368);
        CHECK(defaults.witness_corners_offset == 0xAC);
        CHECK(defaults.witness_planes_offset == 0x10C);
        CHECK(defaults.witness_plane_stride == 0x10);
        CHECK(defaults.witness_matrix_offset == 0x1A0);

        wchar_t error[256]{};
        CHECK(poe2tpc::validate_runtime_config(defaults_with_layout(defaults), error, 256));
    }

    // Explicit [witness] section parses into the config.
    {
        CHECK(write_ini("poe2tpc_witness_good.ini",
            std::string(kBaseIni) +
            "[witness]\nenabled=1\nchain_game_state_rva=0x1234\nworlddata_offset=0x368\n"
            "corners_offset=0xB0\nplanes_offset=0x110\nplane_stride=0x10\nmatrix_offset=0x1A4\n"));
        wchar_t error[256]{};
        RuntimeConfig config{};
        const std::wstring wpath = temp_path("poe2tpc_witness_good.ini");
        CHECK(poe2tpc::load_runtime_config(wpath.c_str(), config, error, 256));
        CHECK(error[0] == L'\0');
        CHECK(config.witness_enabled);
        CHECK(config.witness_chain_game_state_rva == 0x1234);
        CHECK(config.witness_worlddata_offset == 0x368);
        CHECK(config.witness_corners_offset == 0xB0);
        CHECK(config.witness_planes_offset == 0x110);
        CHECK(config.witness_plane_stride == 0x10);
        CHECK(config.witness_matrix_offset == 0x1A4);
    }

    // enabled=0 parses off.
    {
        CHECK(write_ini("poe2tpc_witness_off.ini",
            std::string(kBaseIni) + "[witness]\nenabled=0\n"));
        wchar_t error[256]{};
        RuntimeConfig config{};
        const std::wstring wpath = temp_path("poe2tpc_witness_off.ini");
        CHECK(poe2tpc::load_runtime_config(wpath.c_str(), config, error, 256));
        CHECK(!config.witness_enabled);
        // Off, the block offsets are not validated: the section is inert.
        RuntimeConfig broken = config;
        broken.witness_corners_offset = 0x10C;
        broken.witness_planes_offset = 0xAC;
        CHECK(poe2tpc::validate_runtime_config(broken, error, 256));
    }

    // Rejections while enabled: unordered corners/planes, a stride below one
    // plane, a zero chain RVA, a WorldData offset outside the guard window.
    {
        auto rejects = [&](const std::string& name, const std::string& witness) {
            CHECK(write_ini(name, std::string(kBaseIni) + witness));
            wchar_t error[256]{};
            RuntimeConfig config{};
            const std::wstring wpath = temp_path(name);
            return !poe2tpc::load_runtime_config(wpath.c_str(), config, error, 256);
        };
        CHECK(rejects("poe2tpc_witness_bad1.ini",
            "[witness]\nenabled=1\ncorners_offset=0x10C\nplanes_offset=0xAC\n"));
        CHECK(rejects("poe2tpc_witness_bad2.ini",
            "[witness]\nenabled=1\nplane_stride=0x8\n"));
        CHECK(rejects("poe2tpc_witness_bad3.ini",
            "[witness]\nenabled=1\nchain_game_state_rva=0\n"));
        CHECK(rejects("poe2tpc_witness_bad4.ini",
            "[witness]\nenabled=1\nworlddata_offset=0x10000\n"));
    }
}
} // namespace

int main()
{
    test_synth_agree();
    test_synth_corners_misaligned();
    test_synth_matrix_decoy();
    test_synth_non_unit_normals();
    test_synth_player_outside();
    test_synth_player_untested();
    test_synth_player_nonfinite();
    test_synth_off_edge_tolerance();
    test_synth_aspect();
    test_layout_and_access_failures();
    test_pure_helpers();
    test_config_witness();

    if (g_failures == 0)
    {
        std::printf("PASS: world_witness (12 tests: agree, misalignment control, matrix decoy, "
                    "unit-normal gate, player inside/untested/nonfinite, agreement tolerance, "
                    "aspect, invalid/unreadable, pure helpers, [witness] config)\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", g_failures);
    return 1;
}