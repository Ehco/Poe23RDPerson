#pragma once
#include <algorithm>
#include <cmath>

namespace poe2tpc
{
inline constexpr float minimum_orbit_degrees = -12.0F;
// Horizontal distance beyond the player where a level-ground aim ray lands
// at the upper stop. Keep the horizon reachable without aiming into empty sky.
inline constexpr float default_ground_aim = 3600.0F;
inline constexpr float shortest_ground_aim = 1200.0F;
inline constexpr float longest_ground_aim = 4800.0F;
// The 0.5.5h gameplay viewport measured about 30 degrees vertically at 16:9.
inline constexpr float gameplay_tan_half_fov = 0.26794919F;
struct CameraFraming
{
    float shoulder{}, ahead{}, rise{}, travel{}, floor_z{};
    float reticle_y{0.5F};
    float reticle_x{0.5F}, aspect{16.0F/9.0F}, ground_z_offset{};
    float aim_reach{default_ground_aim}, uphill_grade{}, projectile_horizon_blend{};
};

// Estimate the grade of ground the player has actually crossed. Sampling by
// distance keeps stationary animation and render frame rate out of the result.
class GroundGrade
{
public:
    void sample(float x, float y, float z, bool reset) noexcept
    {
        const float dx=x-last_x_, dy=y-last_y_, dz=z-last_z_;
        const float length=std::hypot(dx,dy);
        if (reset || !ready_ || length>600.0F || std::fabs(dz)>0.5F*length+40.0F)
        {
            grade_x_=grade_y_=0.0F;
            ready_=true;
        }
        else
        {
            if (length<64.0F) return;
            const float ux=dx/length, uy=dy/length;
            const float observed=std::clamp(-dz/length,-0.2F,0.2F);
            const float gain=1.0F-std::exp(-length/160.0F);
            const float along=grade_x_*ux+grade_y_*uy;
            const float updated=along+gain*(observed-along);
            const float across=std::exp(-length/450.0F)*(grade_y_*ux-grade_x_*uy);
            grade_x_=updated*ux-across*uy;
            grade_y_=updated*uy+across*ux;
        }
        last_x_=x; last_y_=y; last_z_=z;
    }

    float uphill(float forward_x, float forward_y) const noexcept
    {
        return std::fmax(0.0F,grade_x_*forward_x+grade_y_*forward_y);
    }
private:
    float last_x_{},last_y_{},last_z_{},grade_x_{},grade_y_{};
    bool ready_{};
};

struct ReticleProjection
{
    float right, down;

    float camera_pitch(float ray_z) const noexcept
    {
        const float vertical_length = std::hypot(1.0F, down);
        const float ray_length = std::hypot(vertical_length, right);
        return std::asin(std::clamp(ray_z * ray_length / vertical_length, -1.0F, 1.0F)) - std::atan(down);
    }

