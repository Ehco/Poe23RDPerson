// Byte-level lock for the installer stub encoding (v4+).
// History: 0xB9 encoded movabs r9 (v2 black viewport); v3 caught missing REX.B 0x41
// on r8 ops with capstone; v4 first authoring encoded wrong modrm.reg fields and a
// delta-slot mismatch - the whole encoding is locked structurally below.
// v16: buffer-identity feedback cancellation + the rdx-never-written incident lock
// (v16 build 1 corrupted the engine's rdx input and AV'd the live game, 2026-12-04).
// If this test fails, the stub no longer matches the byte-verified encoding.
#include <cstdio>
#include <cstdint>
#include <cstring>

#include "camera_hook.h"
#include "camera_hook.cpp"

namespace
{
bool check(bool cond, const char* what)
{
    std::printf("[%s] %s\n", cond ? "PASS" : "FAIL", what);
    return cond;
}

// Stub size, derived structurally:
//  23 prologue + 24 spill(xmm0/xmm6/xmm7/xmm1/xmm2) + 10 movabs + 8 delta preload
//  + 15 caller-RA probe (v14)
//  + stash 138 (view 47 + basis 51 + pos 40)
//  + vcam gate 10 + vcam rows 55 + value-cancel 88 + basis gate 10 (v29: SSE |row3-ref-delta|<eps gate)
//  + delta 24 (v14: no pos displacement) + ring 58 + restore 29 (v21: + xmm5) + tail 14
constexpr std::size_t kStubSize = 709;
} // namespace

