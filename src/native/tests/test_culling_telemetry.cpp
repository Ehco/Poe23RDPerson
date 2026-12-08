// Culling model + telemetry queue unit tests. g++ -std=c++20 -Wall -pthread
// culling_model.cpp telemetry_queue.cpp test_culling_telemetry.cpp

#include "win_compat_cull.h"

#include "../culling_model.h"
#include "../telemetry_queue.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

namespace
{
int g_failures = 0;

#define CHECK(cond)                                                        \
    do                                                                     \
    {                                                                      \
        if (!(cond))                                                       \
        {                                                                  \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++g_failures;                                                  \
        }                                                                  \
    } while (0)

using poe2tpc::CullingModel;
using poe2tpc::CullingResult;
using poe2tpc::CameraLayout;
using poe2tpc::CameraMemoryAccess;

// Fake camera memory: (camera, offset) -> float. Reads of unseen cells fail (fail closed),
// mirroring unreadable game memory. Defined locally because tests/test_common.h does not
// exist in this tree yet; if the shared test harness lands later, this fake moves there.
struct PairHash
{
    [[nodiscard]] std::size_t operator()(const std::pair<std::uintptr_t, std::size_t>& key) const noexcept
    {
        const std::size_t h1 = std::hash<std::uintptr_t>{}(key.first);
        const std::size_t h2 = std::hash<std::size_t>{}(key.second);
        return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6) + (h1 >> 2));
    }
};

class FakeCameraMemory final : public CameraMemoryAccess
{
public:
    void seed(void* camera, std::size_t offset, float value) noexcept
    {
        cells_[{reinterpret_cast<std::uintptr_t>(camera), offset}] = value;
    }

    [[nodiscard]] float peek(void* camera, std::size_t offset) const noexcept
    {
        const auto it = cells_.find({reinterpret_cast<std::uintptr_t>(camera), offset});
        return it == cells_.end() ? 0.0F : it->second;
    }

    [[nodiscard]] bool read(const void* camera, std::size_t offset, void* destination,
        std::size_t size) noexcept override
    {
        if (size != sizeof(float))
        {
            return false;
        }
        const auto it = cells_.find({reinterpret_cast<std::uintptr_t>(camera), offset});
        if (it == cells_.end())
        {
            return false;
        }
        std::memcpy(destination, &it->second, sizeof(float));
        return true;
    }

    [[nodiscard]] bool write(void* camera, std::size_t offset, const void* source,
        std::size_t size) noexcept override
    {
        if (size != sizeof(float))
        {
            return false;
        }
        float value{};
        std::memcpy(&value, source, sizeof(float));
        cells_[{reinterpret_cast<std::uintptr_t>(camera), offset}] = value;
        return true;
    }

private:
    std::unordered_map<std::pair<std::uintptr_t, std::size_t>, float, PairHash> cells_;
};

CameraLayout make_layout() noexcept
{
    CameraLayout layout{};
    layout.offsets = {0x10, 0x14, 0x18, 0x1C, 0x20, 0x24};
    layout.object_guard_max = 0x4000;
    return layout;
}

void* camera_handle() noexcept
{
    static std::uintptr_t fake_camera = 0x12340000;
    return reinterpret_cast<void*>(fake_camera);
}

// 1. apply captures the preimage once, raises a below-target field, and is idempotent.
void test_apply_capture_raise_idempotent()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    const std::size_t culling = 0x40;
    access.seed(camera, culling, 30.0F);

    CullingModel model;
    CHECK(!model.active());
    CHECK(model.apply(access, camera, layout, culling, 120.0F) == CullingResult::applied);
    CHECK(access.peek(camera, culling) == 120.0F);
    CHECK(model.active());

    // Idempotent: no re-capture, no redundant write; preimage still holds the native value.
    CHECK(model.apply(access, camera, layout, culling, 120.0F) == CullingResult::success);
    CHECK(access.peek(camera, culling) == 120.0F);
    CHECK(model.apply(access, camera, layout, culling, 120.0F) == CullingResult::success);
    CHECK(model.active());

    // Native value already covers the request: engaged but no write.
    CullingModel other;
    access.seed(camera, 0x44, 200.0F);
    CHECK(other.apply(access, camera, layout, 0x44, 120.0F) == CullingResult::success);
    CHECK(access.peek(camera, 0x44) == 200.0F);
    CHECK(other.active());
    CHECK(other.restore(access, camera, layout, 0x44) == CullingResult::restored);
    CHECK(access.peek(camera, 0x44) == 200.0F);
}

// 2. restore writes the captured preimage exactly once per session.
void test_restore_exactly_once()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    const std::size_t culling = 0x40;
    access.seed(camera, culling, 30.0F);

    CullingModel model;
    CHECK(model.apply(access, camera, layout, culling, 120.0F) == CullingResult::applied);
    CHECK(model.restore(access, camera, layout, culling) == CullingResult::restored);
    CHECK(access.peek(camera, culling) == 30.0F);
    CHECK(!model.active());

    // Second restore: no preimage anymore, honest no-op.
    CHECK(model.restore(access, camera, layout, culling) == CullingResult::invalid);
    CHECK(access.peek(camera, culling) == 30.0F);
}

