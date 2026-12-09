// Poe2Tpc runtime DLL — third-person camera for Path of Exile 2.
//
// Doctrine (inherited from GrimAction): fail closed, minimal owned writes, logical stop
// only. The frame pump runs ON THE GAME THREAD via a WH_GETMESSAGE hook with a
// message-only window timer; the injector thread never touches game memory.
//
// SANCTIONED EXCEPTION (2026-12-04): the camera installer hook (camera_hook.h). Two
// field-write attempts proved the engine recomputes the camera every frame from code
// constants (axis values absent from .rdata; matrix writes revert within 0.2 s), so no
// value-level change can survive — code patching is the only engine-legal route. The
// hook shifts the view translation on-axis (delta*axis) inside the installer stub; all
// register/flag state is restored and the original prologue is replayed exactly.
// Culling follows automatically (installed from the same raw inputs).
//
// Culling fix: while third person is resident, the camera's terrain/prop culling distance is
// raised (CullingModel), so the pulled-back view is not cut off ahead of the player; the
// preimage is restored byte-exactly when third person exits.

#ifndef POE2TPC_RUNTIME_EXPORTS
#define POE2TPC_RUNTIME_EXPORTS
#endif

#include "poe2tpc_api.h"
#include "on_axis_adapter.hpp"
#include "runtime_config.h"
#include "screen_aim.h"
#include "camera_hook.h"
#include "camera_scanner.h"
#include "culling_model.h"
#include "discovery_model.h"
#include "telemetry_queue.h"
#include "world_witness.h"
#include "axis_hook.h"
#include "camera_walk_line.h"
#include "reticle_overlay.h"
#include "view_offset_hook.h"
#include "cursor_vis_hook.h"
#include "depth_arm.h"
#include "trainer_ui.h"

#include <windows.h>
#include <fstream>
#include "rig.h"

extern unsigned long long g_last_apply_txn;
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

// bcrypt.h does not pull in NTSTATUS success macros; define locally.
#ifndef BCRYPT_OK
#define BCRYPT_OK(x) ((NTSTATUS)(x) == ((NTSTATUS)0x00000000L))
#endif

namespace poe2tpc
{
wchar_t g_config_path[MAX_PATH] = {};
wchar_t g_config_dir[MAX_PATH] = {};

// v90: the directory holding runtime.ini — the trainer writes presets.ini beside it.
const wchar_t* trainer_config_dir() noexcept
{
    if (g_config_dir[0] != 0) { return g_config_dir; }
    if (g_config_path[0] == 0) { return L""; }
    wcsncpy(g_config_dir, g_config_path, MAX_PATH - 1);
    for (wchar_t* p = g_config_dir + wcslen(g_config_dir); p > g_config_dir; --p)
    {
        if (*p == L'\\' || *p == L'/')
        {
            *(p + 1) = 0;
            break;
        }
    }
    return g_config_dir;
}

void trainer_save_ini(const wchar_t* sec, const wchar_t* key, double v, bool is_int)
{
    if (g_config_path[0] == 0) { return; }
    std::wstring text;
    {
        std::wifstream in(g_config_path);
        text.assign(std::wstring((std::istreambuf_iterator<wchar_t>(in)),
                                 std::istreambuf_iterator<wchar_t>()));
    }
    wchar_t valbuf[64];
    if (is_int)
    {
        std::swprintf(valbuf, 64, L"%lld", static_cast<long long>(v));
    }
    else
    {
        std::swprintf(valbuf, 64, L"%.6f", v);
    }
    const std::wstring want_key = std::wstring(key) + L"=";
    const std::wstring sec_head = std::wstring(L"[") + sec + L"]";
    const std::wstring val_w = std::wstring(valbuf);
    // pass 1: replace an existing `key=` line inside [sec]
    std::wstring out;
    bool in_sec = false;
    bool replaced = false;
    bool sec_seen = false;
    size_t pos = 0;
    while (pos < text.size())
    {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? nl : nl - pos);
        const bool last = (nl == std::wstring::npos);
        if (last && line.empty()) { break; }
        if (!line.empty() && line.back() == L'\n') { line.pop_back(); }
        if (line.find(L'[') == 0)
        {
            in_sec = (line == sec_head);
            sec_seen = sec_seen || in_sec;
            out += line;  // keep the header itself
        }
        else if (in_sec && !replaced && line.compare(0, want_key.size(), want_key) == 0)
        {
            out += std::wstring(key) + L"=" + val_w;
            replaced = true;
        }
        else
        {
            out += line;
        }
        if (!last) { out += L"\n"; }
        pos = last ? text.size() : nl + 1;
    }
    // pass 2: no existing key -> insert right after the section header (or append)
    if (!replaced)
    {
        const size_t hs = out.find(sec_head + L"\n");
        if (hs != std::wstring::npos)
        {
            out.insert(hs + sec_head.size() + 1, want_key + val_w + L"\n");
        }
        else if (sec_seen)
        {
            out += want_key + val_w + L"\n";
        }
        else
        {
            out += L"\n" + sec_head + L"\n" + want_key + val_w + L"\n";
        }
    }
    std::wofstream o(g_config_path, std::ios::trunc);
    o << out;
}

void trainer_save_locks(std::uint32_t mask)
{
    trainer_save_ini(L"trainer_locks", L"lock_mask", static_cast<double>(mask), true);
}

std::uint32_t trainer_load_lock_mask()
{
    if (g_config_path[0] == 0) { return 0; }
    std::wstring text;
    {
        std::wifstream in(g_config_path);
        text.assign(std::wstring((std::istreambuf_iterator<wchar_t>(in)),
                                 std::istreambuf_iterator<wchar_t>()));
    }
    bool in_sec = false;
    size_t pos = 0;
    while (pos < text.size())
    {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? nl : nl - pos);
        const bool last = (nl == std::wstring::npos);
        if (last && line.empty()) { break; }
        if (!line.empty() && line.back() == L'\r') { line.pop_back(); }
        if (line.find(L'[') == 0)
        {
            in_sec = (line == L"[trainer_locks]");
        }
        else if (in_sec && line.compare(0, 10, L"lock_mask=") == 0)
        {
            return static_cast<std::uint32_t>(std::wcstoul(line.c_str() + 10, nullptr, 10));
        }
        pos = last ? text.size() : nl + 1;
    }
    return 0;
}


// v88: camera globals shared across TUs (the trainer UI edits them in place).
RuntimeConfig g_config;
void* g_camera{};
MouseLookModel* g_mouse{};
CollisionModel* g_collision{};
float g_last_walk_angle = 0.0F;
float g_last_walk_distance = 0.0F;
float g_rig_yaw{0.0F};              // radians, world XY azimuth
float g_rig_yaw_target{0.0F};       // mouse/auto-swing target azimuth
float g_rig_elevation{0.0F};        // radians, above horizon
float g_rig_elevation_target{0.0F}; // mouse target elevation
static bool g_upward_stop{};
float g_rig_radius_live{};          // v88 trainer: live boom length
float g_dbg_last_pitch_delta{};     // v88.6: last mouse-look pitch delta (trainer read-out)
// v89 soulslike kick + zoom telemetry (trainer read-out + debug export).
float g_kick_speed{};               // EMA-smoothed horizontal player speed
float g_kick_boom{};                // boom extension applied this tick
float g_rig_zoom_base{1.0F};        // native cam+0x260 zoom captured on rig entry
bool g_rig_zoom_base_valid{};
float g_rig_zoom_last{1.0F};        // last value written to cam+0x260 (FOV kick)
float g_dbg_last_dt{};              // last pump delta in seconds (damping read-out)
float g_rig_pitch_rise{};           // v89: aim-target rise while looking up (view tilt without digging)
// v90 trainer fix: the engine's own cursor handle (captured before blanking;
// restored while the trainer is open so the OS arrow shows over the panel).
HCURSOR g_engine_cursor_orig = nullptr;
// v90 strafe fix: raw player position captured per tick (A is computed against it).
float g_raw_px{};
float g_raw_py{};
float g_raw_pz{};
bool g_raw_valid{};
// v90 strafe estimator state (lifted so the A write can lead the render).
float g_est_x{};
float g_est_y{};
float g_est_vx{};
float g_est_vy{};
float g_est_px{};
float g_est_py{};
unsigned long long g_est_pt{};
bool g_est_init{};
float g_axis_twist{};                 // v90: live engine-basis twist estimate (rad)
int g_dbg_last_arb{};               // v88.6: last mouse-look arbitration
int g_dbg_last_cap{};               // v88.6: last captured flag
bool g_rig_swing_enabled{true};     // v88 trainer: live auto-swing gate

namespace
{
// ---- protected game-memory access (SEH; faults latch faults, never propagate) ----
class Win32MemoryAccess final : public CameraMemoryAccess
{
public:
    [[nodiscard]] bool read(const void* camera, std::size_t offset, void* destination, std::size_t size) noexcept override
    {
        return guarded_copy(destination, static_cast<const char*>(camera) + offset, size, false);
    }
    [[nodiscard]] bool write(void* camera, std::size_t offset, const void* source, std::size_t size) noexcept override
    {
        return guarded_copy(static_cast<char*>(camera) + offset, source, size, true);
    }

    // C-style exception handling cannot live in a C++ function with unwinding semantics;
    // the raw copy is its own C routine, and the class methods are thin noexcept wrappers.
    static bool guarded_copy_raw(void* dst, const void* src, std::size_t size)
    {
        __try
        {
            std::memcpy(dst, src, size);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    static bool guarded_copy(void* dst, const void* src, std::size_t size, bool writing) noexcept
    {
        (void)writing;
        return guarded_copy_raw(dst, src, size);
    }
};

// ---- runtime state ----
struct RuntimeState
{
    Poe2TpcPhase phase{Poe2TpcPhase::inert};
    std::uint32_t hooks_installed{0};
    std::uint32_t game_state_writes_enabled{0};
    std::uint32_t writer_health{0};
    std::uint32_t restore_state{0};
    std::uint32_t config_loaded{0};
    std::uint32_t camera_found{0};
    std::uint32_t discovery_fault_count{0};
    std::uint64_t discovery_hits{0}; // CameraScanner in-window hits (auto mode telemetry)
    std::uint64_t frame_count{0};
    std::uint64_t callback_count{0};
    std::uint64_t control_write_count{0};
    std::uint64_t restore_write_count{0};
    std::uint64_t session_generation{0};
    std::uint64_t telemetry_published{0};
    std::uint64_t telemetry_dropped{0};
    std::uint32_t fault_latched{0};
    bool third_person{};
};
RuntimeState g_state;
bool g_config_valid{};
wchar_t g_error_text[512]{};
Win32MemoryAccess g_access;
// WorldData witness: the last result (Poe2TpcDbgCam out[44..49]); the pump
// re-runs the witness when the camera generation moves. Declared here because
// run_world_witness (below) fills it.
WitnessReport g_witness_report{};

namespace
{
// v42: view-row liveness — a freed/reused camera object no longer stores a
// normalized row at +0x200 (its new occupant writes other data there).
bool view_row_alive(Win32MemoryAccess& acc, const void* cam)
{
    float row[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    if (!acc.read(cam, 0x200, row, sizeof(row)))
    {
        return false;
    }
    const float n = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
    return n > 0.9F && n < 1.1F;
}

// v77: resolve the installer camera object through the pinned GameState chain:
//   module+0x45EF380 -> GameState*; [gs+0x18] -> camera list; [csl-0x10] -> inner
//   game state; [igs+0x368] -> WorldData*; camera = WorldData + 0xA0.
// Reads are SEH-guarded through Win32MemoryAccess; any unreadable link fails closed.

std::uintptr_t read_remote_ptr(std::uintptr_t address) noexcept
{
    std::uintptr_t value = 0;
    if (!g_access.read(reinterpret_cast<const void*>(address), 0, &value, sizeof(value)))
    {
        return 0;
    }
    return value;
}

// The chain's shared half: module+gs_rva -> GameState*; [gs+0x18] -> camera list;
// [csl-0x10] -> inner game state; [igs+wd_offset] -> WorldData*. Used by the rig
// camera (WorldData + rig_chain_camera_offset) and by the WorldData witness, which
// reads the game's own frustum/matrix block off the very same WorldData.
std::uintptr_t resolve_world_data(std::uint32_t gs_rva, std::uintptr_t wd_offset) noexcept
{
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0)
    {
        return 0;
    }
    const std::uintptr_t gs = read_remote_ptr(base + gs_rva);
    if (gs == 0) { return 0; }
    const std::uintptr_t csl = read_remote_ptr(gs + 0x18);
    if (csl == 0) { return 0; }
    const std::uintptr_t igs = read_remote_ptr(csl - 0x10);
    if (igs == 0) { return 0; }
    return read_remote_ptr(igs + wd_offset);
}

void* resolve_rig_camera() noexcept
{
    if (!g_config.rig_enabled || !g_config.rig_use_chain)
    {
        return nullptr;
    }
    const std::uintptr_t wd = resolve_world_data(g_config.rig_chain_game_state_rva, 0x368);
    if (wd == 0)
    {
        return nullptr;
    }
    return reinterpret_cast<void*>(wd + g_config.rig_chain_camera_offset);
}

// The follow point (+0x3D8) is the player/focus position the camera is offset from.
// Requiring a finite, non-zero point keeps rig writes off title/login screens.
bool rig_follow_pos(const void* camera, float out[3]) noexcept
{
    if (camera == nullptr || !g_access.read(camera, 0x3D8, out, 3 * sizeof(float)))
    {
        return false;
    }
    const float mag = std::fabs(out[0]) + std::fabs(out[1]) + std::fabs(out[2]);
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]) && mag > 1.0F;
}

// v86: read the player's actual world XY from the pinned entity/controller chain. The camera
// follow point can lag or average nearby entities; using the real player position as the
// view-builder target keeps the reticle locked to the character through full camera turns.
bool rig_player_position(float out[3]) noexcept
{
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0)
    {
        return false;
    }
    const std::uintptr_t wrapper = read_remote_ptr(base + 0x45EF378);
    if (wrapper == 0) { return false; }
    const std::uintptr_t l2 = read_remote_ptr(wrapper + 0x358);
    if (l2 == 0) { return false; }
    const std::uintptr_t a = read_remote_ptr(l2 + 0x48);
    const std::uintptr_t b = read_remote_ptr(l2 + 0x50);
    if (a == 0 || b <= a || b - a > 0x10000) { return false; }
    const std::uintptr_t ent = read_remote_ptr(a);
    if (ent == 0) { return false; }
    const std::uintptr_t q = read_remote_ptr(ent + 0x188);
    if (q == 0) { return false; }
    const std::uintptr_t l4 = read_remote_ptr(q + 8);
    if (l4 == 0) { return false; }
    const std::uintptr_t col = read_remote_ptr(l4 + 0x98);
    if (col == 0) { return false; }
    return g_access.read(reinterpret_cast<const void*>(col + 0x490), 0, out, 3 * sizeof(float)) &&
        std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

// v90: read the player's stored movement input ints (entity +0x7A38/+0x7A3C)
// — the post-rotation, post-quantization values the engine actually moved on.
bool rig_player_input(float out[2]) noexcept
{
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0)
    {
        return false;
    }
    const std::uintptr_t wrapper = read_remote_ptr(base + 0x45EF378);
    if (wrapper == 0) { return false; }
    const std::uintptr_t l2 = read_remote_ptr(wrapper + 0x358);
    if (l2 == 0) { return false; }
    const std::uintptr_t a = read_remote_ptr(l2 + 0x48);
    const std::uintptr_t b = read_remote_ptr(l2 + 0x50);
    if (a == 0 || b <= a || b - a > 0x10000) { return false; }
    const std::uintptr_t ent = read_remote_ptr(a);
    if (ent == 0) { return false; }
    std::int32_t ints[2] = {0, 0};
    if (!g_access.read(reinterpret_cast<const void*>(ent + 0x7A38), 0, ints, 8))
    {
        return false;
    }
    out[0] = static_cast<float>(ints[0]);
    out[1] = static_cast<float>(ints[1]);
    return std::isfinite(out[0]) && std::isfinite(out[1]);
}

// v89: read the player's world XY velocity from the same entity/controller chain
// (col+0x2F8 velocity). Feeds the soulslike velocity kick (boom extension + FOV).
bool rig_player_vel(float out[2]) noexcept
{
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0)
    {
        return false;
    }
    const std::uintptr_t wrapper = read_remote_ptr(base + 0x45EF378);
    if (wrapper == 0) { return false; }
    const std::uintptr_t l2 = read_remote_ptr(wrapper + 0x358);
    if (l2 == 0) { return false; }
    const std::uintptr_t a = read_remote_ptr(l2 + 0x48);
    const std::uintptr_t b = read_remote_ptr(l2 + 0x50);
    if (a == 0 || b <= a || b - a > 0x10000) { return false; }
    const std::uintptr_t ent = read_remote_ptr(a);
    if (ent == 0) { return false; }
    const std::uintptr_t q = read_remote_ptr(ent + 0x188);
    if (q == 0) { return false; }
    const std::uintptr_t l4 = read_remote_ptr(q + 8);
    if (l4 == 0) { return false; }
    const std::uintptr_t col = read_remote_ptr(l4 + 0x98);
    if (col == 0) { return false; }
    return g_access.read(reinterpret_cast<const void*>(col + 0x2F8), 0, out, 2 * sizeof(float)) &&
        std::isfinite(out[0]) && std::isfinite(out[1]);
}

// The followed point for the witness: the rig's follow point (+0x3D8) when it
// reads live, else the configured look-at target fields — the same liveness rule
// rig_follow_pos uses (finite, non-zero), so title/login screens stay out.
bool witness_player_pos(void* camera, float out[3]) noexcept
{
    if (rig_follow_pos(camera, out))
    {
        return true;
    }
    float tx{}, ty{}, tz{};
    if (!g_access.read(camera, g_config.layout.offsets[field_target_x], &tx, sizeof(tx)) ||
        !g_access.read(camera, g_config.layout.offsets[field_target_y], &ty, sizeof(ty)) ||
        !g_access.read(camera, g_config.layout.offsets[field_target_z], &tz, sizeof(tz)))
    {
        return false;
    }
    const float mag = std::fabs(tx) + std::fabs(ty) + std::fabs(tz);
    if (!std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz) || mag <= 1.0F)
    {
        return false;
    }
    out[0] = tx;
    out[1] = ty;
    out[2] = tz;
    return true;
}

