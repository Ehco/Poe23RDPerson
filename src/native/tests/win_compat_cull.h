#pragma once

// Portability shim for the culling/telemetry unit tests. src/native/tests/win_compat.h does
// not exist yet, so this file stands in for these tests (per task convention). The models
// themselves are compiler-independent; the only Windows-specific surface is the writer's file
// open, which is gated behind _MSC_VER in telemetry_queue.cpp and stays closed on g++ builds.

#include <cstdio>