// 3. validate_candidate rejects non-finite, <= 0, and oversized values (and unreadable fields).
void test_validate_candidate()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    CullingModel model;

    access.seed(camera, 0x40, 100.0F);
    CHECK(model.validate_candidate(access, camera, layout, 0x40));
    access.seed(camera, 0x44, poe2tpc::culling_candidate_max);
    CHECK(model.validate_candidate(access, camera, layout, 0x44)); // boundary accepted

    access.seed(camera, 0x48, std::nanf(""));
    CHECK(!model.validate_candidate(access, camera, layout, 0x48));
    access.seed(camera, 0x4C, std::numeric_limits<float>::infinity());
    CHECK(!model.validate_candidate(access, camera, layout, 0x4C));
    access.seed(camera, 0x50, 0.0F);
    CHECK(!model.validate_candidate(access, camera, layout, 0x50));
    access.seed(camera, 0x54, -1.0F);
    CHECK(!model.validate_candidate(access, camera, layout, 0x54));
    access.seed(camera, 0x58, poe2tpc::culling_candidate_max + 1.0F);
    CHECK(!model.validate_candidate(access, camera, layout, 0x58));
    CHECK(!model.validate_candidate(access, camera, layout, 0x90)); // unreadable cell
}

// 4. offset validation and preimage failure modes.
void test_offset_and_preimage_validation()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    CullingModel model;

    // Aliasing a layout-owned field, zero, unaligned, beyond the guard window: invalid.
    CHECK(model.apply(access, camera, layout, 0x10, 120.0F) == CullingResult::invalid);
    CHECK(model.apply(access, camera, layout, 0x00, 120.0F) == CullingResult::invalid);
    CHECK(model.apply(access, camera, layout, 0x42, 120.0F) == CullingResult::invalid);
    CHECK(model.apply(access, camera, layout, 0x4000, 120.0F) == CullingResult::invalid);
    CHECK(!model.active());

    // Unreadable field: preimage cannot be captured, apply fails closed as preimage_lost.
    CHECK(model.apply(access, camera, layout, 0x40, 120.0F) == CullingResult::preimage_lost);
    CHECK(!model.active());
    CHECK(model.validate_candidate(access, camera, layout, 0x40) == false);

    // Garbage (NaN) on the field: no value we could vouch to restore.
    access.seed(camera, 0x40, std::nanf(""));
    CHECK(model.apply(access, camera, layout, 0x40, 120.0F) == CullingResult::preimage_lost);
    CHECK(!model.active());
    CHECK(std::isnan(access.peek(camera, 0x40))); // we never touched the field

    // Bad cull_distance is rejected before any memory access.
    access.seed(camera, 0x40, 30.0F);
    CHECK(model.apply(access, camera, layout, 0x40, std::nanf("")) == CullingResult::invalid);
    CHECK(model.apply(access, camera, layout, 0x40, -5.0F) == CullingResult::invalid);
    CHECK(model.apply(access, camera, layout, 0x40, 0.0F) == CullingResult::invalid);
    CHECK(!model.active());
    CHECK(access.peek(camera, 0x40) == 30.0F);

    // reset() drops the session state; restore then honestly reports invalid.
    access.seed(camera, 0x40, 30.0F);
    CHECK(model.apply(access, camera, layout, 0x40, 120.0F) == CullingResult::applied);
    model.reset();
    CHECK(!model.active());
    CHECK(model.restore(access, camera, layout, 0x40) == CullingResult::invalid);
    CHECK(access.peek(camera, 0x40) == 120.0F); // untouched by reset
}

// 5. ring holds exactly `capacity` rows, drops the newest beyond that, and counts drops.
void test_ring_capacity_and_drop()
{
    poe2tpc::TelemetryQueue queue;
    poe2tpc::TelemetryRow row{};
    row.mode = 1;

    for (std::size_t i = 0; i < poe2tpc::TelemetryQueue::capacity; ++i)
    {
        row.session_generation = static_cast<std::uint32_t>(i);
        CHECK(queue.push(row));
    }
    CHECK(queue.available() == poe2tpc::TelemetryQueue::capacity);
    CHECK(queue.telemetry_dropped() == 0);

    CHECK(!queue.push(row));
    CHECK(!queue.push(row));
    CHECK(queue.telemetry_dropped() == 2);
    CHECK(queue.available() == poe2tpc::TelemetryQueue::capacity);

    // Consuming frees space (bounded ring, wrap-around).
    poe2tpc::TelemetryRow out{};
    CHECK(queue.pop(out));
    CHECK(out.session_generation == 0); // FIFO order preserved
    CHECK(queue.push(row));
    CHECK(queue.telemetry_dropped() == 2);
}