// WorldData witness (PoEformance workbench logic): read the game's own camera
// block — eight frustum corners, six clipping planes, the world-to-screen matrix,
// all rewritten every frame — through the pinned chain and run its four
// invariants against the followed point. One contiguous read, once per camera
// generation. The result lands in g_witness_report (Poe2TpcDbgCam out[44..49])
// and one trace line; a disagreement is the drift alarm: the camera's two
// descriptions no longer agreeing, which is what a drifted offset looks like
// before any write misbehaves. Read-only; never writes, never faults out.
void run_world_witness(void* camera) noexcept
{
    WorldWitnessLayout layout;
    layout.corners = g_config.witness_corners_offset;
    layout.planes = g_config.witness_planes_offset;
    layout.plane_stride = g_config.witness_plane_stride;
    layout.matrix = g_config.witness_matrix_offset;

    float player[3]{};
    const float* player_ptr = witness_player_pos(camera, player) ? player : nullptr;

    const std::uintptr_t wd =
        resolve_world_data(g_config.witness_chain_game_state_rva, g_config.witness_worlddata_offset);
    g_witness_report =
        world_witness_read(g_access, reinterpret_cast<void*>(wd), layout, player_ptr);

    const WitnessReport& r = g_witness_report;
    char line[384];
    std::snprintf(line, sizeof(line),
        "witness: %s unit_normals=%d corners_on_planes=%d player_inside=%d (tested=%d) "
        "corners_at_edges=%d off_edge=%.6f view=(%.6f,%.6f,%.6f) depth=%.1f aspect=%.4f "
        "margin=%.1f player=%s",
        witness_verdict_name(r.verdict), r.unit_normals ? 1 : 0, r.corners_on_planes ? 1 : 0,
        r.player_inside ? 1 : 0, r.player_tested ? 1 : 0, r.corners_at_edges ? 1 : 0, r.worst_off_edge,
        r.view_direction[0], r.view_direction[1], r.view_direction[2], static_cast<double>(r.depth),
        static_cast<double>(r.aspect), static_cast<double>(r.player_margin),
        player_ptr != nullptr ? "follow" : "none");
    poe2tpc_trace(line);
}
}
HMODULE g_module{};
HHOOK g_message_hook{};
HWND g_game_window{};
static unsigned char g_dbg_last_toggle_edge{};
static unsigned char g_dbg_last_foreground{};
static unsigned long long g_dbg_last_txn{};
static unsigned long long g_dbg_last_trans{};
static unsigned char g_dbg_last_pd{};
static unsigned long long g_dbg_pd_count{};
static unsigned long long g_dbg_toggle_txn{};
static unsigned long long g_dbg_install{};
std::uint64_t g_camera_generation{1};
ProfileSwitchModel* g_profile{};
CullingModel* g_culling{};
DepthArm* g_depth_arm{};
bool g_collision_blocked{};
bool g_collision_stepped{};
float g_collision_depth_view{};
unsigned long long g_collision_tick{};
bool g_depth_arm_logged{};
DiscoveryModel g_discovery;

// Auto-discovery (camera_candidates_mode=auto): the CameraScanner enumerates this
// process's memory itself. The region list is enumerated lazily once and kept between
// pump calls; the give-up latch keeps the runtime inert after the scanner deadline.
CameraScanner g_scanner;
std::vector<CameraScanner::Region> g_scan_regions;
bool g_scan_regions_ready{};
bool g_scanner_gave_up{};
unsigned long long g_scan_rearm_ms{};
std::atomic<bool> g_stop_requested{false};
std::atomic<bool> g_stop_complete{false};
std::atomic<bool> g_stop_indeterminate{false};
std::atomic<long long> g_last_tick_ns{};
std::uint64_t g_adapter_tick_id{}; // strictly increasing; never reset (load screens included)
on_axis::ValidatedDelta g_last_validated_delta{}; // feeds the adapter's step limiter

// ---- build validation (fail closed) ----
bool sha256_file(const wchar_t* path, BYTE out_hash[32]) noexcept
{
    bool ok = false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        BCRYPT_ALG_HANDLE alg{};
        BCRYPT_HASH_HANDLE hash{};
        if (BCRYPT_OK(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
            [&] {
                DWORD object_length = 0, result_size = 0;
                if (!BCRYPT_OK(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH,
                        reinterpret_cast<PUCHAR>(&object_length), sizeof(object_length),
                        &result_size, 0)) || object_length == 0 || object_length > 1u << 20)
                {
                    return false;
                }
                // Fixed object buffer: BCryptCreateHash requires the caller-owned
                // hash-object memory (nullptr is STATUS_INVALID_PARAMETER).
                static BYTE hash_object[4096];
                return object_length <= sizeof(hash_object) &&
                    BCRYPT_OK(BCryptCreateHash(alg, &hash, hash_object, object_length, nullptr, 0, 0));
            }())
        {
            BYTE buffer[65536];
            ok = true;
            for (;;)
            {
                DWORD read{};
                if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr) || read == 0)
                {
                    break;
                }
                if (!BCRYPT_OK(BCryptHashData(hash, buffer, read, 0)))
                {
                    ok = false;
                    break;
                }
            }
            if (ok && !BCRYPT_OK(BCryptFinishHash(hash, out_hash, 32, 0)))
            {
                ok = false;
            }
            BCryptDestroyHash(hash);
        }
        if (alg)
        {
            BCryptCloseAlgorithmProvider(alg, 0);
        }
        CloseHandle(file);
    }
    return ok;
}

// Fail-closed client check. The pinned SHA-256 lives in config/supported-builds.json next to
// the runtime DLL; TBD/unknown hashes keep the runtime inert. We check the executable exists,
// its version resource matches the pinned client tag when available, and its hash matches a
// pinned entry when present.
void write_error(const wchar_t* text) noexcept;

// Hex-parse exactly 64 digits, case-insensitive, whole string.
bool hex64_matches(const wchar_t* text, const BYTE hash[32]) noexcept
{
    for (std::size_t i = 0; i < 32; ++i)
    {
        auto hex_val = [](wchar_t c) -> int {
            if (c >= L'0' && c <= L'9') { return c - L'0'; }
            if (c >= L'a' && c <= L'f') { return c - L'a' + 10; }
            if (c >= L'A' && c <= L'F') { return c - L'A' + 10; }
            return -1;
        };
        const int hi = hex_val(text[2 * i]);
        const int lo = hex_val(text[2 * i + 1]);
        if (hi < 0 || lo < 0 || static_cast<BYTE>(((hi << 4) | lo)) != hash[i])
        {
            return false;
        }
    }
    return text[64] == L'\0';
}

std::uint32_t validate_known_files(const wchar_t* game_root) noexcept
{
    wchar_t exe[MAX_PATH * 4]{};
    swprintf_s(exe, L"%s\\PathOfExile_x64Steam.exe", game_root);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
    {
        return 0;
    }
    BYTE hash[32]{};
    if (!sha256_file(exe, hash))
    {
        return 0; // cannot hash the client: fail closed
    }
    // Pinned-hash gate: the supported-builds manifest beside the runtime DLL must name
    // this exact client hash. Absent, unreadable, or TBD manifests all fail closed.
    wchar_t module_path[MAX_PATH * 4]{};
    if (GetModuleFileNameW(g_module, module_path, MAX_PATH * 4) == 0)
    {
        return 0;
    }
    wchar_t* slash = wcsrchr(module_path, L'\\');
    if (slash == nullptr)
    {
        return 0;
    }
    *slash = L'\0';
    wchar_t manifest[MAX_PATH * 4]{};
    swprintf_s(manifest, L"%s\\supported-builds.json", module_path);
    if (GetFileAttributesW(manifest) == INVALID_FILE_ATTRIBUTES)
    {
        write_error(L"supported-builds.json is missing beside the runtime; refusing to load (fail closed)");
        return 0;
    }
    HANDLE file = CreateFileW(manifest, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    char text[16384]{};
    DWORD read{};
    const BOOL ok_read = ReadFile(file, text, sizeof(text) - 1, &read, nullptr);
    CloseHandle(file);
    if (!ok_read || read == 0)
    {
        return 0;
    }
    // Tiny JSON walk: every "exe_sha256": "<64-hex>" is a pinned hash; match any of them.
    for (char* q = text; (q = strstr(q, "\"exe_sha256\"")) != nullptr; )
    {
        q += 12; // past the closing quote of the key
        while (*q != '\0' && *q != ':' && *q != '"')
        {
            ++q; // skip whitespace between the key and the colon
        }
        if (*q != ':')
        {
            continue;
        }
        ++q;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
        {
            ++q; // skip whitespace between the colon and the value quote
        }
        if (*q != '"')
        {
            continue;
        }
        ++q; // value starts here
        wchar_t value[65]{};
        std::size_t i = 0;
        while (*q != '\0' && i < 64 && *q != '"')
        {
            value[i++] = static_cast<wchar_t>(*q++);
        }
        value[i] = L'\0';
        if (i == 64 && hex64_matches(value, hash))
        {
            return 1;
        }
    }
    write_error(L"installed client hash does not match any pinned supported build");
    return 0;
}

void write_error(const wchar_t* text) noexcept
{
    wcsncpy_s(g_error_text, text != nullptr ? text : L"", _TRUNCATE);
}

// ---- auto discovery (camera_candidates_mode=auto; reads only, never writes) ----
// Enumerate this process's committed, PRIVATE, read/write regions. Regions larger than
// 32 MB are skipped, the list is capped at 4096 regions per enumeration, and any
// unqueryable address stops the walk (fail closed; the runtime stays inert with
// whatever it found). The walk itself performs no game-memory access.
void enumerate_scannable_regions(std::vector<CameraScanner::Region>& out) noexcept
{
    out.clear();
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(info.lpMinimumApplicationAddress);
    const std::uintptr_t high = reinterpret_cast<std::uintptr_t>(info.lpMaximumApplicationAddress);
    constexpr std::uintptr_t k_max_region_bytes = 32ull << 20; // 32 MB
    constexpr std::size_t k_max_regions = 4096;
    MEMORY_BASIC_INFORMATION mbi{};
    while (addr < high && out.size() < k_max_regions)
    {
        if (VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi)) == 0 || mbi.RegionSize == 0)
        {
            break; // fail closed: cannot advance past this address
        }
        const std::uintptr_t region_base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const std::uintptr_t next = region_base + mbi.RegionSize;
        addr = next > addr ? next : addr + 0x1000; // never spin on a stuck cursor
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE)
        {
            continue; // image views and mapped files are not candidate heap
        }
        if ((mbi.Protect & PAGE_GUARD) != 0)
        {
            continue; // touching a guard page faults the thread
        }
        const DWORD rw = mbi.Protect & 0xFF;
        if (rw != PAGE_READWRITE && rw != PAGE_WRITECOPY)
        {
            continue; // 0x04 / 0x08 classes only
        }
        if (mbi.RegionSize > k_max_region_bytes)
        {
            continue; // oversized region: out of budget, skip
        }
        out.push_back(CameraScanner::Region{region_base, mbi.RegionSize});
    }
}

// Auto-discovery step for the game-thread pump. The scanner deadline re-arms: injecting
// at the main menu (before any world exists) must stay inert harmlessly and discover the
// camera itself once the player enters the world. The deadline restarts after a cooldown.
void run_auto_discovery() noexcept;

// v71: discovery runs on its own thread — its chunked heap reads stalled the
// pump's raw-input hook and the user's mouse felt laggy while the scan ran.
void run_auto_discovery_worker() noexcept
{
    while (!g_stop_requested.load())
    {
        if (g_camera == nullptr && g_config.camera_candidates_auto && g_config_valid)
        {
            run_auto_discovery();
            camera_hook_set_diag(
                g_scan_regions.size(), g_scanner.hits_seen(),
                g_scanner_gave_up ? 1ULL : 0ULL,
                g_scan_rearm_ms != 0 && GetTickCount64() < g_scan_rearm_ms
                    ? (unsigned long long)(g_scan_rearm_ms - GetTickCount64())
                    : 0ULL);
        }
        Sleep(16);
    }
}

void run_auto_discovery() noexcept
{
    if (g_scanner_gave_up)
    {
        if (g_scan_rearm_ms != 0 && GetTickCount64() >= g_scan_rearm_ms)
        {
            // v36: the region list was enumerated once (at menu time); the camera
            // object can live in a heap region that did not exist then. Re-enumerate
            // on every re-arm so in-world cameras are reachable.
            g_scan_regions_ready = false;
            g_scan_regions.clear();
            enumerate_scannable_regions(g_scan_regions);
            CameraScanner::Window w{};
            w.distance_min = g_config.distance_min;
            w.distance_max = g_config.distance_max;
            w.pitch_min = g_config.pitch_radian_min;
            w.pitch_max = g_config.pitch_radian_max;
            w.yaw_min = -100.0F; // engine yaw wraps past +-pi; band it wide
            w.yaw_max = 100.0F;
            w.coord_abs_max = 1.0e6F;
            g_scanner.set_access(g_access);
            g_scanner.set_time_budget_ms(90000);
            g_scanner.begin(g_scan_regions, w);
            g_scanner_gave_up = false;
        }
        return;
    }
    if (!g_scan_regions_ready)
    {
        g_scan_regions_ready = true; // lazy, exactly once
        enumerate_scannable_regions(g_scan_regions);
        g_scanner.set_access(g_access);
        CameraScanner::Window window;
        window.distance_min = g_config.distance_min;
        window.distance_max = g_config.distance_max;
        window.pitch_min = g_config.pitch_radian_min;
        window.pitch_max = g_config.pitch_radian_max;
        window.yaw_min = -100.0F;
        window.yaw_max = 100.0F;
        window.coord_abs_max = 1.0e6F;
        g_scanner.set_time_budget_ms(90000); // v36: a full pass over the in-world heap (2700+ regions) exceeds 10 s; the movement diff needs TWO completed passes
        g_scanner.begin(g_scan_regions, window);
        if (g_scan_regions.empty())
        {
            g_scanner_gave_up = true;
            write_error(L"auto discovery found no scannable memory regions");
            return;
        }
    }
    if (g_scanner.advance(32)) // 8 whole regions per pump keeps reads near the ~10 ms budget
    {
        g_camera = g_scanner.camera();
        g_state.camera_found = 1;
    }
    if (g_scanner.expired())
    {
        g_scanner_gave_up = true;
        g_scan_rearm_ms = GetTickCount64() + 8000; // re-arm the scan after a short cooldown
        write_error(L"auto discovery deadline reached; retrying shortly");
    }
    g_state.discovery_hits = g_scanner.hits_seen();
}

// ---- game-thread frame pump ----
std::atomic<LONG> g_delta_x{0};
std::atomic<LONG> g_delta_y{0};
LONG g_wheel_counts{}; // received and drained on the camera pump thread
bool g_raw_mouse{};
RECT g_prior_cursor_clip{}, g_reticle_clip{};
bool g_owns_cursor_clip{};

void release_reticle_clip() noexcept
{
    if (!g_owns_cursor_clip) return;
    RECT current{};
    if (GetClipCursor(&current) && EqualRect(&current, &g_reticle_clip))
        ClipCursor(GetForegroundWindow() == g_game_window ? &g_prior_cursor_clip : nullptr);
    g_owns_cursor_clip = false;
}

void confine_reticle_cursor(POINT center) noexcept
{
    RECT current{};
    if (!GetClipCursor(&current)) return;
    const RECT wanted{center.x, center.y, center.x + 1, center.y + 1};
    if (g_owns_cursor_clip && EqualRect(&current, &wanted)) return;
    if (!g_owns_cursor_clip || !EqualRect(&current, &g_reticle_clip)) g_prior_cursor_clip = current;
    if (ClipCursor(&wanted))
    {
        g_owns_cursor_clip = true;
        g_reticle_clip = wanted;
    }
}
bool g_mouse_registration_known{};
RAWINPUTDEVICE g_original_mouse{};
static bool registered_mouse(RAWINPUTDEVICE& mouse) noexcept
{
    RAWINPUTDEVICE devices[64]{};
    UINT count = 64;
    const UINT read = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
    if (read == static_cast<UINT>(-1)) { return false; }
    mouse = {1, 2, RIDEV_REMOVE, nullptr};
    for (UINT i = 0; i < read; ++i)
    {
        if (devices[i].usUsagePage == 1 && devices[i].usUsage == 2) { mouse = devices[i]; break; }
    }
    return true;
}
POINT g_last_mouse_pt{};
bool g_have_mouse_pt{};
bool g_hook_third_person_active{}; // F8 state when the camera installer hook owns third person
float g_orbit_yaw{0.0F};
static float g_cam_pitch{0.4F}; // v37: dynamic orbit pitch (mouse-driven), rad
// v39 steadycam: displayed yaw/pitch/boom lerp toward the input-accumulated
// targets every tick; the engine's own follow-lerp (0.6/0.3) otherwise fights a
// step-changed delta_v and shows up as frame jitter.
static float g_yaw_target{};
static float g_pitch_target{0.4F};
static float g_boom_smooth{700.0F};           // P3: mouse-orbit yaw accumulator
float g_engine_native_distance{0.0F}; // engine camera distance captured before first mod
bool g_native_distance_valid{false};
constexpr float kPiF = 3.14159265358979323846F;
constexpr float g_orbit_rate = 0.01F; // rad per runtime tick while an orbit key is held

// v77 rig orbit state (A triplet at cam+0x3A8/+0x3AC/+0x3B0; engine-legal position
// offset around the follow point). Native values are captured on entry and restored
// on F8-off/focus loss.
static void* g_rig_camera{};
static bool g_rig_captured{};
static float g_rig_native[3] = {0.0F, 0.0F, 0.0F};
static float g_rig_native_target[3] = {0.0F, 0.0F, 0.0F};
static bool g_rig_target_captured{};
static bool g_rig_target_written{};
static bool g_rig_has_follow{};
static float g_rig_follow_x{};
static float g_rig_follow_y{};
static bool g_rig_user_off{}; // F8-off intent: suppress auto-enter until F8-on
static std::uint64_t g_rig_write_count{};
static bool g_cursor_hidden{false};        // orbit capture hides the OS cursor
static bool g_axis_hook_ok{false};         // movement axis detour installed

static ProfileRestoreState restore_rig_pose() noexcept
{
    g_upward_stop = false;
    if (!g_rig_captured) { return ProfileRestoreState::clean; }
    ProfileRestoreState state = ProfileRestoreState::abandoned;
    if (g_camera != nullptr && g_camera == g_rig_camera)
    {
        bool ok = true;
        const auto restore = [&](std::size_t offset, float value) {
            float readback{};
            if (!g_access.write(g_camera, offset, &value, sizeof(value)) ||
                !g_access.read(g_camera, offset, &readback, sizeof(readback)) || readback != value)
            {
                ok = false;
            }
        };
        restore(g_config.rig_offset_x, g_rig_native[0]);
        restore(g_config.rig_offset_y, g_rig_native[1]);
        restore(g_config.rig_offset_z, g_rig_native[2]);
        if (g_rig_target_written && g_rig_target_captured)
        {
            for (int i = 0; i < 3; ++i) { restore(0x368 + i * sizeof(float), g_rig_native_target[i]); }
        }
        if (g_rig_zoom_base_valid && g_rig_zoom_last != g_rig_zoom_base)
        {
            restore(0x260, g_rig_zoom_base);
        }
        state = ok ? ProfileRestoreState::verified : ProfileRestoreState::impossible;
    }
    g_rig_captured = g_rig_target_written = g_rig_target_captured = g_rig_has_follow = false;
    return state;
}

static void measure_forward_travel(float x, float y, bool eligible) noexcept
{
    static float prev_x{}, prev_y{}, longitudinal{}, lateral{}, distance{};
    static int previous_key{};
    int key = 0;
    if (eligible && !(GetAsyncKeyState('A') & 0x8000) && !(GetAsyncKeyState('D') & 0x8000))
    {
        key = ((GetAsyncKeyState('W') & 0x8000) != 0) - ((GetAsyncKeyState('S') & 0x8000) != 0);
    }
    const float dx = x - prev_x, dy = y - prev_y;
    prev_x = x; prev_y = y;
    if (!key || key != previous_key || std::fabs(dx) + std::fabs(dy) > 100.0F)
    {
        longitudinal = lateral = distance = 0.0F;
        previous_key = key;
        return;
    }
    float bx{}, by{};
    if ((dx || dy) && view_offset_hook_view_fwd(bx, by))
    {
        const float fx = -bx * key, fy = -by * key;
        longitudinal += dx * fx + dy * fy;
        lateral += dy * fx - dx * fy;
        distance += std::hypot(dx, dy);
        if (distance > 24.0F)
        {
            g_last_walk_angle = std::atan2(lateral, longitudinal) * 57.29578F;
            g_last_walk_distance = distance;
        }
    }
}

void drain_mouse_delta(std::int32_t& dx, std::int32_t& dy) noexcept
{
    dx = g_delta_x.exchange(0);
    dy = g_delta_y.exchange(0);
}

static void set_engine_default_cursor(HCURSOR cursor) noexcept;

