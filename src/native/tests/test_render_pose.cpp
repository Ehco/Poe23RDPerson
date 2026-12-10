#include "../camera_pose_history.h"
#include "../camera_walk_line.h"
#include "../shoulder_aim.h"
#include "../screen_aim.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using poe2tpc::CameraPose;
using poe2tpc::CameraPoseHistory;

static std::array<float,2> ground_pick(const float eye[3], const float at[3],
                                       const poe2tpc::CameraFraming& frame, float ground,
                                       float grade=0.0F, float player_x=0.0F, float player_y=0.0F)
{
    const float x=at[0]-eye[0], y=at[1]-eye[1], z=at[2]-eye[2];
    const float flat=std::hypot(x,y), len=std::hypot(flat,z);
    const float sx=(frame.reticle_x*2-1)*poe2tpc::gameplay_tan_half_fov*frame.aspect;
    const float sy=(frame.reticle_y*2-1)*poe2tpc::gameplay_tan_half_fov;
    const float rx=x/len + sx*y/flat - sy*x*z/(flat*len);
    const float ry=y/len - sx*x/flat - sy*y*z/(flat*len);
    const float rz=z/len + sy*flat/len;
    const float forward=(rx*x+ry*y)/flat;
    const float to_player=((player_x-eye[0])*x+(player_y-eye[1])*y)/flat;
    assert(rz+grade*forward>0.0F);
    const float depth=(ground-eye[2]+grade*to_player)/(rz+grade*forward);
    return {eye[0]+rx*depth,eye[1]+ry*depth};
}

