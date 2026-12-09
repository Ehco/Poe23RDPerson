#include "camera_hook.h"
#include "engine_types.h"

#include <cstring>
#include <cstdio>
#ifdef _MSC_VER
#include <windows.h>
#endif

#ifdef _MSC_VER
#include <windows.h>
#else
// Unit tests compile this file without Windows; allocation/patch are exercised only in
// the runtime build. build_stub and prologue validation are testable on any host.
#include <cstddef>
#endif

namespace poe2tpc
{
// v78 trace: milestone log so a post-mortem dump has a narrative.

static FILE* g_trace = nullptr;
void (*g_trace_fn)(const char*) noexcept = nullptr;

// The pinned trace path belongs to one machine; fall back to the per-user logs
// directory the launcher already writes (%LOCALAPPDATA%/Poe2Tpc/logs) so the
// trace survives on any host.
static FILE* trace_fopen(const char* pinned_path, const char* fallback_name) noexcept
{
    FILE* f = std::fopen(pinned_path, "a");
    if (f != nullptr)
    {
        return f;
    }
#ifdef _WIN32
    char dir[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
    {
        return nullptr;
    }
    const std::size_t len = std::strlen(dir);
    const char* rel = "/Poe2Tpc/logs/";
    if (len + std::strlen(rel) + std::strlen(fallback_name) >= MAX_PATH)
    {
        return nullptr;
    }
    std::memcpy(dir + len, rel, std::strlen(rel) + 1);
    std::memcpy(dir + len + std::strlen(rel), fallback_name, std::strlen(fallback_name) + 1);
    return std::fopen(dir, "a");
#else
    (void)fallback_name;
    return nullptr;
#endif
}

static void tr3(const char* what) noexcept
{
    FILE* tf = trace_fopen("C:/Users/Administrator/Hermes-Projects/active/poe2-third-person/package/logs/trace3.log", "trace3.log");
    if (tf) { fprintf(tf, "%s\n", what); fclose(tf); }
}

void poe2tpc_trace_set(void (*fn)(const char*) noexcept) noexcept { g_trace_fn = fn; }

void poe2tpc_trace2(const char* what) noexcept
{
    if (g_trace_fn != nullptr) { g_trace_fn(what); return; }
    static FILE* t2 = nullptr;
    if (t2 == nullptr) t2 = trace_fopen("C:/Users/Administrator/Hermes-Projects/active/poe2-third-person/package/logs/trace2.log", "trace2.log");
    if (t2) { fprintf(t2, "%s\n", what); fflush(t2); }
}

void poe2tpc_trace(const char* what) noexcept
{
    if (g_trace == nullptr)
    {
        g_trace = trace_fopen("C:/Users/Administrator/Hermes-Projects/active/poe2-third-person/package/logs/trace.log", "trace.log");
    }
    if (g_trace != nullptr)
    {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        fprintf(g_trace, "%02u:%02u:%02u.%03u %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, what);
        fflush(g_trace);
    }

}


// v74: SEH-guarded store of the published (E,V) snapshot into the caller's eye
// block ([r9]) and view buffer ([rdx]). A fault on any call path degrades to
// "skip this frame" instead of taking the process down.
void v74_store(unsigned long long* dst_eye, unsigned long long* dst_view, unsigned char* base)
{
    __try
    {
        const float* e = reinterpret_cast<const float*>(base + 0xB00);
        dst_eye[0] = e[0]; dst_eye[1] = e[1]; dst_eye[2] = e[2];
        const unsigned int* v = reinterpret_cast<const unsigned int*>(base + 0xB10);
        unsigned int* d = reinterpret_cast<unsigned int*>(dst_view);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c)
                d[r * 4 + c] = v[r * 4 + c];
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}

namespace
{
// Runtime-written displacement slot (0,0,0,0)=native camera.
constexpr std::uint32_t kDeltaSlot = 0x140;
// Runtime-written virtual-camera rows (engine rows rotated live by the stub).
constexpr std::uint32_t kSlotOutView = 0x000;  // 3 rows x 16B
constexpr std::uint32_t kSlotOutBasis = 0x030; // 3 rows x 16B
// Nonzero once the runtime has computed a valid virtual camera (delta included).
constexpr std::uint32_t kAxisValidSlot = 0x158;
// Forensic ring (per-call call trace; see build_stub 5b).
constexpr std::uint32_t kRingCounterSlot = 0x160;
static std::uintptr_t g_zoom_clamp_addr = 0;
static std::uint8_t g_zoom_clamp_orig[8] = {0};
constexpr std::uint32_t kInViewRow3Slot = 0x0D0; // raw_view row 3 stash = engine camera pos
constexpr std::uint32_t kNativeRefSlot = 0x170;  // native camera pos (runtime feedback filter)
constexpr std::uint32_t kAbsMaskSlot = 0x180;    // |x| SIMD mask vec4 (0x180..0x18F, runtime-initialized)
constexpr std::uint32_t kEpsSlot = 0x190;        // feedback threshold vec4 (0x190..0x19F; 0x188 COLLIDED with the mask)
// v14 caller-identity probe (module base relative offsets of the two installer callers).
constexpr std::uint32_t kCallerLastSlot = 0x1C0;
constexpr std::uint32_t kCallerNativeSlot = 0x1C8;
constexpr std::uint32_t kCallerFeedbackSlot = 0x1D8;  // v17c: 0x1D0 freed for raw_tp
// v17 engine distance override: caller's raw zoom float (installer reads [rsp+0x1B0],
// engine computes its own camera state from it). 0 = leave caller value (native).
// The v14 caller probe writes 16-byte SSE vectors (0x1C0..0x1CF, 0x1D0..0x1DF) -
// kRawTpSlot starts past the probe span; the stub touches it with 4-byte scalars only.
constexpr std::uint32_t kRawTpSlot = 0x1E0;  // 4B
constexpr std::uint32_t kSlotCamBase = 0xC00; // v40b: past ring (0x200..0x7FF) and stub body (0x800..)
// xmm4 spill for the raw_tp channel (engine-untouched SSE reg, capstone-verified).
constexpr std::uint32_t kRawTpScratchSlot = 0x1D0;  // 8B
static_assert(kRawTpScratchSlot + 8 <= kRawTpSlot, "slot overlap: raw_tp scratch vs raw_tp");

// Slot map: every slot must occupy [base, base+size) disjointly.
// 0x000..0x05F vcam out_view/out_basis rows | 0x0A0..0x0DF view stash | 0x0E0..0x11F basis stash
// 0x120/0x130 pos stashes | 0x140..0x14F delta | 0x150/0x154 yaw/pitch | 0x158 axis_valid
// 0x160..0x167 ring counter | 0x170..0x17F native_ref | 0x180..0x18F abs mask | 0x190..0x19F eps
// 0x1C0/0x1C8 caller probe | 0x1D0..0x1D7 xmm4 scratch | 0x1D8 caller feedback | 0x1E0 raw_tp | 0x1E8..0x1EF prev_call_rdx (v16 identity cancel) | 0x200..0x7FF ring entries.
constexpr std::uint32_t kPrevCallSlot = 0x1E8;  // rdx of the previous installer call (v16). NOT 0x1B0:
// the caller's raw camera-distance float lives at caller [rsp+0x1B0]; v17c found
// the v16 record store sharing the slot and overwriting the caller value.
static_assert(kSlotOutView + 0x60 <= 0x0A0, "slot overlap: vcam rows vs view stash");
static_assert(kRingCounterSlot + 8 <= kNativeRefSlot, "slot overlap: ring counter vs native_ref");
static_assert(kNativeRefSlot + 16 <= kAbsMaskSlot, "slot overlap: native_ref vs abs mask");
static_assert(kAbsMaskSlot + 16 <= kEpsSlot, "slot overlap: abs mask vs eps");
static_assert(kEpsSlot + 16 <= kCallerLastSlot, "slot overlap: eps vs caller probe");
static_assert(kRawTpScratchSlot + 8 <= kPrevCallSlot, "slot overlap: raw_tp scratch vs prev_call");
static_assert(kCallerFeedbackSlot + 8 <= kRawTpSlot, "slot overlap: caller probe vs raw_tp");
static_assert(kRawTpSlot + 4 <= 0x200u, "slot overlap: raw_tp vs ring entries");

// The engine installer prologue (23 bytes):
//   48 8B C4        mov rax,rsp
//   48 89 58 08     mov [rax+8],rbx
//   48 89 68 10     mov [rax+0x10],rbp
//   48 89 70 18     mov [rax+0x18],rsi
//   57              push rdi
//   48 81 EC 70010000 sub rsp,0x170
constexpr std::uint8_t kPrologue[23] = {
    0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x68, 0x10,
    0x48, 0x89, 0x70, 0x18, 0x57, 0x48, 0x81, 0xEC, 0x70, 0x01, 0x00, 0x00};

bool g_installed = false;
void* g_slot_region = nullptr; // 4KB RWX: [0x000..] slot layout, [0x800..] stub
void* g_head = nullptr;        // installer entry pointer
std::uint8_t g_saved_head[14]{};
} // namespace

namespace hook_detail
{
const std::uint8_t* camera_hook_prologue() noexcept
{
    return kPrologue;
}

namespace
{
// movups emitter helpers (x86-64 encoding, all with xmm0 = modrm.reg 000):
//   [rdx]/[rdx+d8]  0F 10/11 02 / 0F 10/11 42 d8
//   [r8]/[r8+d8]    41 0F 10/11 00 / 41 0F 10/11 40 d8   (REX.B 0x41 mandatory)
//   [r10]/...       41 0F 10/11 02 / 41 0F 10/11 42 d8
//   [r11+d32]       41 0F 10/11 83 d32
enum MovSrc : std::uint8_t
{
    kRdx, kR8, kR10, kSlot, // kSlot == r11 + disp32
};

inline void movups_load(std::uint8_t*& p, MovSrc base, std::uint32_t disp, unsigned reg = 0) noexcept
{
    auto put = [&p](std::uint8_t b) { *p++ = b; };
    const unsigned rb = reg << 3;
    switch (base)
    {
    case kRdx:
        put(0x0F); put(0x10);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x02 | rb)); }
        else { put(static_cast<std::uint8_t>(0x42 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kR8:
        put(0x41); put(0x0F); put(0x10);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x00 | rb)); }
        else { put(static_cast<std::uint8_t>(0x40 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kR10:
        put(0x41); put(0x0F); put(0x10);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x02 | rb)); }
        else { put(static_cast<std::uint8_t>(0x42 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kSlot:
        put(0x41); put(0x0F); put(0x10);
        if (disp <= 0x7F)
        {
            put(static_cast<std::uint8_t>(0x43 | rb)); put(static_cast<std::uint8_t>(disp));
        }
        else
        {
            put(static_cast<std::uint8_t>(0x83 | rb));
            std::memcpy(p, &disp, 4); p += 4;
        }
        break;
    }
}

inline void movups_store(std::uint8_t*& p, MovSrc base, std::uint32_t disp, unsigned reg = 0) noexcept
{
    auto put = [&p](std::uint8_t b) { *p++ = b; };
    const unsigned rb = reg << 3;
    switch (base)
    {
    case kRdx:
        put(0x0F); put(0x11);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x02 | rb)); }
        else { put(static_cast<std::uint8_t>(0x42 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kR8:
        put(0x41); put(0x0F); put(0x11);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x00 | rb)); }
        else { put(static_cast<std::uint8_t>(0x40 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kR10:
        put(0x41); put(0x0F); put(0x11);
        if (disp == 0) { put(static_cast<std::uint8_t>(0x02 | rb)); }
        else { put(static_cast<std::uint8_t>(0x42 | rb)); put(static_cast<std::uint8_t>(disp)); }
        break;
    case kSlot:
        put(0x41); put(0x0F); put(0x11);
        if (disp <= 0x7F)
        {
            put(static_cast<std::uint8_t>(0x43 | rb)); put(static_cast<std::uint8_t>(disp));
        }
        else
        {
            put(static_cast<std::uint8_t>(0x83 | rb));
            std::memcpy(p, &disp, 4); p += 4;
        }
        break;
    }
}
} // namespace

std::size_t build_stub(std::uint8_t* out, std::size_t capacity, std::uint64_t slot_addr, std::uint64_t landing) noexcept
{
    // v4 stub: STASH the engine's raw inputs (validation/telemetry), then apply the
    // runtime's live delta to the raw buffers (v3-proven live semantics: the delta is
    // player-position-independent, delta = axis_engine*d_eng - axis*dist, so it stays
    // exact even though the runtime updates it only once per tick).
    if (out == nullptr || capacity < 1024)
    {
        return 0;
    }
    std::uint8_t* p = out;
    auto put = [&p](std::uint8_t b) { *p++ = b; };

    // 1. replay the engine's prologue verbatim.
    std::memcpy(p, kPrologue, sizeof(kPrologue));
    p += sizeof(kPrologue);

    // 1a. movabs r11, slot_addr (needed by the v40 override below).
    // 3. movabs r11, slot_addr.
    put(0x49);
    put(0xBB);
    std::memcpy(p, &slot_addr, 8);
    p += 8;

    // 1b. v40: override the float arg (the per-frame zoom input) with the runtime
    // boom while armed. It arrives in XMM0 (first float arg); the engine's input
    // layer rewrites cam+0x260 every frame on the game thread, so a pump-thread
    // write loses the race - overriding the register before the xmm0 spill below
    // wins deterministically (the spill then saves our value).
    put(0x41); put(0x80); put(0xBB); put(0x08); put(0x0C); put(0x00); put(0x00); put(0x00);
    std::size_t v40_je = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);
    put(0xF3); put(0x41); put(0x0F); put(0x10); put(0x83); put(0x10); put(0x0C); put(0x00); put(0x00);
    // v41: overwrite the eye-position vec3 (param_4 = r9 -> [r9]) with the
    // runtime's desired eye (player + boom*orbit-axis). The installer copies it
    // to cam+0x1C0 and derives the frustum from it, so the whole render rig
    // follows one consistent position.
    // v49: synchronized (E',V') handoff. Gate 0xA6B = runtime published a full
    // snapshot this tick; overwrite BOTH the eye block ([r9] = param_4) and the
    // view buffer ([rdx] = param_2) so the installer body rebuilds the frustum
    // from the same consistent pair. Translation rows carry -dot(row, E') already.
    const std::size_t v40_end = static_cast<std::size_t>(p - out);

    // 2. spill xmm0 (stash copy code) and xmm6/xmm7 (delta math) to engine local
    //    slots. The engine zero-inits its own locals at installer+23, after the
    //    tail-jmp lands, so the spill slots are safe. xmm6/xmm7 restore is
    //    MANDATORY: the v2 stub left xmm6 clobbered (callee-saved) and the engine
    //    caller consumed garbage (black viewport, 2026-12-04 live incident).
    put(0x0F); put(0x11); put(0x04); put(0x24);                 // movups [rsp],xmm0
    put(0x0F); put(0x11); put(0x74); put(0x24); put(0x10);      // movups [rsp+0x10],xmm6
    put(0x0F); put(0x11); put(0x7C); put(0x24); put(0x20);      // movups [rsp+0x20],xmm7
    put(0x0F); put(0x11); put(0x4C); put(0x24); put(0x30);      // movups [rsp+0x30],xmm1
    put(0x0F); put(0x11); put(0x54); put(0x24); put(0x38);      // movups [rsp+0x38],xmm2
    // v72: capture the caller RA before anything; the handoff stores only fire for
    // the camera-update callers (0x1411B52xx..0x1411B5Axx). Menu/aspect callers pass
    // non-camera buffers (const views) and were faulting on our stores.
    put(0x4C); put(0x8B); put(0x94); put(0x24);
    std::memcpy(p, "\x78\x01\x00\x00", 4); p += 4;                       // mov r10,[rsp+0x178]
    put(0x49); put(0x81); put(0xFA); put(0x00); put(0x52); put(0x11); put(0x00); // cmp r10,0x1411B5200
    std::size_t lo_jb = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x82); put(0); put(0); put(0); put(0);                     // jb skip_all
    put(0x49); put(0x81); put(0xFA); put(0x00); put(0x5B); put(0x11); put(0x00); // cmp r10,0x1411B5B00
    std::size_t hi_jae = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x83); put(0); put(0); put(0); put(0);                     // jae skip_all
    put(0x41); put(0x80); put(0xBB); put(0x0B); put(0x0C); put(0x00); put(0x00); put(0x00);
    std::size_t v49_je = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x84); put(0x00); put(0x00); put(0x00); put(0x00); // je rel32 (168B span)
    // pointer guards: param_4/param_2 are not pointers on every call path; a
    // dereference of a small-int arg faults before any shape guard can run.
    put(0x49); put(0x81); put(0xF9); put(0x00); put(0x10); put(0x00); put(0x00); // cmp r9,0x1000
    std::size_t p9_jb = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x82); put(0x00); put(0x00); put(0x00); put(0x00); // jb rel32
    put(0x48); put(0x81); put(0xFA); put(0x00); put(0x10); put(0x00); put(0x00); // cmp rdx,0x1000
    std::size_t pdx_jb = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x82); put(0x00); put(0x00); put(0x00); put(0x00); // jb rel32
    // eye guard: |E.x| must look like a world coordinate (>=50), not a zoom field (~+/-20)
    put(0xF3); put(0x41); put(0x0F); put(0x10); put(0x01);                       // movss xmm0,[r9]
    put(0x41); put(0x0F); put(0x54); put(0x83); put(0x74); put(0x0C); put(0x00); put(0x00); // andps abs mask
    put(0xF3); put(0x41); put(0x0F); put(0x10); put(0x8B); put(0x70); put(0x0C); put(0x00); put(0x00); // movss xmm1,[50.0]
    put(0x0F); put(0x2F); put(0xC1);                                            // comiss xmm0,xmm1
    std::size_t eye_jb = static_cast<std::size_t>(p - out);
    put(0x72); put(0x00);                                                        // jb skip_eye
    put(0x49); put(0x89); put(0xC9);   // mov rcx, r9
    put(0x4C); put(0x89); put(0xD0);   // mov r8, rdx
    put(0x49); put(0x89); put(0xD9);   // mov rdx, r11 (slot base)
    put(0xE8); std::size_t v74_call = static_cast<std::size_t>(p - out);
    put(0); put(0); put(0); put(0);    // call v74_store (rel32 patched at emit end)
    const std::size_t skip_eye = static_cast<std::size_t>(p - out);
    out[eye_jb + 1] = static_cast<std::uint8_t>(skip_eye - (eye_jb + 2));
    // rows guard: [rdx] row0 w-component must be 0 (view buffer), not projection's
    put(0xF3); put(0x0F); put(0x10); put(0x42); put(0x0C);                       // movss xmm0,[rdx+0xC]
    put(0x0F); put(0x57); put(0xC9);                                            // xorps xmm1,xmm1
    put(0x0F); put(0x2F); put(0xC1);                                            // comiss xmm0,xmm1
    std::size_t rows_jne = static_cast<std::size_t>(p - out);
    put(0x75); put(0x00);                                                        // jne skip_rows
    const std::size_t v49_end = static_cast<std::size_t>(p - out);
    out[rows_jne + 1] = static_cast<std::uint8_t>(v49_end - (rows_jne + 2));
    std::memcpy(out + lo_jb + 2, &(const std::int32_t&)(v49_end - (lo_jb + 6)), 4);
    std::memcpy(out + hi_jae + 2, &(const std::int32_t&)(v49_end - (hi_jae + 6)), 4);
    std::memcpy(out + p9_jb + 2, &(const std::int32_t&)(v49_end - (p9_jb + 6)), 4);
    std::memcpy(out + pdx_jb + 2, &(const std::int32_t&)(v49_end - (pdx_jb + 6)), 4);
    std::memcpy(out + v49_je + 2, &(const std::int32_t&)(v49_end - (v49_je + 6)), 4);
    {
        const long long rel = static_cast<long long>(
            reinterpret_cast<long long>(&v74_store) -
            reinterpret_cast<long long>(out + v74_call + 5));
        std::memcpy(out + v74_call + 1, &rel, 4);
    }


    // 3a2. v38: capture the camera object (param_1 = rcx at entry) into slot
    // 0x220 so the runtime can write the engine's own camera fields
    // (+0x260 raw zoom, +0x264, +0x268/+0x26C angle coeffs, +0x270/+0x274
    // ratio inputs - offsets read out of FUN_1411b50f0 in Ghidra) without
    // discovery. 49 89 8B <disp32> = mov [r11+0x220], rcx.
    put(0x49); put(0x89); put(0x8B);
    std::memcpy(p, &kSlotCamBase, 4); p += 4;

    // 3b. load the runtime delta (4 floats, w=0) into xmm7. Slot 0x14C is the
    //     zero w-component (runtime writes only x/y/z; w stays 0 from the
    //     install-time memset, and camera_hook_set_angles uses 0x150/0x154).
    put(0x41); put(0x0F); put(0x10); put(0xBB);                 // movups xmm7,[r11+d32]
    std::memcpy(p, &kDeltaSlot, 4); p += 4;

    // 3c. caller identity probe (v14): RA of the installer's caller per call type.
    //     After the prologue, rsp = entry_rsp - 0x178, so the return address sits at
    //     [rsp+0x178]. Captured for all calls (0x1C0), native calls (0x1C8,
    //     fall-through branch), feedback calls (0x1D0, jne branch). 8 direct E8 call
    //     sites into the installer were found statically (0x135AB7, 0xB9F54B, 0xB9F880,
    //     0xEB7FA0, 0x11B525B, 0x11B5465, 0x11B57DD, 0x11B5A5E); the RAs identify which
    //     of them is the live camera-update path.
    put(0x4C); put(0x8B); put(0x94); put(0x24);                 // mov r10,[rsp+0x178]
    std::memcpy(p, "\x78\x01\x00\x00", 4); p += 4;
    put(0x4D); put(0x89); put(0x93);                            // mov [r11+kCallerLastSlot],r10
    std::memcpy(p, &kCallerLastSlot, 4); p += 4;

    // 3d. v17 engine distance override: callers pass their raw camera-distance float
    //     in the stack slot the installer reads at [rsp+0x1B0] (RVA 0x11B3237; engine:
    //     zoom = raw * 0.0133333, floor 1.0). When the runtime arms the override
    //     (kRawTpSlot != 0) we write the third-person raw value into the caller slot so
    //     the ENGINE computes its own camera state displaced - the engine's own zoom
    //     channel, engine-legal, no buffer-displacement race. raw_tp = 0 leaves the
    //     caller value untouched (native camera).
    // v17c encoding fix: NO GPR may hold raw_tp - after our tail lands the engine
    // rereads its argument regs (r9=[rsp+0x1a8], rdx/r8/r10/rcx) and uses rax as the
    // spill base; r10 becomes the camera-object base at 0x11b316c. We spill raw_tp
    // through xmm4 (engine-untouched through the whole installer - capstone-verified)
    // via slot kRawTpScratchSlot.
    put(0x41); put(0x0F); put(0x11); put(0xA3);                  // movups [r11+scratch],xmm4
    std::memcpy(p, &kRawTpScratchSlot, 4); p += 4;
    put(0x41); put(0x0F); put(0x10); put(0xA3);                  // movups xmm4,[r11+kRawTpSlot] (REX.B engine pattern)
    std::memcpy(p, &kRawTpSlot, 4); p += 4;
    put(0x4C); put(0x0F); put(0x57); put(0xE4);                  // testps xmm4,xmm4 (xmm4|4=8 -> 0xE4)
    std::size_t ov_jz = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);                                        // jz native (patched below)
    put(0xF3); put(0x0F); put(0x11); put(0xA4); put(0x24);       // movss [rsp+0x1B0],xmm4
    { constexpr std::uint32_t kCallerRawSlot = 0x1B0u; std::memcpy(p, &kCallerRawSlot, 4); p += 4; }
    put(0x41); put(0x0F); put(0x10); put(0xA3);                  // movups xmm4,[r11+scratch] (restore)
    std::memcpy(p, &kRawTpScratchSlot, 4); p += 4;
    out[ov_jz + 1] = static_cast<std::uint8_t>(
        static_cast<std::int8_t>(p - (out + ov_jz + 2)));

    // 4. stash engine inputs (in_* slots) - engine truth this frame.
    for (int row = 0; row < 4; ++row)
    {
        movups_load(p, kRdx, static_cast<std::uint32_t>(row * 0x10));
        movups_store(p, kSlot, static_cast<std::uint32_t>(kSlotInView + row * 0x10));
    }
    // Null-r8 guard (AV 2026-12-04, dump 5212: caller passed r8=null and our stub
    // dereferenced it unconditionally): skip the basis stash and the basis delta-apply
    // when r8 is null - partial calls must not crash the stub.
    put(0x4D); put(0x85); put(0xC0);                            // test r8,r8
    std::size_t r8_guard = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);                                       // jz skip_basis_stash (patched below)
    for (int row = 0; row < 4; ++row)
    {
        movups_load(p, kR8, static_cast<std::uint32_t>(row * 0x10));
        movups_store(p, kSlot, static_cast<std::uint32_t>(kSlotInBasis + row * 0x10));
    }
    {
        out[r8_guard + 1] = static_cast<std::uint8_t>(p - (out + r8_guard + 2));
    }
    const std::uint8_t kArgLoad[2][8] = {
        {0x4C, 0x8B, 0x94, 0x24, 0xA0, 0x01, 0x00, 0x00}, // mov r10,[rsp+0x1a0]
        {0x4C, 0x8B, 0x94, 0x24, 0xA8, 0x01, 0x00, 0x00}, // mov r10,[rsp+0x1a8]
    };
    for (int v = 0; v < 2; ++v)
    {
        for (std::uint8_t i = 0; i < 8; ++i)
        {
            put(kArgLoad[v][i]);
        }
        movups_load(p, kR10, 0);
        movups_store(p, kSlot, v == 0 ? kSlotInPos1 : kSlotInPos2);
    }

    // 4b. virtual-camera branch. When axis_valid != 0 the runtime has computed a
    //     consistent virtual camera: rows 0..2 of raw_view/raw_basis (out_view/
    //     out_basis slots, engine rows rotated live) and delta = axis_e*d_e - axis_v*d_v
    //     in the delta slot. axis_valid == 0 (fail-closed / F8 off) skips straight to
    //     delta displacement with delta=0 -> native camera.
    put(0x41); put(0x80); put(0xBB);                 // cmp byte ptr [r11+d32], 0
    std::memcpy(p, &kAxisValidSlot, 4); p += 4;
    put(0x00);
    const std::uint8_t* je_site = p;                  // first byte of the je
    put(0x74); put(0x00);                             // je short -> delta path (patched below)

    // virtual rows: raw_view rows 0..2 = out_view rows (xmm0/1/2).
    movups_load(p, kSlot, kSlotOutView + 0x00, 0);
    movups_store(p, kRdx, 0x00, 0);
    movups_load(p, kSlot, kSlotOutView + 0x10, 1);
    movups_store(p, kRdx, 0x10, 1);
    movups_load(p, kSlot, kSlotOutView + 0x20, 2);
    movups_store(p, kRdx, 0x20, 2);
    // raw_basis rows 0..2 = out_basis rows.
    movups_load(p, kSlot, kSlotOutBasis + 0x00, 0);
    movups_store(p, kR8, 0x00, 0);
    movups_load(p, kSlot, kSlotOutBasis + 0x10, 1);
    movups_store(p, kR8, 0x10, 1);
    movups_load(p, kSlot, kSlotOutBasis + 0x20, 2);
    movups_store(p, kR8, 0x20, 2);

    // patch je target: the gate je lands at the start of the feedback cancellation
    // block (below). It is NOT skipped: with delta=0 (fail-closed / F8-off) the cancel
    // block is a no-op path (identity copy either way), and entering it keeps the stub
    // a single straight-line code path for both branches. The v16 AV incident was the
    // 'mov rdx,r10' scratch clobber, not the je target.
    {
        const std::size_t vcam_len = static_cast<std::size_t>(p - je_site); // je is 2 bytes
        if (vcam_len - 2 > 127)
        {
            return 0; // je rel8 range exceeded
        }
        const_cast<std::uint8_t*>(je_site)[1] = static_cast<std::uint8_t>(vcam_len - 2);
    }

    // 5a. feedback cancellation (v21, VALUE identity): the engine alternates camera
    //     buffers and the call ORDER flips between frames (live ring 2026-12-04:
    //     cancels landed in BOTH buffer families under the v16 pointer rule), so
    //     pointer identity misfires. The echo buffer is exactly native + delta, so
    //     classify by value: |row3_in - (native_ref + delta)| < eps => echo => cancel;
    //     otherwise native => apply and roll native_ref = row3_in. Pointer-free:
    //     survives allocator churn, order flips, and camera motion (eps 4.0 covers
    //     follow speeds ~1 u/frame while delta is 400 - four orders of margin).
    //     Teleport residue: one over-displaced frame per area load (echo lands far
    //     from ref+delta and is taken as native) - same single frame v10/v16 had.
    //     The check uses rdx directly and no GPR: rdx is an engine input this stub
    //     MUST NOT clobber (v16 AV incident, dump 47136).
    put(0x0F); put(0x10); put(0x72); put(0x30);                 // movups xmm6,[rdx+0x30] row3_in
    put(0x0F); put(0x11); put(0x74); put(0x24); put(0x40);      // movups [rsp+0x40],xmm6 (keep row3_in)
    put(0x0F); put(0x11); put(0x6C); put(0x24); put(0x48);      // movups [rsp+0x48],xmm5 (spill engine xmm5)
    put(0x41); put(0x0F); put(0x10); put(0xAB);                 // movups xmm5,[r11+kNativeRefSlot]
    std::memcpy(p, &kNativeRefSlot, 4); p += 4;
    put(0x0F); put(0x5C); put(0xF5);                            // subps xmm6,xmm5
    put(0x41); put(0x0F); put(0x10); put(0xAB);                 // movups xmm5,[r11+kDeltaSlot]
    std::memcpy(p, &kDeltaSlot, 4); p += 4;
    put(0x0F); put(0x5C); put(0xF5);                            // subps xmm6,xmm5 (row3 - ref - delta)
    put(0x41); put(0x0F); put(0x10); put(0xAB);                 // movups xmm5,[r11+kAbsMaskSlot]
    std::memcpy(p, &kAbsMaskSlot, 4); p += 4;
    put(0x0F); put(0x54); put(0xF5);                            // andps xmm6,xmm5 (|.|)
    put(0x41); put(0x0F); put(0x10); put(0xAB);                 // movups xmm5,[r11+kEpsSlot]
    std::memcpy(p, &kEpsSlot, 4); p += 4;
    put(0x0F); put(0xC2); put(0xF5); put(0x01);                 // cmpps xmm6,xmm5,lt
    put(0x66); put(0x44); put(0x0F); put(0xD7); put(0xD6);       // movmskps r10d,xmm6 (REX.R; eax is engine-live)
    put(0x41); put(0x83); put(0xFA); put(0x0F);                  // cmp r10d,0xF (all lanes < eps)
    std::size_t id_je_off = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);                                       // je cancel (rel8 patched)
    put(0x0F); put(0x10); put(0x74); put(0x24); put(0x40);      // native: movups xmm6,[rsp+0x40]
    put(0x41); put(0x0F); put(0x11); put(0xB3);                 // movups [r11+kNativeRefSlot],xmm6
    std::memcpy(p, &kNativeRefSlot, 4); p += 4;
    std::size_t id_jmp1 = static_cast<std::size_t>(p - out);
    put(0xEB); put(0x00);                                       // jmp apply (rel8 patched)
    std::size_t id_feedback = static_cast<std::size_t>(p - out);
    put(0x0F); put(0x57); put(0xFF);                            // cancel: xorps xmm7,xmm7 (identity copy)
    std::size_t id_apply = static_cast<std::size_t>(p - out);   // apply block lands here
    out[id_je_off + 1] = static_cast<std::uint8_t>(id_feedback - (id_je_off + 2));
    out[id_jmp1 + 1] = static_cast<std::uint8_t>(id_feedback + 3 - (id_jmp1 + 2));
    // id_apply is the delta-apply block that follows; the record store runs on native
    // calls only (feedback calls jump past it - the channel never re-records itself).

    // 5. live delta apply (SSE vector: delta preloaded in xmm7; xmm7==0 on feedback
    //    calls so the apply becomes a pure identity copy). v14: row3 of raw_view AND
    //    raw_basis is the camera world position and is displaced; pos1/pos2 are
    //    STASHED but NOT displaced (v12 displaced them and the screen flickered -
    //    engine input state must stay native). The w-component stays 0 (v3-proven).
    put(0x0F); put(0x10); put(0x72); put(0x30);                 // movups xmm6,[rdx+0x30]
    put(0x0F); put(0x58); put(0xF7);                            // addps xmm6,xmm7 (vector!)
    put(0x0F); put(0x11); put(0x72); put(0x30);                 // movups [rdx+0x30],xmm6
    put(0x4D); put(0x85); put(0xC0);                            // test r8,r8
    std::size_t r8_apply_guard = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);                                       // jz skip basis delta-apply
    // v29: basis-delta gate (slot 0x1F2). The world pass may cull from the BASIS
    // frustum; rotating view rows while the basis frustum stays native can cull
    // everything (black world). Gate the basis displacement so the experiment can
    // isolate it.
    put(0x41); put(0x80); put(0xBB); put(0xF2); put(0x00); put(0x00); put(0x00); put(0x00);
    std::size_t db_jz_off = static_cast<std::size_t>(p - out);
    put(0x74); put(0x00);
    put(0x41); put(0x0F); put(0x10); put(0x70); put(0x30);      // movups xmm6,[r8+0x30]
    put(0x0F); put(0x58); put(0xF7);                            // addps xmm6,xmm7 (vector!)
    put(0x41); put(0x0F); put(0x11); put(0x70); put(0x30);      // movups [r8+0x30],xmm6
    out[r8_apply_guard + 1] = static_cast<std::uint8_t>(p - (out + r8_apply_guard + 2));
    out[db_jz_off + 1] = static_cast<std::uint8_t>(
        (out[r8_apply_guard + 1] + 2 + r8_apply_guard) - (db_jz_off + 2));

    // 5b. per-call forensic ring (32 entries x 48B at slot+0x200): raw_view row3
    //     (engine truth, pre-displacement), applied delta, raw_view ptr, raw_basis ptr.
    //     The engine feeds displaced cameras back as raw input (observed 12/04: raw
    //     row3 clusters alternating by exactly delta) - this ring is how we see it.
    //     Counter u64 at slot+0x160; entry: [0x00 row3 f16][0x10 delta f16]
    //     [0x20 rdx][0x28 r8]. 46 bytes; r10 is stub scratch, xmm0 is restored below.
    put(0x45); put(0x8B); put(0x93);                          // mov r10d,[r11+0x160] (REX.RB, W=0)
    std::memcpy(p, &kRingCounterSlot, 4); p += 4;
    put(0x41); put(0x81); put(0xE2); put(0x1F);               // and r10d,r10d,0x1F
    put(0x00); put(0x00); put(0x00);
    put(0x45); put(0x6B); put(0xD2); put(0x30);               // imul r10d,r10d,0x30 (REX.RB, W=0)
    put(0x4F); put(0x8D); put(0x94); put(0x13);               // lea r10,[r11+r10*1+0x200] (REX.WRXB)
    put(0x00); put(0x02); put(0x00); put(0x00);
    put(0x41); put(0x0F); put(0x10); put(0x83);               // movups xmm0,[r11+0x0D0]
    std::memcpy(p, &kInViewRow3Slot, 4); p += 4;
    put(0x41); put(0x0F); put(0x11); put(0x02);               // movups [r10],xmm0 (row3)
    put(0x41); put(0x0F); put(0x11); put(0x7A); put(0x10);    // movups [r10+0x10],xmm7 (delta)
    put(0x49); put(0x89); put(0x52); put(0x20);               // mov qword ptr [r10+0x20],rdx
    put(0x4F); put(0x89); put(0x42); put(0x28);               // mov qword ptr [r10+0x28],r8
    put(0x49); put(0xFF); put(0x83);                          // inc qword ptr [r11+0x160]
    std::memcpy(p, &kRingCounterSlot, 4); p += 4;

    out[v40_je + 1] = static_cast<std::uint8_t>(v40_end - (v40_je + 2)); // skip override when unarmed

    // 6. restore spilled SSE state exactly, then tail-jmp (clobbers nothing).
    put(0x0F); put(0x10); put(0x04); put(0x24);                 // movups xmm0,[rsp]
    put(0x0F); put(0x10); put(0x74); put(0x24); put(0x10);      // movups xmm6,[rsp+0x10]
    put(0x0F); put(0x10); put(0x7C); put(0x24); put(0x20);      // movups xmm7,[rsp+0x20]
    put(0x0F); put(0x10); put(0x4C); put(0x24); put(0x30);      // movups xmm1,[rsp+0x30]
    put(0x0F); put(0x10); put(0x54); put(0x24); put(0x38);      // movups xmm2,[rsp+0x38]
    put(0x0F); put(0x10); put(0x6C); put(0x24); put(0x48);      // movups xmm5,[rsp+0x48] (v21 gate spill)
    put(0xFF); put(0x25); put(0x00); put(0x00); put(0x00); put(0x00);
    std::memcpy(p, &landing, 8);
    p += 8;
    return static_cast<std::size_t>(p - out);
}
} // namespace hook_detail

