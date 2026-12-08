#include "reticle_overlay.h"
#include "screen_aim.h"

#include <windows.h>
#include <atomic>
#include <cstdint>

namespace poe2tpc
{
namespace
{
constexpr int kSize = 32;
constexpr int kCenter = 16;
constexpr COLORREF kTransparent = RGB(0, 0, 0);
// v88.8: selectable reticle colours (trainer slider indexes this table).
constexpr COLORREF kPalette[] = {
    RGB(183, 186, 204),  // v90: Yuan's pale blue-white (~80% white)
    RGB(30, 180, 230),   // cyan
    RGB(255, 210, 60),   // yellow
    RGB(120, 230, 120),  // green
    RGB(240, 90, 90),    // red
    RGB(255, 150, 60),   // orange
    RGB(230, 120, 220),  // magenta
};
constexpr int kPaletteCount = int(sizeof(kPalette) / sizeof(kPalette[0]));
constexpr int kStyleCount = 6;

std::atomic<int> g_target_x{0};
std::atomic<int> g_target_y{0};
std::atomic<bool> g_show{false};
std::atomic<bool> g_stop{false};
std::atomic<bool> g_ready{false};
std::atomic<bool> g_started{false};
std::atomic<int> g_style{0};
std::atomic<int> g_colour{0};
std::atomic<void*> g_ohwnd{nullptr};
HANDLE g_thread = nullptr;

LRESULT CALLBACK overlay_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{0, 0, kSize, kSize};
        HBRUSH black = CreateSolidBrush(kTransparent);
        FillRect(dc, &rc, black);
        DeleteObject(black);
        const int style = g_style.load(std::memory_order_relaxed);
        const int col = g_colour.load(std::memory_order_relaxed);
        const COLORREF colr = kPalette[col < 0 ? 0 : (col >= kPaletteCount ? 0 : col)];
        HPEN pen = CreatePen(PS_SOLID, style == 0 ? 3 : 2, colr);
        HGDIOBJ old_pen = SelectObject(dc, pen);
        switch (style)
        {
        case 0:  // white chevron (default)
            MoveToEx(dc, 6, 22, nullptr);
            LineTo(dc, 16, 12);
            LineTo(dc, 26, 22);
            break;
        case 1:  // plain diamond (Yuan's reticle: ~12 px at 1080p, 2 px stroke)
            MoveToEx(dc, kCenter, kCenter - 6, nullptr);
            LineTo(dc, kCenter + 6, kCenter);
            LineTo(dc, kCenter, kCenter + 6);
            LineTo(dc, kCenter - 6, kCenter);
            LineTo(dc, kCenter, kCenter - 6);
            break;
        case 2:  // cross ticks
            MoveToEx(dc, kCenter, 4, nullptr);   LineTo(dc, kCenter, 11);
            MoveToEx(dc, kCenter, 21, nullptr);  LineTo(dc, kCenter, 28);
            MoveToEx(dc, 4, kCenter, nullptr);   LineTo(dc, 11, kCenter);
            MoveToEx(dc, 21, kCenter, nullptr);  LineTo(dc, 28, kCenter);
            break;
        case 3:  // dot
        {
            HBRUSH br = CreateSolidBrush(colr);
            HGDIOBJ old_br = SelectObject(dc, br);
            Ellipse(dc, kCenter - 3, kCenter - 3, kCenter + 3, kCenter + 3);
            SelectObject(dc, old_br);
            DeleteObject(br);
            break;
        }
        case 4:  // ring
            Ellipse(dc, 7, 7, 25, 25);
            break;
        default: // triangle
            MoveToEx(dc, 16, 7, nullptr);
            LineTo(dc, 25, 25);
            LineTo(dc, 7, 25);
            LineTo(dc, 16, 7);
            break;
        }
        SelectObject(dc, old_pen);
        DeleteObject(pen);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

DWORD WINAPI overlay_thread(void*)
{
    const wchar_t* cls = L"Poe2TpcReticleOverlay";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = overlay_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = CreateSolidBrush(kTransparent);
    wc.lpszClassName = cls;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        if (wc.hbrBackground != nullptr)
        {
            DeleteObject(wc.hbrBackground);
        }
        return 0;
    }
    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        cls, L"", WS_POPUP, 0, 0, kSize, kSize, nullptr, nullptr, wc.hInstance, nullptr);
    if (hwnd == nullptr)
    {
        if (wc.hbrBackground != nullptr)
        {
            DeleteObject(wc.hbrBackground);
        }
        return 0;
    }
    SetLayeredWindowAttributes(hwnd, kTransparent, 255, LWA_COLORKEY);
    ShowWindow(hwnd, SW_HIDE);
    g_ohwnd.store(hwnd, std::memory_order_relaxed);
    g_ready = true;
    bool shown = false;
    while (!g_stop.load(std::memory_order_relaxed))
    {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const bool want = g_show.load(std::memory_order_relaxed);
        if (want)
        {
            const int x = g_target_x.load(std::memory_order_relaxed);
            const int y = g_target_y.load(std::memory_order_relaxed);
            SetWindowPos(hwnd, HWND_TOPMOST, x, y, kSize, kSize, SWP_NOACTIVATE);
            if (!shown)
            {
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                InvalidateRect(hwnd, nullptr, TRUE);
                shown = true;
            }
        }
        else if (shown)
        {
            ShowWindow(hwnd, SW_HIDE);
            shown = false;
        }
        Sleep(10);
    }
    DestroyWindow(hwnd);
    if (wc.hbrBackground != nullptr)
    {
        DeleteObject(wc.hbrBackground);
    }
    g_ready = false;
    return 0;
}
}

