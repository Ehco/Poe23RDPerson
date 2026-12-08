// engine_types.h — Ghidra pseudo-C support types for the recompiled camera subsystem
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <stdbool.h>
typedef uint8_t  undefined1;
typedef uint16_t undefined2;
typedef uint32_t undefined4;
typedef uint64_t undefined8;
typedef float    real4;
typedef double   real8;
typedef undefined1 byte;
typedef undefined8 (*code)();
// Ghidra overlay struct for XMM extraout / packed locals (auVarN._0_8_ style access)
typedef struct {
    undefined8 _0_8_;
    undefined4 _0_4_; undefined4 _4_4_;
    undefined8 _8_8_;
    undefined4 _8_4_; undefined4 _12_4_;
    undefined4 _4_8_; undefined4 _12_8_;
    undefined4 _4_12_; undefined4 _8_12_;
    undefined4 _12_12_;
    char pad_[24];
} ov16;
typedef undefined2 ushort;
typedef undefined4 uint;
typedef undefined8 ulonglong;
typedef long long longlong;
#define CONCAT44(h,l) (((ulonglong)(undefined4)(h) << 32) | (undefined4)(l))
#define CONCAT88(h,l) (((ulonglong)(undefined8)(h) << 64) | (undefined8)(l))
#define CONCAT16(h,l) (((undefined2)(h) << 8) | (undefined2)(l))
typedef int8_t   byte_t;
typedef unsigned char uchar;
extern float DAT_143622c20;
extern float DAT_143622c24;
extern float DAT_143622c28;
extern float DAT_143622868;
extern undefined8 extraout_XMM0_Qa;
extern undefined8 g_scratch64[8];
typedef undefined8 (*PTR_FUN_t)();
extern PTR_FUN_t PTR_FUN_14319c5c8;
extern float DAT_143622b28;
extern float DAT_143622c20;
extern float DAT_143622c24;
extern float DAT_143622c28;
extern float DAT_143622c84;
extern float DAT_143622e5c;
extern float DAT_143622e68;
extern float DAT_143623754;
extern float DAT_14362436c;
extern float DAT_1436245e0;
extern float DAT_1445b5270;
extern float DAT_1445b5278;
extern float DAT_1445b5280;
extern float DAT_1445b5290;
extern float DAT_1445b5300;
extern float DAT_1445b534c;
extern float DAT_1445b5388;
extern undefined8* _DAT_00000098;
extern float _DAT_1436228fc;
extern float _DAT_143624410;
extern float _DAT_143624cb0;
extern float _DAT_143624cb4;
extern float _DAT_143626ac0;
extern float _DAT_143633b30;
extern float _DAT_1445ec440;
extern float _UNK_143626ac8;
extern float _UNK_143633b38;

// zero-or-more-argument harness stubs as macros (call sites vary 0..5 args)
#define FUN_14010b220(...) ((undefined8*)g_scratch64)
#define FUN_14010f750(...) ((undefined8*)g_scratch64)
#define FUN_140ba08a0(...) ((undefined8*)g_scratch64)
#define FUN_14104e640(...) ((undefined8*)g_scratch64)
#define FUN_1411b2e90(...) ((undefined8*)g_scratch64)
#define FUN_1411b3690(...) ((undefined8*)g_scratch64)
#define FUN_1411b4160(...) ((undefined8*)g_scratch64)
#define FUN_1411b4aa0(...) ((undefined8*)g_scratch64)
#define FUN_1411e3150(...) ((undefined8*)g_scratch64)
#define FUN_141691fa0(...) ((undefined8*)g_scratch64)
#define FUN_141df2d40(...) (*(float*)g_scratch64)
#define FUN_142125ca0(...) ((undefined8*)g_scratch64)
#define FUN_1421e74c0(...) ((undefined8*)g_scratch64)
#define FUN_142bcce20(...) ((undefined8*)g_scratch64)
#define FUN_142cc8e10(...) ((undefined8*)g_scratch64)

#define LOCK(...)  ((void)0)
#define UNLOCK(...) ((void)0)