// v34: poefixer "Get Back My Zoom" InfiniteZoom site - the engine clamps the
// camera distance with maxps+minps against a RIP constant:
//   F3 0F 5F C8 | F3 0F 5D 0D <disp32> | F3 0F 11 8E ...
// NOPing the 8-byte minps removes the zoom-out clamp (our +side enemy: the
// clamp fight showed as beige/bimodal frames). Same AOB discipline as the
// installer hook: unique scan, prologue-verified, restore on uninstall.
bool camera_hook_scan_zoom_clamp(std::uintptr_t module_base) noexcept
{
    static const std::uint8_t kPat[16] = {
        0xF3, 0x0F, 0x5F, 0xC8,
        0xF3, 0x0F, 0x5D, 0x0D,
        0x00, 0x00, 0x00, 0x00, // disp32 (wildcard)
        0xF3, 0x0F, 0x11, 0x8E};
    // .text scan via the module's own headers: find the section containing the
    // installer RVA (code), scan it for the pattern.
    auto* dos = reinterpret_cast<std::uint8_t*>(module_base);
    const std::uint32_t pe_off = *reinterpret_cast<std::uint32_t*>(dos + 0x3C);
    auto* nt = dos + pe_off;
    const std::uint16_t nsec = *reinterpret_cast<std::uint16_t*>(nt + 6);
    const std::uint16_t opt_sz = *reinterpret_cast<std::uint16_t*>(nt + 20);
    auto* sec = reinterpret_cast<std::uint8_t*>(nt + 24 + opt_sz);
    const std::uint32_t rva = kCameraInstallerRva;
    std::uintptr_t base = 0, size = 0;
    for (int i = 0; i < nsec; ++i)
    {
        auto* s = sec + i * 40;
        const std::uint32_t va = *reinterpret_cast<std::uint32_t*>(s + 12);
        const std::uint32_t vs = *reinterpret_cast<std::uint32_t*>(s + 8);
        const std::uint32_t rp = *reinterpret_cast<std::uint32_t*>(s + 20);
        if (rva >= va && rva < va + vs)
        {
            base = module_base + rp;
            size = vs;
            break;
        }
    }
    if (size == 0) return false;
    const std::uint8_t* b = reinterpret_cast<const std::uint8_t*>(base);
    for (std::uintptr_t i = 0; i + 16 <= size; ++i)
    {
        bool hit = true;
        for (int k = 0; k < 16; ++k)
        {
            if (k >= 8 && k < 12) continue; // disp32 wildcard
            if (b[i + k] != kPat[k]) { hit = false; break; }
        }
        if (!hit) continue;
        g_zoom_clamp_addr = base + i + 4; // the minps instruction
        return true;
    }
    return false;
}

