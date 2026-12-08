#include "camera_collision_model.h"

#include <cmath>

namespace poe2tpc
{
bool valid_collision_settings(const CollisionSettings& s) noexcept
{
    return std::isfinite(s.skin_margin) && s.skin_margin >= 0.0F && s.skin_margin <= 2.0F &&
        std::isfinite(s.extension_rate) && s.extension_rate >= 0.1F && s.extension_rate <= 100.0F &&
        s.extend_delay_frames >= 1 && s.extend_delay_frames <= 120;
}

CollisionModel::CollisionModel(CollisionSettings settings, float max_arm) noexcept
    : settings_{settings}, max_arm_{max_arm}, arm_{max_arm}
{
}

void CollisionModel::reset(float max_arm) noexcept
{
    max_arm_ = max_arm;
    arm_ = max_arm;
    shortened_ = false;
    clear_frames_ = 0;
}

float CollisionModel::step(bool query_valid, bool blocked, float delta_time) noexcept
{
    if (!std::isfinite(delta_time) || delta_time < 0.0F || delta_time > 0.5F)
    {
        ++fault_count_;
        return arm_; // stale or invalid timing: hold position
    }
    if (!query_valid)
    {
        ++fault_count_;
        // No query result this frame (e.g. not in-world): hold and let the arm relax slowly
        // so a fault in the query never pins the camera inside geometry.
        if (shortened_)
        {
            arm_ += settings_.extension_rate * delta_time;
            if (arm_ >= max_arm_)
            {
                arm_ = max_arm_;
                shortened_ = false;
                clear_frames_ = 0;
            }
        }
        return arm_;
    }
    if (blocked)
    {
        ++hit_count_;
        // Pull in immediately with skin margin. The exact hit distance is supplied by the
        // caller through `arm_` semantics: runtime clamps arm_ to (hit - margin) before
        // calling step when it has a real hit distance; without one we shorten by 25%.
        const float target = arm_ * 0.75F;
        arm_ = target > settings_.skin_margin ? target : settings_.skin_margin;
        shortened_ = true;
        clear_frames_ = 0;
        return arm_;
    }
    if (shortened_)
    {
        if (++clear_frames_ < settings_.extend_delay_frames)
        {
            return arm_;
        }
        arm_ += settings_.extension_rate * delta_time;
        if (arm_ >= max_arm_)
        {
            arm_ = max_arm_;
            shortened_ = false;
            clear_frames_ = 0;
        }
    }
    return arm_;
}
}
