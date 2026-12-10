// keytrace.cpp — dev-only IAT tracer for GetKeyState/GetAsyncKeyState movement keys.
// Logs (type,vk,return_address) for W/A/S/D calls into logs/keytrace.csv. Read-only behavior.
#include <windows.h>
#include <intrin.h>
#include <cstdio>
#include <cstdint>

namespace {
FILE* g_file = nullptr;
CRITICAL_SECTION g_cs;
HMODULE g_self = nullptr;
using KeyStateFn = SHORT(WINAPI*)(int);
KeyStateFn g_orig_ks = nullptr;
KeyStateFn g_orig_aks = nullptr;
int g_flush = 0;

bool is_move_key(int vk) { return vk == 0x57 || vk == 0x41 || vk == 0x53 || vk == 0x44; }

void log_call(const char* kind, int vk, void* ra, void* rdi) {
    if (!g_file) return;
    EnterCriticalSection(&g_cs);
    std::fprintf(g_file, "%s,%d,%p,%p\n", kind, vk, ra, rdi);
    std::fflush(g_file);
    LeaveCriticalSection(&g_cs);
}

SHORT WINAPI hook_ks(int vk) {
    CONTEXT ctx{};
    RtlCaptureContext(&ctx);
    if (is_move_key(vk)) log_call("KS", vk, _ReturnAddress(), reinterpret_cast<void*>(ctx.Rdi));
    return g_orig_ks ? g_orig_ks(vk) : 0;
}
SHORT WINAPI hook_aks(int vk) {
    CONTEXT ctx{};
    RtlCaptureContext(&ctx);
    if (is_move_key(vk)) log_call("AKS", vk, _ReturnAddress(), reinterpret_cast<void*>(ctx.Rdi));
    return g_orig_aks ? g_orig_aks(vk) : 0;
}

void patch_iat(HMODULE module) {
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0) return;
    auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        auto* name = base + desc->Name;
        if (g_file) { std::fprintf(g_file, "DESC %s\n", reinterpret_cast<const char*>(name)); std::fflush(g_file); }
        if (_stricmp(reinterpret_cast<const char*>(name), "USER32.dll") != 0) continue;
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->FirstThunk);
        auto* it = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->OriginalFirstThunk);
        for (; thunk->u1.Function != 0; ++thunk, ++it) {
            auto** slot = reinterpret_cast<void**>(&thunk->u1.Function);
            DWORD old = 0;
            VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
            if (it->u1.AddressOfData) {
                auto* import_name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + it->u1.AddressOfData);
                const char* fn = reinterpret_cast<const char*>(import_name->Name);
                if (g_file) { std::fprintf(g_file, "IMP %s\n", fn); std::fflush(g_file); }
                if (_stricmp(fn, "GetKeyState") == 0) { g_orig_ks = reinterpret_cast<KeyStateFn>(*slot); *slot = reinterpret_cast<void*>(&hook_ks); }
                else if (_stricmp(fn, "GetAsyncKeyState") == 0) { g_orig_aks = reinterpret_cast<KeyStateFn>(*slot); *slot = reinterpret_cast<void*>(&hook_aks); }
            }
            DWORD tmp = 0;
            VirtualProtect(slot, sizeof(void*), old, &tmp);
        }
        break;
    }
}

DWORD WINAPI init_thread(void*) {
    InitializeCriticalSection(&g_cs);
    const char* path = "C:\\Users\\Administrator\\Hermes-Projects\\active\\poe2-third-person\\logs\\keytrace.csv";
    g_file = std::fopen(path, "w");
    if (g_file) { std::fprintf(g_file, "INIT\n"); std::fflush(g_file); }
    HMODULE host = GetModuleHandleW(nullptr);
    if (g_file) { std::fprintf(g_file, "HOST %p SELF %p\n", host, g_self); std::fflush(g_file); }
    patch_iat(host);
    return 0;
}
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = module;
        DisableThreadLibraryCalls(module);
        HANDLE th = CreateThread(nullptr, 0, init_thread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_file) { std::fflush(g_file); std::fclose(g_file); g_file = nullptr; }
    }
    return TRUE;
}
