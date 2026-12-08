#include "cursor_vis_hook.h"

#include "MinHook.h"
#include <atomic>
#include <cstdint>
#include <windows.h>

namespace poe2tpc
{
namespace
{
constexpr std::uintptr_t kCursorVisRva = 0x174B8A0;

// void FUN_14174b8a0(__time64_t, byte visible) — x64 fastcall: rcx = stamp, dl = visible
using SetCursorVisFn = void(__fastcall*)(std::uint64_t, unsigned char);

SetCursorVisFn g_orig{};
std::atomic<bool> g_installed{false};
std::atomic<bool> g_force_hidden{false};
std::atomic<int> g_mode{0}; // 0 normal, 1 force-hide, 2 force-show-arrow
std::uintptr_t g_target_addr{};

void __fastcall cursor_vis_detour(std::uint64_t stamp, unsigned char visible)
{
    // third person wants the cursor gone: force the hide even when the engine
    // asks to show it (its own handlers re-assert visibility constantly).
    if (g_force_hidden.load(std::memory_order_relaxed))
    {
        visible = 0;
    }
    g_orig(stamp, visible);
}

// ---- IAT hooks on user32 imports the game calls directly ----
HCURSOR (WINAPI* g_real_SetCursor)(HCURSOR) = nullptr;
BOOL (WINAPI* g_real_SetCursorPos)(int, int) = nullptr;
HCURSOR g_blank_cursor = nullptr;
void* g_iat_setcursor_slot = nullptr;
void* g_iat_setcursorpos_slot = nullptr;
std::atomic<int> g_pin_x{0};
std::atomic<int> g_pin_y{0};
std::atomic<bool> g_pin_on{false};

HCURSOR WINAPI set_cursor_detour(HCURSOR cursor)
{
    const int mode = g_mode.load(std::memory_order_relaxed);
    if (mode == 1)
    {
        return g_real_SetCursor(nullptr); // no OS cursor at all in third person
    }
    if (mode == 2)
    {
        return g_real_SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW)));
    }
    return g_real_SetCursor(cursor);
}

BOOL WINAPI set_cursor_pos_detour(int x, int y)
{
    const int mode = g_mode.load(std::memory_order_relaxed);
    // v90: the engine re-centers the cursor with its own SetCursorPos while we
    // warp it to the reticle — the two fought, the OS cursor oscillated, the
    // engine's cursor-based facing wobbled, and the movement direction shook.
    // In third person every SetCursorPos lands on the pinned reticle point.
    if (mode == 1 && g_pin_on.load(std::memory_order_relaxed))
    {
        return g_real_SetCursorPos(g_pin_x.load(std::memory_order_relaxed),
                                   g_pin_y.load(std::memory_order_relaxed));
    }
    return g_real_SetCursorPos(x, y);
}

// Locate the IAT thunk the exe uses to call user32!<fn>; returns the slot.
void** find_iat_slot(const char* dll, const char* fn) noexcept
{
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (base == 0) { return nullptr; }
    const auto* dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) { return nullptr; }
    const auto* nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) { return nullptr; }
    const auto& imp = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (imp.VirtualAddress == 0) { return nullptr; }
    auto* desc = reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(base + imp.VirtualAddress);
    for (; desc->Name != 0; ++desc)
    {
        const char* name = reinterpret_cast<const char*>(base + desc->Name);
        if (_stricmp(name, dll) != 0) { continue; }
        auto* thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(base + desc->FirstThunk);
        auto* orig = reinterpret_cast<PIMAGE_THUNK_DATA>(
            base + (desc->OriginalFirstThunk != 0 ? desc->OriginalFirstThunk : desc->FirstThunk));
        for (; orig->u1.AddressOfData != 0; ++thunk, ++orig)
        {
            if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG) { continue; }
            const auto* ibn = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(base + orig->u1.AddressOfData);
            if (strcmp(ibn->Name, fn) == 0)
            {
                return reinterpret_cast<void**>(&thunk->u1.Function);
            }
        }
    }
    return nullptr;
}

