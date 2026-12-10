// testhost.cpp — tiny GetKeyState loop used to validate keytrace injection.
#include <windows.h>
int main() {
    for (;;) {
        GetKeyState(0x57);
        Sleep(50);
    }
}