void update_cursor_hidden(bool hide) noexcept
{
    if (hide == g_cursor_hidden) { return; }
    static HCURSOR blank{};
    if (hide && blank == nullptr)
    {
        const BYTE transparent[2] = {0xFF, 0xFF};
        const BYTE black[2] = {};
        blank = CreateCursor(g_module, 0, 0, 1, 1, transparent, black);
    }
    const HCURSOR arrow = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    set_engine_default_cursor(hide ? blank : (g_engine_cursor_orig ? g_engine_cursor_orig : arrow));
    SetCursor(hide ? nullptr : arrow);
    g_cursor_hidden = hide;
}

// v88.2: the trainer window is part of "ours" while it holds the foreground, so
// opening the menu no longer drops third person / restores native behind it.

// v88.3: dragging a trainer slider must not orbit the camera: when the OS cursor
// sits over the trainer window, mouse-look releases like it does for Left Alt.

static std::uintptr_t read_module_u64(std::uintptr_t mod, std::uintptr_t rva) noexcept;

static void set_engine_default_cursor(HCURSOR blank) noexcept
{
    if (blank == nullptr) { return; }
    __try
    {
        // v89 fix 1: the constant was a preferred-base VA used as an RVA; it is
        // the real RVA 0x45ED9F8. v89 fix 2: g_module is the RUNTIME DLL handle
        // (DllMain's module param) — engine addresses need the EXE base from
        // GetModuleHandleW(nullptr), like the camera chain uses.
        *reinterpret_cast<HCURSOR*>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x45ED9F8) = blank;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}

static void set_engine_cursor_visible(bool vis) noexcept
{
    // v88.4: the engine draws its own cursor sprite from a visibility byte on its
    // window context (FUN_14174B8A0); ShowCursor alone leaves the sprite up.
    const std::uintptr_t ctx =
        read_module_u64(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)), 0x45F17A8);
    if (ctx == 0) { return; }
    __try
    {
        *reinterpret_cast<std::uint8_t*>(ctx + 0x38) = vis ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}

static std::uintptr_t read_module_u64(std::uintptr_t mod, std::uintptr_t rva) noexcept
{
    if (mod == 0) { return 0; }
    std::uintptr_t v = 0;
    __try
    {
        std::memcpy(&v, reinterpret_cast<char*>(mod) + rva, sizeof(v));
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        v = 0;
    }
    return v;
}

// v88.4: project the player (chest height) to screen fractions through the live
// camera view matrix so the reticle/cursor can stay locked next to the player
// while the camera pitches, instead of riding a fixed screen point.
static bool project_world(float wx, float wy, float wz, float& fx, float& fy,
                          int& client_w, int& client_h) noexcept
{
    if (g_camera == nullptr) { return false; }
    float view[16] = {0};
    if (!g_access.read(g_camera, 0x200, view, sizeof(view))) { return false; }
    std::uint32_t sw_bits = 0, sh_bits = 0;
    g_access.read(g_camera, 0x270, &sw_bits, 4);
    g_access.read(g_camera, 0x274, &sh_bits, 4);
    client_w = static_cast<int>(sw_bits);
    client_h = static_cast<int>(sh_bits);
    if (client_w < 2 || client_h < 2) { return false; }
    // Translation is the final group of four floats. Forward points have positive depth.
    const float vx = view[0] * wx + view[4] * wy + view[8] * wz + view[12];
    const float vy = view[1] * wx + view[5] * wy + view[9] * wz + view[13];
    const float vz = view[2] * wx + view[6] * wy + view[10] * wz + view[14];
    if (!(vz > 1.0F)) { return false; }
    const float kFov = 0.7853981634F; // engine projection fov (pi/4, refs=1 const)
    const float f = 1.0F / std::tan(kFov * 0.5F);
    const float aspect = static_cast<float>(client_w) / static_cast<float>(client_h);
    const float ndc_x = (vx / vz) * f / aspect;
    const float ndc_y = (vy / vz) * f;
    fx = (ndc_x + 1.0F) * 0.5F;
    fy = (1.0F - ndc_y) * 0.5F;
    return std::isfinite(fx) && std::isfinite(fy);
}

static bool project_player_screen(float& fx, float& fy, float off_px_x, float off_px_y,
                                  int& client_w, int& client_h) noexcept
{
    float follow[3] = {0};
    if (!rig_follow_pos(g_camera, follow)) { return false; }
    // chest height above the follow plane (engine is Z-down).
    const float pz = follow[2] - 70.0F;
    float fx2 = 0.0F, fy2 = 0.0F;
    if (!project_world(follow[0], follow[1], pz, fx2, fy2, client_w, client_h)) { return false; }
    fx = fx2;
    fy = fy2;
    float sx = fx * static_cast<float>(client_w) + off_px_x;
    float sy = fy * static_cast<float>(client_h) + off_px_y;
    sx = sx < 0.0F ? 0.0F : (sx > static_cast<float>(client_w) ? static_cast<float>(client_w) : sx);
    sy = sy < 0.0F ? 0.0F : (sy > static_cast<float>(client_h) ? static_cast<float>(client_h) : sy);
    fx = sx / static_cast<float>(client_w);
    fy = sy / static_cast<float>(client_h);
    return true;
}

static bool cursor_over_trainer() noexcept
{
    if (!trainer_ui::open()) { return false; }
    POINT pt;
    if (GetCursorPos(&pt) == FALSE) { return false; }
    HWND under = WindowFromPoint(pt);
    if (under == nullptr) { return false; }
    return GetAncestor(under, GA_ROOT) == trainer_ui::hwnd();
}

static bool game_foreground() noexcept
{
    const HWND fg = GetForegroundWindow();
    if (fg == g_game_window) { return true; }
    if (g_game_window != nullptr && GetAncestor(fg, GA_ROOTOWNER) == g_game_window) { return true; }
    return trainer_ui::open() && fg == trainer_ui::hwnd();
}

bool hotkey_pressed(std::uint32_t vk) noexcept
{
    static bool previous[256]{};
    if (vk==0 || vk>=256) return false;
    const bool down=(GetAsyncKeyState(static_cast<int>(vk)) & 0x8000)!=0;
    const bool edge=down && !previous[vk];
    previous[vk]=down;
    return edge;
}

static HWND g_pump_hwnd{}; // v39: re-register target for the raw-input reclaim