// v36: allocate the 4 KB slot region WITHOUT installing the installer hook: the
// memory-path mode (use_hook=0) still uses the region for diagnostics and debug
// pointers. Idempotent.
bool camera_hook_alloc_slot() noexcept
{
    if (g_slot_region != nullptr)
    {
        return true;
    }
    void* region = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (region == nullptr)
    {
        return false;
    }
    std::memset(region, 0, 0x1000);
    g_slot_region = region;
    return true;
}

bool camera_hook_install(std::uintptr_t module_base) noexcept
{
    if (g_installed)
    {
        return true;
    }
    auto* head = reinterpret_cast<std::uint8_t*>(module_base + kCameraInstallerRva);
    if (std::memcmp(head, kPrologue, sizeof(kPrologue)) != 0)
    {
        return false; // pinned-build mismatch: fail closed, touch nothing
    }

#ifdef _MSC_VER
    void* region = VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (region == nullptr)
    {
        return false;
    }
    auto* base = static_cast<std::uint8_t*>(region);
    g_slot_region = region;
    void* stub = base + 0x800;

    const std::size_t stub_size = hook_detail::build_stub(
        static_cast<std::uint8_t*>(stub), 1024,
        reinterpret_cast<std::uint64_t>(base),
        module_base + kCameraInstallerRva + sizeof(kPrologue));
    if (stub_size == 0 || stub_size > 1024)
    {
        VirtualFree(region, 0, MEM_RELEASE);
        g_slot_region = nullptr;
        return false;
    }
    // Zero the slot region (delta=0 => native camera until validated).
    std::memset(base, 0, 0x800);
    {
        // Feedback-cancellation constants (v10): |x| mask + eps threshold vec4.
        std::uint32_t abs_mask = 0x7FFFFFFFu;
        std::uint32_t eps = 0x40800000u; // 4.0f: covers camera follow speed ~1 u/frame; delta is 400
        std::uint32_t* m = reinterpret_cast<std::uint32_t*>(base + kAbsMaskSlot);
        for (int i = 0; i < 4; ++i) m[i] = abs_mask;
        std::uint32_t* e = reinterpret_cast<std::uint32_t*>(base + kEpsSlot);
        for (int i = 0; i < 4; ++i) e[i] = eps;
    }

    std::memcpy(g_saved_head, head, sizeof(g_saved_head));
    DWORD old_prot = 0;
    if (!VirtualProtect(head, 64, PAGE_EXECUTE_READWRITE, &old_prot))
    {
        VirtualFree(region, 0, MEM_RELEASE);
        g_slot_region = nullptr;
        return false;
    }
    std::uint8_t patch[14];
    patch[0] = 0xFF;
    patch[1] = 0x25; // jmp [rip+0]
    std::memset(patch + 2, 0, 4);
    std::memcpy(patch + 6, &stub, 8);
    std::memcpy(head, patch, sizeof(patch));
    VirtualProtect(head, 64, old_prot, &old_prot);
    g_head = head;
    g_installed = true;
    return true;
#else
    (void)head;
    g_installed = true; // test host: no real memory
    return true;
#endif
}

