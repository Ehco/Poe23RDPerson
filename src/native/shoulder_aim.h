#pragma once
#include <algorithm>
#include <cmath>

namespace poe2tpc
{
inline constexpr float minimum_orbit_degrees = -5.0F;
inline constexpr float maximum_ground_aim = 1200.0F;
struct CameraFraming
{
    float shoulder{}, ahead{}, rise{}, travel{}, floor_z{};
    float reticle_y{0.5F};
};

inline bool frame_shoulder_view(float eye[3], const float player[3], const CameraFraming& f, float target[3]) noexcept
{
    for (int i=0; i<3; ++i) target[i] = player[i];
    const float dx = player[0]-eye[0], dy = player[1]-eye[1];
    const float len = std::hypot(dx,dy);
    if (len < 1e-4F) return false;
    // Both the eye and target have a shoulder shift in the preferred reference view.
    if (std::fabs(f.shoulder) > 0.001F)
    {
        target[0] += (dy/len)*f.shoulder;
        target[1] += (-dx/len)*f.shoulder;
    }
    target[0] += (dx/len)*f.ahead;
    target[1] += (dy/len)*f.ahead;
    target[2] += f.rise;
    // The game aims at the ground under the pointer. Keep that ray on the
    // player's floor across the upper orbit, including a displaced reticle.
    // Solve before the dolly so wheel zoom keeps the same center sightline.
    const float forward_x = target[0] - eye[0], forward_y = target[1] - eye[1];
    const float horizontal = std::hypot(forward_x, forward_y);
    if (horizontal < 1e-4F) return false;
    const float to_player = (dx * forward_x + dy * forward_y) / horizontal;
    const float ground_angle = std::atan2(std::fmax(0.0F, player[2] - eye[2]),
                                           std::fmax(1.0F, to_player + maximum_ground_aim));
    constexpr float tan_half_fov = 0.41421356F;
    const float reticle_angle = std::atan((2.0F * f.reticle_y - 1.0F) * tan_half_fov);
    const float min_target_z = eye[2] + horizontal * std::tan(ground_angle - reticle_angle);
    const bool limited = target[2] <= min_target_z;
    target[2] = std::fmax(target[2], min_target_z);
    if (f.travel == 0.0F) return limited;
    // A wheel movement is a dolly along the sightline. Every surface on that
    // ray stays under the reticle at every zoom, including sloped ground.
    const float offset[3]{eye[0]-target[0],eye[1]-target[1],eye[2]-target[2]};
    const float distance = std::hypot(offset[0],offset[1],offset[2]);
    if (distance < 1e-4F) return limited;
    float scale = f.travel / distance;
    if (offset[2]*scale > f.floor_z-eye[2] && std::fabs(offset[2])>1e-4F)
        scale = std::fmax(0.0F,f.floor_z-eye[2])/offset[2];
    for (int i=0; i<3; ++i)
    {
        const float shift = offset[i]*scale;
        eye[i] += shift;
        target[i] += shift;
    }
    return limited;
}

class ShoulderSpring
{
public:
    float update(float target, float seconds, bool reset) noexcept
    {
        if (reset) { position_=target; velocity_=0.0F; return target; }
        const float t=std::clamp(seconds,0.0F,0.25F);
        constexpr float rate=24.0F;
        const float error=position_-target, term=velocity_+rate*error;
        const float decay=std::exp(-rate*t);
        position_=target+(error+term*t)*decay;
        velocity_=(velocity_-rate*term*t)*decay;
        return position_;
    }
private:
    float position_{}, velocity_{};
};
}
