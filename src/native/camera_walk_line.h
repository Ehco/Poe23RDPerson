#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace poe2tpc
{
// Keep a burst of manual forward/back reversals on its original screen-space line.
// A sidestep, mouse turn, ordinary held key, or pause returns control immediately.
class CameraWalkLine
{
public:
    float update(std::int64_t ns, float x, float y, float fx, float fy, int direction, bool eligible) noexcept
    {
        constexpr std::int64_t reversal_window = 180'000'000;
        if (!eligible || !std::isfinite(x+y+fx+fy) || (fx*fx+fy*fy)<0.98F)
        {
            last_direction_ = 0;
            return 0.0F;
        }
        if (!direction)
        {
            if (ns-last_pressed_ > 100'000'000) last_direction_ = 0;
            return 0.0F;
        }
        if (!last_direction_ || ns-last_pressed_ > 100'000'000 ||
            fx*forward_x_ + fy*forward_y_ < 0.9994F || std::hypot(x-origin_x_,y-origin_y_)>900.0F)
        {
            origin_x_=x; origin_y_=y; forward_x_=fx; forward_y_=fy;
            last_reversal_=0; direction_start_=ns;
        }
        else if (last_direction_!=direction)
        {
            if (ns-direction_start_<=reversal_window) last_reversal_=ns;
            else { origin_x_=x; origin_y_=y; last_reversal_=0; }
            direction_start_=ns;
        }
        last_direction_=direction;
        last_pressed_=ns;
        if (!last_reversal_ || ns-last_reversal_>reversal_window) return 0.0F;
        const float sideways=(x-origin_x_)*forward_y_-(y-origin_y_)*forward_x_;
        if (std::fabs(sideways)<0.5F) return 0.0F;
        return std::clamp(-sideways/36.0F,-0.14F,0.14F);
    }
private:
    int last_direction_{};
    std::int64_t last_pressed_{}, direction_start_{}, last_reversal_{};
    float origin_x_{},origin_y_{},forward_x_{},forward_y_{};
};
}