#ifdef _MSC_VER
bool camera_hook_snapshot(float* in_view, float* in_basis, float* in_pos1, float* in_pos2) noexcept
{
    if (!g_installed || g_slot_region == nullptr)
    {
        return false;
    }
    const auto* base = static_cast<const std::uint8_t*>(g_slot_region);
    if (in_view != nullptr)
    {
        std::memcpy(in_view, base + kSlotInView, 16 * sizeof(float));
    }
    if (in_basis != nullptr)
    {
        std::memcpy(in_basis, base + kSlotInBasis, 16 * sizeof(float));
    }
    if (in_pos1 != nullptr)
    {
        std::memcpy(in_pos1, base + kSlotInPos1, 4 * sizeof(float));
    }
    if (in_pos2 != nullptr)
    {
        std::memcpy(in_pos2, base + kSlotInPos2, 4 * sizeof(float));
    }
    return true;
}

void camera_hook_set_delta(const float delta[3]) noexcept
{
    if (!g_installed || g_slot_region == nullptr || delta == nullptr)
    {
        return;
    }
    auto* base = static_cast<std::uint8_t*>(g_slot_region);
    float* slot = reinterpret_cast<float*>(base + kSlotDelta);
    slot[0] = delta[0];
    slot[1] = delta[1];
    slot[2] = delta[2];
    // Delta-only fallback (native rows + displacement, or native with delta=0):
    // this is the fail-closed path - clears vcam.
    base[kAxisValidSlot] = 0;
}