void tick_pump() noexcept
{
    // An early exit for loading, a missing camera or a stopped session releases capture.
    struct CursorFrame
    {
        bool captured{};
        ~CursorFrame() { if (!captured) release_reticle_clip(); }
    } cursor_frame;
    ++g_state.callback_count;
    const LONG wheel_counts = g_wheel_counts;
    g_wheel_counts = 0;
    // v44: hotkey edges are consumed once per tick. hotkey_pressed() keeps a
    // static previous-state per vk, so querying the same key twice in one tick
    // (hook branch + profile frame) starved the second reader of the edge.
    const bool hot_toggle = hotkey_pressed(g_config.toggle_key);
    if (hot_toggle) { g_dbg_last_toggle_edge = 1; }
    // v57: while the camera is unvalidated the tick returns before the profile
    // step, so a hotkey edge here would be dropped. Hold it as pending intent and
    // feed it to the first profile frame once the camera validates.
    static bool g_pending_toggle = false;
    if (hot_toggle && g_camera == nullptr) { g_pending_toggle = true; }
    g_dbg_last_foreground = game_foreground() ? 1 : 0;
    const bool hot_shoulder = hotkey_pressed(g_config.shoulder_key);
    const bool hot_swap = hotkey_pressed(g_config.swap_shoulder_key);
    const bool hot_p1 = hotkey_pressed(g_config.preset1_key);
    const bool hot_p2 = hotkey_pressed(g_config.preset2_key);
    const bool hot_p3 = hotkey_pressed(g_config.preset3_key);
    // v39: the game re-registers the mouse device on focus changes and the raw
    // input then flows to the GAME window only; re-claim it for the pump every
    // ~0.5 s so mouse-look keeps receiving (delivery was ~3% without this).
    {
        static int re_reg39 = 0;
        if (g_raw_mouse && g_config.orbit_reclaim && (++re_reg39 & 0x3F) == 0 && g_pump_hwnd != nullptr)
        {
            RAWINPUTDEVICE rd39{};
            rd39.usUsagePage = 0x01;
            rd39.usUsage = 0x02;
            rd39.dwFlags = RIDEV_INPUTSINK;
            rd39.hwndTarget = g_pump_hwnd;
            RegisterRawInputDevices(&rd39, 1, sizeof(rd39));
        }
    }
    // Camera damping uses elapsed pump time, including sub-millisecond intervals.
    const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto previous_ns = g_last_tick_ns.exchange(now_ns, std::memory_order_relaxed);
    const float delta_time = previous_ns == 0 ? 0.016F :
        std::chrono::duration<float>(std::chrono::nanoseconds(now_ns - previous_ns)).count();

    if (g_stop_requested.load())
    {
        // Logical stop on the game thread: restore profile + culling, then signal.
        if (g_profile != nullptr && g_config_valid)
        {
            CameraLayout layout = g_config.layout;
            ProfileFrame frame{};
            frame.camera = g_camera;
            frame.session.camera = reinterpret_cast<std::uintptr_t>(g_camera);
            frame.session.generation = g_camera_generation;
            frame.foreground = true;
            frame.stop_requested = true;
            const ProfileStepResult r = g_profile->step(g_access, layout, frame);
            g_state.restore_state = static_cast<std::uint32_t>(r.restore_state);
            g_state.restore_write_count = r.restore_write_count;
            g_state.game_state_writes_enabled = 0;
        }
        if (g_culling != nullptr && g_culling->active() && g_config.can_set_culling_distance())
        {
            g_culling->restore(g_access, g_camera, g_config.layout, g_config.culling_offset);
        }
        const auto rig_restore = restore_rig_pose();
        if (rig_restore != ProfileRestoreState::clean &&
            g_state.restore_state != static_cast<std::uint32_t>(ProfileRestoreState::impossible))
        {
            g_state.restore_state = static_cast<std::uint32_t>(rig_restore);
        }
        view_offset_hook_set(false, 0.0F, 0.0F);
        axis_hook_set_rotation(1.0F, 0.0F, false);
        cursor_vis_hook_set_pin(false, 0, 0);
        cursor_vis_hook_set_mode(0);
        cursor_vis_hook_set_force(false);
        update_cursor_hidden(false);
        set_engine_cursor_visible(true);
        reticle_destroy();
        if (trainer_ui::hwnd() != nullptr) { DestroyWindow(trainer_ui::hwnd()); }
        cursor_vis_hook_uninstall();
        view_offset_hook_uninstall();
        camera_hook_zoom_clamp(0);
        camera_hook_uninstall();
        axis_hook_uninstall();
        g_state.third_person = false;
        RAWINPUTDEVICE live_mouse{};
        if (g_raw_mouse && g_mouse_registration_known && registered_mouse(live_mouse) &&
            live_mouse.hwndTarget == g_pump_hwnd)
        {
            RegisterRawInputDevices(&g_original_mouse, 1, sizeof(g_original_mouse));
        }
        if (g_pump_hwnd != nullptr) { DestroyWindow(g_pump_hwnd); }
        return;
    }

    if (!g_config_valid)
    {
        return; // inert: config not validated
    }

    // v77: before auto-discovery, resolve the installer camera through the pinned
    // GameState chain. This is the object the installer writes (view at +0x200,
    // A-offset at +0x3A8); it exists in-world even when the value-window scanner
    // locks onto a zero-filled decoy. Fail closed: a dead row falls back.
    if (!camera_hook_installed() && g_config.rig_enabled && g_config.rig_use_chain)
    {
        void* chain = resolve_rig_camera();
        if (chain != nullptr && view_row_alive(g_access, chain))
        {
            if (g_camera != chain)
            {
                ++g_camera_generation;
            }
            g_camera = chain;
            g_state.camera_found = 1;
        }
    }

    // Installer-hook path: on this engine the camera object is not writable state (the
    // engine recomputes raw_view/raw_basis every frame), so third person is driven purely
    // through the installer stub delta. F8 toggles; delta=0 returns to native framing.
    // Culling installs from the same raw inputs and follows automatically.
    if (camera_hook_installed())
    {
        const bool hook_toggle = hot_toggle;
        if (hook_toggle)
        {
            g_hook_third_person_active = !g_hook_third_person_active;
        }
        const bool third_person = g_hook_third_person_active && g_config.third_person_enabled;
        // Fail closed: the delta only arms when the stub's stashed engine inputs are
        // live and finite (torn-read guard; invalid => native camera, delta 0).
        float in_view[16];
        float in_basis[16];
        float in_pos1[4] = {0.0F, 0.0F, 0.0F, 0.0F}; // player world position (arg5)
        float in_pos2[4] = {0.0F, 0.0F, 0.0F, 0.0F}; // camera world position (arg2 row 3)
        const bool engine_live =
            camera_hook_snapshot(in_view, in_basis, in_pos1, in_pos2) &&
            std::isfinite(in_basis[12]) && std::isfinite(in_basis[13]) && std::isfinite(in_basis[14]) &&
            std::isfinite(in_pos1[0]) && std::isfinite(in_pos1[1]) && std::isfinite(in_pos1[2]);
        float delta[3] = {0.0F, 0.0F, 0.0F};
        // v17: caller raw camera-distance value (installer's [rsp+0x1B0] channel).
        // 0 = native; >0 = engine computes its own camera state displaced by
        // raw * kRawZoomScale along the engine axis (engine-legal zoom channel).
        float raw_tp = 0.0F;
        if (third_person && engine_live)
        {
            // P3b SAFE ORBIT (v7): arrow-key yaw orbit. raw_view rows 0..2 are the
            // engine's rotation (verified orthonormal); raw_basis is a SCALE matrix
            // (diag ~1.57/3.73/1.03) and its rows are NEVER touched - rotating them
            // is what blacked v5. Mouse stays 100% free (mouse = gameplay input in
            // PoE2; raw mouse capture is banned). Fail-closed: rows must pass the
            // orthonormality gate before vcam arms; any invalid tick drops to
            // delta-only.
            float rot_ok = true;
            for (std::size_t r = 0; r < 3 && rot_ok; ++r)
            {
                const float* v = in_view + r * 4;
                rot_ok = std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
            }
            if (rot_ok)
            {
                const float* r0 = in_view;
                const float* r1 = in_view + 4;
                const float* r2 = in_view + 8;
                const float dot = r0[0]*r1[0] + r0[1]*r1[1] + r0[2]*r1[2];
                const float n0 = r0[0]*r0[0] + r0[1]*r0[1] + r0[2]*r0[2];
                const float n1 = r1[0]*r1[0] + r1[1]*r1[1] + r1[2]*r1[2];
                rot_ok = std::isfinite(dot) && std::isfinite(n0) && std::isfinite(n1) &&
                         std::abs(dot) < 0.15F && std::abs(n0 - 1.0F) < 0.15F &&
                         std::abs(n1 - 1.0F) < 0.15F;
            }
            float out_view[12];
            float out_basis[12]; // stashed scale rows, unchanged (never rotated)
            bool vcam_ok = false;
            // v30: native-row cache. The engine re-feeds the displaced (rotated)
            // view rows back as raw input, so rotating in_view every tick COMPOUNDS
            // (camera spins away -> black world). Cache the native rows: a tick
            // whose in_view matches the cache is a native call (update the cache);
            // one matching R*cache is a feedback echo (keep the cache). Rotation
            // always sources from the cache.
            static bool s_have_native = false;
            static float s_native_rows[12];
            const float* src_rows = in_view;
            if (s_have_native)
            {
                // build R = Rpitch(Ryaw) applied per row for the echo comparison
                const float y_c = std::cos(g_orbit_yaw), y_s = std::sin(g_orbit_yaw);
                const float pth = g_config.vcam_pitch_deg * 0.0174532925F;
                const float cp = std::cos(pth), sp = std::sin(pth);
                // same axis construction as the w/r block: u from the live
                // camera-player vector, yawed, then r = normalize(cross(z, u_yawed))
                const float ddx = in_pos2[0] - in_pos1[0];
                const float ddy = in_pos2[1] - in_pos1[1];
                const float ddz = in_pos2[2] - in_pos1[2];
                const float dd = std::sqrt(ddx * ddx + ddy * ddy + ddz * ddz);
                const float u0 = dd > 1.0F ? ddx / dd : 0.4665306F;
                const float u1 = dd > 1.0F ? ddy / dd : 0.4665306F;
                const float u2 = dd > 1.0F ? ddz / dd : 0.7514641F;
                const float uy0 = u0 * y_c - u1 * y_s;
                const float uy1 = u0 * y_s + u1 * y_c;
                const float rly = std::sqrt(uy0 * uy0 + uy1 * uy1);
                float rx = 0.0F, ry = 0.0F;
                if (rly > 1e-4F) { rx = -uy1 / rly; ry = uy0 / rly; }
                float rot[12];
                for (int ri = 0; ri < 3; ++ri)
                {
                    const float x0 = s_native_rows[ri * 3 + 0], y0 = s_native_rows[ri * 3 + 1], z0 = s_native_rows[ri * 3 + 2];
                    // yaw, then full Rodrigues pitch around r (r.z = 0)
                    const float x = x0 * y_c - y0 * y_s;
                    const float y = x0 * y_s + y0 * y_c;
                    const float z = z0;
                    const float cr = rx * x + ry * y;
                    const float cx = ry * z;
                    const float cy = -rx * z;
                    const float cz = rx * y - ry * x;
                    rot[ri * 3 + 0] = x * cp + cx * sp + rx * cr * (1.0F - cp);
                    rot[ri * 3 + 1] = y * cp + cy * sp + ry * cr * (1.0F - cp);
                    rot[ri * 3 + 2] = z * cp + cz * sp;
                }
                float dN = 0.0F, dR = 0.0F;
                for (int ri = 0; ri < 12; ++ri)
                {
                    dN += std::fabs(in_view[ri] - s_native_rows[ri]);
                    dR += std::fabs(in_view[ri] - rot[ri]);
                }
                if (dN <= dR)
                {
                    std::memcpy(s_native_rows, in_view, 12 * sizeof(float)); // native tick
                }
                else
                {
                    src_rows = s_native_rows; // feedback echo: rotate from the cache
                }
            }
            else
            {
                std::memcpy(s_native_rows, in_view, 12 * sizeof(float));
                s_have_native = true;
            }
            // v26: the pump's snapshot read tears against the game thread's writes
            // (in_view rows arrive half-old/half-new on some ticks), so a strict
            // per-tick orthonormality gate FLAPS and the renderer alternates
            // vcam/native rows every frame - the flicker. Hold the last good rows
            // through flap ticks (see the hold block after the rot block).
            static bool s_vcam_armed = false;
            static float s_out_view[12];
            static float s_out_basis[12];
            static int s_bad_ticks = 0;
            if (rot_ok)
            {
                for (std::size_t r = 0; r < 3; ++r)
                {
                    std::memcpy(out_basis + r * 3, in_basis + r * 4, 3 * sizeof(float));
                }
                float dxy = 0.0F;
                if (GetAsyncKeyState(VK_LEFT) & 0x8000) dxy -= g_orbit_rate;
                if (GetAsyncKeyState(VK_RIGHT) & 0x8000) dxy += g_orbit_rate;
                g_orbit_yaw += dxy;
                while (g_orbit_yaw > kPiF) { g_orbit_yaw -= 2.0F * kPiF; }
                while (g_orbit_yaw < -kPiF) { g_orbit_yaw += 2.0F * kPiF; }
                const float yaw_c = std::cos(g_orbit_yaw);
                const float yaw_s = std::sin(g_orbit_yaw);
                vcam_ok = true;
                for (std::size_t r = 0; r < 3; ++r)
                {
                    const float* row = src_rows + r * 4;
                    const float x = row[0], y = row[1];
                    if (!std::isfinite(x) || !std::isfinite(y)) { vcam_ok = false; break; }
                    out_view[r * 3 + 0] = x * yaw_c - y * yaw_s;
                    out_view[r * 3 + 1] = x * yaw_s + y * yaw_c;
                    out_view[r * 3 + 2] = row[2];
                }
            }
            // v26 hold: save the good rows; flap ticks re-arm with the held copies
            // instead of dropping to native rows mid-frame.
            if (rot_ok)
            {
                s_vcam_armed = true;
                s_bad_ticks = 0;
                std::memcpy(s_out_view, out_view, 12 * sizeof(float));
                std::memcpy(s_out_basis, out_basis, 12 * sizeof(float));
            }
            else if (s_vcam_armed && ++s_bad_ticks <= 64)
            {
                rot_ok = true;
                vcam_ok = true;
                std::memcpy(out_view, s_out_view, 12 * sizeof(float));
                std::memcpy(out_basis, s_out_basis, 12 * sizeof(float));
            }
            // v39: preset hotkeys (F5/F6/F7) snap the orbit targets.
            if (hot_p1)
            {
                g_yaw_target = g_config.preset1_yaw;
                g_pitch_target = g_config.preset1_pitch;
                g_boom_smooth = g_config.preset1_dist;
            }
            if (hot_p2)
            {
                g_yaw_target = g_config.preset2_yaw;
                g_pitch_target = g_config.preset2_pitch;
                g_boom_smooth = g_config.preset2_dist;
            }
            if (hot_p3)
            {
                g_yaw_target = g_config.preset3_yaw;
                g_pitch_target = g_config.preset3_pitch;
                g_boom_smooth = g_config.preset3_dist;
            }
            // v39: integrate input into targets, then lerp displayed values.
            {
                int mdx39 = 0, mdy39 = 0;
                // (mouse deltas were already drained above for the model; the
                //  targets advance from the decision below instead)
            }
            // v37: hook-mode orbit input. Mouse-look deltas and arrow keys drive
            // the virtual axis (yaw around the character, pitch toward the horizon);
            // the POSITION delta then carries the whole third-person rig (look-at
            // follows the displaced camera, so no view-row rotation is needed -
            // that was the black-world path).
            if (g_mouse != nullptr)
            {
                MouseLookInput mi{};
                int mdx = 0, mdy = 0;
                drain_mouse_delta(mdx, mdy);
                mi.delta_x = mdx;
                mi.delta_y = mdy;
                mi.control_enabled = true;
                const HWND fg37 = GetForegroundWindow();
                mi.foreground = game_foreground() ||
                    (g_game_window != nullptr && GetAncestor(fg37, GA_ROOTOWNER) == g_game_window);
                mi.alt_held = (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0;
                mi.alt_toggle = g_config.alt_cursor_toggle;
                mi.settings_open = trainer_ui::open() || cursor_over_trainer();
                const MouseLookDecision dec37 = g_mouse->step(mi);
                if (void* const reg39 = camera_hook_slot_base(); reg39 != nullptr)
                {
                    auto* b39 = reinterpret_cast<std::uint8_t*>(reg39);
                    const float fmdx = (float)mdx;
                    const float fmdy = (float)mdy;
                    const float farb = (float)(dec37.arbitration == MouseLookArbitration::captured ? 1 : 0);
                    std::memcpy(b39 + 0xAB0, &fmdx, 4);
                    std::memcpy(b39 + 0xAB4, &fmdy, 4);
                    std::memcpy(b39 + 0xAB8, &farb, 4);
                }
                if (dec37.arbitration == MouseLookArbitration::captured)
                {
                    g_yaw_target += dec37.yaw_delta;
                    float np = g_pitch_target - dec37.pitch_delta;
                    if (np < g_config.mouse.pitch_min) { np = g_config.mouse.pitch_min; }
                    if (np > g_config.mouse.pitch_max) { np = g_config.mouse.pitch_max; }
                    g_pitch_target = np;
                }
                if (GetAsyncKeyState(VK_LEFT) & 0x8000) { g_yaw_target -= g_orbit_rate; }
                if (GetAsyncKeyState(VK_RIGHT) & 0x8000) { g_yaw_target += g_orbit_rate; }
                while (g_yaw_target > kPiF) { g_yaw_target -= 2.0F * kPiF; }
                while (g_yaw_target < -kPiF) { g_yaw_target += 2.0F * kPiF; }
            }
            // v39 steadycam: lerp displayed orbit state toward the targets, and
            // lerp the boom toward the config distance. smooth=1 is instant.
            {
                const float k39 = g_config.orbit_smooth;
                g_orbit_yaw += (g_yaw_target - g_orbit_yaw) * k39;
                g_cam_pitch += (g_pitch_target - g_cam_pitch) * k39;
                g_boom_smooth += (g_config.third_person.distance - g_boom_smooth) * k39;
                if (void* const reg39 = camera_hook_slot_base(); reg39 != nullptr)
                {
                    auto* b39 = reinterpret_cast<std::uint8_t*>(reg39);
                    const float fyt = g_yaw_target;
                    const float foy = g_orbit_yaw;
                    std::memcpy(b39 + 0xBC0, &fyt, 4);
                    std::memcpy(b39 + 0xBC4, &foy, 4);
                }
                while (g_orbit_yaw > kPiF) { g_orbit_yaw -= 2.0F * kPiF; }
                while (g_orbit_yaw < -kPiF) { g_orbit_yaw += 2.0F * kPiF; }
            }
            // v23 vcam orbit: the virtual camera sits BEHIND and BELOW the
            // character (boom along a yaw+pitch-rotated view axis) instead of
            // pulling back along the steep iso axis, which exits the rendered
            // volume (the beige captures). The adapter validates/ramps the boom
            // along the rotated axis; delta = pos_v - pos_e = -(boom*w + d_e*u);
            // the stashed view rows get the same world rotation (yaw above, pitch
            // here) so the engine renders the virtual basis. Fail-closed: any
            // invalid gate drops to the delta-only path.
            const float dx1 = in_pos2[0] - in_pos1[0];
            const float dy1 = in_pos2[1] - in_pos1[1];
            const float dz1 = in_pos2[2] - in_pos1[2];
            const float d_e = std::sqrt(dx1 * dx1 + dy1 * dy1 + dz1 * dz1);
            float u[3] = {0.4665306F, 0.4665306F, 0.7514641F};
            if (d_e > 1.0F && std::isfinite(d_e))
            {
                u[0] = dx1 / d_e; u[1] = dy1 / d_e; u[2] = dz1 / d_e;
            }
            // pitch axis r = normalize(cross(z, u)); w = u*cos + (r x u)*sin lowers
            // the camera elevation (Rodrigues, r.u = 0).
            float rl = std::sqrt(u[0] * u[0] + u[1] * u[1]);
            float w[3] = {u[0], u[1], u[2]};
            float r[3] = {0.0F, 0.0F, 0.0F};
            if (rl > 1e-4F)
            {
                const float kVcamPitch = g_cam_pitch; // v37: dynamic orbit pitch
                const float cp = std::cos(kVcamPitch), sp = std::sin(kVcamPitch);
                // rows carry yaw FIRST then pitch (row loop below); w/r follow the
                // same order: yaw u, pitch axis r = normalize(cross(z, u_yawed)),
                // w = Rpitch(r)(u_yawed)  (r.u = 0 kills the third Rodrigues term).
                const float yaw_c = std::cos(g_orbit_yaw);
                const float yaw_s = std::sin(g_orbit_yaw);
                const float uy[3] = {u[0] * yaw_c - u[1] * yaw_s,
                                     u[0] * yaw_s + u[1] * yaw_c,
                                     u[2]};
                const float rly = std::sqrt(uy[0] * uy[0] + uy[1] * uy[1]);
                if (rly > 1e-4F)
                {
                    r[0] = -uy[1] / rly; r[1] = uy[0] / rly; r[2] = 0.0F;
                    const float kx = r[1] * uy[2] - r[2] * uy[1];
                    const float ky = r[2] * uy[0] - r[0] * uy[2];
                    const float kz = r[0] * uy[1] - r[1] * uy[0];
                    w[0] = uy[0] * cp + kx * sp;
                    w[1] = uy[1] * cp + ky * sp;
                    w[2] = uy[2] * cp + kz * sp;
                }
            }
            constexpr on_axis::AdapterParams params = {
                {kCameraViewAxis[0], kCameraViewAxis[1], kCameraViewAxis[2]}, // |axis| verified 1.000000
                kNativeCameraDistance, 1000.0F, 1.0F, 800.0F, 0.5F, 0.01F};
            camera_hook_set_debug(rot_ok ? 1 : 0, vcam_ok ? 1 : 0);
            camera_hook_set_dbasis(g_config.vcam_dbasis ? 1 : 0);
            // v24/v27: delta-only mode wants the NEGATIVE side (camera 1443-1743u
            // from the player; positive deltas land where the engine's zoom clamp /
            // render volume fights the displacement - beige or bimodal frames).
            // vcam mode wants POSITIVE: pos_v = player + boom*w (camera side, low,
            // above ground); negative put it inside the terrain (black frames).
            const bool kUseVcam = g_config.vcam_rows; // v29: config-gated (experiment matrix)
            // v37: the position rig (vcam_dpos) always rides the orbit axis w;
            // the plain pull-back (dpos off) rides the engine axis u.
            const bool orbit_rig = g_config.vcam_dpos || kUseVcam;
            on_axis::AdapterParams params_w = params;
            params_w.axis = orbit_rig ? on_axis::Vec3f{w[0], w[1], w[2]}
                                      : on_axis::Vec3f{u[0], u[1], u[2]};
            params_w.native_distance = d_e;
            on_axis::DesiredCameraState desired{};
            desired.player_pos = {in_pos1[0], in_pos1[1], in_pos1[2]};
            desired.camera_pos = {in_pos2[0], in_pos2[1], in_pos2[2]};
            desired.desired_distance =
                orbit_rig ? g_boom_smooth
                          : -g_config.third_person.distance;
            desired.delta_time = delta_time > 0.0F && delta_time <= params.stale_ticks
                                     ? delta_time
                                     : 0.016F; // clamp load-screen hitches
            desired.tick_id = ++g_adapter_tick_id; // strictly increasing, never reset
            const on_axis::ValidatedDelta d = on_axis::ProjectAndValidate(
                desired, params_w.axis, params_w, desired.tick_id, g_last_validated_delta);
            if (d.valid)
            {
                g_last_validated_delta = d;
                float dv[3];
                d.xyz(dv); // ~= boom * w (ramped)
                // vcam placement delta = pos_v - pos_e (or zero when dpos off)
                float delta_v[3];
                if (g_config.vcam_dpos)
                {
                    delta_v[0] = dv[0] - d_e * u[0];
                    delta_v[1] = dv[1] - d_e * u[1];
                    delta_v[2] = dv[2] - d_e * u[2];
                }
                else
                {
                    delta_v[0] = 0.0F;
                    delta_v[1] = 0.0F;
                    delta_v[2] = 0.0F;
                }
                if (vcam_ok && kUseVcam && g_config.vcam_store)
                {
                    // v33: look-at orientation (spring-arm/crane pattern): build the
                    // view basis directly from eye=pos_v, target=player. The stash is
                    // stored transposed (basis as columns), which made every
                    // rotate-rows convention guess ambiguous; look-at needs no
                    // convention: b0=right, b1=up', b2=-forward, written into the
                    // stash's transposed layout (S[r][i] = b_i[r]).
                    // pitch the stashed rows with FULL Rodrigues around the yawed
                    // pitch axis r (rows are orthonormal; r.row != 0 for two rows)
                    const float kVcamPitch = g_config.vcam_pitch_deg * 0.0174532925F;
                    const float cp = std::cos(kVcamPitch), sp = std::sin(kVcamPitch);
                    for (std::size_t ri = 0; ri < 3; ++ri)
                    {
                        float* row = out_view + ri * 3;
                        const float x = row[0], y = row[1], z = row[2];
                        const float cr = r[0] * x + r[1] * y + r[2] * z;
                        const float cx = r[1] * z - r[2] * y;
                        const float cy = r[2] * x - r[0] * z;
                        const float cz = r[0] * y - r[1] * x;
                        row[0] = x * cp + cx * sp + r[0] * cr * (1.0F - cp);
                        row[1] = y * cp + cy * sp + r[1] * cr * (1.0F - cp);
                        row[2] = z * cp + cz * sp + r[2] * cr * (1.0F - cp);
                    }
                    // v32: pad rows to 16B with the engine's own w lane (basis
                    // row2 carries affine 1; view rows carry 0).
                    float ov16[12];
                    float ob16[12];
                    if (g_config.vcam_lookat)
                    {
                        const float ex = in_pos1[0] + dv[0];
                        const float ey = in_pos1[1] + dv[1];
                        const float ez = in_pos1[2] + dv[2];
                        float fx = in_pos1[0] - ex, fy = in_pos1[1] - ey, fz = in_pos1[2] - ez;
                        const float fl = std::sqrt(fx * fx + fy * fy + fz * fz) + 1e-6F;
                        fx /= fl; fy /= fl; fz /= fl;             // forward
                        // right = normalize(cross(worldZ, forward)) - engine
                        // handedness (verified against native col0 = (0.707,-0.707,0)
                        // for native forward = -u; cross(forward,worldZ) mirrors).
                        float rx = 0.0F - fy, ry = fx * 1.0F - 0.0F, rz = 0.0F;
                        const float rl2 = std::sqrt(rx * rx + ry * ry) + 1e-6F;
                        rx /= rl2; ry /= rl2; rz = 0.0F;
                        // up' = cross(right, forward)
                        const float ux = ry * fz - rz * fy;
                        const float uy = rz * fx - rx * fz;
                        const float uz = rx * fy - ry * fx;
                        for (int ri = 0; ri < 3; ++ri)
                        {
                            ov16[ri * 4 + 0] = (ri == 0 ? rx : (ri == 1 ? ry : rz));
                            ov16[ri * 4 + 1] = (ri == 0 ? ux : (ri == 1 ? uy : uz));
                            ov16[ri * 4 + 2] = (ri == 0 ? -fx : (ri == 1 ? -fy : -fz));
                            ov16[ri * 4 + 3] = in_view[ri * 4 + 3];
                        }
                    }
                    if (!g_config.vcam_lookat)
                    {
                        for (int ri = 0; ri < 3; ++ri)
                        {
                            ov16[ri * 4 + 0] = out_view[ri * 3 + 0];
                            ov16[ri * 4 + 1] = out_view[ri * 3 + 1];
                            ov16[ri * 4 + 2] = out_view[ri * 3 + 2];
                            ov16[ri * 4 + 3] = in_view[ri * 4 + 3];
                            ob16[ri * 4 + 0] = in_basis[ri * 4 + 0];
                            ob16[ri * 4 + 1] = in_basis[ri * 4 + 1];
                            ob16[ri * 4 + 2] = in_basis[ri * 4 + 2];
                            ob16[ri * 4 + 3] = in_basis[ri * 4 + 3];
                        }
                    }
                    camera_hook_set_vcam(ov16, ob16, delta_v);
                }
                else if (orbit_rig)
                {
                    // v37: position rig through the delta path (no row store): the
                    // displaced camera + engine look-at IS the third-person/orbit rig.
                    camera_hook_set_delta(delta_v);
                }
                else
                {
                    camera_hook_set_delta(dv);
                }
                camera_hook_set_raw_tp(0.0F);
            }
            else
            {
                g_last_validated_delta = on_axis::ValidatedDelta{}; // restart ramp after refusals
                camera_hook_set_delta(delta); // delta is zero: native camera (fail safe)
                camera_hook_set_raw_tp(0.0F);
            }
        }
        else
        {
            camera_hook_set_delta(delta); // native (delta=0)
            // v19: toggle-off / dead-engine fail-safe must also release the engine's
            // zoom channel, otherwise raw_tp keeps the last pull-back forever.
            camera_hook_set_raw_tp(0.0F);
        }
        // v38: owned camera-field writes. The stub captures the camera object
        // (rcx) at slot 0x220 every call; when the arm flag (slot 0x228) is set,
        // copy the six input floats from region 0x230..0x247 into the engine's
        // own fields (+0x260..+0x274) so orbit/zoom ride the engine's input
        // channel instead of fighting it.
        // v40: while third person is active the runtime OWNS the distance field
        // (+0x260, the engine's per-frame zoom input): write the smoothed boom
        // there every tick and let the engine's own updater place the camera with
        // its own look-at. The hook position rig (vcam_dpos) shifts translation
        // without the look-at following it, which produced the horizon/beige view;
        // the field path keeps view and look-at consistent. Fields 1..5 stay
        // probe-owned (slot values), field 0 is runtime-owned.
        if (void* const reg = camera_hook_slot_base(); reg != nullptr)
        {
            auto* b = reinterpret_cast<std::uint8_t*>(reg);
            std::uint64_t cam_base = *reinterpret_cast<const std::uint64_t*>(b + 0xC00);
            if (cam_base != 0 && !view_row_alive(g_access, reinterpret_cast<const void*>(cam_base)))
            {
                cam_base = 0; // area transition: object reused; skip this tick
            }
            const bool arm = third_person && engine_live;
            b[0xC08] = arm ? 1 : 0;
            b[0xC09] = (arm && g_config.eye_over) ? 1 : 0;
            if (!(g_config.vcam_full && arm)) { b[0xC0B] = 0; }
            // v49/v74: ChatGPT's rig produces ONE consistent (E,V) pair per tick;
            // the stub writes it at the installer handoff ([r9]=eye, [rdx]=view).
            if (g_config.vcam_full && arm)
            {
                static Boom g_boom = {false, 0.0F};
                Frame fr;
                fr.feet.x = in_pos1[0]; fr.feet.y = in_pos1[1]; fr.feet.z = in_pos1[2];
                fr.facing.x = in_pos2[0] - in_pos1[0];
                fr.facing.y = in_pos2[1] - in_pos1[1];
                fr.facing.z = in_pos2[2] - in_pos1[2];
                fr.height = g_config.third_person.character_height;
                fr.dt = delta_time;
                fr.sweep = nullptr; // collision pull-in is a later item
                fr.world = nullptr;
                Pose p = ::third_person(fr, &shipped, &g_boom);
                std::memcpy(b + 0xC30, &p.eye, sizeof(p.eye));
                std::memcpy(b + 0xC40, p.view, 16);
                b[0xC0B] = 1;
            }
            if (cam_base != 0 && arm)
            {
                // v41: publish the desired eye (player + boom*orbit-axis) for the
                // stub's r9 overwrite (cam+0x1C0 + frustum source). w is
                // recomputed here (the rig's copy is in a nested scope): u = the
                // engine camera axis, tilted by the orbit pitch around r.
                {
                    const float ddx2 = in_pos2[0] - in_pos1[0];
                    const float ddy2 = in_pos2[1] - in_pos1[1];
                    const float ddz2 = in_pos2[2] - in_pos1[2];
                    const float d_e2 = std::sqrt(ddx2 * ddx2 + ddy2 * ddy2 + ddz2 * ddz2);
                    float u2[3] = {0.4665306F, 0.4665306F, 0.7514641F};
                    if (d_e2 > 1.0F)
                    {
                        u2[0] = ddx2 / d_e2; u2[1] = ddy2 / d_e2; u2[2] = ddz2 / d_e2;
                    }
                    const float yc2 = std::cos(g_orbit_yaw), ys2 = std::sin(g_orbit_yaw);
                    const float uy0 = u2[0] * yc2 - u2[1] * ys2;
                    const float uy1 = u2[0] * ys2 + u2[1] * yc2;
                    const float uy2 = u2[2];
                    const float rly2 = std::sqrt(uy0 * uy0 + uy1 * uy1);
                    float w2[3] = {uy0, uy1, uy2};
                    if (rly2 > 1e-4F)
                    {
                        const float rx2 = -uy1 / rly2, ry2 = uy0 / rly2;
                        const float pc2 = std::cos(g_cam_pitch), ps2 = std::sin(g_cam_pitch);
                        const float kx2 = ry2 * uy2;
                        const float ky2 = -rx2 * uy2;
                        const float kz2 = -(rx2 * rx2 + ry2 * ry2) * 0.0F - (uy0 * uy0 + uy1 * uy1) * 0.0F;
                        (void)kz2;
                        const float kxv = ry2 * uy2 - 0.0F;
                        const float kyv = 0.0F - rx2 * uy2;
                        const float kzv = rx2 * uy1 - ry2 * uy0;
                        w2[0] = uy0 * pc2 + kxv * ps2;
                        w2[1] = uy1 * pc2 + kyv * ps2;
                        w2[2] = uy2 * pc2 + kzv * ps2;
                    }
                    float ex, ey, ez;
                    if (g_config.eye_over)
                    {
                        ex = in_pos1[0] + g_boom_smooth * w2[0];
                        ey = in_pos1[1] + g_boom_smooth * w2[1];
                        ez = in_pos1[2] + g_boom_smooth * w2[2];
                    }
                    else
                    {
                        // no-op overwrite: publish the engine's CURRENT eye so the
                        // stub's r9 store changes nothing (bisect aid)
                        float cur[3] = {0.0F, 0.0F, 0.0F};
                        g_access.read(reinterpret_cast<const void*>(cam_base + 0x1C0), 0,
                                      cur, sizeof(cur));
                        ex = cur[0]; ey = cur[1]; ez = cur[2];
                    }
                    std::memcpy(b + 0xC14, &ex, 4);
                    std::memcpy(b + 0xC18, &ey, 4);
                    std::memcpy(b + 0xC1C, &ez, 4);
                    const float zw = 0.0F;
                    std::memcpy(b + 0xC20, &zw, 4);
                }
                static constexpr std::uint32_t kFieldOff[6] = {
                    0x260, 0x264, 0x268, 0x26C, 0x270, 0x274};
                static constexpr std::uint32_t kFieldSlot[6] = {
                    0xC10, 0xC14, 0xC18, 0xC1C, 0xC20, 0xC24};
                for (int i = 0; i < 6; ++i)
                {
                    const float v = i == 0 ? (g_config.arg_over ? g_boom_smooth : 150.0F)
                                           : *reinterpret_cast<const float*>(b + kFieldSlot[i]);
                    if (i == 0)
                    {
                        // publish the boom for the stub's arg7 override
                        std::memcpy(b + kFieldSlot[0], &v, 4);
                    }
                    g_access.write(reinterpret_cast<void*>(static_cast<std::uintptr_t>(cam_base) + kFieldOff[i]), 0, &v, sizeof(v));
                }
            }
        }
        g_state.control_write_count = third_person && engine_live ? 1 : 0;
        return;
    }

    if (!g_config.camera_candidates_auto && g_config.camera_candidates.empty())
    {
        return; // inert (manual mode): never guess game addresses without candidates
    }

    // Discovery: manual candidates are DLL-base-relative addresses, validated twice
    // before acceptance; auto mode runs the CameraScanner over enumerated memory instead.
    if (g_camera == nullptr)
    {
        if (!g_config.camera_candidates_auto)
        {
            std::vector<std::uintptr_t> bases;
            bases.reserve(g_config.camera_candidates.size());
            const std::uintptr_t base =
                g_config.camera_candidates_absolute ? 0 : reinterpret_cast<std::uintptr_t>(g_module);
            for (const std::uintptr_t candidate : g_config.camera_candidates)
            {
                bases.push_back(base + candidate);
            }
            DiscoveryModel::Window window{g_config.distance_min, g_config.distance_max, g_config.pitch_radian_min, g_config.pitch_radian_max};
            g_discovery.scan(bases.data(), bases.size(), g_access, g_config.layout, window);
            g_state.discovery_fault_count = g_discovery.fault_count();
            if (g_discovery.validated())
            {
                g_camera = g_discovery.camera();
                g_state.camera_found = 1;
            }
        }
    }

    // v83: the value-window scanner can latch a zero-filled decoy at login before the world
    // camera exists. Re-resolve the pinned GameState chain AFTER discovery and prefer it while
    // rig is enabled; the chain object is what the installer writes (A triplet + view rows).
    if (!camera_hook_installed() && g_config.rig_enabled && g_config.rig_use_chain)
    {
        void* chain = resolve_rig_camera();
        if (chain != nullptr && view_row_alive(g_access, chain))
        {
            if (g_camera != chain)
            {
                ++g_camera_generation;
            }
            g_camera = chain;
            g_state.camera_found = 1;
        }
    }

    if (g_camera == nullptr)
    {
        return;
    }

    // v42: area-transition guard — suspend all writes while the camera object
    // reads dead; drop the pointer after 8 dead ticks so discovery re-validates.
    static int g_cam_dead_ticks = 0;
    if (!view_row_alive(g_access, g_camera))
    {
        if (++g_cam_dead_ticks >= 8)
        {
            g_camera = nullptr;
            g_cam_dead_ticks = 0;
        }
    }
    else
    {
        g_cam_dead_ticks = 0;
    }

    // WorldData witness (PoEformance workbench logic): once per camera generation,
    // read the game's own frustum + W2S matrix block and run its four invariants
    // against the follow point. Read-only; the result goes to the trace log and
    // the dbg export. An unreadable block (WorldData dead between areas) retries
    // at a bounded pace — once every 64 frames, at most 64 times — until the
    // generation moves on.
    if (g_config.witness_enabled)
    {
        static std::uint64_t witness_seen_generation = 0;
        static std::uint64_t witness_attempts = 0;
        static std::uint64_t witness_retry_frames = 0;
        const bool witness_fresh = witness_seen_generation != g_camera_generation;
        const bool witness_retry = g_witness_report.verdict == WitnessVerdict::unreadable &&
                                   witness_attempts < 64 && ++witness_retry_frames >= 64;
        if (witness_fresh || witness_retry)
        {
            if (witness_fresh)
            {
                witness_seen_generation = g_camera_generation;
                witness_attempts = 0;
                witness_retry_frames = 0;
            }
            ++witness_attempts;
            run_world_witness(g_camera);
        }
    }

    // Hotkeys (game-thread polling; the game's own hotkeys are untouched).
    const bool toggle_down = hot_toggle;
    if (hot_shoulder)
    {
        static int shoulder_step{};
        shoulder_step = (shoulder_step + 1) % 3;
        g_config.third_person.target_x = static_cast<float>(shoulder_step - 1) * g_config.shoulder_offset;
    }

    const bool ours = game_foreground();

    MouseLookInput mouse_input{};
    std::int32_t dx = 0;
    std::int32_t dy = 0;
    drain_mouse_delta(dx, dy);
    // Cancel the delta the cursor warp itself produced, once, if the game reported it.
    // Cancel the delta the cursor warp itself produced, once, if the sampled delta matches it.
    // v81: test x and y independently (the old code required expected_x != 0, so a pure-Y warp
    // fed a spurious vertical look delta back into the camera).
    mouse_input.delta_x = dx;
    mouse_input.delta_y = dy;
    mouse_input.control_enabled = g_profile->mode() == ProfileMode::third_person && g_state.fault_latched == 0;
    mouse_input.foreground = ours;
    mouse_input.alt_held = (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0;
    mouse_input.alt_toggle = g_config.alt_cursor_toggle;
    mouse_input.settings_open = trainer_ui::open() || cursor_over_trainer();
    // panel_open stays false: no validated panel-flag field exists for this client build.
    // The cursor-release affordance therefore relies on Left Alt. (Documented limit.)
    if (mouse_input.control_enabled)
    {
        float yaw = 0.0F;
        float pitch = 0.0F;
        if (g_config.rig_enabled)
        {
            mouse_input.pitch = g_rig_elevation;
        }
        else if (g_access.read(g_camera, g_config.layout.offsets[field_yaw], &yaw, sizeof(yaw)) &&
            g_access.read(g_camera, g_config.layout.offsets[field_pitch], &pitch, sizeof(pitch)))
        {
            mouse_input.pitch = pitch;
        }
    }
    RECT client{};
    if (g_game_window != nullptr && GetClientRect(g_game_window, &client))
    {
        POINT top_left{client.left, client.top};
        ClientToScreen(g_game_window, &top_left);
        mouse_input.client.left = top_left.x;
        mouse_input.client.top = top_left.y;
        mouse_input.client.right = top_left.x + (client.right - client.left);
        mouse_input.client.bottom = top_left.y + (client.bottom - client.top);
    }

    // v56: the engine's aim/orbit solver re-owns dist+pitch every frame, so the
    // enter-time transaction wins exactly once. Re-assert both every tick (the
    // mechanism that makes mouse yaw persist); the mouse-look owned-float write
    // below still overrides pitch on captured frames.
    if (g_config.third_person.write_fields &&
        g_profile != nullptr && g_profile->mode() == ProfileMode::third_person && g_camera != nullptr)
    {
        const float dv = g_config.third_person.distance;
        g_access.write(g_camera, g_config.layout.offsets[field_distance], &dv, sizeof(dv));
        const float pv = g_config.third_person.pitch;
        g_access.write(g_camera, g_config.layout.offsets[field_pitch], &pv, sizeof(pv));
    }

    camera_hook_set_dbg_ptr(g_camera);
    MouseLookDecision decision = g_mouse->step(mouse_input);
    static std::uint64_t capture_edge{};
    if (decision.arbitration == MouseLookArbitration::captured && decision.capture_edges != capture_edge)
    {
        capture_edge = decision.capture_edges;
        decision.yaw_delta = decision.pitch_delta = 0.0F;
    }
    g_dbg_last_pitch_delta = decision.pitch_delta;
    g_dbg_last_arb = static_cast<int>(decision.arbitration);
    g_dbg_last_cap = decision.arbitration == MouseLookArbitration::captured ? 1 : 0;

    float reticle_x = g_config.rig_reticle_x;
    float reticle_y = g_config.rig_reticle_y;
    if (g_config.rig_reticle_follow && mouse_input.control_enabled)
    {
        int width{}, height{};
        project_player_screen(reticle_x, reticle_y, static_cast<float>(g_config.rig_reticle_off_x),
                              static_cast<float>(g_config.rig_reticle_off_y), width, height);
    }
    POINT aim_cursor{decision.warp_screen_x, decision.warp_screen_y};
    if (g_config.rig_enabled && client.right > 0 && client.bottom > 0)
    {
        // The game's Cursor Targeting option compensates for projectile height.
        POINT point{reticle_pixel(reticle_x,client.right),reticle_pixel(reticle_y,client.bottom)};
        if (ClientToScreen(g_game_window, &point)) { aim_cursor = point; }
    }
    if (decision.arbitration == MouseLookArbitration::captured)
    {
        if (g_config.third_person.write_fields)
        {
            float yaw = 0.0F;
            float pitch = 0.0F;
            if (g_access.read(g_camera, g_config.layout.offsets[field_yaw], &yaw, sizeof(yaw)) &&
                g_access.read(g_camera, g_config.layout.offsets[field_pitch], &pitch, sizeof(pitch)))
            {
                const float new_yaw = wrap_yaw(yaw + decision.yaw_delta);
                const float new_pitch = clamp_pitch(pitch - decision.pitch_delta, g_config.mouse);
                bool yielded = false;
                if (write_owned_float(g_access, g_camera, g_config.layout.offsets[field_yaw], yaw, yaw, new_yaw, yielded) && !yielded)
                {
                    ++g_state.control_write_count;
                }
                yielded = false;
                if (write_owned_float(g_access, g_camera, g_config.layout.offsets[field_pitch], pitch, pitch, new_pitch, yielded) && !yielded)
                {
                    ++g_state.control_write_count;
                }
                g_state.game_state_writes_enabled = 1;
            }
        }
        if (decision.warp_applied && mouse_input.control_enabled)
        {
            POINT current{};
            if (GetCursorPos(&current))
            {
                // A first click can arrive at any point between pump ticks. Keep its
                // hardware pick on the visible reticle even during a strafe or reversal.
                cursor_vis_hook_set_pin(true, aim_cursor.x, aim_cursor.y);
                if ((current.x != aim_cursor.x || current.y != aim_cursor.y) &&
                    SetCursorPos(aim_cursor.x, aim_cursor.y) && !g_raw_mouse)
                {
                    // Absolute-position fallback resumes from the cursor's actual destination.
                    g_last_mouse_pt = aim_cursor;
                    g_have_mouse_pt = true;
                }
            }
        }
    }

    // Profile switch (F8).
    ProfileFrame profile_frame{};
    profile_frame.camera = g_camera;
    profile_frame.session.camera = reinterpret_cast<std::uintptr_t>(g_camera);
    profile_frame.session.generation = g_camera_generation;
    profile_frame.foreground = ours;
    profile_frame.hold_unfocused = g_config.rig_hold_unfocused;
    bool rig_auto_enter_edge = false;
    if (hot_toggle && g_profile != nullptr)
    {
        g_rig_user_off = g_profile->mode() == ProfileMode::third_person;
    }
    if (g_config.rig_enabled && g_config.rig_auto_enter && !g_rig_user_off &&
        g_camera != nullptr && ours && g_profile != nullptr &&
        g_profile->mode() != ProfileMode::third_person)
    {
        float follow[3] = {0.0F, 0.0F, 0.0F};
        if (rig_follow_pos(g_camera, follow))
        {
            rig_auto_enter_edge = true;
        }
    }
    profile_frame.toggle_down = toggle_down || g_pending_toggle;
    profile_frame.auto_enter = rig_auto_enter_edge;
    g_pending_toggle = false;
    profile_frame.verify_writes = g_config.third_person.verify_writes;
    const ProfileStepResult profile = g_profile->step(g_access, g_config.layout, profile_frame);
    if ((g_state.frame_count & 255) == 0)
    {
        char dbgbuf[128];
        float dbgfollow[3] = {0.0F, 0.0F, 0.0F};
        const bool dbgfollow_ok = g_camera != nullptr && rig_follow_pos(g_camera, dbgfollow);
        std::snprintf(dbgbuf, sizeof(dbgbuf),
                      "v87: mode=%d ours=%d fg=%d follow=%d tog=%d autoedge=%d useroff=%d",
                      static_cast<int>(g_profile->mode()), ours ? 1 : 0,
                      g_dbg_last_foreground ? 1 : 0, dbgfollow_ok ? 1 : 0,
                      toggle_down ? 1 : 0, rig_auto_enter_edge ? 1 : 0,
                      g_rig_user_off ? 1 : 0);
        poe2tpc_trace(dbgbuf);
    }
    g_dbg_last_txn = static_cast<unsigned long long>(static_cast<unsigned>(profile.transaction));
    g_dbg_last_trans = static_cast<unsigned long long>(static_cast<unsigned>(profile.transition));
    g_dbg_last_pd = profile_frame.toggle_down ? 1 : 0;
    if (profile_frame.toggle_down) { g_dbg_toggle_txn = static_cast<unsigned long long>(static_cast<unsigned>(profile.transaction)); }
    if (profile_frame.toggle_down) { ++g_dbg_pd_count; }
    g_state.control_write_count = profile.control_write_count;
    g_state.restore_write_count = profile.restore_write_count;
    g_state.restore_state = static_cast<std::uint32_t>(profile.restore_state);
    const bool third_person = profile.mode == ProfileMode::third_person;
    float smooth_eye[3]{};
    static float smooth_follow[3]{};
    static float smooth_boom = 0.0F;
    static float smooth_player[3]{};
    static bool have_smooth_eye = false;
    static bool have_smooth_player = false;
    float reference_eye[3]{};
    CameraFraming framing{};
    static ShoulderSpring shoulder_spring;
    bool publish_player = false;
    float aim_ahead = g_config.rig_target_ahead;
    float pivot_height = g_config.rig_orbit_height;
    bool reset_pose = false;
    if (g_config.rig_enabled)
    {
        if (third_person && g_camera != nullptr)
        {
            float follow[3] = {0.0F, 0.0F, 0.0F};
            const bool in_world = rig_follow_pos(g_camera, follow);
            // v90: the engine renders eye = engine_follow + A. Keep a copy of
            // ITS follow for the A write — the rig geometry below may re-anchor
            // `follow` to the smoothed player position, but A must stay
            // relative to the engine follow or the (engine_follow - player)
            // difference jitters straight into the rendered camera.
            float follow_eng[3] = {follow[0], follow[1], follow[2]};
            const bool new_camera = !g_rig_captured || g_rig_camera != g_camera;
            g_raw_valid = false;
            if (new_camera || !in_world || delta_time >= 0.25F)
            {
                have_smooth_eye = false;
                have_smooth_player = false;
                g_est_init = false;
            }
            if (in_world)
            {
                // v90: capture the raw player position EVERY tick (the A-vs-
                // raw step cancellation needs it; independent of the follow
                // anchor), and optionally anchor `follow` to the smoothed
                // player position (v88.7 follow_player, default off).
                {
                    float player_xy[3]{};
                    if (rig_player_position(player_xy))
                    {
                        // v90 strafe fix (core): the engine renders
                        // eye = its_follow + A, and its follow steps WITH the
                        // raw player position (server ~30 Hz). Computing
                        // A = smooth_eye - raw_player cancels the steps in the
                        // rendered eye: eye = follow + smooth - player
                        //           = smooth + (follow - player)
                        // where (follow - player) is the engine's slowly
                        // varying follow lag, NOT the staircase.
                        g_raw_px = player_xy[0];
                        g_raw_py = player_xy[1];
                        g_raw_pz = player_xy[2];
                        g_raw_valid = true;
                        if (g_config.rig_follow_player)
                        {
                            // v90 strafe smoothing: the server updates the player
                            // position in ~30 Hz steps; a velocity-driven
                            // dead-reckoner turns the staircase into a continuous
                            // path (mouse orbit is untouched by this).
                            if (g_config.rig_strafe_smooth > 0.0F)
                            {
                                const unsigned long long now = GetTickCount64();
                                if (!g_est_init ||
                                    std::fabs(player_xy[0] - g_est_x) > 1000.0F ||
                                    std::fabs(player_xy[1] - g_est_y) > 1000.0F)
                                {
                                    g_est_init = true;
                                    g_est_x = player_xy[0];
                                    g_est_y = player_xy[1];
                                    g_est_px = player_xy[0];
                                    g_est_py = player_xy[1];
                                    g_est_vx = 0.0F;
                                    g_est_vy = 0.0F;
                                    g_est_pt = now;
                                }
                                else
                                {
                                    // v90 ghosting fix: the velocity dead-reckoner
                                    // (integrator + slow anchor) RESONATED at
                                    // ~1.3-2.7 Hz with ±100-250 unit excursions
                                    // (the "bumpy road" shake, measured by FFT).
                                    // A single-pole follower cannot oscillate; it
                                    // trades a little more trail for stability.
                                    const float dtc2 = delta_time > 0.0F
                                        ? (delta_time > 0.25F ? 0.25F : delta_time) : 0.016F;
                                    const float kf = 1.0F - std::exp(-8.0F * dtc2);
                                    g_est_x += (player_xy[0] - g_est_x) * kf;
                                    g_est_y += (player_xy[1] - g_est_y) * kf;
                                    g_est_vx = 0.0F;
                                    g_est_vy = 0.0F;
                                    g_est_px = player_xy[0];
                                    g_est_py = player_xy[1];
                                    g_est_pt = now;
                                }
                                follow[0] = g_est_x;
                                follow[1] = g_est_y;
                            }
                            else
                            {
                                follow[0] = player_xy[0];
                                follow[1] = player_xy[1];
                            }
                        }
                    }
                }
            }
            if (g_rig_camera != g_camera || !g_rig_captured)
            {
                float native_a[3] = {0.0F, 0.0F, 0.0F};
                if (g_access.read(g_camera, g_config.rig_offset_x, &native_a[0], 4) &&
                    g_access.read(g_camera, g_config.rig_offset_y, &native_a[1], 4) &&
                    g_access.read(g_camera, g_config.rig_offset_z, &native_a[2], 4) &&
                    std::isfinite(native_a[0]) && std::isfinite(native_a[1]) && std::isfinite(native_a[2]))
                {
                    g_rig_native[0] = native_a[0];
                    g_rig_native[1] = native_a[1];
                    g_rig_native[2] = native_a[2];
                    float native_target[3] = {0.0F, 0.0F, 0.0F};
                    if (g_access.read(g_camera, 0x368, &native_target[0], 4) &&
                        g_access.read(g_camera, 0x36C, &native_target[1], 4) &&
                        g_access.read(g_camera, 0x370, &native_target[2], 4) &&
                        std::isfinite(native_target[0]) && std::isfinite(native_target[1]) && std::isfinite(native_target[2]))
                    {
                        g_rig_native_target[0] = native_target[0];
                        g_rig_native_target[1] = native_target[1];
                        g_rig_native_target[2] = native_target[2];
                        g_rig_target_captured = true;
                    }
                    else
                    {
                        g_rig_target_captured = false;
                    }
                    // v89: capture the native zoom input (cam+0x260) for the
                    // experimental FOV kick; restored on F8-off.
                    float zoom_base = 0.0F;
                    if (g_access.read(g_camera, 0x260, &zoom_base, 4) &&
                        std::isfinite(zoom_base) && zoom_base > 1.0F && zoom_base < 1000.0F)
                    {
                        g_rig_zoom_base = zoom_base;
                        g_rig_zoom_last = zoom_base;
                        g_rig_zoom_base_valid = true;
                    }
                    else
                    {
                        g_rig_zoom_base_valid = false;
                    }
                    g_rig_camera = g_camera;
                    g_rig_target_written = false;
                    g_rig_captured = true;
                    g_rig_yaw = g_config.rig_yaw_deg * 0.0174532925F;
                    g_rig_elevation = g_config.rig_elevation_deg * 0.0174532925F;
                    g_rig_yaw_target = g_rig_yaw;
                    g_rig_elevation_target = g_rig_elevation;
                    g_rig_has_follow = false;
                }
            }
            if (in_world && g_rig_captured)
            {
                bool& rig_swing_enabled = g_rig_swing_enabled;
                float& rig_radius_live = g_rig_radius_live;
                if (wheel_counts && decision.arbitration == MouseLookArbitration::captured &&
                    !trainer_ui::knob_locked(100))
                {
                    const float notches = static_cast<float>(wheel_counts) / WHEEL_DELTA;
                    const float radius = rig_radius_live * std::pow(g_config.zoom_ratio, -notches);
                    rig_radius_live = std::clamp(radius, 420.0F, 2000.0F);
                    g_config.rig_radius = rig_radius_live;
                }
                if (hot_swap && ours && decision.arbitration==MouseLookArbitration::captured && !trainer_ui::open() &&
                    !trainer_ui::knob_locked(107)) {
                    const float current=g_config.rig_shoulder_offset;
                    g_config.rig_shoulder_offset=std::fabs(current)<0.001F ? 62.0F : -current;
                    trainer_save_ini(L"rig",L"shoulder_offset",g_config.rig_shoulder_offset,false);
                }
                if (hot_shoulder && ours && decision.arbitration==MouseLookArbitration::captured)
                {
                    rig_swing_enabled = !rig_swing_enabled;
                }
                if (hot_p1)
                {
                    // v88.6 trainer locks: a locked knob keeps its value across presets.
                    if (!trainer_ui::knob_locked(100)) { rig_radius_live = g_config.preset1_dist; }
                    if (!trainer_ui::knob_locked(101))
                    {
                        g_rig_elevation = g_config.preset1_pitch;
                        g_rig_elevation_target = g_rig_elevation;
                    }
                    if (!trainer_ui::knob_locked(103)) { g_config.rig_target_ahead = g_config.preset1_ahead; }
                    if (!trainer_ui::knob_locked(104)) { g_config.rig_target_up = g_config.preset1_up; }
                    if (!trainer_ui::knob_locked(105)) { g_config.rig_orbit_height = g_config.preset1_orbit; }
                }
                if (hot_p2)
                {
                    // v88.6 trainer locks: a locked knob keeps its value across presets.
                    if (!trainer_ui::knob_locked(100)) { rig_radius_live = g_config.preset2_dist; }
                    if (!trainer_ui::knob_locked(101))
                    {
                        g_rig_elevation = g_config.preset2_pitch;
                        g_rig_elevation_target = g_rig_elevation;
                    }
                    if (!trainer_ui::knob_locked(103)) { g_config.rig_target_ahead = g_config.preset2_ahead; }
                    if (!trainer_ui::knob_locked(104)) { g_config.rig_target_up = g_config.preset2_up; }
                    if (!trainer_ui::knob_locked(105)) { g_config.rig_orbit_height = g_config.preset2_orbit; }
                }
                if (hot_p3)
                {
                    // v88.6 trainer locks: a locked knob keeps its value across presets.
                    if (!trainer_ui::knob_locked(100)) { rig_radius_live = g_config.preset3_dist; }
                    if (!trainer_ui::knob_locked(101))
                    {
                        g_rig_elevation = g_config.preset3_pitch;
                        g_rig_elevation_target = g_rig_elevation;
                    }
                    if (!trainer_ui::knob_locked(103)) { g_config.rig_target_ahead = g_config.preset3_ahead; }
                    if (!trainer_ui::knob_locked(104)) { g_config.rig_target_up = g_config.preset3_up; }
                    if (!trainer_ui::knob_locked(105)) { g_config.rig_orbit_height = g_config.preset3_orbit; }
                }
                rig_radius_live = std::clamp(rig_radius_live, 420.0F, 2000.0F);
                const float elev_min = std::fmax(minimum_orbit_degrees, g_config.rig_elevation_min_deg) * 0.0174532925F;
                const float elev_max = std::fmax(elev_min, g_config.rig_elevation_max_deg * 0.0174532925F);
                if (g_config.rig_mouse_orbit && decision.arbitration == MouseLookArbitration::captured)
                {
                    const float yaw_delta = g_config.rig_invert_mouse_x ? -decision.yaw_delta : decision.yaw_delta;
                    if (!trainer_ui::knob_locked(102))
                    {
                        g_rig_yaw_target = wrap_yaw(g_rig_yaw_target + yaw_delta);
                    }
                    // v88.1: vertical sign pinned by feel test — with invert_mouse_y=1
                    // (ship default) mouse-forward raises... no: mouse-forward DROPS the
                    // boom so the view looks UP; invert_mouse_y=0 restores the old sign.
                    // Horizontal stays as v85.
                    const float pitch_delta = g_config.rig_invert_mouse_y ? decision.pitch_delta
                                                                          : -decision.pitch_delta;
                    if (!trainer_ui::knob_locked(101) && !(g_upward_stop && pitch_delta < 0.0F))
                    {
                        g_rig_elevation_target += pitch_delta;
                    }
                }
                g_rig_elevation_target = std::clamp(g_rig_elevation_target, elev_min, elev_max);
                if (rig_swing_enabled && std::fabs(decision.yaw_delta) < 0.001F)
                {
                    if (g_rig_has_follow)
                    {
                        const float dx = follow[0] - g_rig_follow_x;
                        const float dy = follow[1] - g_rig_follow_y;
                        if (dx * dx + dy * dy > 1.0F)
                        {
                            const float target = std::atan2(-dy, -dx);
                            const float d = wrap_yaw(target - g_rig_yaw_target);
                            if (!trainer_ui::knob_locked(102))
                            {
                                g_rig_yaw_target = wrap_yaw(g_rig_yaw_target + d * g_config.rig_swing_rate);
                            }
                        }
                    }
                    g_rig_follow_x = follow[0];
                    g_rig_follow_y = follow[1];
                    g_rig_has_follow = true;
                }
                // v80: smooth displayed yaw/elevation toward the input/auto-swing targets.
                // Jitter from the engine's camera follow-lerp and cursor re-anchor is damped
                // here; `smooth=1` is instant.
                // v89: frame-rate independent exponential damping toward the
                // input/auto-swing targets (1 - exp(-lambda*dt)); damp_rot=0
                // restores the legacy per-tick `smooth` lerp.
                const float smooth = g_config.rig_smooth;
                const float dtc = delta_time > 0.0F ? (delta_time > 0.25F ? 0.25F : delta_time) : 0.016F;
                g_dbg_last_dt = dtc;
                float k_rot = smooth;
                if (g_config.rig_damp_rot > 0.0F)
                {
                    k_rot = 1.0F - std::exp(-g_config.rig_damp_rot * dtc);
                }
                g_rig_yaw = wrap_yaw(g_rig_yaw + wrap_yaw(g_rig_yaw_target - g_rig_yaw) * k_rot);
                g_rig_elevation += (g_rig_elevation_target - g_rig_elevation) * k_rot;
                g_rig_elevation = g_rig_elevation < elev_min ? elev_min : g_rig_elevation > elev_max ? elev_max : g_rig_elevation;
                // v80: rotate the engine movement input axes by the camera-yaw delta so held
                // W/A/S/D follows the camera. The consumer (FUN_142122EA0) quantizes/sends
                // these axes at native speed, so this is a server-safe input rotation.
                // v90 revert: the self-calibrating estimator chased its own tail through the
                // quantized input (the walk direction wandered) — back to the v88 constant
                // that walked straight.
                if (g_axis_hook_ok)
                {
                    float vx = 0.0F, vy = 0.0F;
                    const float heading = view_offset_hook_view_fwd(vx, vy) ? std::atan2(vy, vx) : g_rig_yaw;
                    const float axis_delta = wrap_yaw(heading + 2.35619449F +
                        g_config.rig_move_offset_deg * 0.0174532925F);
                    axis_hook_set_rotation(std::cos(axis_delta), std::sin(axis_delta), g_config.rig_move_with_camera);
                }
                // v87 depth-buffer spring arm: probe the backbuffer depth around the
                // character at the DESIRED boom length; when geometry sits between the
                // camera and the character the CollisionModel pulls the arm in and the
                // boom is written shorter this tick (hysteresis lives in the model).
                float arm_scale = 1.0F;
                g_collision_stepped = false;
                if (g_config.collision_enabled && g_collision != nullptr)
                {
                    ++g_collision_tick;
                    // The engine loads d3d11.dll lazily (first rendered frame, after
                    // login): keep retrying discovery until the module exists.
                    // Discovery work runs on the render thread via
                    // view_offset_hook_set_depth_step (D3D12 object affinity).
                    const std::uint64_t every = g_config.rig_collision_probe_every > 0
                                                    ? g_config.rig_collision_probe_every
                                                    : 4;
                    if ((g_collision_tick % every) == 0 && g_depth_arm != nullptr && g_depth_arm->ready())
                    {
                        const float cos_e0 = std::cos(g_rig_elevation);
                        const float sin_e0 = std::sin(g_rig_elevation);
                        const float eye0[3] = {
                            follow[0] + rig_radius_live * cos_e0 * std::cos(g_rig_yaw),
                            follow[1] + rig_radius_live * cos_e0 * std::sin(g_rig_yaw),
                            follow[2] - rig_radius_live * sin_e0 - g_config.rig_orbit_height};
                        float view16[16] = {0.0F};
                        std::uint32_t sw_bits = 0, sh_bits = 0;
                        const bool has_view =
                            g_access.read(g_camera, 0x200, view16, sizeof(view16)) &&
                            g_access.read(g_camera, 0x270, &sw_bits, 4) &&
                            g_access.read(g_camera, 0x274, &sh_bits, 4);
                        bool blocked = g_collision_blocked;
                        float dv = 0.0F;
                        if (has_view &&
                            g_depth_arm->probe(follow, eye0, view16,
                                               static_cast<float>(sw_bits), static_cast<float>(sh_bits),
                                               g_config.rig_collision_margin,
                                               g_config.rig_collision_probe_fx,
                                               g_config.rig_collision_probe_fy,
                                               24, g_config.rig_collision_near, g_config.rig_collision_far,
                                               blocked, dv))
                        {
                            g_collision_blocked = blocked;
                            g_collision_depth_view = dv;
                            if (!g_depth_arm_logged)
                            {
                                g_depth_arm_logged = true;
                                poe2tpc_trace("v87: depth arm ready");
                            }
                        }
                    }
                    g_collision->step(true, g_collision_blocked, delta_time);
                    g_collision_stepped = true;
                    if (g_collision->max_arm() > 1.0F)
                    {
                        const float frac = g_collision->arm() / g_collision->max_arm();
                        arm_scale = frac < 1.0F ? frac : 1.0F;
                    }
                }
                // v89 velocity kick: extend the boom with horizontal speed
                // (EMA-smoothed, frame-rate independent); the arm still scales
                // the kicked boom so wall pull-in wins in tight rooms.
                float kick_frac = 0.0F;
                if (g_config.rig_kick_max > 0.0F)
                {
                    float vel[2] = {0.0F, 0.0F};
                    const bool vok = rig_player_vel(vel);
                    const float speed = vok ? std::sqrt(vel[0] * vel[0] + vel[1] * vel[1]) : 0.0F;
                    const float k_v = 1.0F - std::exp(-8.0F * dtc);
                    g_kick_speed = g_kick_speed + (speed - g_kick_speed) * k_v;
                    if (!vok) { g_kick_speed = 0.0F; }
                    const float v0 = g_config.rig_kick_v0;
                    const float v1 = g_config.rig_kick_v1;
                    if (v1 > v0 && g_kick_speed > v0)
                    {
                        kick_frac = (g_kick_speed - v0) / (v1 - v0);
                        if (kick_frac > 1.0F) { kick_frac = 1.0F; }
                    }
                }
                g_kick_boom = g_config.rig_kick_max * kick_frac;
                // v89 experimental FOV kick through the engine's zoom input
                // (cam+0x260): zoom shrinks as speed rises, widening the FOV.
                if (g_config.rig_kick_fov > 0.0F && g_rig_zoom_base_valid && kick_frac > 0.001F)
                {
                    const float zoom = g_rig_zoom_base * (1.0F - g_config.rig_kick_fov * kick_frac);
                    if (std::fabs(zoom - g_rig_zoom_last) > 0.0001F)
                    {
                        g_access.write(g_camera, 0x260, &zoom, 4);
                        g_rig_zoom_last = zoom;
                    }
                }
                else if (g_config.rig_kick_fov > 0.0F && g_rig_zoom_base_valid &&
                         std::fabs(g_rig_zoom_last - g_rig_zoom_base) > 0.0001F)
                {
                    g_access.write(g_camera, 0x260, &g_rig_zoom_base, 4);
                    g_rig_zoom_last = g_rig_zoom_base;
                }
                float radius = (rig_radius_live + g_kick_boom) * arm_scale;
                if (radius < g_config.rig_collision_min_radius)
                {
                    radius = std::fmin(rig_radius_live, g_config.rig_collision_min_radius);
                }
                const float cos_e = std::cos(g_rig_elevation);
                const float sin_e = std::sin(g_rig_elevation);
                // Zoom and dodge impulses change distance; turning the mouse never shortens the arm.
                if (!have_smooth_eye || !std::isfinite(smooth_boom) || arm_scale < 1.0F)
                    smooth_boom = radius;
                else
                    smooth_boom += (radius - smooth_boom) * (1.0F - std::exp(-22.0F * dtc));
                const bool sightline_zoom = g_config.rig_follow_player && g_config.rig_eye_fix &&
                    !g_config.rig_reticle_lock && !g_config.rig_reticle_follow && arm_scale >= 1.0F;
                constexpr float reference_radius = 1021.0F;
                framing.travel = sightline_zoom ? smooth_boom-reference_radius : 0.0F;
                radius = sightline_zoom ? reference_radius : smooth_boom;
                // Keep the look point over the character as the shoulder view closes in.
                // Use the rendered arm length so zoom and framing settle together.
                const float framing_scale = std::clamp(radius / 1021.0F, 0.4F, 1.0F);
                aim_ahead *= framing_scale;
                pivot_height *= framing_scale;
                float a[3] = {radius * cos_e * std::cos(g_rig_yaw),
                              radius * cos_e * std::sin(g_rig_yaw),
                              -radius * sin_e};
                // v85: raise the orbit pivot above the player head. The camera eye and the
                // look-at target move up together, so the camera swings around a sphere above
                // the character; this removes the "underside of the sphere" curve when pitching.
                a[2] -= pivot_height;
                // The near plane extends below the eye. On this build its snowy-floor
                // clearance is 240 units at the native near distance of 200 (Z down).
                const float clearance = std::fmax(240.0F, g_config.rig_ground_margin);
                const float desired_z = a[2];
                a[2] = std::fmin(a[2], -clearance);
                g_rig_pitch_rise = a[2] - desired_z;
                if (std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]))
                {
                    // v81 over-the-shoulder: shift the camera aim target along the camera-right axis
                    // by `shoulder_offset`; the engine rebuilds the view from target+A (eye moves with
                    // the target), so the character sits left of centre while the reticle stays centre.
                    const float shoulder = shoulder_spring.update(g_config.rig_shoulder_offset, dtc, !have_smooth_eye);
                    framing.shoulder = shoulder;
                    float aim[3] = {follow[0], follow[1], follow[2]};
                    {
                        // v90: publish the exact camera axes so the view-builder
                        // detour shifts the look point with the SAME vectors the
                        // eye shift uses. The old detour derived its right from
                        // the already-shifted eye vector, so the two shifts were
                        // not parallel and the view yawed ~5 deg off the movement
                        // rotation (the diagonal walking drift).
                        const float fh_x = -a[0];
                        const float fh_y = -a[1];
                        const float flen = std::sqrt(fh_x * fh_x + fh_y * fh_y);
                        if (flen > 1e-6F)
                        {
                            const float rx = a[1] / flen;
                            const float ry = -a[0] / flen;
                            view_offset_hook_set_axes(fh_x / flen, fh_y / flen, rx, ry);
                            if (std::fabs(shoulder) > 0.001F)
                            {
                                // v88.8: sign fixed by eye — with the old axis the
                                // player ended up RIGHT of centre; camera-right puts
                                // them left of centre (Yuan's over-the-shoulder look).
                                a[0] += rx * shoulder;
                                a[1] += ry * shoulder;
                            }
                        }
                    }
                    // v88.2 reticle lock: the engine's look target becomes the ground
                    // aim point (follow + camera-horizontal-forward * target_ahead, z on
                    // the follow plane). The view detour then re-adds ahead/rise, so the
                    // camera axis always passes through that point: yaw swings it left and
                    // right, pitch can no longer drag it forward/back or up/down.
                    if (g_config.rig_reticle_lock && g_rig_target_captured)
                    {
                        const float lk_fx = -std::cos(g_rig_yaw);
                        const float lk_fy = -std::sin(g_rig_yaw);
                        const float rise_z = g_config.rig_target_up - pivot_height + g_rig_pitch_rise;
                        float aim_lock[3] = {
                            follow[0] + lk_fx * aim_ahead,
                            follow[1] + lk_fy * aim_ahead,
                            follow[2] + rise_z};
                        g_rig_target_written = true;
                        g_access.write(g_camera, 0x368, &aim_lock[0], sizeof(float));
                        g_access.write(g_camera, 0x36C, &aim_lock[1], sizeof(float));
                        g_access.write(g_camera, 0x370, &aim_lock[2], sizeof(float));
                    }
                    // v88.8 follow lag: smooth the EYE (follow + a) so the camera
                    // trails the player like Yuan's mod — strafing then drifts the
                    // character in frame instead of pinning it to centre.
                    // Filter world translation only. Filtering orbit coordinates cuts through the circle.
                    const float lag = g_config.rig_follow_lag;
                    // v89: split frame-rate independent damping — horizontal (XZ)
                    // responds fast (damp_xz), vertical (Y) slower (damp_y) so
                    // stairs and slam animations don't jitter the camera.
                    float k_xz = lag;
                    float k_y = lag;
                    if (g_config.rig_damp_xz > 0.0F)
                    {
                        k_xz = 1.0F - std::exp(-g_config.rig_damp_xz * dtc);
                    }
                    if (g_config.rig_damp_y > 0.0F)
                    {
                        k_y = 1.0F - std::exp(-g_config.rig_damp_y * dtc);
                    }
                    const bool instant = g_config.rig_damp_xz <= 0.0F &&
                        g_config.rig_damp_y <= 0.0F && lag <= 0.001F;
                    // Filter the lateral aim anchor and eye from the same pump sample.
                    // A raw aim point rotates a damped eye on every movement update.
                    const bool jumped = g_raw_valid && have_smooth_player &&
                        (std::fabs(g_raw_px - smooth_player[0]) > 1000.0F ||
                         std::fabs(g_raw_py - smooth_player[1]) > 1000.0F);
                    reset_pose = !have_smooth_player || !have_smooth_eye || jumped;
                    if (g_raw_valid)
                    {
                        const float alpha = !have_smooth_player || jumped || instant ? 1.0F : k_xz;
                        smooth_player[0] += (g_raw_px - smooth_player[0]) * alpha;
                        smooth_player[1] += (g_raw_py - smooth_player[1]) * alpha;
                        publish_player = true;
                    }
                    if (!have_smooth_eye || jumped || instant)
                    {
                        std::copy_n(follow, 3, smooth_follow);
                        have_smooth_eye = true;
                    }
                    else
                    {
                        smooth_follow[0] += (follow[0] - smooth_follow[0]) * k_xz;
                        smooth_follow[1] += (follow[1] - smooth_follow[1]) * k_xz;
                        smooth_follow[2] += (follow[2] - smooth_follow[2]) * k_y;
                    }
                    for (int i = 0; i < 3; ++i) { smooth_eye[i] = smooth_follow[i] + a[i]; }
                    smooth_player[2] = smooth_follow[2];
                    if (g_config.rig_follow_player && publish_player)
                    {
                        // The boom and the aim share one horizontal anchor. Translating
                        // the player cannot turn the view sideways during a strafe.
                        smooth_eye[0] = smooth_player[0] + a[0];
                        smooth_eye[1] = smooth_player[1] + a[1];
                    }
                    const float limit_z = (g_raw_valid ? std::fmin(g_raw_pz, follow_eng[2]) : follow_eng[2]) - clearance;
                    if (smooth_eye[2] > limit_z)
                    {
                        g_rig_pitch_rise += limit_z - smooth_eye[2];
                        smooth_eye[2] = limit_z;
                    }
                    std::copy_n(smooth_eye,3,reference_eye);
                    framing.ahead = aim_ahead;
                    framing.rise = g_config.rig_target_up-pivot_height+g_rig_pitch_rise;
                    framing.floor_z = limit_z;
                    framing.reticle_y = reticle_y;
                    float look_point[3]{};
                    g_upward_stop = frame_shoulder_view(smooth_eye,smooth_player,framing,look_point);
                    if (g_upward_stop && g_rig_elevation_target < g_rig_elevation)
                        g_rig_elevation_target = g_rig_elevation;
                    a[0] = smooth_eye[0] - follow_eng[0];
                    a[1] = smooth_eye[1] - follow_eng[1];
                    a[2] = smooth_eye[2] - follow_eng[2];
                    // v90 strafe_a mode 1 (default): A against the raw player
                    // position (step-cancelling) with a small lead.
                    if (g_raw_valid && g_config.rig_strafe_a == 1.0F)
                    {
                        // v90 drift root cause: the engine's follow point sits
                        // at a CONSTANT world offset from the player (measured
                        // (-40,-40), 56.6 units). The engine's camera forward
                        // tilts by it and the movement (which follows the
                        // engine's forward) drifts on screen, rotating with
                        // the camera yaw. Estimate the offset (slow EMA) and
                        // subtract it so the engine eye lands on the smoothed
                        // player position exactly.
                        static float g_fol_off_x = 0.0F, g_fol_off_y = 0.0F;
                        static bool g_fol_off_init = false;
                        const float ox = follow_eng[0] - g_raw_px;
                        const float oy = follow_eng[1] - g_raw_py;
                        if (!g_fol_off_init ||
                            std::fabs(ox - g_fol_off_x) > 500.0F ||
                            std::fabs(oy - g_fol_off_y) > 500.0F)
                        {
                            g_fol_off_init = true;
                            g_fol_off_x = ox;
                            g_fol_off_y = oy;
                        }
                        else
                        {
                            const float ko = 1.0F - std::exp(-2.0F * dtc);
                            g_fol_off_x += (ox - g_fol_off_x) * ko;
                            g_fol_off_y += (oy - g_fol_off_y) * ko;
                        }
                        a[0] = smooth_eye[0] - (g_raw_px + g_fol_off_x);
                        a[1] = smooth_eye[1] - (g_raw_py + g_fol_off_y);
                    }
                    // v90 strafe_a mode 2: A against the estimator (continuous;
                    // no raw steps in A at all).
                    else if (g_raw_valid && g_config.rig_strafe_a == 2.0F)
                    {
                        a[0] = smooth_eye[0] - g_est_x;
                        a[1] = smooth_eye[1] - g_est_y;
                    }
                    // v90 strafe_a mode 0: legacy v88.8 (A against the engine follow).
                    g_raw_valid = false;
                    // v90: atomic A write — the engine reads A on its render
                    // thread; a torn read mixed old/new azimuth components of
                    // this ~700-unit vector and the rendered eye jumped up to
                    // ~1000 units for a frame (the "bumpy road" shake). The
                    // x,y pair is 8-byte aligned: one aligned 8-byte store is
                    // atomic on x64, and z is a separate atomic 4-byte store.
                    const bool w1 = [&]() -> bool
                    {
                        __try
                        {
                            std::uint32_t xb = 0, yb = 0, zb = 0;
                            std::memcpy(&xb, &a[0], 4);
                            std::memcpy(&yb, &a[1], 4);
                            std::memcpy(&zb, &a[2], 4);
                            volatile std::uint64_t* slot =
                                reinterpret_cast<volatile std::uint64_t*>(
                                    reinterpret_cast<std::uintptr_t>(g_camera) + g_config.rig_offset_x);
                            volatile std::uint32_t* zslot =
                                reinterpret_cast<volatile std::uint32_t*>(
                                    reinterpret_cast<std::uintptr_t>(g_camera) + g_config.rig_offset_z);
                            *slot = (static_cast<std::uint64_t>(yb) << 32) | xb;
                            *zslot = zb;
                            return true;
                        }
                        __except (EXCEPTION_EXECUTE_HANDLER)
                        {
                            return false;
                        }
                    }();
                    const bool w2 = w1;
                    const bool w3 = w1;
                    bool wt = true;

                    if (w1 && w2 && w3 && wt)
                    {
                        ++g_rig_write_count;
                        g_state.control_write_count += 3 + (g_rig_target_captured ? 3 : 0);
                    }
                }
            }
        }
        else if (g_rig_captured)
        {
            g_state.restore_state = static_cast<std::uint32_t>(restore_rig_pose());
        }
    }
    // v80: native mode must leave the movement axes untouched; also drive cursor/reticle.
    if (!third_person && g_axis_hook_ok)
    {
        axis_hook_set_rotation(1.0F, 0.0F, false);
    }
    reticle_update(g_game_window, third_person && g_config.rig_reticle, reticle_x, reticle_y);
    reticle_set_style(static_cast<int>(g_config.rig_reticle_style), static_cast<int>(g_config.rig_reticle_colour));
    const bool panel_open = trainer_ui::open();
    const bool captured = decision.arbitration == MouseLookArbitration::captured;
    const bool hide_cursor = third_person && g_config.rig_enabled && ours && captured && !panel_open;
    cursor_frame.captured = hide_cursor && g_raw_mouse && g_config.rig_reticle_warp_cursor &&
        decision.warp_applied && GetForegroundWindow() == g_game_window;
    // Raw mouse deltas still drive orbit. Constrain the OS hit point continuously
    // so clicks between two pump samples also use the pixel marked by the reticle.
    if (cursor_frame.captured) confine_reticle_cursor(aim_cursor);
    else release_reticle_clip();
    cursor_vis_hook_set_mode(hide_cursor ? 1 : (panel_open || (ours && third_person) ? 2 : 0));
    cursor_vis_hook_set_force(hide_cursor);
    cursor_vis_hook_set_pin(hide_cursor && decision.warp_applied, aim_cursor.x, aim_cursor.y);
    update_cursor_hidden(hide_cursor);
    set_engine_cursor_visible(!hide_cursor);
    trainer_ui::tick(g_rig_yaw, g_rig_elevation, third_person);
    // v82 framing hook: shift the view-builder target forwards/up while third person owns the
    // camera. The eye is unchanged, so the character sits lower in frame exactly like the
    // reference third-person capture; the aim axis stays the reticle/cursor axis.
    view_offset_hook_set(third_person && g_config.rig_enabled && g_rig_captured,
                         aim_ahead,
                         g_config.rig_target_up - pivot_height + g_rig_pitch_rise);
    view_offset_hook_set_rollfix(g_config.rig_roll_fix);
    view_offset_hook_set_eyefix(g_config.rig_eye_fix);
    g_shoulder.store(g_config.rig_shoulder_offset, std::memory_order_relaxed);
    measure_forward_travel(g_raw_px, g_raw_py, publish_player && ours && !panel_open);
    static CameraWalkLine walk_line;
    float back_x{},back_y{};
    const bool heading_valid=view_offset_hook_view_fwd(back_x,back_y);
    const bool steering=(GetAsyncKeyState('A') | GetAsyncKeyState('D') | GetAsyncKeyState(VK_LBUTTON) |
        GetAsyncKeyState(VK_RBUTTON)) & 0x8000;
    const int direction=((GetAsyncKeyState('W') & 0x8000)!=0)-((GetAsyncKeyState('S') & 0x8000)!=0);
    axis_set_walk_trim(walk_line.update(now_ns,g_raw_px,g_raw_py,-back_x,-back_y,direction,
        third_person && publish_player && ours && captured && !panel_open && !steering && heading_valid));
    have_smooth_player = publish_player;
    view_offset_hook_set_pose(now_ns, publish_player, reset_pose, reference_eye, smooth_player, framing);
    static std::uint64_t cull_generation{};
    static float last_cull_distance{};
    const bool enter = third_person && !g_state.third_person;
    if (enter) { g_config.third_person.target_x = 0.0F; }
    if (g_config.can_set_culling_distance() && g_culling)
    {
        if (cull_generation != g_camera_generation)
        {
            g_culling->reset();
            cull_generation = g_camera_generation;
            last_cull_distance = 0.0F;
        }
        if (third_person && (enter || last_cull_distance != g_config.culling_distance))
        {
            (void)g_culling->apply(g_access, g_camera, g_config.layout, g_config.culling_offset, g_config.culling_distance);
            last_cull_distance = g_config.culling_distance;
        }
        else if (!third_person && g_culling->active())
        {
            (void)g_culling->restore(g_access, g_camera, g_config.layout, g_config.culling_offset);
            last_cull_distance = 0.0F;
        }
    }
    g_state.third_person = third_person;
    if (profile.transaction != CameraTransactionResult::success &&
        profile.transaction != CameraTransactionResult::invalid_argument)
    {
        ++g_state.discovery_fault_count;
    }

    if (!g_collision_stepped && g_collision != nullptr)
    {
        g_collision->step(true, false, delta_time);
    }

    if (g_config.telemetry_enabled)
    {
        // Row pushed by the game thread; the writer thread drains to CSV.
        // (Wiring completed when the telemetry queue object is initialized at startup.)
    }
    ++g_state.frame_count;
}

