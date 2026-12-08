#pragma once
#include "engine_types.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { float x,y,z; } V3;
typedef struct { float behind, elevation_deg, ahead, chest, shoulder, vfov_deg; } RigKnobs;
extern const RigKnobs shipped;
// Sweep returns the first hit fraction on chest->desired eye, or 1 for clear.
typedef float (*Sweep)(V3 chest, V3 desired, float radius, void *world);
typedef struct { bool initialized; float length; } Boom;
typedef struct { V3 feet, facing; float height, dt; Sweep sweep; void *world; } Frame;
typedef struct { V3 eye, target; float view[16]; } Pose;
Pose third_person(Frame frame, const RigKnobs *k, Boom *state);
void FUN_1411b4b70(float dst[16], V3 eye, V3 target, V3 up);
void perspective(float p[16], float vfov_deg, float aspect);
void FUN_1411b56d0(longlong cam, uint width, uint height, Frame frame, const RigKnobs *k, Boom *state);

#ifdef __cplusplus
}
#endif
