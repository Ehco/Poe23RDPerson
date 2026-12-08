// Standalone regression: exercises the same mouse arbitration called by both camera modes.
#include "../mouse_look_model.h"
#include <cstdio>
using namespace poe2tpc;
int main() {
 MouseLookModel model({}); MouseLookInput in{}; in.control_enabled=in.foreground=true;
 in.client={0,0,800,600}; in.delta_x=15;
 using A=MouseLookArbitration; int failures=0;
 auto check=[&](bool alt,A expected,const char* label){in.alt_held=alt;auto d=model.step(in);
 if(d.arbitration!=expected || (expected!=A::captured && (d.warp_cursor || d.yaw_delta!=0))){std::printf("FAIL %s\n",label);++failures;}};
 check(true,A::free_cursor,"default hold");check(false,A::captured,"release in hold mode");
 in.alt_toggle=true;check(false,A::captured,"enable toggle does not detach");
 check(true,A::free_cursor,"first press");check(true,A::free_cursor,"key repeat");check(false,A::free_cursor,"remains free after release");
 in.settings_open=true;check(true,A::free_cursor,"Alt in settings ignored");in.settings_open=false;check(false,A::free_cursor,"latch survives settings");
 check(true,A::captured,"second press recaptures");check(true,A::captured,"repeat does not detach");check(false,A::captured,"second release");
 in.settings_open=true;check(false,A::free_cursor,"menu temporarily releases");in.settings_open=false;check(false,A::captured,"closing menu does not toggle");
 check(true,A::free_cursor,"detach before alt-tab");in.foreground=false;check(true,A::ineligible,"focus lost");in.foreground=true;check(true,A::captured,"held Alt on focus return ignored");check(false,A::captured,"release after returning");
 check(true,A::free_cursor,"detach before F8");in.control_enabled=false;check(false,A::ineligible,"native camera");in.control_enabled=true;check(false,A::captured,"no sticky latch on returning");
 check(true,A::free_cursor,"detach again");check(false,A::free_cursor,"still free");in.alt_toggle=false;check(false,A::captured,"switch back to hold clears latch");
 if(!failures)std::puts("PASS Alt hold/toggle, repeat, settings, focus and camera transitions");return failures?1:0;
}
