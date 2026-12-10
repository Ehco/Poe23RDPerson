#include <cstdio>
#include <cstdint>
#include "camera_hook.h"
#include "camera_hook.cpp"
int main()
{
    std::uint8_t buf[1024];
    const std::uint64_t slot_addr = 0x10000DEAD000ULL;
    const std::uint64_t landing = 0x14011B30000ULL;
    const std::size_t n = poe2tpc::hook_detail::build_stub(buf, sizeof(buf), slot_addr, landing);
    FILE* f = std::fopen("stub.bin", "wb");
    std::fwrite(buf, 1, n, f);
    std::fclose(f);
    std::printf("stub size %zu\n", n);
    return 0;
}
