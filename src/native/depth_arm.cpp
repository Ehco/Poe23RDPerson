#include "depth_arm.h"
#include "camera_hook.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace poe2tpc
{
namespace
{
// DXGI_FORMAT values used for depth-stencil depths.
constexpr std::uint32_t kFmtD24UnormS8 = 43;
constexpr std::uint32_t kFmtD32Float = 46;
constexpr std::uint32_t kFmtR32G8X24Typeless = 54;
constexpr std::uint32_t kFmtD32FloatS8X24 = 61;
constexpr std::uint32_t kFmtR32Float = 8;

// GUIDs from d3d12.h (Windows SDK 10.0.22621).
static GUID g_res = {0x696442be, 0xa72e, 0x4059,
                     {0x5b, 0x80, 0x40, 0xad, 0xc0, 0x42, 0x00, 0x00}};
static GUID g_alloc = {0x6102dee4, 0xaf59, 0x4b09,
                       {0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24, 0x00, 0x00}};
static GUID g_cl = {0x5b160d0f, 0xac1b, 0x4185,
                    {0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55, 0x00, 0x00}};
static GUID g_queue = {0x0ec870a6, 0x5d7e, 0x4c22,
                       {0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed, 0x00, 0x00}};

bool is_dsv_format(std::uint32_t f) noexcept
{
    return f == kFmtR32Float || f == kFmtD24UnormS8 || f == kFmtD32Float ||
           f == kFmtR32G8X24Typeless || f == kFmtD32FloatS8X24;
}

// SEH-safe vtable calls; unused register slots get explicit nulls so a
// wrong-arity method at the slot cannot read caller garbage.
bool vt1(void* obj, unsigned slot, void* a1) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(obj);
        typedef void (*PFN)(void*, void*, void*, void*);
        reinterpret_cast<PFN>(vt[slot])(obj, a1, nullptr, nullptr);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

bool vt2(void* obj, unsigned slot, void* a1, void* a2) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(obj);
        typedef void (*PFN)(void*, void*, void*, void*, void*);
        reinterpret_cast<PFN>(vt[slot])(obj, a1, a2, nullptr, nullptr);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

bool vt3(void* obj, unsigned slot, void* a1, void* a2, void* a3) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(obj);
        typedef void (*PFN)(void*, void*, void*, void*, void*, void*);
        reinterpret_cast<PFN>(vt[slot])(obj, a1, a2, a3, nullptr, nullptr);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

bool vt7(void* obj, unsigned slot, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(obj);
        typedef void (*PFN)(void*, void*, void*, void*, void*, void*, void*);
        reinterpret_cast<PFN>(vt[slot])(obj, a1, a2, a3, a4, a5, a6);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

bool vt8(void* obj, unsigned slot, void* a1, void* a2, void* a3, void* a4, void* a5, void* a6,
         void* a7) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(obj);
        typedef void (*PFN)(void*, void*, void*, void*, void*, void*, void*, void*);
        reinterpret_cast<PFN>(vt[slot])(obj, a1, a2, a3, a4, a5, a6, a7);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

// CopyTextureRegion: this + pDst, dstX, dstY, dstZ, pSrc, srcX, srcY, srcZ, w, h, d.
bool vt_copy_region(void* cl, void* dst_loc, unsigned dx, unsigned dy, unsigned dz,
                    void* src_loc, unsigned sx, unsigned sy, unsigned sz,
                    unsigned w, unsigned h, unsigned d) noexcept
{
    bool ok = false;
    __try
    {
        void** vt = *reinterpret_cast<void***>(cl);
        typedef void (*PFN)(void*, void*, unsigned, unsigned, unsigned, void*,
                            unsigned, unsigned, unsigned, unsigned, unsigned, unsigned);
        reinterpret_cast<PFN>(vt[16])(cl, dst_loc, dx, dy, dz, src_loc, sx, sy, sz, w, h, d);
        ok = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    return ok;
}

std::uintptr_t module_range(const wchar_t* name, std::uintptr_t& size) noexcept
{
    HMODULE m = GetModuleHandleW(name);
    if (m == nullptr)
    {
        size = 0;
        return 0;
    }
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(m);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
    {
        size = 0;
        return 0;
    }
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<char*>(m) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
    {
        size = 0;
        return 0;
    }
    size = nt->OptionalHeader.SizeOfImage;
    return reinterpret_cast<std::uintptr_t>(m);
}

} // namespace

// Module ranges filled on the first step; kept for the vtable sanity filter.
namespace
{
std::uintptr_t g_ranges_lo[2] = {0, 0};
std::uintptr_t g_ranges_hi[2] = {0, 0};
std::uint32_t g_ranges_n = 0;
}

bool DepthArm::discover_step(std::uint32_t& budget) noexcept
{
    if (ready_) { return true; }
    if (g_ranges_n == 0)
    {
        std::uintptr_t s12 = 0, sc = 0;
        const std::uintptr_t b12 = module_range(L"d3d12.dll", s12);
        const std::uintptr_t bc = module_range(L"D3D12Core.dll", sc);
        if (b12 != 0) { g_ranges_lo[0] = b12; g_ranges_hi[0] = b12 + s12; g_ranges_n = 1; }
        if (bc != 0)
        {
            const std::uint32_t k = g_ranges_n;
            g_ranges_lo[k] = bc; g_ranges_hi[k] = bc + sc; g_ranges_n = k + 1;
        }
        if (g_ranges_n == 0)
        {
            diag_phase_ = 1;
            return false;
        }
        step_state_ = 0;
        scan_addr_ = 0x10000;
        diag_objects_ = 0;
    }

    while (budget > 0)
    {
        // ---- state 0: heap-scan committed private memory for D3D12 vtable pointers
        if (step_state_ == 0)
        {
            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQuery(reinterpret_cast<void*>(scan_addr_), &mbi, sizeof(mbi)) == 0)
            {
                // whole space walked
                std::sort(objects_, objects_ + diag_objects_);
                const std::uint32_t n = diag_objects_;
                std::uint32_t w = 0;
                for (std::uint32_t i = 0; i < n; ++i)
                {
                    if (w == 0 || objects_[i] != objects_[w - 1]) { objects_[w++] = objects_[i]; }
                }
                diag_objects_ = w;
                poe2tpc_trace("v87: scan done");
                step_state_ = 1;
                ident_i_ = 0;
                desc_buf_ = new (std::nothrow) std::uint64_t[512];
                if (desc_buf_ == nullptr)
                {
                    diag_phase_ = 3;
                    return false;
                }
                continue;
            }
            const std::uint32_t prot = mbi.Protect & 0xFF;
            const bool scan = mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE &&
                              prot != 0 && prot != 0x20;
            const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
            const std::uintptr_t end = base + mbi.RegionSize;
            if (scan && diag_objects_ < 8192)
            {
                const std::uintptr_t cur = scan_addr_;
                std::uintptr_t want = end - cur;
                if (want > (1 << 20)) { want = 1 << 20; }
                // One-time 1 MB buffer: per-chunk new/delete churned the process
                // heap and the engine's fail-fast heap check kept firing (two
                // crashes at the same ntdll offset).
                static char* s_chunk = nullptr;
                if (s_chunk == nullptr) { s_chunk = new (std::nothrow) char[1 << 20]; }
                char* const chunk = s_chunk;
                if (chunk == nullptr) { break; }
                bool rd = false;
                __try
                {
                    std::memcpy(chunk, reinterpret_cast<void*>(cur), want);
                    rd = true;
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    rd = false;
                }
                if (rd)
                {
                    const std::size_t nq = want / 8;
                    for (std::size_t i = 0; i < nq; ++i)
                    {
                        std::uintptr_t p;
                        std::memcpy(&p, chunk + i * 8, 8);
                        if (p == 0) { continue; }
                        bool in = false;
                        for (std::uint32_t k = 0; k < g_ranges_n; ++k)
                        {
                            if (p >= g_ranges_lo[k] && p < g_ranges_hi[k]) { in = true; break; }
                        }
                        if (in && diag_objects_ < 8192) { objects_[diag_objects_++] = cur + i * 8; }
                    }
                }
                --budget;
            }
            scan_addr_ = end;
            if (scan_addr_ == 0 || scan_addr_ > 0x7FFFFFFFFFFFULL)
            {
                scan_addr_ = 0x7FFFFFFFFFFFULL; // force the walk-complete branch next pass
                // emulate: VirtualQuery at the top will still succeed; use a sentinel
            }
            continue;
        }

        // ---- state 1: identify the main depth resource
        if (step_state_ == 1)
        {
            if (ident_i_ >= diag_objects_)
            {
                if (best_res_ == nullptr)
                {
                    diag_phase_ = 3;
                    delete[] desc_buf_;
                    desc_buf_ = nullptr;
                    return false;
                }
                depth_res_ = best_res_;
                if (!vt1(depth_res_, 7, &dev_) || dev_ == nullptr)
                {
                    diag_phase_ = 4;
                    return false;
                }
                poe2tpc_trace("v87: device ok");
                step_state_ = 2;
                continue;
            }
            const std::uint32_t i = ident_i_++;
            --budget;
            if ((i & 1023) == 0)
            {
                char buf[48];
                std::snprintf(buf, sizeof(buf), "v87: id %u/%u", i, diag_objects_);
                poe2tpc_trace(buf);
            }
            ident_one(i);
            continue;
        }

        // ---- state 2: build the readback pipeline (one tick)
        if (step_state_ == 2)
        {
            poe2tpc_trace("v87: create begin");
            if (!vt3(dev_, 9, nullptr, &g_alloc, &alloc_) || alloc_ == nullptr) { diag_phase_ = 5; return false; }
            struct QueueDesc
            {
                std::uint32_t type;
                std::int32_t priority;
                std::uint32_t flags;
                std::uint32_t node_mask;
            } qdesc = {0, 0, 0, 0};
            if (!vt3(dev_, 8, &qdesc, &g_queue, &queue_) || queue_ == nullptr) { diag_phase_ = 5; return false; }
            // CreateFence(initialValue, type, ppFence): the rewrite lost this call and
            // the probe then signaled a null fence (Queue Signal failed E_INVALIDARG).
            if (!vt3(dev_, 36, nullptr, nullptr, &fence_) || fence_ == nullptr) { diag_phase_ = 5; return false; }
            if (!vt8(dev_, 12, nullptr, nullptr, nullptr, alloc_, nullptr, &g_cl, &cmdlist_) ||
                cmdlist_ == nullptr)
            {
                diag_phase_ = 5;
                return false;
            }
            poe2tpc_trace("v87: pipeline ok");
            struct HeapProps
            {
                std::uint32_t type;
                std::uint32_t cpu_page;
                std::uint32_t mem_pool;
                std::uint32_t creation_node;
                std::uint32_t visible_node;
            } hp = {3, 0, 0, 0, 0};
            struct ResDesc
            {
                std::uint32_t dimension;
                std::uint32_t pad;
                unsigned long long alignment;
                unsigned long long width;
                unsigned long long height;
                std::uint16_t depth_or_array;
                std::uint16_t mip_levels;
                std::uint32_t format;
                std::uint32_t sample_count;
                std::uint32_t sample_quality;
                std::uint32_t layout;
                std::uint32_t flags;
            } rd = {3, 0, 0, pw_, ph_, 1, 1, depth_format_, 1, 0, 0, 0};
            if (!vt8(dev_, 27, &hp, nullptr, &rd, nullptr, nullptr, &g_res, &staging_) ||
                staging_ == nullptr)
            {
                diag_phase_ = 6;
                return false;
            }
            event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (event_ == nullptr)
            {
                diag_phase_ = 6;
                return false;
            }
            delete[] desc_buf_;
            desc_buf_ = nullptr;
            diag_phase_ = 7;
            ready_ = true;
            return true;
        }
        return ready_;
    }
    return ready_;
}

bool DepthArm::discover() noexcept
{
    std::uint32_t budget = 1000000;
    bool guard = true;
    while (!ready_ && guard)
    {
        const std::uint32_t before = budget;
        guard = discover_step(budget);
        if (before == budget) { break; } // no progress
    }
    return ready_;
}

bool DepthArm::ident_one(std::uint32_t i) noexcept
{
    if (i >= diag_objects_) { return false; }
    bool updated = false;
    __try
    {
        // vtable sanity (guarded): the scan proved the region committed once;
        // the engine can free it mid-run.
        std::uintptr_t vt_p = 0;
        bool vt_ok = false;
        __try
        {
            vt_p = *reinterpret_cast<std::uintptr_t*>(objects_[i]);
            vt_ok = vt_p != 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            vt_ok = false;
        }
        if (vt_ok)
        {
            std::uintptr_t s7 = 0, s10 = 0;
            __try
            {
                s7 = *reinterpret_cast<std::uintptr_t*>(vt_p + 56);
                s10 = *reinterpret_cast<std::uintptr_t*>(vt_p + 80);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                s7 = 0; s10 = 0;
            }
            bool in7 = false, in10 = false;
            for (std::uint32_t k = 0; k < g_ranges_n; ++k)
            {
                if (s7 >= g_ranges_lo[k] && s7 < g_ranges_hi[k]) { in7 = true; }
                if (s10 >= g_ranges_lo[k] && s10 < g_ranges_hi[k]) { in10 = true; }
            }
            vt_ok = in7 && in10;
        }
        if (!vt_ok) { return false; }
        // device consensus: GetDevice (slot 7) must return a scanned object
        void* dev_of_i = nullptr;
        if (!vt1(reinterpret_cast<void*>(objects_[i]), 7, &dev_of_i) || dev_of_i == nullptr)
        {
            return false;
        }
        const std::uintptr_t dv = reinterpret_cast<std::uintptr_t>(dev_of_i);
        const bool dev_is_d3d = std::binary_search(objects_, objects_ + diag_objects_, dv);
        if (!dev_is_d3d) { return false; }
        std::memset(desc_buf_, 0, 512 * 8);
        if (!vt1(reinterpret_cast<void*>(objects_[i]), 10, desc_buf_)) { return false; }
        std::uint8_t raw[64];
        std::memcpy(raw, desc_buf_, 64);
        std::uint32_t dim = 0, fmt = 0;
        unsigned long long width = 0, height = 0;
        std::memcpy(&dim, raw + 0, 4);
        std::memcpy(&width, raw + 16, 8);
        std::memcpy(&height, raw + 24, 8);
        std::memcpy(&fmt, raw + 36, 4);
        if (dim != 3 || !is_dsv_format(fmt)) { return false; }
        const unsigned long long area = width * height;
        if (best_res_ == nullptr || area > best_area_)
        {
            best_area_ = area;
            best_res_ = reinterpret_cast<void*>(objects_[i]);
            depth_format_ = fmt;
            updated = true;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "v87: ident fault at %u", i);
        poe2tpc_trace(buf);
    }
    return updated;
}

bool DepthArm::probe(const float player[3], const float eye[3], const float view16[16],
                     float screen_w, float screen_h, float margin,
                     float probe_fx, float probe_fy, int rect_px,
                     float near_plane, float far_plane,
                     bool& blocked, float& depth_view) noexcept
{
    blocked = false;
    depth_view = 0.0F;
    if (!ready_ || rect_px < 4)
    {
        ++fail_count_;
        return false;
    }
    // View-space depth of the player (row-major view: z_view = row2 . p + row2.w).
    const float pv = view16[8] * player[0] + view16[9] * player[1] + view16[10] * player[2] + view16[11];
    if (!(pv > 1.0F) || !(near_plane > 0.0F) || !(far_plane > near_plane))
    {
        ++fail_count_;
        return false;
    }
    if (screen_w < 2.0F || screen_h < 2.0F)
    {
        ++fail_count_;
        return false;
    }
    int rx = static_cast<int>(probe_fx * screen_w) - rect_px / 2;
    int ry = static_cast<int>(probe_fy * screen_h) - rect_px / 2;
    if (rx < 0) { rx = 0; }
    if (ry < 0) { ry = 0; }
    if (rx + rect_px > static_cast<int>(screen_w)) { rx = static_cast<int>(screen_w) - rect_px; }
    if (ry + rect_px > static_cast<int>(screen_h)) { ry = static_cast<int>(screen_h) - rect_px; }

    // Record: reset allocator + command list, copy the depth rect into staging,
    // close, execute, wait the fence.
    if (!vt1(alloc_, 8, nullptr)) { ++fail_count_; return false; }
    if (!vt2(cmdlist_, 10, alloc_, nullptr)) { ++fail_count_; return false; }
    struct CopyLoc
    {
        void* resource;
        std::uint32_t type;
        std::uint32_t pad;
        unsigned long long placed_offset;
        std::uint32_t fw, fh, fd, fpitch, fpitch2;
    } dst_loc = {staging_, 0, 0, 0, 0, 0, 0, 0, 0}, src_loc = {depth_res_, 0, 0, 0, 0, 0, 0, 0, 0};
    if (!vt_copy_region(cmdlist_, &dst_loc, 0, 0, 0, &src_loc,
                        static_cast<unsigned>(rx), static_cast<unsigned>(ry), 0,
                        static_cast<unsigned>(rect_px), static_cast<unsigned>(rect_px), 1))
    {
        ++fail_count_;
        return false;
    }
    if (!vt1(cmdlist_, 9, nullptr)) { ++fail_count_; return false; }
    if (!vt3(queue_, 10, &cmdlist_, reinterpret_cast<void*>(static_cast<std::uintptr_t>(1)), nullptr))
    {
        ++fail_count_;
        return false;
    }
    ++fence_value_;
    if (!vt2(queue_, 14, fence_, reinterpret_cast<void*>(static_cast<std::uintptr_t>(fence_value_))))
    {
        ++fail_count_;
        return false;
    }
    if (!vt2(fence_, 9, reinterpret_cast<void*>(static_cast<std::uintptr_t>(fence_value_)), event_))
    {
        ++fail_count_;
        return false;
    }
    if (WaitForSingleObject(event_, 3) != WAIT_OBJECT_0)
    {
        ++fail_count_; // engine still busy: keep the previous verdict
        return false;
    }
    void* mapped = nullptr;
    if (!vt3(staging_, 8, nullptr, nullptr, &mapped) || mapped == nullptr)
    {
        ++fail_count_;
        return false;
    }
    const std::uint8_t* row0 = reinterpret_cast<const std::uint8_t*>(mapped);
    const std::size_t pitch = rect_px * 4;
    float best = 1.0F;
    for (int y = 0; y < rect_px; ++y)
    {
        const std::uint8_t* row = row0 + static_cast<std::size_t>(y) * pitch;
        for (int x = 0; x < rect_px; ++x)
        {
            float z = 1.0F;
            if (depth_format_ != kFmtD24UnormS8)
            {
                std::memcpy(&z, row + static_cast<std::size_t>(x) * 4, 4);
            }
            else
            {
                std::uint32_t packed = 0;
                std::memcpy(&packed, row + static_cast<std::size_t>(x) * 4, 4);
                z = static_cast<float>(packed >> 8) / 16777216.0F;
            }
            if (z < best) { best = z; }
        }
    }
    vt1(staging_, 9, nullptr);
    const float denom = far_plane - best * (far_plane - near_plane);
    if (denom <= 1.0F)
    {
        ++fail_count_;
        return false;
    }
    depth_view = near_plane * far_plane / denom;
    blocked = depth_view < pv - margin;
    ++query_count_;
    if (query_count_ <= 8)
    {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "v87: probe %llu blk=%d dep=%.1f pv=%.1f",
                      static_cast<unsigned long long>(query_count_), blocked ? 1 : 0,
                      depth_view, pv);
        poe2tpc_trace(buf);
    }
    return true;
}
}
