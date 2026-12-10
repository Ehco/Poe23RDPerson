// injector.cpp — minimal LoadLibraryW injector for dev tooling.
// Usage: injector.exe <pid> <dll-path>
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::wprintf(L"usage: injector.exe <pid> <dll>\n"); return 1; }
    DWORD pid = (DWORD)wcstoul(argv[1], nullptr, 10);
    const wchar_t* dll = argv[2];
    HANDLE h = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!h) { std::wprintf(L"OpenProcess failed %lu\n", GetLastError()); return 1; }
    SIZE_T bytes = (wcslen(dll) + 1) * sizeof(wchar_t);
    LPVOID mem = VirtualAllocEx(h, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) { std::wprintf(L"VirtualAllocEx failed %lu\n", GetLastError()); CloseHandle(h); return 1; }
    SIZE_T written = 0;
    if (!WriteProcessMemory(h, mem, dll, bytes, &written)) { std::wprintf(L"WriteProcessMemory failed %lu\n", GetLastError()); CloseHandle(h); return 1; }
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryW"));
    if (!load_library) { std::wprintf(L"GetProcAddress failed\n"); CloseHandle(h); return 1; }
    DWORD tid = 0;
    HANDLE th = CreateRemoteThread(h, nullptr, 0, load_library, mem, 0, &tid);
    if (!th) { std::wprintf(L"CreateRemoteThread failed %lu\n", GetLastError()); CloseHandle(h); return 1; }
    DWORD wait = WaitForSingleObject(th, 10000);
    DWORD exit_code = 0;
    GetExitCodeThread(th, &exit_code);
    std::wprintf(L"WaitForSingleObject=%lu tid=%lu exit=0x%X\n", wait, tid, exit_code);
    CloseHandle(th);
    CloseHandle(h);
    return 0;
}