void camera_hook_set_vcam(const float* out_view, const float* out_basis, const float* delta) noexcept
// v32: out_view/out_basis are ROW-STRIDED 4-float rows (16B). The stub's movups
// stores 16 bytes per row; a 3-float row left the affine w lane zeroed and the
// basis matrix (row2 w = 1) came back corrupted -> black world layer.
{
    if (!g_installed || g_slot_region == nullptr)
    {
        return;
    }
    auto* base = static_cast<std::uint8_t*>(g_slot_region);
    // Rows are 16-byte aligned SSE slots: each movups store/load is atomic on x86-64,
    // so the stub sees each row whole-old or whole-new. delta is written last and is
    // 16-byte aligned too. axis_valid stays armed during updates (it is only cleared
    // by camera_hook_set_delta) - disarming per update would inject native frames
    // between ticks, which is exactly the flicker we are eliminating.
    // v31: ROW-WISE stores. The stub loads each row with a 16-byte stride
    // (movups [r11+kSlotOutView + row*0x10]); a contiguous 12-float memcpy left
    // rows 1-2 reading into the next row's floats (garbage rotation => black
    // world). Pad each row to 16 bytes like every other slot in the region.
    for (int row = 0; row < 3; ++row)
    {
        std::memcpy(base + kSlotOutView + row * 16, out_view + row * 4, 4 * sizeof(float));
        std::memcpy(base + kSlotOutBasis + row * 16, out_basis + row * 4, 4 * sizeof(float));
    }
    auto* slot = reinterpret_cast<float*>(base + kSlotDelta);
    slot[0] = delta[0];
    slot[1] = delta[1];
    slot[2] = delta[2];
    slot[3] = 0.0F; // w-lane stays zero (v3-proven)
    base[kAxisValidSlot] = 1; // x86-TSO: stores commit in program order, no fence needed
}

