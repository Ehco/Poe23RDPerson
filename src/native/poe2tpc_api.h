#pragma once

#include <cstddef>
#include <cstdint>

// This header speaks the Windows API surface (DWORD/WINAPI) and is used by the runtime,
// the injector tests, and the g++ unit-test harness; on non-MSVC hosts (unit tests) we
// provide the minimal definitions the exports need.
#ifdef _MSC_VER
#include <windows.h>
#else
using DWORD = unsigned long;
#define WINAPI __cdecl
#endif

#if defined(POE2TPC_RUNTIME_EXPORTS)
#define POE2TPC_API extern "C" __declspec(dllexport)
#else
#define POE2TPC_API extern "C" __declspec(dllimport)
#endif

enum class Poe2TpcPhase : std::uint32_t
{
    inert = 0,
    validating = 1,
    ready_validation_only = 2,
    active = 3,
    stop_requested = 4,
    stopped_resident = 5,
    shutdown_pending = 6,
    rejected_host = 100,
    rejected_module = 101,
    rejected_build = 102,
    rejected_config = 104,
    rejected_discovery = 105,
    internal_error = 199
};

struct Poe2TpcRuntimeStatus
{
    std::uint32_t abi_version;
    Poe2TpcPhase phase;
    std::uint32_t hooks_installed;
    std::uint32_t game_state_writes_enabled;
};

// ABI v2 is append-only; the v1 status export remains for old tools.
// Field offsets are contract (injector parses these): abi@0, structure_size@4, phase@8,
// hooks@12, writes@16, writer_health@20, restore_state@24, config_loaded@28,
// callback_count@32, telemetry_published@40, telemetry_dropped@48, session_generation@56,
// control_writes@64, restore_writes@72, camera_found@80, discovery_faults@84,
// frame_count@88. The trailing padding is reserved: future fields append and the
// injector's size check accepts larger structures (it validates size >= 128).
struct Poe2TpcRuntimeStatusV2
{
    std::uint32_t abi_version;
    std::uint32_t structure_size;
    Poe2TpcPhase phase;
    std::uint32_t hooks_installed;
    std::uint32_t game_state_writes_enabled;
    std::uint32_t writer_health;
    std::uint32_t restore_state;
    std::uint32_t config_loaded;
    std::uint64_t callback_count;
    std::uint64_t telemetry_published;
    std::uint64_t telemetry_dropped;
    std::uint64_t session_generation;
    std::uint64_t control_write_count;
    std::uint64_t restore_write_count;
    std::uint32_t camera_found;
    std::uint32_t discovery_fault_count;
    std::uint64_t frame_count;
    std::uint64_t reserved_v2_tail[3];
    std::uint32_t reserved_v2_pad[2];
};

constexpr std::uint32_t POE2TPC_REMOTE_REQUEST_ABI = 2;
constexpr std::size_t POE2TPC_REMOTE_PATH_CAPACITY = 32768;

struct Poe2TpcRemoteInitializeRequest
{
    std::uint32_t abi_version;
    std::uint32_t structure_size;
    wchar_t log_path[POE2TPC_REMOTE_PATH_CAPACITY];
    wchar_t config_path[POE2TPC_REMOTE_PATH_CAPACITY];
    Poe2TpcRuntimeStatusV2 result;
    std::uint32_t completed;
    std::uint32_t reserved;
};

struct Poe2TpcRemoteStopRequest
{
    std::uint32_t abi_version;
    std::uint32_t structure_size;
    std::uint32_t timeout_ms;
    std::uint32_t reserved;
    Poe2TpcRuntimeStatusV2 result;
    std::uint32_t completed;
    std::uint32_t reserved2;
};

static_assert(sizeof(Poe2TpcRuntimeStatusV2) == 128);
static_assert(sizeof(Poe2TpcRemoteInitializeRequest) == 131216);
static_assert(sizeof(Poe2TpcRemoteStopRequest) == 152);

POE2TPC_API Poe2TpcRuntimeStatus __cdecl Poe2TpcGetRuntimeStatus() noexcept;
// NOTE: do NOT call the value-returning V2 export from FFI hosts (C#); a 128-byte
// value return uses MSVC sret semantics that non-native callers marshal unsafely.
// FFI hosts must use the pointer-out variant below; native internal code keeps the
// value return.
POE2TPC_API void __cdecl Poe2TpcGetRuntimeStatusV2Ptr(Poe2TpcRuntimeStatusV2* status) noexcept;
// SHA-256-validates the installed game client against config/supported-builds.json constants.
// Returns 1 when the installed files match a supported build; 0 otherwise. Safe to call in-process.
POE2TPC_API std::uint32_t __cdecl Poe2TpcValidateKnownFiles(const wchar_t* game_root) noexcept;
// Logical stop: restores the camera, ends observation, joins the writer. Never detaches,
// never unloads, never kills a thread. Bounded join (timeout_ms); completion reported honestly.
POE2TPC_API Poe2TpcPhase __cdecl Poe2TpcRequestLogicalStop(std::uint32_t timeout_ms) noexcept;
POE2TPC_API DWORD WINAPI Poe2TpcInitializeRemote(void* request) noexcept;
POE2TPC_API DWORD WINAPI Poe2TpcRequestLogicalStopRemote(void* request) noexcept;
POE2TPC_API std::uint32_t __cdecl Poe2TpcGetLastErrorText(wchar_t* destination, std::uint32_t capacity) noexcept;
// Offline settings check with the runtime's own strict parser. Returns 1 when valid; the
// reason (or empty string) goes to error_text. Never touches lifecycle, hooks or game state.
POE2TPC_API std::uint32_t __cdecl Poe2TpcCheckConfigFile(const wchar_t* config_path, wchar_t* error_text, std::uint32_t capacity) noexcept;
#ifdef __cplusplus
extern "C" {
#endif
POE2TPC_API void __cdecl Poe2TpcDbgCam(unsigned long long* out) noexcept;
#ifdef __cplusplus
}
#endif