// The game thread must not host the pump: PoE 2's engine retrieves window messages on its
// own schedule, so a WH_GETMESSAGE hook (and any thread timer installed from it) only ticks
// sporadically. The pump therefore runs on our own thread with a message-only window and a
// 8 ms timer, guaranteeing tick_pump advances at its configured rate regardless of engine
// behavior. Raw mouse input is registered on that pump window with default flags - an
// additive registration: the game keeps its own registrations and device behavior, so the
// v39g: global low-level mouse hook on the pump thread. The game re-registers
// the raw mouse device on focus changes and WM_INPUT delivery to the pump starved
// (~3%); periodic re-registration crashed (AV in user32 on the pump thread), so
// delivery moves to WH_MOUSE_LL: cursor-position deltas, same accumulators.
static LRESULT CALLBACK MouseLLHook(int code, WPARAM wparam, LPARAM lparam) noexcept
{
    if (code == HC_ACTION && wparam == WM_MOUSEMOVE)
    {
        const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
        if (g_have_mouse_pt)
        {
            g_delta_x.fetch_add(m->pt.x - g_last_mouse_pt.x, std::memory_order_relaxed);
            g_delta_y.fetch_add(m->pt.y - g_last_mouse_pt.y, std::memory_order_relaxed);
        }
        g_last_mouse_pt = m->pt;
        g_have_mouse_pt = true;
    }
    if (code == HC_ACTION && wparam == WM_MOUSEWHEEL)
    {
        const auto* mouse = reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
        g_wheel_counts += GET_WHEEL_DELTA_WPARAM(mouse->mouseData);
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}
static HHOOK g_mouse_ll{};

// mod observes WM_INPUT deltas without altering the player's input path.
LRESULT CALLBACK PumpWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept
{
    switch (message)
    {
    case WM_HOTKEY:
        if (wparam == 0xF10)
        {
            RECT client = {};
            if (g_game_window != nullptr)
            {
                GetClientRect(g_game_window, &client);
            }
            if (!trainer_ui::open()) release_reticle_clip();
            trainer_ui::toggle(reinterpret_cast<std::uintptr_t>(g_game_window),
                               client.right, client.bottom);
            return 0;
        }
        break;
    case WM_TIMER:
        if (wparam == 0xA1)
        {
            tick_pump();
            return 0;
        }
        break;
    case WM_INPUT:
    {
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == size &&
            raw.header.dwType == RIM_TYPEMOUSE)
        {
            if ((raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0)
            {
                g_delta_x.fetch_add(raw.data.mouse.lLastX, std::memory_order_relaxed);
                g_delta_y.fetch_add(raw.data.mouse.lLastY, std::memory_order_relaxed);
            }
            if (raw.data.mouse.usButtonFlags & RI_MOUSE_WHEEL)
            {
                g_wheel_counts += static_cast<SHORT>(raw.data.mouse.usButtonData);
            }
        }
        return 0;
    }
    case WM_DESTROY:
        release_reticle_clip();
        KillTimer(window, 0xA1);
        if (g_mouse_ll != nullptr)
        {
            UnhookWindowsHookEx(g_mouse_ll);
            g_mouse_ll = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

HANDLE g_pump_thread{};
HANDLE g_pump_ready_event{};
bool g_pump_ok{};

void signal_pump(bool ok) noexcept
{
    g_pump_ok = ok;
    if (g_pump_ready_event != nullptr)
    {
        SetEvent(g_pump_ready_event);
    }
}

DWORD WINAPI pump_thread_procedure(void*) noexcept
{
    const wchar_t* class_name = L"Poe2TpcPumpWindow";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PumpWndProc;
    wc.hInstance = g_module;
    wc.lpszClassName = class_name;
    if (RegisterClassExW(&wc) == 0)
    {
        signal_pump(false);
        return 1;
    }
    const HWND pump_window = CreateWindowExW(0, class_name, nullptr, 0, 0, 0, 0, 0,
                                             HWND_MESSAGE, nullptr, g_module, nullptr);
    g_pump_hwnd = pump_window;
    if (pump_window == nullptr)
    {
        signal_pump(false);
        return 1;
    }
    RAWINPUTDEVICE mouse{};
    mouse.usUsagePage = 0x01;
    mouse.usUsage = 0x02; // mouse
    // RIDEV_INPUTSINK: the pump is a message-only window and never foregrounds, so
    // with dwFlags=0 raw input only ever reached the GAME window's queue and the
    // pump drained nothing (mouse look inert on every build). INPUTSINK delivers
    // to hwndTarget regardless of foreground; still never RIDEV_NOLEGACY (the game
    // keeps its own mouse).
    mouse.dwFlags = RIDEV_INPUTSINK;
    mouse.hwndTarget = pump_window;
    // v81: use exactly ONE delta source. Raw input (RIDEV_INPUTSINK) is the hardware delta and
    // does not contain the SetCursorPos warp echo. Installing the low-level hook as well as raw
    // input double-counted every movement and fed the warp back into the camera. The LL hook is
    // the fallback only when raw registration fails.
    g_mouse_registration_known = registered_mouse(g_original_mouse);
    const bool raw_mouse = RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) != FALSE;
    g_raw_mouse = raw_mouse;
    g_mouse_ll = raw_mouse ? nullptr : SetWindowsHookExW(WH_MOUSE_LL, MouseLLHook, GetModuleHandleW(nullptr), 0);
    // Raw input is best-effort: without it mouse look stays inert, but discovery, hotkeys,
    // third person, and culling all still work - input is never taken from the player.
    (void)raw_mouse;
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_MODIFY_STATE | SYNCHRONIZE);
    LARGE_INTEGER due{};
    due.QuadPart = -80000; // 8 ms, in 100-ns units
    if (timer && !SetWaitableTimer(timer, &due, 8, nullptr, nullptr, FALSE))
    {
        CloseHandle(timer);
        timer = nullptr;
    }
    if (!timer && SetTimer(pump_window, 0xA1, 8, nullptr) == 0)
    {
        DestroyWindow(pump_window);
        signal_pump(false);
        return 1;
    }
    // v88.4: the trainer toggle is a registered hotkey (WM_HOTKEY), not a polled
    // GetAsyncKeyState edge - the poll flickered down/up inside a single hold and
    // toggled the panel several times per press.
    RegisterHotKey(pump_window, 0xF10, 0, g_config.trainer_key);
    g_state.hooks_installed = 1; // the pump thread + its message-only window is the one pump
    signal_pump(true);
    bool running = true;
    while (running)
    {
        const DWORD ready = MsgWaitForMultipleObjectsEx(timer ? 1 : 0, timer ? &timer : nullptr,
            INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (ready == WAIT_FAILED) { break; }
        MSG msg{};
        for (int n = 0; n < 128 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++n)
        {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (running && timer && (ready == WAIT_OBJECT_0 || WaitForSingleObject(timer, 0) == WAIT_OBJECT_0))
        {
            tick_pump();
        }
    }
    if (timer) { CloseHandle(timer); }
    g_pump_hwnd = nullptr;
    if (g_stop_requested.load())
    {
        // These counters cover writes after the final restore. The pump has exited.
        g_state.hooks_installed = 0;
        g_state.control_write_count = 0;
        g_state.restore_write_count = 0;
        g_stop_complete.store(true);
    }
    return 0;
}

bool install_pump_thread() noexcept
{
    g_pump_ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_pump_ready_event == nullptr)
    {
        return false;
    }
    // 8 MB stack: the depth-arm discovery calls into D3D12Core/nvwgf2umx, whose
    // frames overflowed the default 1 MB and killed the process inside the call
    // (the SEH filter itself needed stack, so the fault escaped __except).
    g_pump_thread = CreateThread(nullptr, 8 * 1024 * 1024, pump_thread_procedure, nullptr, 0, nullptr);
    if (g_pump_thread == nullptr)
    {
        return false;
    }
    if (WaitForSingleObject(g_pump_ready_event, 2000) != WAIT_OBJECT_0 || !g_pump_ok)
    {
        return false;
    }
    // Locate the game window for foreground detection and cursor-warp geometry. Failure to
    // find it only disables mouse look (the control model stays inert); discovery, hotkeys,
    // third person, and culling continue.
    struct Target { HWND window{}; };
    Target target{};
    EnumWindows([](HWND window, LPARAM lparam) -> BOOL {
        auto* t = reinterpret_cast<Target*>(lparam);
        DWORD pid{};
        GetWindowThreadProcessId(window, &pid);
        if (IsWindowVisible(window) && pid == GetCurrentProcessId())
        {
            wchar_t name[64]{};
            GetClassNameW(window, name, 64);
            if (std::wcscmp(name, L"POEWindowClass") == 0)
            {
                t->window = window;
                return FALSE;
            }
            if (t->window == nullptr) { t->window = window; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&target));
    g_game_window = target.window;
    return true;
}

bool initialize_runtime(const wchar_t* log_path, const wchar_t* config_path) noexcept
{
    if (g_state.phase != Poe2TpcPhase::inert && g_state.phase != Poe2TpcPhase::ready_validation_only)
    {
        return g_state.phase == Poe2TpcPhase::active;
    }
    g_state.phase = Poe2TpcPhase::validating;
    wcsncpy(g_config_path, config_path, MAX_PATH - 1);
    g_config_path[MAX_PATH - 1] = 0;
    if (!load_runtime_config(config_path, g_config, g_error_text, 512))
    {
        g_state.phase = Poe2TpcPhase::rejected_config;
        return false;
    }
    g_config_valid = true;
    g_state.config_loaded = 1;

    // v81: bind the cursor warp and the reticle overlay to the same aim point. The character
    // model faces the game's cursor, so a cursor placed anywhere else makes it stare away from
    // the direction W/A/S/D is sent. Fixed aim also removes the pitch-band cursor bob/jitter.
    if (g_config.rig_enabled)
    {
        g_config.mouse.fixed_aim = true;
        g_config.mouse.aim_x = g_config.rig_reticle_x;
        g_config.mouse.aim_start = g_config.rig_reticle_y;
    }

    // v81 movement link: detour the engine's movement-axis consumer. Failure is non-fatal:
    // the camera still runs; movement stays native. Target is pinned to 0.5.5h.
    if (g_config.rig_enabled && g_config.rig_move_with_camera)
    {
        g_axis_hook_ok = axis_hook_install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
        if (!g_axis_hook_ok)
        {
            write_error(L"movement axis hook rejected (prologue/build); movement stays native");
        }
    }
    if (g_config.rig_enabled)
    {
        if (!view_offset_hook_install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))))
        {
            write_error(L"view offset hook rejected (prologue/build); camera target stays centred");
        }
        // v90: hook the engine's SetCursorVisibility so the third-person hide
        // wins over the engine's own show calls (the pump byte-write lost).
        if (!cursor_vis_hook_install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))))
        {
            write_error(L"cursor visibility hook rejected; cursor may stay visible");
        }
    }

    g_profile = new (std::nothrow) ProfileSwitchModel(g_config.third_person);
    if (g_config.camera_candidates_auto)
    {
        std::thread(run_auto_discovery_worker).detach();
    }
    g_rig_radius_live = g_config.rig_radius;
    g_rig_swing_enabled = g_config.rig_auto_swing;
    trainer_ui::set_lock_mask(trainer_load_lock_mask());
    {
        const auto exe_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        g_engine_cursor_orig = reinterpret_cast<HCURSOR>(read_module_u64(exe_base, 0x45ED9F8));
    }
    g_mouse = new (std::nothrow) MouseLookModel(g_config.mouse);
    g_culling = new (std::nothrow) CullingModel();
    g_collision = new (std::nothrow) CollisionModel(g_config.collision, g_config.rig_radius);
    // v87 depth-buffer spring arm: identify the engine D3D11 objects once at init.
    // Fail-closed: if discovery fails the arm simply never shortens.
    if (g_config.collision_enabled)
    {
        g_depth_arm = new (std::nothrow) DepthArm();
        view_offset_hook_set_depth_step([](unsigned b) noexcept
        {
            if (g_depth_arm != nullptr)
            {
                std::uint32_t budget = b;
                g_depth_arm->discover_step(budget);
            }
        });
    }
    if (g_profile == nullptr || g_mouse == nullptr || g_culling == nullptr || g_collision == nullptr)
    {
        g_state.phase = Poe2TpcPhase::internal_error;
        return false;
    }

    // The frame pump: a thread-local WH_GETMESSAGE hook on the game thread plus raw mouse
    // input registration. Installation failure leaves the runtime inert - never partial.
    if (!install_pump_thread())
    {
        write_error(L"frame pump could not be installed on the game thread");
        g_state.phase = Poe2TpcPhase::rejected_host;
        return false;
    }

    g_state.phase = Poe2TpcPhase::active;
    g_state.writer_health = 1;
    g_last_tick_ns.store(0);

    // Camera installer hook (sanctioned exception): the engine recomputes raw_view/raw_basis
    // every frame, so no field write survives — the installer stub is the only engine-legal
    // control path. Fails closed: prologue mismatch or allocation failure leaves it inert.
    if (g_config.third_person_enabled)
    {
        const std::uintptr_t game_module_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        // v34: poefixer InfiniteZoom site - second hot-patch location. Runs
        // REGARDLESS of use_hook: the memory path needs the distance clamps
        // gone too (black below ~1100 with the min clamp active).
        camera_hook_scan_zoom_clamp(game_module_base);
        g_cam_pitch = g_config.vcam_pitch_deg * 0.0174532925F; // v37 orbit pitch seed
        // v36: the slot region serves diagnostics/debug pointers in memory mode too.
        camera_hook_alloc_slot();
        camera_hook_zoom_clamp(g_config.zoom_clamp ? 1 : 0);
        poe2tpc_trace_set(poe2tpc_trace);
        g_dbg_install = (g_config.use_hook == 2 ? camera_hook_install_caller(game_module_base)
                                   : (g_config.use_hook && camera_hook_install(game_module_base))) ? 1 : 0;
        if (g_dbg_install)
        {
            // The installer hook is the camera control channel on this build: the raw
            // camera object is not writable engine state, so camera_found is asserted by
            // the hook installation itself, not by the memory-model scan.
            g_state.camera_found = 1;
            g_hook_third_person_active = true; // F8 toggles back to native
            // Fail closed: delta stays 0 (native camera) until the frame pump
            // validates live engine inputs and arms it with the real delta.
            const float zero_delta[3] = {0.0F, 0.0F, 0.0F};
            camera_hook_set_delta(zero_delta);
        }
        else
        {
            write_error(L"camera installer hook rejected (prologue/allocation); third person inert");
        }
        poe2tpc_trace(g_dbg_install ? "runtime: install ok" : "runtime: install off/failed");
    }

    (void)log_path; // telemetry wiring finalized in telemetry_queue initialization
    return true;
}
} // namespace
} // namespace poe2tpc