    void ray(float x, float y, float pitch, float out[3]) const noexcept
    {
        const float c = std::cos(pitch), s = std::sin(pitch);
        const float forward = c - down*s;
        const float length = std::hypot(1.0F, right, down);
        out[0] = (x*forward + y*right)/length;
        out[1] = (y*forward - x*right)/length;
        out[2] = (s + down*c)/length;
    }
};

struct AimPixelFraction
{
    float x, y;
};

// At the horizon, the crosshair can miss the ground. Intersect its horizontal
// ray with a circle around the player to retain a finite firing direction.
inline float projectile_ray_depth(float to_x, float to_y, float ray_x, float ray_y,
                                  float reach, float ground_height, float descent) noexcept
{
    const float a = ray_x*ray_x + ray_y*ray_y;
    if (!(a > 0.000001F)) return 0.0F;
    const float b = to_x*ray_x + to_y*ray_y;
    const float disc = b*b + a*(reach*reach-to_x*to_x-to_y*to_y);
    const float ground = descent > 0.0001F ? ground_height/descent : 0.0F;
    if (disc < 0.0F) return ground;
    const float outer = (b+std::sqrt(disc))/a;
    if (outer <= 0.0F) return ground;
    return ground > 0.0F ? std::fmin(outer,ground) : outer;
}

// A forward projectile needs a bearing. Some high-angle rays land beyond the
// selectable part of the map. Pick nearer ground on the same line from the player.
inline AimPixelFraction projectile_ground_pick(const float eye[3], const float look[3],
                                               const float player[3], const CameraFraming& f) noexcept
{
    const AimPixelFraction reticle{f.reticle_x, f.reticle_y};
    constexpr float pick_range = 900.0F;
    constexpr float left = 0.03F, right = 0.97F, top = 0.04F, bottom = 0.82F;
    if (!(f.aspect > 0.0F && reticle.x >= 0.0F && reticle.x <= 1.0F &&
          reticle.y >= 0.0F && reticle.y <= 1.0F)) return reticle;
    const auto playable = [&](AimPixelFraction p) {
        return p.x>=left && p.x<=right && p.y>=top && p.y<=bottom;
    };

    const float dx = look[0]-eye[0], dy = look[1]-eye[1], dz = look[2]-eye[2];
    const float flat = std::hypot(dx,dy), length = std::hypot(flat,dz);
    if (!(flat > 0.001F)) return reticle;
    const float fx = dx/flat, fy = dy/flat, c = flat/length, s = dz/length;
    const float sx = (2*reticle.x-1)*gameplay_tan_half_fov*f.aspect;
    const float sy = (2*reticle.y-1)*gameplay_tan_half_fov;
    const float forward = c-sy*s;
    const float ray_x = forward*fx+sx*fy, ray_y = forward*fy-sx*fx;
    const float grade = std::clamp(f.uphill_grade,0.0F,0.2F);
    const float denom = s+sy*c+grade*forward;
    const float ground_z = player[2]+f.ground_z_offset;
    const float ex = player[0]-eye[0], ey = player[1]-eye[1];
    const float ground_height = ground_z-eye[2]+grade*(ex*fx+ey*fy);
    const float distance = f.projectile_horizon_blend > 0.0F
        ? projectile_ray_depth(ex,ey,ray_x,ray_y,f.aim_reach,ground_height,denom)
        : (denom > 0.0001F ? ground_height/denom : 0.0F);
    if (!(distance > 0.0F)) return reticle;
    const float px = distance*ray_x-ex, py = distance*ray_y-ey;
    const float range = std::hypot(px,py);
    if (!(range > 0.001F) || (range <= pick_range && playable(reticle))) return reticle;

    auto project_ground = [&](float scale, AimPixelFraction& pixel) {
        const float qx = ex+px*scale, qy = ey+py*scale;
        const float qz = ground_z-eye[2]-grade*scale*(px*fx+py*fy);
        const float along = qx*fx+qy*fy, depth = along*c+qz*s;
        if (!(depth > 0.001F)) return false;
        pixel.x = 0.5F+(qx*fy-qy*fx)/(2*depth*gameplay_tan_half_fov*f.aspect);
        pixel.y = 0.5F+(qz*c-along*s)/(2*depth*gameplay_tan_half_fov);
        return std::isfinite(pixel.x) && std::isfinite(pixel.y);
    };
    AimPixelFraction near_pixel{}, far_pixel{};
    if (!project_ground(pick_range/range,near_pixel)) return reticle;
    if (playable(near_pixel)) return near_pixel;
    if (!project_ground(1.0F,far_pixel)) return reticle;
    if (!playable(far_pixel) && !project_ground(std::fmax(2.0F,2*f.aim_reach/range),far_pixel)) return reticle;

    // Both endpoints must lie on the floor. A crosshair on a hillside or in the
    // sky can sit above the distant ground point that defines this bearing.
    float enter=0.0F, leave=1.0F;
    auto clip_axis = [&](float value,float delta,float low,float high) {
        if (std::fabs(delta)<1e-6F) return value>=low && value<=high;
        const float lo=(low-value)/delta, hi=(high-value)/delta;
        enter=std::fmax(enter,std::fmin(lo,hi));
        leave=std::fmin(leave,std::fmax(lo,hi));
        return enter<=leave;
    };
    const bool crosses_x=clip_axis(near_pixel.x,far_pixel.x-near_pixel.x,left,right);
    const bool crosses_y=clip_axis(near_pixel.y,far_pixel.y-near_pixel.y,top,bottom);
    if ((!crosses_x || !crosses_y) && playable(reticle)) return reticle;
    // At an extreme corner the whole line can pass outside the playable area.
    // Use its closest screen edge there so the click cannot activate the HUD.
    const float t=std::clamp(enter,0.0F,1.0F);
    return {std::clamp(std::lerp(near_pixel.x,far_pixel.x,t),left,right),
            std::clamp(std::lerp(near_pixel.y,far_pixel.y,t),top,bottom)};
}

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
    const float ground_z = player[2] + f.ground_z_offset;
    const float height = std::fmax(0.0F,ground_z-eye[2]);
    const float reach = std::clamp(f.aim_reach,shortest_ground_aim,longest_ground_aim);
    // Limit uphill credit so the reticle still points below the true horizon
    // if a slope levels off before the target.
    const float grade = std::clamp(f.uphill_grade,0.0F,0.5F*height/reach);
    constexpr float highest_projectile_angle = -0.034906585F; // two degrees above horizontal
    const float ground_angle = std::lerp(std::atan2(height-grade*reach,std::fmax(1.0F,to_player+reach)),
                                          highest_projectile_angle,f.projectile_horizon_blend);
    const ReticleProjection projection{(2*f.reticle_x-1)*f.aspect*gameplay_tan_half_fov,
                                       (2*f.reticle_y-1)*gameplay_tan_half_fov};
    float min_pitch = projection.camera_pitch(std::sin(ground_angle));
    // A low custom reticle can tilt the whole playfield behind the bottom HUD.
    // Keep a strip of selectable ground below the horizon for projectile picks.
    constexpr float lowest_horizon_y = 0.68F;
    if (f.projectile_horizon_blend > 0.0F)
        min_pitch = std::fmax(min_pitch,-std::atan((2*lowest_horizon_y-1)*gameplay_tan_half_fov));
    const float min_target_z = eye[2] + horizontal * std::tan(min_pitch);
    const bool limited = target[2] <= min_target_z;
    target[2] = std::fmax(target[2], min_target_z);
    if (f.travel == 0.0F) return limited;
    // Dolly along the actual reticle ray, including an off-centre reticle.
    float ray[3]{};
    const float vertical = target[2]-eye[2];
    projection.ray(forward_x/horizontal,forward_y/horizontal,std::atan2(vertical,horizontal),ray);
    if (eye[2]-f.travel*ray[2] > f.floor_z && std::fabs(ray[2]) > 1e-5F)
    {
        // Continue the wheel's horizontal travel along the clearance plane.
        // Reframe the same ground point when the straight dolly would enter the floor.
        const float along = (ray[0]*forward_x + ray[1]*forward_y)/horizontal;
        const float focus_grade = f.projectile_horizon_blend > 0.0F ? std::clamp(f.uphill_grade,0.0F,0.2F) : grade;
        const float descent = ray[2]+focus_grade*along;
        const float focus_depth = f.projectile_horizon_blend > 0.0F
            ? projectile_ray_depth(dx,dy,ray[0],ray[1],reach,height+focus_grade*to_player,descent)
            : (height+grade*to_player)/std::fmax(1e-5F,descent);
        if (!(focus_depth > 0.0F)) return limited;
        const float dz = eye[2]+focus_depth*ray[2]-f.floor_z;
        const float flat_ray = std::hypot(ray[0],ray[1]);
        if (flat_ray < 1e-4F) return limited;
        // An offset reticle cannot point directly beneath a roll-free camera.
        const float min_flat = 1.0F + std::fabs(dz*projection.right)/std::hypot(1.0F,projection.down);
        const float advance = std::fmin(-f.travel,std::fmax(0.0F,focus_depth-min_flat/flat_ray));
        const float to_x = (focus_depth-advance)*ray[0], to_y = (focus_depth-advance)*ray[1];
        const float flat = std::hypot(to_x,to_y);
        if (flat < 1e-4F) return limited;
        eye[0] += advance*ray[0];
        eye[1] += advance*ray[1];
        eye[2] = f.floor_z;
        const float pitch = projection.camera_pitch(dz/std::hypot(flat,dz));
        const float c = std::cos(pitch), s = std::sin(pitch);
        const float forward = c-projection.down*s;
        const float focus = std::hypot(horizontal,vertical);
        const float scale = c*focus/(flat*std::hypot(forward,projection.right));
        target[0] = eye[0]+(to_x*forward-to_y*projection.right)*scale;
        target[1] = eye[1]+(to_y*forward+to_x*projection.right)*scale;
        target[2] = eye[2]+s*focus;
        return limited;
    }
    for (int i=0; i<3; ++i)
    {
        const float shift = -ray[i]*f.travel;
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
