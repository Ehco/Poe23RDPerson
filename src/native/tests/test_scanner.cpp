// CameraScanner unit tests. Fake memory is byte-addressed: each float cell is registered
// at its absolute address; reads of unregistered cells fail (fail closed), exactly like
// the runtime's guarded access on unmapped memory.
#include "camera_scanner.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <unordered_map>

using namespace poe2tpc;

namespace
{
class RawFakeMemory final : public CameraMemoryAccess
{
public:
    void seed(std::uintptr_t address, float value) noexcept { cells_[address] = value; }

    // Real game memory reads whole chunks: unseeded cells read as zeros (zero-filled
    // pages). fail_reads models an access violation — the read itself fails, and the
    // scanner must fail closed on it.
    bool fail_reads = false;

    [[nodiscard]] bool read(const void* ptr, std::size_t offset, void* destination,
        std::size_t size) noexcept override
    {
        if (fail_reads)
        {
            return false;
        }
        const auto* base = static_cast<const unsigned char*>(ptr) + offset;
        auto* out = static_cast<unsigned char*>(destination);
        for (std::size_t i = 0; i < size; i += 4)
        {
            const auto it = cells_.find(reinterpret_cast<std::uintptr_t>(base + i));
            const float value = it == cells_.end() ? 0.0F : it->second;
            std::memcpy(out + i, &value, sizeof(float));
        }
        return true;
    }

    [[nodiscard]] bool write(void*, std::size_t, const void*, std::size_t) noexcept override
    {
        return false;
    }

private:
    std::unordered_map<std::uintptr_t, float> cells_{};
};

#define CHECK(cond)                                                                              \
    do                                                                                           \
    {                                                                                            \
        if (!(cond))                                                                             \
        {                                                                                        \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                          \
            ++g_failures;                                                                        \
        }                                                                                        \
    } while (0)

int g_failures = 0;

constexpr std::uintptr_t kCamera = 0x1000;
constexpr std::uintptr_t kDecoy = 0x2000;

void seed_camera(RawFakeMemory& mem, std::uintptr_t address, const float* fields) noexcept
{
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        mem.seed(address + i * 4, fields[i]);
    }
}

void test_scanner_accepts_moving_camera_and_rejects_static_decoy()
{
    RawFakeMemory mem;
    const float camera[]{30.0F, 0.5F, 0.4F, 100.0F, 200.0F, 50.0F};
    const float decoy[]{56.127F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F}; // engine default array
    seed_camera(mem, kCamera, camera);
    seed_camera(mem, kDecoy, decoy);

    const CameraScanner::Region region{kCamera & ~0xFFFULL, 0x2000};
    std::vector<CameraScanner::Region> regions{region};
    CameraScanner scanner;

    CHECK(!scanner.scan_frame(regions, mem, {})); // first frame: no reference yet
    CHECK(!scanner.done());

    // Second frame: the camera target moves; the decoy stays static.
    const float camera_moved[]{30.0F, 0.5F, 0.4F, 101.0F, 200.0F, 50.0F};
    seed_camera(mem, kCamera, camera_moved);
    CHECK(scanner.scan_frame(regions, mem, {}));
    CHECK(scanner.done());
    CHECK(scanner.camera() == reinterpret_cast<void*>(kCamera));
}

void test_scanner_stays_inert_without_movement()
{
    RawFakeMemory mem;
    const float static_hit[]{25.0F, 0.1F, 0.3F, 10.0F, 20.0F, 30.0F};
    seed_camera(mem, kCamera, static_hit);
    const CameraScanner::Region region{kCamera & ~0xFFFULL, 0x2000};
    std::vector<CameraScanner::Region> regions{region};
    CameraScanner scanner;
    for (int frame = 0; frame < 8; ++frame)
    {
        CHECK(!scanner.scan_frame(regions, mem, {}));
    }
    CHECK(!scanner.done()); // static in-window values are never a camera
}

void test_scanner_rejects_out_of_window_values()
{
    RawFakeMemory mem;
    const float bad_distance[]{400.0F, 0.5F, 0.4F, 100.0F, 200.0F, 50.0F}; // distance too big
    seed_camera(mem, kCamera, bad_distance);
    const CameraScanner::Region region{kCamera & ~0xFFFULL, 0x2000};
    std::vector<CameraScanner::Region> regions{region};
    CameraScanner scanner;
    const float bad_pitch[]{30.0F, 0.5F, 2.5F, 100.0F, 200.0F, 50.0F}; // pitch too big, moving
    seed_camera(mem, kCamera, bad_pitch);
    CHECK(!scanner.scan_frame(regions, mem, {}));
    seed_camera(mem, kCamera, bad_distance);
    CHECK(!scanner.scan_frame(regions, mem, {}));
    CHECK(!scanner.done());
}