int main()
{
    const float origin[3]{9059.42F,2821.0F,0.0F};
    for (float shoulder : {-62.0F,0.0F,62.0F})
    for (float travel : {-601.0F,0.0F,979.0F})
    for (float grade : {0.0F,0.025F})
    for (float aspect : {4.0F/3,16.0F/9,21.0F/9})
    for (float position : {0.36F,0.5F,0.66F})
    {
        float eye[]{origin[0]-1021.0F,origin[1]+shoulder,-240.0F}, at[3]{};
        poe2tpc::CameraFraming framing{shoulder,260,-500,travel,-240};
        framing.uphill_grade=grade;
        framing.reticle_x=position;
        framing.reticle_y=position;
        framing.aspect=aspect;
        poe2tpc::frame_shoulder_view(eye,origin,framing,at);
        const auto aim=ground_pick(eye,at,framing,origin[2],grade,origin[0],origin[1]);
        const auto pixel=poe2tpc::projectile_ground_pick(eye,at,origin,framing);
        framing.reticle_x=pixel.x; framing.reticle_y=pixel.y;
        const auto near=ground_pick(eye,at,framing,origin[2],grade,origin[0],origin[1]);
        const float ax=aim[0]-origin[0], ay=aim[1]-origin[1];
        const float nx=near[0]-origin[0], ny=near[1]-origin[1];
        const float range=std::hypot(nx,ny);
        assert(std::fabs(ax*ny-ay*nx)/(range*std::hypot(ax,ay))<0.00001F);
        assert(ax*nx+ay*ny>0 && pixel.x>=0.0299F && pixel.x<=0.9701F && pixel.y<=0.8201F);
        assert(range>=899.98F && range<=std::hypot(ax,ay)+0.02F);
        if (pixel.y<0.8199F) assert(std::fabs(range-900.0F)<0.02F);
    }
    {
        const float eye[]{0,0,-240}, at[]{500,0,0}, player[]{0,0,0};
        const poe2tpc::CameraFraming framing{};
        auto pick=poe2tpc::projectile_ground_pick(eye,at,player,framing);
        assert(pick.x==.5F && pick.y==.5F);
        pick=poe2tpc::projectile_ground_pick(eye,eye,player,framing);
        assert(pick.x==.5F && pick.y==.5F);
    }
    std::puts("PASS: distant projectile bearing through zoom, shoulder changes, slopes and viewport edges");
    for (float shoulder : {-62.0F,62.0F})
    for (float aspect : {4.0F/3,21.0F/9})
    for (float cursor : {0.42F,0.5F,0.59F})
    {
        poe2tpc::CameraFraming f{shoulder,260,-700,0,-240};
        f.reticle_x=cursor; f.reticle_y=cursor; f.aspect=aspect;
        f.aim_reach=4800; f.projectile_horizon_blend=1;
        std::array<float,3> reference{};
        for (float travel : {0.0F,-601.0F,979.0F})
        {
            float eye[]{origin[0]-1021.0F,origin[1]+shoulder,-240.0F}, at[3]{};
            f.travel=travel;
            assert(poe2tpc::frame_shoulder_view(eye,origin,f,at));
            assert(eye[2]<=f.floor_z+0.001F);
            const float dx=at[0]-eye[0], dy=at[1]-eye[1], dz=at[2]-eye[2];
            const float flat=std::hypot(dx,dy), len=std::hypot(flat,dz);
            const float sx=(2*cursor-1)*poe2tpc::gameplay_tan_half_fov*aspect;
            const float sy=(2*cursor-1)*poe2tpc::gameplay_tan_half_fov;
            const float rx=dx/len+sx*dy/flat-sy*dx*dz/(flat*len);
            const float ry=dy/len-sx*dx/flat-sy*dy*dz/(flat*len);
            const float rz=dz/len+sy*flat/len;
            assert(rz<0);
            float start=0, end=12000;
            for (int i=0;i<27;++i)
            {
                const float d=(start+end)*0.5F;
                if (std::hypot(eye[0]+rx*d-origin[0],eye[1]+ry*d-origin[1]) < f.aim_reach) start=d;
                else end=d;
            }
            const std::array<float,3> far{eye[0]+rx*end,eye[1]+ry*end,eye[2]+rz*end};
            if (travel==0) reference=far;
            for (int axis=0;axis<3;++axis) assert(std::fabs(far[axis]-reference[axis])<0.04F);
            const auto pick=poe2tpc::projectile_ground_pick(eye,at,origin,f);
            auto near_f=f; near_f.reticle_x=pick.x; near_f.reticle_y=pick.y;
            const auto near=ground_pick(eye,at,near_f,0);
            const float ax=far[0]-origin[0], ay=far[1]-origin[1], nx=near[0]-origin[0], ny=near[1]-origin[1];
            assert(std::fabs(ax*ny-ay*nx)/(f.aim_reach*std::hypot(nx,ny))<0.00002F);
            assert(ax*nx+ay*ny>0 && pick.y<=0.8201F);
        }
    }
    std::puts("PASS: above-horizon aim stays on the same bearing and clears the floor through wheel travel");
    for (float reticle_x : {.08F,.5F,.92F})
    for (float reticle_y : {.8F,.9F,.95F})
    for (float travel : {-601.0F,979.0F})
    {
        float eye[]{origin[0]-1021,origin[1]+62,-240.0F}, at[3]{};
        poe2tpc::CameraFraming f{62,260,-700,travel,-240};
        f.reticle_x=reticle_x; f.reticle_y=reticle_y; f.projectile_horizon_blend=1; f.aim_reach=4800;
        poe2tpc::frame_shoulder_view(eye,origin,f,at);
        const auto pick=poe2tpc::projectile_ground_pick(eye,at,origin,f);
        assert(pick.x>=0.0299F && pick.x<=0.9701F && pick.y>=0.0399F && pick.y<=0.8201F);
        f.reticle_x=pick.x; f.reticle_y=pick.y;
        const auto hit=ground_pick(eye,at,f,0);
        assert(hit[0]>origin[0]);
    }
    std::puts("PASS: lower custom reticles keep projectile clicks in the playable viewport");
    assert(poe2tpc::reticle_pixel(0.5F,1920)==960 && poe2tpc::reticle_pixel(0.5F,1080)==540);
    assert(poe2tpc::reticle_pixel(0.5F,799)==400 && poe2tpc::reticle_pixel(0.27F,601)==162);
    assert(poe2tpc::reticle_pixel(1.0F,800)==799 && poe2tpc::reticle_pixel(-0.1F,600)==0);
    constexpr float radius = 2000.0F;
    constexpr float pi = 3.14159265359F;
    const auto orbit_pose = [](float player_x, float degrees, float z) {
        const float angle = degrees * pi / 180.0F;
        return CameraPose{{player_x + radius * std::cos(angle), radius * std::sin(angle), z - 300.0F},
                          {player_x, 0.0F, z}};
    };
    CameraPoseHistory history;
    CameraPose pose{};
    constexpr auto delay = CameraPoseHistory::delay_ns;
    assert(!history.read(0, true, pose));
    history.push(0, orbit_pose(100, 170, -250), true);
    history.push(8'000'000, orbit_pose(120, -170, -240), false);
    assert(history.read(delay + 4'000'000, true, pose));
    assert(std::fabs(pose.player[0] - 110.0F) < 0.01F);
    assert(std::fabs(pose.player[2] + 245.0F) < 0.01F);
    assert(std::fabs(pose.eye[0] - (110.0F - radius)) < 0.01F);
    assert(std::fabs(pose.eye[1]) < 0.01F);
    assert(std::fabs(pose.eye[2] + 545.0F) < 0.01F);
    assert(history.read(delay + 8'000'000, true, pose));
    assert(std::fabs(pose.player[0] - 120.0F) < 0.01F);
    assert(!history.read(8'000'001 + CameraPoseHistory::stale_ns, true, pose));
    history.push(200'000'000, orbit_pose(5000, 0, -110), true);
    assert(history.read(200'000'000, true, pose));
    assert(pose.player[0] == 5000.0F);
    history.clear();
    assert(!history.read(200'000'001, false, pose));
    std::puts("PASS: rotating and translating pose, yaw wrap, height, stale data and area reset");
    for (float yaw : {0.0F, 0.57F, 3.13F, -2.2F})
    for (float shoulder : {-62.0F, 0.0F, 62.0F})
    for (float pitch : {poe2tpc::minimum_orbit_degrees*pi/180.0F, -0.08F, 0.157F, 0.8F})
    {
        const float bx=std::cos(yaw), by=std::sin(yaw), boom=1021*std::cos(pitch);
        const float player[3]{4800,5700,-250};
        float eye[3]{player[0]+boom*bx+shoulder*by,player[1]+boom*by-shoulder*bx,
                     player[2]-std::max(240.0F,169.0F+1021*std::sin(pitch))};
        float base_eye[3]{eye[0],eye[1],eye[2]}, base_target[3]{};
        poe2tpc::CameraFraming f{shoulder,260,-136,0,player[2]-240};
        poe2tpc::frame_shoulder_view(base_eye,player,f,base_target);
        for (float travel : {-601.0F, 0.0F, 979.0F})
        {
            float moved[3]{eye[0],eye[1],eye[2]}, look[3]{};
            f.travel=travel; poe2tpc::frame_shoulder_view(moved,player,f,look);
            assert(moved[2]<=f.floor_z+0.001F);
            const float dx=moved[0]-base_eye[0],dy=moved[1]-base_eye[1];
            const float vx=base_target[0]-base_eye[0],vy=base_target[1]-base_eye[1];
            assert(std::fabs(dx*vy-dy*vx)/std::hypot(vx,vy)<0.002F);
            assert(travel==0.0F || std::hypot(dx,dy)>std::fabs(travel)*0.7F);
            const auto before=ground_pick(base_eye,base_target,f,player[2]);
            const auto after=ground_pick(moved,look,f,player[2]);
            assert(std::hypot(before[0]-after[0],before[1]-after[1])<0.035F);
            if (moved[2]<f.floor_z-0.01F)
                for(int k=0;k<3;++k) assert(std::fabs((look[k]-moved[k])-(base_target[k]-base_eye[k]))<0.002F);
        }
    }
    for (float shoulder : {-62.0F, 0.0F, 62.0F})
    for (float travel : {-601.0F, 0.0F, 979.0F})
    for (float rise : {-1400.0F, -390.0F, -250.0F})
    {
        const float player[3]{4800,5700,-250};
        float eye[3]{5800,5700+shoulder,-490}, target[3]{};
        poe2tpc::CameraFraming framing{shoulder,260,rise,travel,-490};
        assert(poe2tpc::frame_shoulder_view(eye,player,framing,target));
        const float height = player[2]-eye[2], depth=target[2]-eye[2];
        assert(depth>0.0F);
        const float x = eye[0]+(target[0]-eye[0])*height/depth-player[0];
        const float y = eye[1]+(target[1]-eye[1])*height/depth-player[1];
        assert(x < -2900.0F && std::fabs(std::hypot(x,y) - poe2tpc::default_ground_aim) < 20.0F);
    }
    for (float reticle : {0.25F,0.5F,0.75F})
    {
        const float player[]{0.0F,0.0F,0.0F};
        float eye[]{1000.0F,0.0F,-240.0F}, target[3]{};
        assert(poe2tpc::frame_shoulder_view(eye,player,{0,260,-900,0,-240,reticle},target));
        const float down = std::atan2(target[2]-eye[2],eye[0]-target[0])+
                           std::atan((2.0F*reticle-1.0F)*poe2tpc::gameplay_tan_half_fov);
        assert(std::fabs(240.0F/std::tan(down)-1000.0F-poe2tpc::default_ground_aim)<0.01F);
    }
    poe2tpc::GroundGrade grade;
    grade.sample(0,0,0,true);
    for (int i=1; i<=12; ++i) grade.sample(80.0F*i,0,-8.0F*i,false);
    assert(grade.uphill(1,0)>0.098F && grade.uphill(-1,0)==0 && grade.uphill(0,1)==0);
    grade.sample(960,0,-96,false);
    assert(grade.uphill(1,0)>0.098F);
    grade.sample(3000,0,200,false);
    assert(grade.uphill(1,0)==0);
    for (const float reach : {1200.0F,3000.0F,3600.0F,4800.0F})
    for (const float uphill : {0.0F,0.015F,0.12F})
    {
        const float player[]{0,0,0};
        const float slope=std::min(uphill,120.0F/reach);
        for (const float travel : {-601.0F,0.0F,979.0F})
        {
            float eye[]{-1000,0,-240}, look[3]{};
            poe2tpc::CameraFraming f{0,260,-900,travel,-240};
            f.aim_reach=reach; f.uphill_grade=uphill;
            assert(poe2tpc::frame_shoulder_view(eye,player,f,look));
            const float dx=look[0]-eye[0], dz=look[2]-eye[2];
            assert(dx>0 && dz>0 && eye[2]<=-240.0F);
            const float t=(-slope*eye[0]-eye[2])/(dz+slope*dx);
            assert(std::fabs(eye[0]+t*dx-reach)<0.025F);
        }
    }
    std::puts("PASS: uphill and flat aim distances, stationary hold, teleport reset and full wheel travel");
    for(float aspect : {4.0F/3,16.0F/9,21.0F/9})
    for(float shoulder : {-62.0F,62.0F})
    for(float x : {0.34F,0.67F})
    for(float y : {0.37F,0.58F})
    {
        const float player[]{1400,2200,30};
        float eye[]{2400,2200+shoulder,-240}, look[3]{};
        poe2tpc::CameraFraming frame{shoulder,260,-440,0,-240,y,x,aspect,-30};
        poe2tpc::frame_shoulder_view(eye,player,frame,look);
        const auto before=ground_pick(eye,look,frame,0);
        for(float travel : {-601.0F,979.0F})
        {
            float moved[]{2400,2200+shoulder,-240};
            frame.travel=travel;
            poe2tpc::frame_shoulder_view(moved,player,frame,look);
            const auto after=ground_pick(moved,look,frame,0);
            assert(moved[2]<=frame.floor_z+0.001F && std::hypot(moved[0]-eye[0],moved[1]-eye[1])>500);
            assert(std::hypot(after[0]-before[0],after[1]-before[1])<0.025F);
        }
    }
    std::puts("PASS: high-angle floor sliding, both shoulders, three aspect ratios and off-centre ground picks through zoom");
    poe2tpc::ShoulderSpring spring;
    assert(spring.update(62,0,true)==62);
    for(int i=0;i<12;i++) spring.update(-62,0.008F,false);
    float midpoint=spring.update(-62,0.008F,false);
    assert(midpoint>-62 && midpoint<62);
    assert(std::fabs(spring.update(62,0.001F,false)-midpoint)<2.0F);
    for(int i=0;i<75;i++)spring.update(62,0.008F,false);
    assert(std::fabs(spring.update(62,0.008F,false)-62)<0.01F);
    std::puts("PASS: zoom sightline, floor clearance, both shoulders and reversible shoulder spring");
    poe2tpc::CameraWalkLine line;
    constexpr auto ms=1'000'000LL;
    auto walk=[&](int t,float y,int key) {
        return line.update(t*ms,100,y,1,0,key,true);
    };
    assert(walk(1,0,1)==0);
    assert(walk(45,1,0)==0);
    // With forward along +X, right is -Y. Either held key steers the same small drift back.
    assert(walk(53,2,-1)>0);
    assert(walk(105,3,1)>0);
    assert(walk(157,0,-1)==0);
    assert(walk(340,-8,-1)==0);
    assert(walk(550,-8,0)==0);
    assert(walk(570,-8,1)==0);
    assert(line.update(620*ms,100,3,0,1,-1,true)==0);
    assert(line.update(670*ms,100,3,0,1,1,false)==0);
    std::puts("PASS: rapid forward/back correction, normal held keys, turn and release");
}