using namespace poe2tpc; // exports see the anonymous-namespace globals via the enclosing namespace


BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    else if (reason == DLL_PROCESS_DETACH && reserved == nullptr)
    {
        // v76: physical unload (FreeLibrary) must not leave the pump thread or
        // the installer hook pointing into freed code.
        Poe2TpcRequestLogicalStop(3000);
        update_cursor_hidden(false);
        reticle_destroy();
        axis_hook_uninstall();
        view_offset_hook_uninstall();
    }
    return TRUE;
}

POE2TPC_API Poe2TpcRuntimeStatus __cdecl Poe2TpcGetRuntimeStatus() noexcept
{
    Poe2TpcRuntimeStatus status{};
    status.abi_version = POE2TPC_REMOTE_REQUEST_ABI;
    status.phase = g_state.phase;
    status.hooks_installed = g_state.hooks_installed;
    status.game_state_writes_enabled = g_state.game_state_writes_enabled;
    return status;
}

void Poe2TpcFillStatusV2(Poe2TpcRuntimeStatusV2& status) noexcept
{
    status = {};
    status.abi_version = POE2TPC_REMOTE_REQUEST_ABI;
    status.structure_size = sizeof(Poe2TpcRuntimeStatusV2);
    status.phase = g_state.phase;
    status.hooks_installed = g_state.hooks_installed;
    status.game_state_writes_enabled = g_state.game_state_writes_enabled;
    status.writer_health = g_state.writer_health;
    status.restore_state = g_state.restore_state;
    status.config_loaded = g_state.config_loaded;
    status.callback_count = g_state.callback_count;
    status.telemetry_published = g_state.telemetry_published;
    status.telemetry_dropped = g_state.telemetry_dropped;
    status.session_generation = g_state.session_generation;
    status.control_write_count = g_state.control_write_count;
    status.restore_write_count = g_state.restore_write_count;
    status.camera_found = g_state.camera_found;
    status.discovery_fault_count = g_state.discovery_fault_count;
    status.frame_count = g_state.frame_count;
}