int main()
{
    std::uint8_t buf[1024];
    const std::uint64_t slot_addr = 0x10000DEAD000ULL;
    const std::uint64_t landing = 0x14011B30000ULL;
    const std::size_t n = poe2tpc::hook_detail::build_stub(buf, sizeof(buf), slot_addr, landing);

    bool ok = true;

    // 0. capacity contract.
    ok &= check(poe2tpc::hook_detail::build_stub(buf, 1023, slot_addr, landing) == 0, "capacity < 1024 refuses");
    ok &= check(poe2tpc::hook_detail::build_stub(nullptr, 1024, slot_addr, landing) == 0, "null buffer refuses");
    ok &= check(n == kStubSize, "stub size == 709 (structural; v21 value-cancel + v17 raw_tp override)");
    if (n != kStubSize)
    {
        std::printf("stub size = %zu\n", n);
        return 1;
    }

    // 1. engine prologue replayed verbatim.
    ok &= check(std::memcmp(buf, poe2tpc::hook_detail::camera_hook_prologue(), 23) == 0,
                "stub replays the engine prologue verbatim");

    // 2. spills: xmm0/xmm6/xmm7/xmm1/xmm2 (v2 incident lock on the xmm6/xmm7 restore).
    {
        std::printf("tail dump:");
        for (std::size_t i = 0x2A0; i < 0x2C5; ++i) std::printf(" %02X", buf[i]);
        std::printf("\n");
    }
    static const std::uint8_t kSp0[] = {0x0F, 0x11, 0x04, 0x24};
    for (std::size_t i = 76; i + 8 <= 258; i += 8)
    {
        std::printf("%3zu: %02x %02x %02x %02x %02x %02x %02x %02x\n", i,
            buf[i],buf[i+1],buf[i+2],buf[i+3],buf[i+4],buf[i+5],buf[i+6],buf[i+7]);
    }

    for (std::size_t i = 40; i + 4 <= sizeof(buf); ++i)
    {
        if (std::memcmp(buf + i, kSp0, 4) == 0)
        {
            std::printf("spill_at=%zu\n", i);
            break;
        }
    }
    static const std::uint8_t kSp6[] = {0x0F, 0x11, 0x74, 0x24, 0x10};
    static const std::uint8_t kSp7[] = {0x0F, 0x11, 0x7C, 0x24, 0x20};
    static const std::uint8_t kSp1[] = {0x0F, 0x11, 0x4C, 0x24, 0x30};
    static const std::uint8_t kSp2[] = {0x0F, 0x11, 0x54, 0x24, 0x38};
    ok &= check(std::memcmp(buf + 52, kSp0, 4) == 0, "spill xmm0 [rsp]");
    ok &= check(std::memcmp(buf + 56, kSp6, 5) == 0, "spill xmm6 [rsp+0x10]");
    ok &= check(std::memcmp(buf + 61, kSp7, 5) == 0, "spill xmm7 [rsp+0x20]");
    ok &= check(std::memcmp(buf + 66, kSp1, 5) == 0, "spill xmm1 [rsp+0x30]");
    ok &= check(std::memcmp(buf + 71, kSp2, 5) == 0, "spill xmm2 [rsp+0x38]");

    // 3. movabs r11, slot_addr.
    ok &= check(buf[23] == 0x49 && buf[24] == 0xBB, "slot_addr loaded via movabs r11 (never r9)");
    ok &= check(std::memcmp(buf + 25, &slot_addr, 8) == 0, "movabs operand == slot_addr");

    // 3b. delta preload: movups xmm7,[r11+0x140].
    static const std::uint8_t kDeltaPre[] = {0x41, 0x0F, 0x10, 0xBB};
    ok &= check(std::memcmp(buf + 211, kDeltaPre, 4) == 0, "delta preload movups xmm7,[r11+d32]");
    ok &= check(std::memcmp(buf + 215, "\x40\x01\x00\x00", 4) == 0, "delta preload disp32 == 0x140");

    // 3c. caller-RA probe (v14): mov r10,[rsp+0x178] ; mov [r11+0x1C0],r10.
    static const std::uint8_t kRaLd[] = {0x4C, 0x8B, 0x94, 0x24, 0x78, 0x01, 0x00, 0x00};
    ok &= check(std::memcmp(buf + 219, kRaLd, 8) == 0, "probe: mov r10,[rsp+0x178] (return address)");
    static const std::uint8_t kRaSt[] = {0x4D, 0x89, 0x93};
    ok &= check(std::memcmp(buf + 227, kRaSt, 3) == 0, "probe: mov [r11+d32],r10");
    static const std::uint32_t kCallerLastSlot = 0x1C0;
    ok &= check(std::memcmp(buf + 230, &kCallerLastSlot, 4) == 0, "probe: caller slot disp32 == 0x1C0");

    // 3d. v17 raw_tp engine distance override (xmm4 channel; GPRs forbidden -
    //     the engine rereads rdx/r8/r9/r10/rcx and uses rax as spill base).
    //     Locate the block by its load encoding; assert the whole sequence
    //     spill -> load -> testps -> jz -> movss -> restore byte-for-byte.
    static const std::uint8_t kRawTpLd[] = {0x41, 0x0F, 0x10, 0xA3};                 // movups xmm4,[r11+d32]
    std::size_t rt = 0;
    for (std::size_t i = 57; i + 4 <= kStubSize; ++i)
    {
        if (std::memcmp(buf + i, kRawTpLd, 4) == 0 && buf[i - 1] != 0xF3 &&
            std::memcmp(buf + i - 8, kDeltaPre, 4) != 0) { rt = i; break; }
    }
    static const std::uint8_t kRawTpSp[] = {0x41, 0x0F, 0x11, 0xA3};                 // movups [r11+d32],xmm4
    static const std::uint8_t kRawTpT[] = {0x4C, 0x0F, 0x57, 0xE4};                  // testps xmm4,xmm4
    static const std::uint8_t kRawTpSt[] = {0xF3, 0x0F, 0x11, 0xA4, 0x24};           // movss [rsp+0x1B0],xmm4
    static const std::uint8_t kRawTpRt[] = {0x41, 0x0F, 0x10, 0xA3};                 // movups xmm4,[r11+d32] (restore)
    const std::uint32_t kScratchSlot = 0x1D0, kRawSlot = 0x1E0, kCallerRaw = 0x1B0;
    ok &= check(rt != 0, "raw_tp block located");
    ok &= check(rt >= 8 && std::memcmp(buf + rt - 8, kRawTpSp, 4) == 0 && std::memcmp(buf + rt - 4, &kScratchSlot, 4) == 0,
                "raw_tp: spill precedes load");
    ok &= check(std::memcmp(buf + rt + 4, &kRawSlot, 4) == 0, "raw_tp: raw_tp slot disp32");
    ok &= check(std::memcmp(buf + rt + 8, kRawTpT, 4) == 0, "raw_tp: testps xmm4,xmm4");
    ok &= check(buf[rt + 12] == 0x74, "raw_tp: jz skips override");
    const std::int8_t ov_rel = static_cast<std::int8_t>(buf[rt + 13]);
    ok &= check(ov_rel == 17, "raw_tp: jz skips movss+restore (+17)");
    ok &= check(std::memcmp(buf + rt + 14, kRawTpSt, 5) == 0, "raw_tp: movss [rsp+0x1B0],xmm4");
    ok &= check(std::memcmp(buf + rt + 19, &kCallerRaw, 4) == 0, "raw_tp: caller raw slot disp32 == 0x1B0");
    ok &= check(std::memcmp(buf + rt + 23, kRawTpRt, 4) == 0, "raw_tp: restore xmm4");
    ok &= check(std::memcmp(buf + rt + 27, &kScratchSlot, 4) == 0, "raw_tp: restore slot disp32");
    ok &= check(rt + 31 <= kStubSize, "raw_tp: block fits");

    std::size_t o = rt + 31;
    const auto slot32 = [&](std::uint32_t v, const char* what) {
        ok &= check(std::memcmp(buf + o, &v, 4) == 0, what);
        o += 4;
    };

    // 4. stash view rows -> in_view.
    static const std::uint8_t kLd0Rdx[] = {0x0F, 0x10, 0x02};
    static const std::uint8_t kLdNRdx[] = {0x0F, 0x10, 0x42};
    static const std::uint8_t kSlotSt[] = {0x41, 0x0F, 0x11, 0x83};
    ok &= check(std::memcmp(buf + o, kLd0Rdx, 3) == 0, "stash view row0: movups xmm0,[rdx]"); o += 3;
    ok &= check(std::memcmp(buf + o, kSlotSt, 4) == 0, "stash view row0: store [r11+d32]"); o += 4;
    slot32(poe2tpc::kSlotInView, "stash view row0 slot disp32");
    for (int row = 1; row < 4; ++row)
    {
        ok &= check(std::memcmp(buf + o, kLdNRdx, 3) == 0, "stash view: movups xmm0,[rdx+disp8]"); o += 3;
        ok &= check(buf[o] == static_cast<std::uint8_t>(row * 0x10), "stash view disp8 == row*0x10"); o += 1;
        ok &= check(std::memcmp(buf + o, kSlotSt, 4) == 0, "stash view: store [r11+d32]"); o += 4;
        slot32(poe2tpc::kSlotInView + row * 0x10, "stash view row slot disp32");
    }
    // 4c. r8 null guard (AV 5212: caller passed null raw_basis).
    ok &= check(std::memcmp(buf + o, "\x4D\x85\xC0", 3) == 0, "r8 guard: test r8,r8"); o += 3;
    ok &= check(buf[o] == 0x74, "r8 guard: jz skips basis stash");
    ok &= check(buf[o + 1] == 51, "r8 guard: jz lands after basis stash (51 bytes)"); o += 2;

    // 5. stash basis rows -> in_basis (REX.B).
    static const std::uint8_t kLd0R8[] = {0x41, 0x0F, 0x10, 0x00};
    static const std::uint8_t kLdNR8[] = {0x41, 0x0F, 0x10, 0x40};
    for (int row = 0; row < 4; ++row)
    {
        ok &= check(std::memcmp(buf + o, row == 0 ? kLd0R8 : kLdNR8, 4) == 0, "stash basis: movups xmm0,[r8..] (REX.B)");
        o += 4;
        if (row != 0)
        {
            ok &= check(buf[o] == static_cast<std::uint8_t>(row * 0x10), "stash basis disp8 == row*0x10");
            o += 1;
        }
        ok &= check(std::memcmp(buf + o, kSlotSt, 4) == 0, "stash basis: store [r11+d32]"); o += 4;
        slot32(poe2tpc::kSlotInBasis + row * 0x10, "stash basis row slot disp32");
    }
    // 6. pos stashes (20B each).
    static const std::uint8_t kArg1[] = {0x4C, 0x8B, 0x94, 0x24, 0xA0, 0x01, 0x00, 0x00};
    static const std::uint8_t kArg2[] = {0x4C, 0x8B, 0x94, 0x24, 0xA8, 0x01, 0x00, 0x00};
    static const std::uint8_t kLd0R10[] = {0x41, 0x0F, 0x10, 0x02};
    for (int v = 0; v < 2; ++v)
    {
        ok &= check(std::memcmp(buf + o, v == 0 ? kArg1 : kArg2, 8) == 0,
                    v == 0 ? "stash pos1: arg load [rsp+0x1a0]" : "stash pos2: arg load [rsp+0x1a8]");
        o += 8;
        ok &= check(std::memcmp(buf + o, kLd0R10, 4) == 0, "stash pos: movups xmm0,[r10]");
        o += 4;
        ok &= check(std::memcmp(buf + o, kSlotSt, 4) == 0, "stash pos: store [r11+d32]");
        o += 4;
        slot32(v == 0 ? poe2tpc::kSlotInPos1 : poe2tpc::kSlotInPos2, "stash pos slot disp32");
    }

    // 6b. vcam gate: cmp byte [r11+kAxisValidSlot],0 / je cancel-block entry.
    ok &= check(std::memcmp(buf + o, "\x41\x80\xBB", 3) == 0, "vcam gate: cmp byte ptr [r11+d32],0"); o += 3;
    slot32(poe2tpc::kAxisValidSlot, "vcam gate axis_valid disp32");
    ok &= check(buf[o] == 0x00, "vcam gate: compare against 0"); o += 1;
    const std::size_t gate_je_at = o;
    ok &= check(buf[gate_je_at] == 0x74 && buf[gate_je_at + 1] == 0x37,
                "vcam gate: je rel8 lands on the identity-cancel cmp (0x37)");
    const std::size_t gate_je_target = gate_je_at + 2 + buf[gate_je_at + 1];
    o += 2;

    // 6c. vcam row application: out_view rows 0..2 -> raw_view, out_basis rows 0..2 -> raw_basis.
    static const std::uint8_t kVcLd[] = {0x41, 0x0F, 0x10, 0x43, 0x00};  // movups xmm0,[r11+0x00]
    ok &= check(std::memcmp(buf + o, kVcLd, 5) == 0, "vcam: load out_view row0"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x11\x02", 3) == 0, "vcam: store raw_view row0"); o += 3;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x4B\x10", 5) == 0, "vcam: load out_view row1"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x11\x4A\x10", 4) == 0, "vcam: store raw_view row1"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x53\x20", 5) == 0, "vcam: load out_view row2"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x11\x52\x20", 4) == 0, "vcam: store raw_view row2"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x43\x30", 5) == 0, "vcam: load out_basis row0"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x00", 4) == 0, "vcam: store raw_basis row0"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x4B\x40", 5) == 0, "vcam: load out_basis row1"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x48\x10", 5) == 0, "vcam: store raw_basis row1"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x53\x50", 5) == 0, "vcam: load out_basis row2"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x50\x20", 5) == 0, "vcam: store raw_basis row2"); o += 5;

    // 6d. feedback cancellation block (v21, VALUE identity, 84 bytes): classify by
    //     |row3_in - (native_ref + delta)| < eps. Echo (== native_ref + delta) =>
    //     xorps cancel; native => roll native_ref = row3_in, then apply. Pointer-free:
    //     survives allocator churn, order flips and camera motion. No rdx clobber.
    const std::size_t fb_start = o;
    static const std::uint8_t kXorps[] = {0x0F, 0x57, 0xFF};
    static const std::uint8_t kLdRow3[] = {0x0F, 0x10, 0x72, 0x30};          // movups xmm6,[rdx+0x30]
    static const std::uint8_t kSpRow3[] = {0x0F, 0x11, 0x74, 0x24, 0x40};    // movups [rsp+0x40],xmm6
    static const std::uint8_t kSp5[] = {0x0F, 0x11, 0x6C, 0x24, 0x48};       // movups [rsp+0x48],xmm5
    static const std::uint8_t kLdR11D[] = {0x41, 0x0F, 0x10, 0xAB};          // movups xmm5,[r11+d32]
    static const std::uint8_t kStR11D[] = {0x41, 0x0F, 0x11, 0xB3};          // movups [r11+d32],xmm6
    static const std::uint8_t kSub[] = {0x0F, 0x5C, 0xF5};                   // subps xmm6,xmm5
    static const std::uint8_t kAnd[] = {0x0F, 0x54, 0xF5};                   // andps xmm6,xmm5
    static const std::uint8_t kCmpLt[] = {0x0F, 0xC2, 0xF5, 0x01};           // cmpps xmm6,xmm5,lt
    static const std::uint8_t kMsk[] = {0x66, 0x44, 0x0F, 0xD7, 0xD6};             // movmskps r10d,xmm6
    static const std::uint8_t kRelRow3[] = {0x0F, 0x10, 0x74, 0x24, 0x40};   // movups xmm6,[rsp+0x40]
    ok &= check(std::memcmp(buf + o, kLdRow3, 4) == 0, "fb: movups xmm6,[rdx+0x30] (row3_in)"); o += 4;
    ok &= check(std::memcmp(buf + o, kSpRow3, 5) == 0, "fb: spill row3_in [rsp+0x40]"); o += 5;
    ok &= check(std::memcmp(buf + o, kSp5, 5) == 0, "fb: spill xmm5 [rsp+0x48]"); o += 5;
    ok &= check(std::memcmp(buf + o, kLdR11D, 4) == 0, "fb: load native_ref"); o += 4;
    slot32(poe2tpc::kNativeRefSlot, "fb: native_ref disp32");
    ok &= check(std::memcmp(buf + o, kSub, 3) == 0, "fb: subps (row3-ref)"); o += 3;
    ok &= check(std::memcmp(buf + o, kLdR11D, 4) == 0, "fb: load delta"); o += 4;
    slot32(poe2tpc::kDeltaSlot, "fb: delta disp32");
    ok &= check(std::memcmp(buf + o, kSub, 3) == 0, "fb: subps (-delta)"); o += 3;
    ok &= check(std::memcmp(buf + o, kLdR11D, 4) == 0, "fb: load abs mask"); o += 4;
    slot32(poe2tpc::kAbsMaskSlot, "fb: abs mask disp32");
    ok &= check(std::memcmp(buf + o, kAnd, 3) == 0, "fb: andps (|.|)"); o += 3;
    ok &= check(std::memcmp(buf + o, kLdR11D, 4) == 0, "fb: load eps"); o += 4;
    slot32(poe2tpc::kEpsSlot, "fb: eps disp32");
    ok &= check(std::memcmp(buf + o, kCmpLt, 4) == 0, "fb: cmpps lt"); o += 4;
    ok &= check(std::memcmp(buf + o, kMsk, 5) == 0, "fb: movmskps r10d"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x41\x83\xFA\x0F", 4) == 0, "fb: cmp r10d,0xF (all lanes < eps)"); o += 4;
    const std::size_t je_at = o;
    ok &= check(buf[je_at] == 0x74, "fb: je cancel"); o += 2;
    ok &= check(std::memcmp(buf + o, kRelRow3, 5) == 0, "fb: native reload row3_in"); o += 5;
    ok &= check(std::memcmp(buf + o, kStR11D, 4) == 0, "fb: native rolls native_ref"); o += 4;
    slot32(poe2tpc::kNativeRefSlot, "fb: native_ref store disp32");
    const std::size_t jmp1_at = o;
    ok &= check(buf[jmp1_at] == 0xEB, "fb: native jmp apply"); o += 2;
    const std::size_t cancel_at = o;
    ok &= check(std::memcmp(buf + cancel_at, kXorps, 3) == 0, "fb: xorps xmm7,xmm7 (cancel: delta=0)"); o += 3;
    // Branch targets: je lands on the xorps cancel; the native jmp lands on the apply
    // block (cancel + 3); the vcam gate lands on this value-cancel gate.
    ok &= check(je_at + 2 + static_cast<std::size_t>(static_cast<std::uint8_t>(buf[je_at + 1])) == cancel_at,
                "fb: je target == cancel xorps");
    ok &= check(jmp1_at + 2 + static_cast<std::size_t>(static_cast<std::uint8_t>(buf[jmp1_at + 1])) == cancel_at + 3,
                "fb: native jmp target == apply block");
    ok &= check(gate_je_target == fb_start, "vcam gate: je target == value-cancel gate start");

    // rdx immutability lock: the stub must never write rdx (engine input; v16 AV incident).
    bool rdx_written = false;
    for (std::size_t i = 0; i + 3 <= kStubSize; ++i)
    {
        if (buf[i] == 0x4C && buf[i + 1] == 0x89 && buf[i + 2] == 0xD2) { rdx_written = true; break; }
    }
    ok &= check(!rdx_written, "rdx-never-written (v16 AV incident lock)");

    // 7. delta apply (v14: camera row3 only; pos1/pos2 stashed, NOT displaced): view 11B + basis 13B.
    static const std::uint8_t kAddps[] = {0x0F, 0x58, 0xF7}; // addps xmm6,xmm7 (vector, no prefix)
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x72\x30", 4) == 0, "delta view: movups xmm6,[rdx+0x30]"); o += 4;
    ok &= check(std::memcmp(buf + o, kAddps, 3) == 0, "delta view: addps xmm6,xmm7"); o += 3;
    ok &= check(std::memcmp(buf + o, "\x0F\x11\x72\x30", 4) == 0, "delta view: movups [rdx+0x30],xmm6"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x4D\x85\xC0", 3) == 0, "r8 guard(apply): test r8,r8"); o += 3;
    ok &= check(buf[o] == 0x74 && buf[o + 1] == 23, "r8 guard(apply): jz skips basis delta-apply (jz rel 23)"); o += 2;
    ok &= check(std::memcmp(buf + o, "\x41\x80\xBB\xF2\x00\x00\x00\x00", 8) == 0,
                "basis gate: cmp byte ptr [r11+0x1F2],0 (v29)"); o += 8;
    ok &= check(buf[o] == 0x74 && buf[o + 1] == 13, "basis gate: jz skips basis delta-apply (rel 13)"); o += 2;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x70\x30", 5) == 0, "delta basis: movups xmm6,[r8+0x30]"); o += 5;
    ok &= check(std::memcmp(buf + o, kAddps, 3) == 0, "delta basis: addps xmm6,xmm7"); o += 3;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x70\x30", 5) == 0, "delta basis: movups [r8+0x30],xmm6"); o += 5;

    // 7b. forensic ring block: counter read -> slot index -> entry writes -> counter inc.
    static const std::uint8_t kRingCt1[] = {0x45, 0x8B, 0x93};  // mov r10d,[r11+0x160] (REX.RB)
    ok &= check(std::memcmp(buf + o, kRingCt1, 3) == 0, "ring: mov r10d,[r11+ctr]"); o += 3;
    slot32(poe2tpc::kRingCounterSlot, "ring counter slot disp32");
    static const std::uint8_t kRingMask[] = {0x41, 0x81, 0xE2, 0x1F, 0x00, 0x00, 0x00};
    ok &= check(std::memcmp(buf + o, kRingMask, 7) == 0, "ring: and r10d,0x1F (CAP GUARD)"); o += 7;
    static const std::uint8_t kRingMul[] = {0x45, 0x6B, 0xD2, 0x30};  // imul r10d,r10d,0x30 (REX.RB)
    ok &= check(std::memcmp(buf + o, kRingMul, 4) == 0, "ring: imul r10d,0x30"); o += 4;
    static const std::uint8_t kRingLea[] = {0x4F, 0x8D, 0x94, 0x13, 0x00, 0x02, 0x00, 0x00};  // REX.WRXB
    ok &= check(std::memcmp(buf + o, kRingLea, 8) == 0, "ring: lea r10,[r11+r10+0x200]"); o += 8;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x10\x83", 4) == 0, "ring: movups xmm0,[r11+0x0D0]"); o += 4;
    slot32(poe2tpc::kInViewRow3Slot, "ring row3 stash disp32");
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x02", 4) == 0, "ring: movups [r10],xmm0"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x41\x0F\x11\x7A\x10", 5) == 0, "ring: movups [r10+0x10],xmm7"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x49\x89\x52\x20", 4) == 0, "ring: mov [r10+0x20],rdx"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x4F\x89\x42\x28", 4) == 0, "ring: mov [r10+0x28],r8"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x49\xFF\x83", 3) == 0, "ring: inc qword [r11+ctr]"); o += 3;
    slot32(poe2tpc::kRingCounterSlot, "ring counter inc disp32");

    // 8. restore spilled SSE state, then tail jmp [rip+0] to the engine landing.
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x04\x24", 4) == 0, "restore xmm0"); o += 4;
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x74\x24\x10", 5) == 0, "restore xmm6 (v2 black-viewport incident lock)"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x7C\x24\x20", 5) == 0, "restore xmm7"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x4C\x24\x30", 5) == 0, "restore xmm1"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x54\x24\x38", 5) == 0, "restore xmm2"); o += 5;
    ok &= check(std::memcmp(buf + o, "\x0F\x10\x6C\x24\x48", 5) == 0, "restore xmm5 (v21 gate spill)"); o += 5;
    ok &= check(std::memcmp(buf + o, "\xFF\x25\x00\x00\x00\x00", 6) == 0, "tail jmp [rip+0] (clobbers nothing)"); o += 6;
    ok &= check(std::memcmp(buf + o, &landing, 8) == 0, "tail jmp operand == landing"); o += 8;
    ok &= check(o == n && o == kStubSize, "stub ends at the tail jmp");

    std::printf("%s\n", ok ? "ALL STUB TESTS PASS" : "STUB TESTS FAILED");
    return ok ? 0 : 1;
}
