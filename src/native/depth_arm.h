#pragma once

// v87 depth-buffer spring arm: the engine's depth buffer is the only oracle that
// sees static mesh walls (the world entity list holds neither walls nor terrain).
// The runtime is in-process, so it identifies the D3D objects by heap-scanning for
// vtable pointers inside d3d12.dll / D3D12Core.dll, calls them directly, and per
// probe copies a small rectangle of the backbuffer depth around the character
// into a READBACK texture and compares the nearest depth with the character's
// view depth. The engine runs D3D12 on this build (no d3d11.dll module), so the
// vtables below are the D3D12 ones.
//
// Slot indices / GUIDs are pinned to d3d12.h (Windows SDK 10.0.22621):
//   ID3D12Object:               GetDevice = 7
//   ID3D12Resource:             Map = 8, Unmap = 9, GetDesc = 10
//   ID3D12Device:               CreateCommandQueue = 8, CreateCommandAllocator = 9,
//                               CreateCommandList = 12, CreateCommittedResource = 27,
//                               CreateFence = 36
//   ID3D12CommandAllocator:     Reset = 8
//   ID3D12GraphicsCommandList:  Close = 9, Reset = 10, CopyTextureRegion = 16
//   ID3D12CommandQueue:         ExecuteCommandLists = 10, Signal = 14
//   ID3D12Fence:                GetCompletedValue = 8, SetEventOnCompletion = 9,
//                               Signal = 10

#include <cstdint>

namespace poe2tpc
{
class DepthArm final
{
public:
    // One-time discovery: heap-scan for D3D12 objects, identify the main depth
    // resource + device, build the readback pipeline (allocator, queue, fence,
    // command list, staging texture). Fail-closed; safe to retry while phase 1/2.
    bool discover() noexcept;

    // Incremental discovery for the pump thread: runs discover until `budget`
    // work units are spent (scan chunks / candidate objects), so no single tick
    // stalls the 8 ms pump long enough to starve the engine's in-flight D3D12
    // driver calls (the AV moved across D3D12Core/nvwgf2umx when it did).
    // Returns true when ready or already ready.
    bool discover_step(std::uint32_t& budget) noexcept;

    [[nodiscard]] bool ready() const noexcept { return ready_; }

    // One identify step under its own SEH: a callee faulting through a guarded
    // vtable call must not take the pump thread down (the engine AVed right after
    // "scan done" three runs in a row with every call individually guarded).
    bool ident_one(std::uint32_t i) noexcept;

    // One probe: copy a rect_px x rect_px depth rectangle at the character's screen
    // position and return the nearest view-space depth inside it. `blocked` is set
    // when that depth is closer than player_view - margin (geometry between camera
    // and character). `player_view` = view-space z of the player (row-major view).
    bool probe(const float player[3], const float eye[3], const float view16[16],
               float screen_w, float screen_h, float margin,
               float probe_fx, float probe_fy, int rect_px,
               float near_plane, float far_plane,
               bool& blocked, float& depth_view) noexcept;

    [[nodiscard]] std::uint64_t query_count() const noexcept { return query_count_; }
    [[nodiscard]] std::uint64_t fail_count() const noexcept { return fail_count_; }
    [[nodiscard]] std::uint32_t depth_format() const noexcept { return depth_format_; }
    // discover() phase: 0 not run, 1 no d3d module, 2 no candidate objects,
    // 3 no depth resource, 4 no device, 5 pipeline build failed, 6 no staging,
    // 7 ready.
    [[nodiscard]] std::uint32_t diag_phase() const noexcept { return diag_phase_; }
    [[nodiscard]] std::uint32_t diag_objects() const noexcept { return diag_objects_; }

private:
    bool ready_ = false;
    void* depth_res_ = nullptr;
    void* dev_ = nullptr;
    void* alloc_ = nullptr;
    void* queue_ = nullptr;
    void* fence_ = nullptr;
    void* cmdlist_ = nullptr;
    void* staging_ = nullptr;
    void* event_ = nullptr;
    unsigned long long fence_value_ = 0;
    std::uint32_t depth_format_ = 0;
    std::uint32_t pw_ = 24;
    std::uint32_t ph_ = 24;
    std::uint64_t query_count_ = 0;
    std::uint64_t fail_count_ = 0;
    std::uint32_t diag_phase_ = 0;
    std::uint32_t diag_objects_ = 0;
    // incremental discover state
    std::uintptr_t objects_[8192];
    std::uintptr_t scan_addr_ = 0x10000;
    std::uint32_t ident_i_ = 0;
    std::uint32_t ident_budget_used_ = 0;
    unsigned long long best_area_ = 0;
    void* best_res_ = nullptr;
    std::uint32_t step_state_ = 0;  // 0 scan, 1 identify, 2 create, 3 done
    std::uint64_t* desc_buf_ = nullptr;
};
}