bool camera_hook_vcam_active() noexcept
{
    return g_slot_region != nullptr &&
           static_cast<const std::uint8_t*>(g_slot_region)[kAxisValidSlot] != 0;
}

// v23 debug: two bytes at region+0x1F0/+0x1F1 (free slot window) so a host
// probe can read the tick's rot_ok / vcam_ok gates live.
void camera_hook_set_debug(int rot_ok, int vcam_ok) noexcept
{
    if (g_slot_region == nullptr)
    {
        return;
    }
    auto* base = static_cast<std::uint8_t*>(g_slot_region);
    base[0x1F0] = static_cast<std::uint8_t>(rot_ok ? 1 : 0);
    base[0x1F1] = static_cast<std::uint8_t>(vcam_ok ? 1 : 0);
}

// v34: apply/restore the poefixer InfiniteZoom NOP (8 bytes of 0x90 over the
// minps clamp). First apply snapshots the original bytes for the restore.
bool camera_hook_zoom_clamp(int on) noexcept
{
    if (g_zoom_clamp_addr == 0)
    {
        return false;
    }
    static bool s_saved = false;
    void* addr = reinterpret_cast<void*>(g_zoom_clamp_addr);
    DWORD old_prot = 0;
    if (!VirtualProtect(addr, 8, PAGE_EXECUTE_READWRITE, &old_prot))
    {
        return false;
    }
    auto* b = reinterpret_cast<std::uint8_t*>(g_zoom_clamp_addr);
    if (on)
    {
        if (!s_saved)
        {
            std::memcpy(g_zoom_clamp_orig, b, 8);
            s_saved = true;
        }
        std::memset(b, 0x90, 8);
    }
    else if (s_saved)
    {
        std::memcpy(b, g_zoom_clamp_orig, 8);
    }
    DWORD tmp = 0;
    VirtualProtect(addr, 8, old_prot, &tmp);
    return true;
}

