#include <cstdio>
#include <cstdint>
#include <cstring>
#include "camera_hook.h"
int main() {
    std::uint8_t buf[1024];
    std::size_t n = poe2tpc::hook_detail::build_stub(buf, sizeof(buf), 0x10000DEAD000ULL, 0x14011B30000ULL);
    std::FILE* f = nullptr;
    fopen_s(&f, "stub.bin", "wb");
    if (f) { fwrite(buf, 1, n, f); fclose(f); }
    printf("stub bytes = %zu\n", n);
    return 0;
}