bool patch_iat_slot(void** slot, void* detour, void** orig_out) noexcept
{
    if (slot == nullptr || detour == nullptr || *slot == nullptr) { return false; }
    DWORD old_protect = 0;
    if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_protect) == 0)
    {
        return false;
    }
    if (orig_out != nullptr) { *orig_out = *slot; }
    *slot = detour;
    VirtualProtect(slot, sizeof(void*), old_protect, &old_protect);
    return true;
}
}

bool cursor_vis_hook_install(std::uintptr_t module_base) noexcept
{
    if (g_installed.load(std::memory_order_relaxed))
    {
        return true;
    }
    void* target = reinterpret_cast<void*>(module_base + kCursorVisRva);
    if (MH_CreateHook(target, reinterpret_cast<void*>(&cursor_vis_detour),
                      reinterpret_cast<void**>(&g_orig)) != MH_OK)
    {
        return false;
    }
    if (MH_EnableHook(target) != MH_OK)
    {
        return false;
    }
    g_target_addr = module_base + kCursorVisRva;
    // IAT hooks: the game also calls ShowCursor/SetCursor directly from paths
    // the visibility function doesn't cover.
    g_iat_setcursor_slot = find_iat_slot("user32.dll", "SetCursor");
    g_iat_setcursorpos_slot = find_iat_slot("user32.dll", "SetCursorPos");
    patch_iat_slot(reinterpret_cast<void**>(g_iat_setcursor_slot),
                   reinterpret_cast<void*>(&set_cursor_detour),
                   reinterpret_cast<void**>(&g_real_SetCursor));
    patch_iat_slot(reinterpret_cast<void**>(g_iat_setcursorpos_slot),
                   reinterpret_cast<void*>(&set_cursor_pos_detour),
                   reinterpret_cast<void**>(&g_real_SetCursorPos));
    static const BYTE and_mask[2] = {0xFF, 0xFF};
    static const BYTE xor_mask[2] = {0x00, 0x00};
    g_blank_cursor = CreateCursor(GetModuleHandleW(nullptr), 0, 0, 1, 1, and_mask, xor_mask);
    g_installed.store(true, std::memory_order_relaxed);
    return true;
}

void cursor_vis_hook_uninstall() noexcept
{
    if (!g_installed.load(std::memory_order_relaxed))
    {
        return;
    }
    MH_DisableHook(reinterpret_cast<void*>(g_target_addr));
    MH_RemoveHook(reinterpret_cast<void*>(g_target_addr));
    if (g_iat_setcursor_slot != nullptr && g_real_SetCursor != nullptr)
    {
        patch_iat_slot(reinterpret_cast<void**>(g_iat_setcursor_slot),
                       reinterpret_cast<void*>(g_real_SetCursor), nullptr);
    }
    if (g_iat_setcursorpos_slot != nullptr && g_real_SetCursorPos != nullptr)
    {
        auto** slot = reinterpret_cast<void**>(g_iat_setcursorpos_slot);
        if (*slot == reinterpret_cast<void*>(set_cursor_pos_detour))
        {
            patch_iat_slot(slot, reinterpret_cast<void*>(g_real_SetCursorPos), nullptr);
        }
    }
    g_installed.store(false, std::memory_order_relaxed);
}

void cursor_vis_hook_set_force(bool force_hidden) noexcept
{
    g_force_hidden.store(force_hidden, std::memory_order_relaxed);
}

void cursor_vis_hook_set_mode(int mode) noexcept
{
    g_mode.store(mode, std::memory_order_relaxed);
}

// v90: pin every SetCursorPos (the engine's included) to this point in mode 1.
void cursor_vis_hook_set_pin(bool on, int x, int y) noexcept
{
    g_pin_on.store(on, std::memory_order_relaxed);
    g_pin_x.store(x, std::memory_order_relaxed);
    g_pin_y.store(y, std::memory_order_relaxed);
}

bool cursor_vis_hook_installed() noexcept
{
    return g_installed.load(std::memory_order_relaxed);
}
}