void test_scanner_fail_closed_on_unmapped_memory()
{
    RawFakeMemory mem; // nothing seeded
    mem.fail_reads = true;
    const CameraScanner::Region region{0x5000, 0x1000};
    std::vector<CameraScanner::Region> regions{region};
    CameraScanner scanner;
    CHECK(!scanner.scan_frame(regions, mem, {}));
    CHECK(!scanner.scan_frame(regions, mem, {}));
    CHECK(!scanner.done());
    CHECK(scanner.hits_seen() == 0);
}

// Incremental mode: advance() walks the region list with the cursor; two passes over
// the same address on different ticks are the two frames for the movement diff.
void test_incremental_advance_finds_moving_camera()
{
    RawFakeMemory mem;
    const float camera[]{30.0F, 0.5F, 0.4F, 100.0F, 200.0F, 50.0F};
    seed_camera(mem, kCamera, camera);
    std::vector<CameraScanner::Region> regions{
        CameraScanner::Region{0x100000, 0x100}, // filler region before the camera
        CameraScanner::Region{kCamera & ~0xFFFULL, 0x2000}};
    CameraScanner scanner;
    scanner.set_access(mem);
    scanner.begin(regions, {});

    CHECK(!scanner.advance(1)); // tick 1: filler region (cursor 0)
    CHECK(!scanner.advance(1)); // tick 2: camera region (cursor 1) -> pass 1 wrapped, no reference yet
    CHECK(!scanner.done());

    const float camera_moved[]{30.0F, 0.5F, 0.4F, 101.0F, 200.0F, 50.0F};
    seed_camera(mem, kCamera, camera_moved);
    CHECK(!scanner.advance(1)); // tick 3: filler again
    CHECK(scanner.advance(1));  // tick 4: camera again -> pass 2 wrapped, target moved -> accept
    CHECK(scanner.done());
    CHECK(scanner.camera() == reinterpret_cast<void*>(kCamera));
}

// Incremental mode: once the deadline passes, advance() gives up and stays inert even
// though a live, moving camera is present.
void test_incremental_advance_gives_up_after_deadline()
{
    RawFakeMemory mem;
    std::vector<CameraScanner::Region> regions{CameraScanner::Region{kCamera & ~0xFFFULL, 0x2000}};
    CameraScanner scanner;
    scanner.set_access(mem);
    scanner.set_time_budget_ms(1);
    scanner.begin(regions, {});
    std::this_thread::sleep_for(std::chrono::milliseconds(10)); // past the 1 ms deadline

    const float camera_moved[]{30.0F, 0.5F, 0.4F, 101.0F, 200.0F, 50.0F};
    seed_camera(mem, kCamera, camera_moved); // a camera the scanner WOULD accept if live
    CHECK(!scanner.advance(1)); // deadline passed: no work, no accept
    CHECK(scanner.expired());
    CHECK(!scanner.advance(1)); // stays given up
    CHECK(!scanner.done());
    CHECK(scanner.camera() == nullptr);
    CHECK(scanner.hits_seen() == 0); // it never even read after the deadline
}

// Incremental mode: static in-window values are never a camera, however many cycles pass.
void test_incremental_advance_stays_inert_when_static()
{
    RawFakeMemory mem;
    const float static_hit[]{25.0F, 0.1F, 0.3F, 10.0F, 20.0F, 30.0F};
    seed_camera(mem, kCamera, static_hit);
    std::vector<CameraScanner::Region> regions{CameraScanner::Region{kCamera & ~0xFFFULL, 0x2000}};
    CameraScanner scanner;
    scanner.set_access(mem);
    scanner.begin(regions, {});
    for (int tick = 0; tick < 16; ++tick)
    {
        CHECK(!scanner.advance(1));
    }
    CHECK(!scanner.done());
    CHECK(!scanner.expired()); // budget 0: no deadline
    CHECK(scanner.hits_seen() > 0); // it really did scan
}
} // namespace

int main()
{
    test_scanner_accepts_moving_camera_and_rejects_static_decoy();
    test_scanner_stays_inert_without_movement();
    test_scanner_rejects_out_of_window_values();
    test_scanner_fail_closed_on_unmapped_memory();
    test_incremental_advance_finds_moving_camera();
    test_incremental_advance_gives_up_after_deadline();
    test_incremental_advance_stays_inert_when_static();
    if (g_failures != 0)
    {
        std::printf("FAILURES: %d\n", g_failures);
        return 1;
    }
    std::printf("PASS: camera_scanner (7 tests)\n");
    return 0;
}