void reticle_update(void* game_window, bool visible, float aim_x, float aim_y) noexcept
{
    if (game_window == nullptr)
    {
        g_show.store(false, std::memory_order_relaxed);
        return;
    }
    if (!visible)
    {
        g_show.store(false, std::memory_order_relaxed);
        return;
    }
    auto* hwnd_game = static_cast<HWND>(game_window);
    RECT client{};
    if (!GetClientRect(hwnd_game, &client))
    {
        return;
    }
    POINT tl{client.left, client.top};
    ClientToScreen(hwnd_game, &tl);
    const int cw = client.right - client.left;
    const int ch = client.bottom - client.top;
    g_target_x.store(tl.x + poe2tpc::reticle_pixel(aim_x,cw) - kCenter, std::memory_order_relaxed);
    g_target_y.store(tl.y + poe2tpc::reticle_pixel(aim_y,ch) - kCenter, std::memory_order_relaxed);
    g_show.store(true, std::memory_order_relaxed);
    if (!g_started.load(std::memory_order_relaxed))
    {
        g_started.store(true, std::memory_order_relaxed);
        g_stop.store(false, std::memory_order_relaxed);
        g_thread = CreateThread(nullptr, 0, overlay_thread, nullptr, 0, nullptr);
        if (g_thread == nullptr)
        {
            g_started.store(false, std::memory_order_relaxed);
        }
    }
}

void reticle_set_style(int style, int colour) noexcept
{
    int s = style < 0 ? 0 : (style >= kStyleCount ? kStyleCount - 1 : style);
    int cl = colour < 0 ? 0 : (colour >= kPaletteCount ? kPaletteCount - 1 : colour);
    if (g_style.load(std::memory_order_relaxed) != s ||
        g_colour.load(std::memory_order_relaxed) != cl)
    {
        g_style.store(s, std::memory_order_relaxed);
        g_colour.store(cl, std::memory_order_relaxed);
        HWND oh = static_cast<HWND>(g_ohwnd.load(std::memory_order_relaxed));
        if (oh != nullptr)
        {
            InvalidateRect(oh, nullptr, TRUE);
        }
    }
}

void reticle_destroy() noexcept
{
    g_show.store(false, std::memory_order_relaxed);
    g_stop.store(true, std::memory_order_relaxed);
    if (g_thread != nullptr)
    {
        WaitForSingleObject(g_thread, 2000);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
    g_started.store(false, std::memory_order_relaxed);
}
}