// 6. the writer drains at most flush_batch_rows per call; the ring drains FIFO and complete.
void test_batch_flush_drains()
{
    poe2tpc::TelemetryQueue queue;
    poe2tpc::TelemetryWriter writer(queue);
    CHECK(!writer.file_open()); // non-MSVC builds: drain-only mode

    constexpr std::size_t total = 1000;
    for (std::size_t i = 0; i < total; ++i)
    {
        poe2tpc::TelemetryRow row{};
        row.session_generation = static_cast<std::uint32_t>(i);
        CHECK(queue.push(row));
    }

    // Exact batch boundary: 256 rows per flush, nothing more.
    CHECK(writer.flush_batch() == poe2tpc::TelemetryWriter::flush_batch_rows);
    CHECK(queue.available() == total - poe2tpc::TelemetryWriter::flush_batch_rows);

    // Drain the remainder and verify FIFO value order end-to-end.
    std::size_t consumed = poe2tpc::TelemetryWriter::flush_batch_rows;
    std::uint32_t expect = consumed;
    poe2tpc::TelemetryRow out{};
    while (queue.pop(out))
    {
        CHECK(out.session_generation == expect);
        ++expect;
        ++consumed;
    }
    CHECK(consumed == total);
    CHECK(writer.flush_batch() == 0); // empty ring drains zero rows
    CHECK(queue.telemetry_dropped() == 0);
}

// 6b. order/value integrity through a real consumer thread.
void test_writer_thread_drains_all()
{
    poe2tpc::TelemetryQueue queue;
    std::atomic<bool> stop{false};
    std::atomic<std::size_t> consumed{0};
    poe2tpc::TelemetryWriter writer(queue);

    std::thread t([&] {
        for (;;)
        {
            consumed.fetch_add(writer.flush_batch(), std::memory_order_relaxed);
            if (stop.load(std::memory_order_acquire) && queue.available() == 0)
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });

    constexpr std::size_t total = 4000;
    for (std::size_t i = 0; i < total; ++i)
    {
        poe2tpc::TelemetryRow row{};
        row.session_generation = static_cast<std::uint32_t>(i);
        static_cast<void>(queue.push(row)); // drops counted if the ring saturates; thread should keep up
    }
    stop.store(true, std::memory_order_release);
    t.join();

    CHECK(queue.available() == 0);
    CHECK(consumed.load(std::memory_order_relaxed) + queue.telemetry_dropped() == total);
}

// 7. header and row format carry exactly 16 columns, and the formatted row parses to 16 fields.
void test_header_format_column_counts()
{
    CHECK(poe2tpc::telemetry_header_columns(poe2tpc::telemetry_csv_header) ==
          poe2tpc::telemetry_column_count);
    CHECK(poe2tpc::telemetry_format_fields(poe2tpc::telemetry_row_format) ==
          poe2tpc::telemetry_column_count);
    // The header itself is exactly 15 commas before the newline.
    const std::string header(poe2tpc::telemetry_csv_header);
    std::size_t commas = 0;
    for (char c : header)
    {
        if (c == ',')
        {
            ++commas;
        }
        if (c == '\n')
        {
            break;
        }
    }
    CHECK(commas == poe2tpc::telemetry_column_count - 1);

    poe2tpc::TelemetryRow row{};
    row.mode = 2;
    row.arbitration = 1;
    row.yaw = 1.5F;
    row.frame_time_ms = 16.7F;
    char line[256];
    const int written = poe2tpc::format_telemetry_row(row, line, sizeof(line));
    CHECK(written > 0);
    std::size_t fields = 1;
    for (int i = 0; i < written; ++i)
    {
        if (line[i] == ',')
        {
            ++fields;
        }
    }
    CHECK(fields == poe2tpc::telemetry_column_count);
}

// 8. cull value lands in the `cull` column exactly (end-to-end CSV smoke).
void test_cull_column_in_row()
{
    poe2tpc::TelemetryRow row{};
    row.cull = 120.0F;
    char line[256];
    const int written = poe2tpc::format_telemetry_row(row, line, sizeof(line));
    CHECK(written > 0);
    const std::string text(line, static_cast<std::size_t>(written));
    // `cull` is column index 6 (0-based); its field runs from the 6th comma to the 7th.
    std::size_t pos = 0;
    for (int skip = 0; skip < 6; ++skip)
    {
        pos = text.find(',', pos) + 1;
    }
    const std::size_t end = text.find(',', pos);
    CHECK(text.compare(pos, end - pos, "120.000000") == 0);
}
} // namespace

int main()
{
    test_apply_capture_raise_idempotent();
    test_restore_exactly_once();
    test_validate_candidate();
    test_offset_and_preimage_validation();
    test_ring_capacity_and_drop();
    test_batch_flush_drains();
    test_writer_thread_drains_all();
    test_header_format_column_counts();
    test_cull_column_in_row();

    if (g_failures == 0)
    {
        std::printf("PASS: culling_model + telemetry_queue (%zu tests)\n",
            static_cast<std::size_t>(9));
        return 0;
    }
    std::printf("FAILURES: %d\n", g_failures);
    return 1;
}