// v35 debug: publish the discovered camera object pointer at region+0x1F8 so a
// host probe can read the yaw/pitch fields directly around input bursts.
// v36 diag: 4 u64s at region+0x200: regions, hits, gave_up, rearm_ms_left.
void* camera_hook_slot_base() noexcept
{
    return g_slot_region;
}

void camera_hook_set_diag(unsigned long long a, unsigned long long b, unsigned long long c, unsigned long long d) noexcept
{
    if (g_slot_region == nullptr)
    {
        return;
    }
    auto* base = reinterpret_cast<std::uint8_t*>(g_slot_region);
    std::memcpy(base + 0xA90, &a, 8);
    std::memcpy(base + 0xA98, &b, 8);
    std::memcpy(base + 0xAA0, &c, 8);
    std::memcpy(base + 0xAA8, &d, 8);
}

void camera_hook_set_dbg_ptr(void* ptr) noexcept
{
    if (g_slot_region == nullptr)
    {
        return;
    }
    std::memcpy(reinterpret_cast<std::uint8_t*>(g_slot_region) + 0x1F8, &ptr, sizeof(ptr));
}

void camera_hook_set_dbasis(int on) noexcept
{
    if (g_slot_region == nullptr)
    {
        return;
    }
    static_cast<std::uint8_t*>(g_slot_region)[0x1F2] = static_cast<std::uint8_t>(on ? 1 : 0);
}

void camera_hook_set_raw_tp(float raw_tp) noexcept
{
    if (!g_installed || g_slot_region == nullptr)
    {
        return;
    }
    auto* base = static_cast<std::uint8_t*>(g_slot_region);
    std::memcpy(base + kRawTpSlot, &raw_tp, sizeof(float)); // x86-TSO: no fence needed
}