POE2TPC_API std::uint32_t __cdecl Poe2TpcValidateKnownFiles(const wchar_t* game_root) noexcept
{
    return game_root != nullptr && validate_known_files(game_root) ? 1u : 0u;
}

POE2TPC_API std::uint32_t __cdecl Poe2TpcCheckConfigFile(const wchar_t* config_path, wchar_t* error_text, std::uint32_t capacity) noexcept
{
    RuntimeConfig scratch{};
    return load_runtime_config(config_path, scratch, error_text, capacity) ? 1u : 0u;
}

POE2TPC_API std::uint32_t __cdecl Poe2TpcGetLastErrorText(wchar_t* destination, std::uint32_t capacity) noexcept
{
    if (destination == nullptr || capacity == 0)
    {
        return 0;
    }
    wcsncpy_s(destination, capacity, g_error_text, _TRUNCATE);
    return static_cast<std::uint32_t>(wcslen(destination));
}

POE2TPC_API DWORD WINAPI Poe2TpcInitializeRemote(void* raw_request) noexcept
{
    auto* request = static_cast<Poe2TpcRemoteInitializeRequest*>(raw_request);
    if (request == nullptr || request->abi_version != POE2TPC_REMOTE_REQUEST_ABI ||
        request->structure_size != sizeof(Poe2TpcRemoteInitializeRequest))
    {
        return 0;
    }
    const bool ok = initialize_runtime(request->log_path, request->config_path);
    Poe2TpcFillStatusV2(request->result);
    request->completed = 1;
    return ok ? 1u : 0u;
}

