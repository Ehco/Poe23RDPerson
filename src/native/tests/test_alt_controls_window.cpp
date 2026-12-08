// Exercise the real F10 Controls page in a standalone process. Pass a disposable copy of runtime.ini.
#include "../trainer_ui.h"
#include "../runtime_config.h"
#include <cstdio>
#include <cwchar>
namespace poe2tpc {extern RuntimeConfig g_config; extern wchar_t g_config_path[MAX_PATH];}
int wmain(int argc,wchar_t** argv){using namespace poe2tpc;if(argc!=2)return 2;
 if(wcslen(argv[1])>=MAX_PATH)return 2;wcscpy_s(g_config_path,argv[1]);wchar_t err[512]{};
 if(!load_runtime_config(argv[1],g_config,err,512)||g_config.alt_cursor_toggle)return 3;
 if(!trainer_ui::toggle(0,800,600))return 4;
 HWND h=trainer_ui::hwnd();HWND page=FindWindowExW(h,nullptr,L"Button",L"Controls");if(!page)return 5;
 SendMessageW(page,BM_CLICK,0,0); HWND btn=FindWindowExW(h,nullptr,L"Button",L"Alt cursor: Hold");if(!btn||!IsWindowVisible(btn))return 6;
 for(bool enabled:{true,false}){SendMessageW(btn,BM_CLICK,0,0);wchar_t text[80]{};GetWindowTextW(btn,text,80);RuntimeConfig reloaded{};
 if(!load_runtime_config(argv[1],reloaded,err,512)||reloaded.alt_cursor_toggle!=enabled||g_config.alt_cursor_toggle!=enabled||wcscmp(text,enabled?L"Alt cursor: Toggle":L"Alt cursor: Hold"))return 7;
 std::wprintf(L"PASS actual Controls click: %ls, live + reloaded INI agree\n",text);}
 DestroyWindow(h);return 0;}