void camera_hook_set_angles(float yaw, float pitch) noexcept
{
    if (!g_installed || g_slot_region == nullptr)
    {
        return;
    }
    auto* base = static_cast<std::uint8_t*>(g_slot_region);
    *reinterpret_cast<float*>(base + kSlotYaw) = yaw;
    *reinterpret_cast<float*>(base + kSlotPitch) = pitch;
}
#else
bool camera_hook_snapshot(float*, float*, float*, float*) noexcept { return false; }
void camera_hook_set_delta(const float*) noexcept {}
void camera_hook_set_vcam(const float*, const float*, const float*) noexcept {}
bool camera_hook_vcam_active() noexcept { return false; }
void camera_hook_set_angles(float, float) noexcept {}
#endif

bool camera_hook_installed() noexcept
{
    return g_installed;
}

void camera_hook_uninstall() noexcept
{
    if (!g_installed)
    {
        return;
    }
#ifdef _MSC_VER
    if (g_head != nullptr)
    {
        DWORD old_prot = 0;
        VirtualProtect(g_head, 64, PAGE_EXECUTE_READWRITE, &old_prot);
        std::memcpy(g_head, g_saved_head, sizeof(g_saved_head));
        VirtualProtect(g_head, 64, old_prot, &old_prot);
    }
    if (g_slot_region != nullptr)
    {
        VirtualFree(g_slot_region, 0, MEM_RELEASE);
        g_slot_region = nullptr;
    }
#endif
    g_head = nullptr;
    g_installed = false;
}

// v78: caller-site handoff. Patch the E8 to FUN_1411b2fd0 inside the per-frame
// caller with a wrapper that overwrites the eye block (param_4) and the view
// buffer (param_3) from the published (E,V) snapshot, then tail-calls the
// original installer. No stub, no prologue replay, no extra stack frame —
// the small-stack call paths that killed the stub never enter it.
typedef void (*InstallerFn)(longlong, undefined8*, undefined8*, undefined8*,
                            undefined8*, undefined8*, float);
static InstallerFn g_installer_orig = nullptr;
static int g_wrapper_gate_only = 1;
std::uint32_t g_hook_call_site_rva = 0;
static unsigned char* g_call_site = nullptr;
static long long g_call_site_rel = 0;

void __fastcall poe2tpc_installer_wrapper(longlong cam, undefined8* p2, undefined8* p3,
                                          undefined8* p4, undefined8* p5, undefined8* p6,
                                          float f7)
{
    const unsigned char* base = camera_hook_slot_base_ptr();
    if (g_wrapper_gate_only == 0 && base != nullptr && base[0xC0B] != 0 && p4 != nullptr && p3 != nullptr)
    {
        const float* e = reinterpret_cast<const float*>(base + 0xC30);
        p4[0] = e[0]; p4[1] = e[1]; p4[2] = e[2];
        const unsigned int* v = reinterpret_cast<const unsigned int*>(base + 0xC40);
        unsigned int* d = reinterpret_cast<unsigned int*>(p3);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c)
                d[r * 4 + c] = v[r * 4 + c];
    }
    static int wrapper_entries = 0;
    if (wrapper_entries < 5)
    {
        ++wrapper_entries;
        tr3("wrapper entered");
        char buf[96];
        sprintf(buf, "wrapper entry %d gate=%d", wrapper_entries,
                base != nullptr ? base[0xC0B] : -1);
        tr3(buf);
    }
    g_installer_orig(cam, p2, p3, p4, p5, p6, f7);
}

const unsigned char* camera_hook_slot_base_ptr() noexcept
{ return reinterpret_cast<const unsigned char*>(g_slot_region); }

bool camera_hook_install_caller(std::uintptr_t module_base) noexcept
{
    tr3("install_caller enter");
    if (g_installed) return true;
    // FUN_1411b56d0 body: scan for E8 with target 0x11B2FD0.
    auto* dos = reinterpret_cast<std::uint8_t*>(module_base);
    const std::uint32_t pe_off = *reinterpret_cast<std::uint32_t*>(dos + 0x3C);
    auto* nt = dos + pe_off;
    const std::uint16_t nsec = *reinterpret_cast<std::uint16_t*>(nt + 6);
    const std::uint16_t opt_sz = *reinterpret_cast<std::uint16_t*>(nt + 20);
    auto* sec = reinterpret_cast<std::uint8_t*>(nt + 24 + opt_sz);
    std::uintptr_t base = 0, size = 0;
    const std::uint32_t rva = 0x11B56D0;
    for (int i = 0; i < nsec; ++i)
    {
        auto* s2 = sec + i * 40;
        const std::uint32_t va = *reinterpret_cast<std::uint32_t*>(s2 + 12);
        const std::uint32_t vs = *reinterpret_cast<std::uint32_t*>(s2 + 8);
        const std::uint32_t rp = *reinterpret_cast<std::uint32_t*>(s2 + 20);
        if (rva >= va && rva < va + vs) { base = module_base + rp; size = vs; break; }
    }
    if (size == 0) return false;
    const std::uint8_t* b = reinterpret_cast<const std::uint8_t*>(base);
    const std::uint32_t caller_rva = 0x11B56D0;
    const std::uint32_t inst_rva = 0x11B2FD0;
    for (std::uint32_t i = 0; i + 5 <= 0x130; ++i)   // caller body is ~0x130 bytes
    {
        if (b[i] != 0xE8) continue;
        std::int32_t rel = 0;
        std::memcpy(&rel, b + i + 1, 4);
        const std::uintptr_t from = base + i + 5;
        if (static_cast<std::uint32_t>(from + rel - module_base) == inst_rva)
        {
            g_call_site = const_cast<std::uint8_t*>(b + i);
            g_call_site_rel = rel;
            g_hook_call_site_rva = 0x11B56D0 + i;
            g_installer_orig = reinterpret_cast<InstallerFn>(module_base + inst_rva);
            break;
        }
    }
    tr3("site scan done");
    if (g_call_site == nullptr) return false;
    if (g_slot_region == nullptr && !camera_hook_alloc_slot()) return false;
    DWORD old_prot = 0;
    if (!VirtualProtect(g_call_site, 8, PAGE_EXECUTE_READWRITE, &old_prot))
        return false;
    std::int32_t rel = static_cast<std::int32_t>(
        reinterpret_cast<longlong>(&poe2tpc_installer_wrapper) -
        reinterpret_cast<longlong>(g_call_site + 5));
    {
        char buf[160];
        sprintf(buf, "patch site=%p rel=%d wrapper=%p next=%p", (void*)g_call_site, rel,
                (void*)&poe2tpc_installer_wrapper, (void*)(g_call_site + 5));
        tr3(buf);
    }
    g_call_site[0] = 0xE8;
    std::memcpy(g_call_site + 1, &rel, 4);
    poe2tpc_trace("install_caller patched site");
    VirtualProtect(g_call_site, 8, PAGE_EXECUTE_READ, &old_prot);
    g_installed = true;
    return true;
}

void camera_hook_uninstall_caller() noexcept
{
    if (g_call_site != nullptr)
    {
        g_call_site[0] = 0xE8;
        std::memcpy(g_call_site + 1, &g_call_site_rel, 4);
        g_call_site = nullptr;
    }
    g_installed = false;
}

} // namespace poe2tpc
