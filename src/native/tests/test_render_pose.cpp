#include "../camera_pose_history.h"
#include "../camera_walk_line.h"
#include "../shoulder_aim.h"
#include "../screen_aim.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using poe2tpc::CameraPose;
using poe2tpc::CameraPoseHistory;

int main()
{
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
    for (float pitch : {-0.08F, 0.157F, 0.8F})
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
            for(int k=0;k<3;++k) assert(std::fabs((look[k]-moved[k])-(base_target[k]-base_eye[k]))<0.002F);
            const float dx=moved[0]-base_eye[0],dy=moved[1]-base_eye[1];
            const float vx=base_target[0]-base_eye[0],vy=base_target[1]-base_eye[1];
            assert(std::fabs(dx*vy-dy*vx)/std::hypot(vx,vy)<0.002F);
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
        assert(x < -1000.0F && std::hypot(x,y) < poe2tpc::maximum_ground_aim + 20.0F);
    }
    for (float reticle : {0.25F,0.5F,0.75F})
    {
        const float player[]{0.0F,0.0F,0.0F};
        float eye[]{1000.0F,0.0F,-240.0F}, target[3]{};
        assert(poe2tpc::frame_shoulder_view(eye,player,{0,260,-900,0,-240,reticle},target));
        const float down = std::atan2(target[2]-eye[2],eye[0]-target[0])+
                           std::atan((2.0F*reticle-1.0F)*0.41421356F);
        assert(std::fabs(240.0F/std::tan(down)-1000.0F-poe2tpc::maximum_ground_aim)<0.01F);
    }
    std::puts("PASS: playable upward stop, centered ground picks at both zoom limits and displaced reticles");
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

