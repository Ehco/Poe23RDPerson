#include "camera_scanner.h"

#include <cmath>
#include <cstring>

#if defined(_MSC_VER)
#include <windows.h>
#else
#include <chrono>
#endif

namespace poe2tpc
{
namespace
{
// Monotonic milliseconds: GetTickCount64 in the MSVC runtime DLL, steady_clock in
// portable unit tests. Unsigned wrap-around arithmetic handles the 49.7-day tick
// rollover of GetTickCount64 without a special case.
[[nodiscard]] std::uint64_t monotonic_ms() noexcept
{
#if defined(_MSC_VER)
    return static_cast<std::uint64_t>(GetTickCount64());
#else
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

constexpr std::size_t kIncrementalChunk = 1u << 20; // chunk size for advance() reads
} // namespace

bool CameraScanner::in_window(const float* f, const Window& w) const noexcept
{
    if (!std::isfinite(f[field_distance]) || !std::isfinite(f[field_yaw]) ||
        !std::isfinite(f[field_pitch]) || !std::isfinite(f[field_target_x]) ||
        !std::isfinite(f[field_target_y]) || !std::isfinite(f[field_target_z]))
    {
        return false;
    }
    return f[field_distance] >= w.distance_min && f[field_distance] <= w.distance_max &&
        f[field_yaw] >= w.yaw_min && f[field_yaw] <= w.yaw_max &&
        f[field_pitch] >= w.pitch_min && f[field_pitch] <= w.pitch_max &&
        std::fabs(f[field_target_x]) <= w.coord_abs_max &&
        std::fabs(f[field_target_y]) <= w.coord_abs_max &&
        std::fabs(f[field_target_z]) <= w.coord_abs_max;
}

bool CameraScanner::scan_frame(const std::vector<Region>& regions, CameraMemoryAccess& access,
    const Window& window, std::size_t chunk_size) noexcept
{
    if (camera_ != nullptr)
    {
        return true;
    }

    std::unordered_map<std::uintptr_t, std::array<float, camera_field_count>> hits{};

    std::vector<unsigned char> chunk(chunk_size);
    for (const Region& region : regions)
    {
        for (std::uintptr_t off = 0; off + 24 <= region.size; off += chunk_size)
        {
            const std::size_t want =
                static_cast<std::size_t>((region.size - off < chunk_size) ? (region.size - off) : chunk_size);
            if (want < sizeof(float) * camera_field_count)
            {
                break;
            }
            // Chunk reads are 24-byte-overlapped by construction: the tail of a chunk
            // re-presents itself as the head of the next.
            if (!access.read(reinterpret_cast<const void*>(region.base + off), 0, chunk.data(), want))
            {
                continue; // fail closed: unreadable chunk contributes nothing
            }
            for (std::size_t i = 0; i + sizeof(float) * camera_field_count <= want; i += 4)
            {
                std::array<float, camera_field_count> f{};
                std::memcpy(f.data(), chunk.data() + i, sizeof(f));
                if (in_window(f.data(), window))
                {
                    hits.emplace(region.base + off + i, f);
                    ++hits_seen_;
                }
            }
        }
    }

    // Diff against the previous frame: same address, both in window, view field moved.
    if (accept_moved(hits))
    {
        return true;
    }

    prev_.swap(hits);
    return false;
}

bool CameraScanner::accept_moved(
    const std::unordered_map<std::uintptr_t, std::array<float, camera_field_count>>& hits) noexcept
{
    for (const auto& [address, values] : hits)
    {
        const auto it = prev_.find(address);
        if (it == prev_.end())
        {
            continue;
        }
        const auto& old = it->second;
        const bool moved = std::memcmp(&old[field_yaw], &values[field_yaw], sizeof(float)) != 0 ||
            std::memcmp(&old[field_pitch], &values[field_pitch], sizeof(float)) != 0 ||
            std::memcmp(&old[field_target_x], &values[field_target_x], sizeof(float)) != 0 ||
            std::memcmp(&old[field_target_y], &values[field_target_y], sizeof(float)) != 0 ||
            std::memcmp(&old[field_target_z], &values[field_target_z], sizeof(float)) != 0;
        if (moved)
        {
            camera_ = reinterpret_cast<void*>(address);
            return true;
        }
    }
    return false;
}

bool CameraScanner::deadline_passed() const noexcept
{
    if (gave_up_)
    {
        return true; // once the scanner gave up it stays given up
    }
    if (budget_ms_ == 0)
    {
        return false; // no deadline configured
    }
    return monotonic_ms() - start_ms_ >= budget_ms_;
}

bool CameraScanner::expired() const noexcept
{
    return deadline_passed();
}

void CameraScanner::begin(const std::vector<Region>& regions, const Window& window) noexcept
{
    regions_ = regions; // defensive copy: the scanner owns its region list
    window_ = window;
    cursor_ = 0;
    resume_off_ = 0;
    current_.clear();
    start_ms_ = monotonic_ms();
}

bool CameraScanner::advance(std::size_t region_budget) noexcept
{
    if (camera_ != nullptr)
    {
        return true;
    }
    if (deadline_passed())
    {
        gave_up_ = true; // the scanner gives up and stays inert from here on
        return false;
    }
    if (access_ == nullptr || regions_.empty() || region_budget == 0)
    {
        return false; // fail closed: no accessor, no regions, no budget
    }
    if (chunk_.size() < kIncrementalChunk)
    {
        chunk_.resize(kIncrementalChunk);
    }

    std::size_t chunks_used = 0;
    for (std::size_t n = 0; n < region_budget && camera_ == nullptr && chunks_used < 96; ++n)
    {
        const Region& region = regions_[cursor_];
        // resumable: a huge heap region is visited across many ticks, starting
        // where the last visit stopped (resume_off_), never from offset 0 again
        for (std::uintptr_t off = resume_off_; off + 24 <= region.size; off += kIncrementalChunk)
        {
            ++chunks_used;
            if (chunks_used > 96)
            {
                resume_off_ = off;
                break;
            }
            const std::size_t want = static_cast<std::size_t>(
                (region.size - off < kIncrementalChunk) ? (region.size - off) : kIncrementalChunk);
            if (want < sizeof(float) * camera_field_count)
            {
                break;
            }
            if (!access_->read(reinterpret_cast<const void*>(region.base + off), 0, chunk_.data(), want))
            {
                continue; // fail closed: unreadable chunk contributes nothing
            }
            for (std::size_t i = 0; i + sizeof(float) * camera_field_count <= want; i += 4)
            {
                std::array<float, camera_field_count> f{};
                std::memcpy(f.data(), chunk_.data() + i, sizeof(f));
                if (in_window(f.data(), window_))
                {
                    // prune: the wide window admits nearly every float tuple; cap
                    // the pass map so wraps and accept_moved stay affordable
                    if (current_.size() < 1000000)
                    {
                        current_.emplace(region.base + off + i, f);
                    }
                    ++hits_seen_;
                }
            }
        }

        resume_off_ = 0;
        cursor_ = (cursor_ + 1) % regions_.size();
        if (cursor_ == 0)
        {
            // Completed a pass over every region: this is the next frame. Diff against
            // the values seen on the previous pass; two reads of the same address on
            // different passes are the two consecutive frames the movement test needs.
            if (require_motion_)
            {
                if (accept_moved(current_))
                {
                    return true;
                }
                prev_.swap(current_);
                current_.clear();
            }
            else if (!current_.empty())
            {
                // motion gate off: adopt the first in-window hit as the camera
                camera_ = reinterpret_cast<void*>(current_.begin()->first);
                return true;
            }
        }
    }
    return false;
}

} // namespace poe2tpc
