#pragma once

#include "shoulder_aim.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace poe2tpc
{
struct CameraPose
{
    std::array<float, 3> eye;
    std::array<float, 3> player;
    CameraFraming framing{};
};

// Both positions are sampled at the same instant. A short, fixed playback delay
// lets a faster render loop interpolate between real pump ticks without predicting
// through a stop, reversal or area transition.
class CameraPoseHistory
{
public:
    static constexpr std::int64_t delay_ns = 18'000'000;
    static constexpr std::int64_t stale_ns = 100'000'000;

    void clear() noexcept { count_ = 0; }

    void push(std::int64_t time, const CameraPose& pose, bool reset) noexcept
    {
        if (reset || (count_ && (time <= samples_[head_].time ||
                                time - samples_[head_].time > stale_ns)))
        {
            clear();
        }
        head_ = (head_ + 1) % samples_.size();
        samples_[head_] = {time, pose};
        if (count_ < samples_.size()) { ++count_; }
    }

    bool read(std::int64_t now, bool interpolate, CameraPose& result) const noexcept
    {
        if (count_ == 0 || now - samples_[head_].time > stale_ns) { return false; }
        const auto playback = interpolate ? now - delay_ns : now;
        auto newer = head_;
        if (playback >= samples_[newer].time) { result = samples_[newer].pose; return true; }
        for (std::size_t n = 1; n < count_; ++n)
        {
            const auto older = (newer + samples_.size() - 1) % samples_.size();
            const auto& a = samples_[older];
            const auto& b = samples_[newer];
            if (playback >= a.time)
            {
                const float t = static_cast<float>(playback - a.time) / static_cast<float>(b.time - a.time);
                const auto& before = a.pose.framing;
                const auto& after = b.pose.framing;
                result.framing = {std::lerp(before.shoulder,after.shoulder,t), std::lerp(before.ahead,after.ahead,t),
                                  std::lerp(before.rise,after.rise,t), std::lerp(before.travel,after.travel,t),
                                  std::lerp(before.floor_z,after.floor_z,t), std::lerp(before.reticle_y,after.reticle_y,t),
                                  std::lerp(before.reticle_x,after.reticle_x,t), after.aspect,
                                  std::lerp(before.ground_z_offset,after.ground_z_offset,t), after.aim_reach,
                                  std::lerp(before.uphill_grade,after.uphill_grade,t),
                                  std::lerp(before.projectile_horizon_blend,after.projectile_horizon_blend,t)};
                for (std::size_t i = 0; i < result.player.size(); ++i)
                {
                    result.player[i] = std::lerp(a.pose.player[i], b.pose.player[i], t);
                }
                // A fast orbit at long zoom follows an arc around the moving player.
                // Interpolating the world-space eye cuts a chord through that arc.
                const float ax = a.pose.eye[0] - a.pose.player[0], ay = a.pose.eye[1] - a.pose.player[1];
                const float bx = b.pose.eye[0] - b.pose.player[0], by = b.pose.eye[1] - b.pose.player[1];
                const float ar = std::hypot(ax, ay), br = std::hypot(bx, by);
                if (ar > 1.0F && br > 1.0F)
                {
                    const float turn = t * std::atan2(ax * by - ay * bx, ax * bx + ay * by);
                    const float scale = std::lerp(ar, br, t) / ar;
                    result.eye[0] = result.player[0] + scale * (ax * std::cos(turn) - ay * std::sin(turn));
                    result.eye[1] = result.player[1] + scale * (ax * std::sin(turn) + ay * std::cos(turn));
                }
                else
                {
                    result.eye[0] = std::lerp(a.pose.eye[0], b.pose.eye[0], t);
                    result.eye[1] = std::lerp(a.pose.eye[1], b.pose.eye[1], t);
                }
                result.eye[2] = std::lerp(a.pose.eye[2], b.pose.eye[2], t);
                return true;
            }
            newer = older;
        }
        result = samples_[newer].pose;
        return true;
    }

private:
    struct Sample { std::int64_t time; CameraPose pose; };
    std::array<Sample, 8> samples_{};
    std::size_t head_{};
    std::size_t count_{};
};
}
