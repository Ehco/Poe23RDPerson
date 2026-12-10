// axishook.cpp — dev test: detour FUN_142122EA0 (movement axis consumer) and rotate the
// two axis floats by +90 degrees before it quantizes/sends them.
#include <windows.h>
#include <cstdio>
#include "MinHook.h"

namespace {
FILE* g_file = nullptr;
using AxisFn = void(__fastcall*)(void*, float*);
AxisFn g_orig = nullptr;
constexpr float kCos = 0.0f;
constexpr float kSin = 1.0f; // +90 deg rotation

void hook_axis(void* a, float* axes) {
    if (axes && axes[0] >= 0.0f && axes[1] >= 0.0f) { // only real input, not release zero
        const float x = axes[0], y = axes[1];
        axes[0] = x * kCos - y * kSin;
        axes[1] = x * kSin + y * kCos;
    }
    g_orig(a, axes);
}

DWORD WINAPI init_thread(void*) {
    MH_Initialize();
    HMODULE host = GetModuleHandleW(nullptr);
    auto target = reinterpret_cast<void*>(reinterpret_cast<unsigned char*>(host) + 0x2122EA0);
    MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(&hook_axis), reinterpret_cast<void**>(&g_orig));
    MH_STATUS e = MH_EnableHook(target);
    const char* path = "C:\\Users\\Administrator\\Hermes-Projects\\active\\poe2-third-person\\logs\\axishook.log";
    g_file = std::fopen(path, "w");
    if (g_file) { std::fprintf(g_file, "create=%d enable=%d target=%p orig=%p\n", (int)s, (int)e, target, g_orig); std::fflush(g_file); }
    return 0;
}
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        HANDLE th = CreateThread(nullptr, 0, init_thread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_Uninitialize();
        if (g_file) { std::fflush(g_file); std::fclose(g_file); g_file = nullptr; }
    }
    return TRUE;
}