POE2TPC_API Poe2TpcPhase __cdecl Poe2TpcRequestLogicalStop(std::uint32_t timeout_ms) noexcept
{
    if (g_state.phase != Poe2TpcPhase::active)
    {
        return g_state.phase;
    }
    g_stop_requested.store(true);
    // The game thread restores the camera; wait for its completion marker (bounded).
    const DWORD deadline = GetTickCount() + timeout_ms;
    while (!g_stop_complete.load())
    {
        if (static_cast<int>(deadline - GetTickCount()) < 0)
        {
            g_stop_indeterminate.store(true);
            g_state.phase = Poe2TpcPhase::shutdown_pending;
            return g_state.phase;
        }
        Sleep(1);
    }
    g_state.phase = Poe2TpcPhase::stopped_resident;
    g_state.game_state_writes_enabled = 0;
    g_state.writer_health = 4; // complete
    return g_state.phase;
}

POE2TPC_API DWORD WINAPI Poe2TpcRequestLogicalStopRemote(void* raw_request) noexcept
{
    auto* request = static_cast<Poe2TpcRemoteStopRequest*>(raw_request);
    if (request == nullptr || request->abi_version != POE2TPC_REMOTE_REQUEST_ABI ||
        request->structure_size != sizeof(Poe2TpcRemoteStopRequest))
    {
        return 0;
    }
    const Poe2TpcPhase phase = Poe2TpcRequestLogicalStop(request->timeout_ms);
    Poe2TpcFillStatusV2(request->result);
    request->completed = 1;
    return 1;
}

// v35 debug export: publish the discovered camera object pointer.
POE2TPC_API void __cdecl Poe2TpcDbgCam(unsigned long long* out) noexcept
{
    if (out != nullptr)
    {
        out[0] = static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(g_camera));
        out[1] = 0xDEADBEEFULL; // liveness marker: proves the remote call ran
        out[2] = static_cast<unsigned long long>(
            reinterpret_cast<std::uintptr_t>(camera_hook_slot_base()));
        // v43 telemetry: profile mode (1 = third person engaged) + fault latch.
        out[3] = (g_profile != nullptr && g_profile->mode() == ProfileMode::third_person) ? 1 : 0;
        out[4] = g_state.fault_latched;
        out[5] = g_state.callback_count;
        out[6] = g_dbg_last_toggle_edge ? 1 : 0;
        out[7] = g_dbg_last_foreground ? 1 : 0;
        out[8] = g_dbg_last_txn;
        out[9] = g_dbg_last_trans;
        out[10] = g_dbg_last_pd ? 1 : 0;
        out[11] = g_dbg_pd_count;
        out[12] = static_cast<unsigned long long>(g_scan_regions.size());
        out[13] = g_scanner.hits_seen();
        out[14] = g_scanner_gave_up ? 1 : 0;
        out[15] = (g_scan_rearm_ms != 0 && GetTickCount64() < g_scan_rearm_ms)
            ? static_cast<unsigned long long>(g_scan_rearm_ms - GetTickCount64()) : 0;
        out[16] = static_cast<unsigned long long>(g_scanner.current_size());
        float fd = 0.0F, fy = 0.0F, fp = 0.0F;
        if (g_scanner.first_hit(fd, fy, fp))
        {
            unsigned int bd = 0, by = 0, bp = 0;
            std::memcpy(&bd, &fd, 4); std::memcpy(&by, &fy, 4); std::memcpy(&bp, &fp, 4);
            out[17] = bd; out[18] = by; out[19] = bp;
        }
        else
        {
            out[17] = out[18] = out[19] = 0;
        }
        if (g_profile != nullptr)
        {
            out[20] = static_cast<unsigned long long>(g_profile->dbg_steps);
            out[21] = g_profile->dbg_applied;
            out[22] = g_profile->dbg_restored;
            out[23] = g_profile->dbg_abandoned;
            out[24] = g_profile->dbg_rejected;
            out[25] = g_dbg_toggle_txn;
            out[26] = g_last_apply_txn;
            out[27] = g_dbg_install;
            out[28] = g_hook_call_site_rva;
        }
        // v77 rig orbit ladder (fits the 256-byte remote buffer exactly).
        unsigned int yaw_bits = 0, elev_bits = 0;
        std::memcpy(&yaw_bits, &g_rig_yaw, 4);
        std::memcpy(&elev_bits, &g_rig_elevation, 4);
        out[29] = yaw_bits;
        out[30] = elev_bits;
        out[31] = g_rig_write_count;
        // v87 depth-arm telemetry: arm bits | blocked | probe depth bits | query/fail counts.
        std::uint32_t arm_bits = 0, dep_bits = 0;
        const float arm_v = g_collision != nullptr ? g_collision->arm() : 0.0F;
        std::memcpy(&arm_bits, &arm_v, 4);
        std::memcpy(&dep_bits, &g_collision_depth_view, 4);
        out[32] = static_cast<unsigned long long>(arm_bits) |
                  (g_collision_blocked ? 1ULL : 0ULL);
        out[33] = dep_bits;
        out[34] = g_depth_arm != nullptr ? g_depth_arm->query_count() : 0ULL;
        out[35] = (g_depth_arm != nullptr ? g_depth_arm->fail_count() : 0ULL) |
                  (g_depth_arm != nullptr && g_depth_arm->ready() ? 1ULL : 0ULL);
        out[36] = (g_depth_arm != nullptr ? g_depth_arm->diag_objects() : 0ULL) |
                  (static_cast<unsigned long long>(g_depth_arm != nullptr ? g_depth_arm->diag_phase() : 0) << 32);
        // v89 soulslike telemetry: kick speed/boom bits, zoom base + valid flag, last dt.
        std::uint32_t ks_bits = 0, kb_bits = 0, zb_bits = 0, dt_bits = 0;
        std::memcpy(&ks_bits, &g_kick_speed, 4);
        std::memcpy(&kb_bits, &g_kick_boom, 4);
        std::memcpy(&zb_bits, &g_rig_zoom_base, 4);
        std::memcpy(&dt_bits, &g_dbg_last_dt, 4);
        out[37] = static_cast<unsigned long long>(ks_bits);
        out[38] = static_cast<unsigned long long>(kb_bits);
        out[39] = static_cast<unsigned long long>(zb_bits) | (g_rig_zoom_base_valid ? 1ULL : 0ULL);
        out[40] = static_cast<unsigned long long>(dt_bits) |
                  (g_config.rig_kick_max > 0.0F ? (1ULL << 32) : 0ULL);
        // v89 gimbal pitch: aim rise while looking up (bits) | looking-up flag.
        std::uint32_t pr_bits = 0;
        std::memcpy(&pr_bits, &g_rig_pitch_rise, 4);
        out[41] = static_cast<unsigned long long>(pr_bits) |
                  (g_rig_elevation < 0.0F ? (1ULL << 32) : 0ULL);
        // v90 roll diagnosis: the engine's up vector (x bits | y bits << 32),
        // then z bits | roll_fix << 32.
        float upx = 0.0F, upy = 0.0F, upz = 0.0F;
        view_offset_hook_up_vector(upx, upy, upz);
        std::uint32_t upx_b = 0, upy_b = 0, upz_b = 0;
        std::memcpy(&upx_b, &upx, 4);
        std::memcpy(&upy_b, &upy, 4);
        std::memcpy(&upz_b, &upz, 4);
        out[42] = static_cast<unsigned long long>(upx_b) |
                  (static_cast<unsigned long long>(upy_b) << 32);
        out[43] = static_cast<unsigned long long>(upz_b) |
                  (g_config.rig_roll_fix ? (1ULL << 32) : 0ULL);
        // WorldData witness (PoEformance workbench invariants): out[44] = verdict |
        // unit_normals<<8 | corners_on_planes<<9 | player_inside<<10 |
        // corners_at_edges<<11 | player_tested<<12; out[45] = worst corner
        // off-edge (double bits); out[46] = aspect bits | depth bits<<32;
        // out[47] = view x | y<<32; out[48] = view z; out[49] = player margin
        // bits. The remote buffer is 512 bytes (64 slots): this fits with room.
        const WitnessReport& w = g_witness_report;
        out[44] = static_cast<unsigned long long>(w.verdict) |
                  (w.unit_normals ? 1ULL << 8 : 0ULL) |
                  (w.corners_on_planes ? 1ULL << 9 : 0ULL) |
                  (w.player_inside ? 1ULL << 10 : 0ULL) |
                  (w.corners_at_edges ? 1ULL << 11 : 0ULL) |
                  (w.player_tested ? 1ULL << 12 : 0ULL);
        unsigned long long witness_off_bits = 0;
        std::memcpy(&witness_off_bits, &w.worst_off_edge, sizeof(witness_off_bits));
        out[45] = witness_off_bits;
        unsigned int witness_aspect_bits = 0, witness_depth_bits = 0;
        std::memcpy(&witness_aspect_bits, &w.aspect, sizeof(witness_aspect_bits));
        std::memcpy(&witness_depth_bits, &w.depth, sizeof(witness_depth_bits));
        out[46] = witness_aspect_bits | (static_cast<unsigned long long>(witness_depth_bits) << 32);
        unsigned int witness_vx = 0, witness_vy = 0, witness_vz = 0;
        std::memcpy(&witness_vx, &w.view_direction[0], sizeof(witness_vx));
        std::memcpy(&witness_vy, &w.view_direction[1], sizeof(witness_vy));
        std::memcpy(&witness_vz, &w.view_direction[2], sizeof(witness_vz));
        out[47] = witness_vx | (static_cast<unsigned long long>(witness_vy) << 32);
        out[48] = witness_vz;
        unsigned int witness_margin_bits = 0;
        std::memcpy(&witness_margin_bits, &w.player_margin, sizeof(witness_margin_bits));
        out[49] = witness_margin_bits;
    }
}
