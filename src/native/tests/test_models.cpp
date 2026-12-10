// Unit tests for the poe2tpc pure models: camera_memory_model, mouse_look_model,
// profile_switch_model, camera_collision_model, discovery_model, runtime_config.
//
// g++ -std=c++20 -Wall -pthread -include tests/win_compat_config.h
//     runtime_config.cpp camera_memory_model.cpp mouse_look_model.cpp
//     profile_switch_model.cpp camera_collision_model.cpp discovery_model.cpp
//     tests/test_models.cpp -o test_models.exe
//
// runtime_config.cpp's only Win32 surface (GetPrivateProfileStringW) is provided by
// win_compat_config.h, which parses real INI files with Win32 lookup semantics.

#include "win_compat_config.h"

#include "../camera_collision_model.h"
#include "../camera_memory_model.h"
#include "../discovery_model.h"
#include "../mouse_look_model.h"
#include "../profile_switch_model.h"
#include "../runtime_config.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>

namespace
{
int g_failures = 0;

#define CHECK(cond)                                                      \
    do                                                                   \
    {                                                                    \
        if (!(cond))                                                     \
        {                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);  \
            ++g_failures;                                                \
        }                                                                \
    } while (0)

using poe2tpc::CameraLayout;
using poe2tpc::CameraMemoryAccess;
using poe2tpc::CameraRawSnapshot;
using poe2tpc::CameraTransactionResult;
using poe2tpc::CameraWriteJournal;
using poe2tpc::CollisionModel;
using poe2tpc::CollisionSettings;
using poe2tpc::DiscoveryModel;
using poe2tpc::MouseLookArbitration;
using poe2tpc::MouseLookDecision;
using poe2tpc::MouseLookInput;
using poe2tpc::MouseLookModel;
using poe2tpc::MouseLookSettings;
using poe2tpc::ProfileFrame;
using poe2tpc::ProfileMode;
using poe2tpc::ProfileRestoreState;
using poe2tpc::ProfileStepResult;
using poe2tpc::ProfileSwitchModel;
using poe2tpc::ProfileTransition;
using poe2tpc::RuntimeConfig;
using poe2tpc::ThirdPersonProfile;

constexpr float kEps = 0.0001F;

[[nodiscard]] bool near(float a, float b) noexcept
{
    return std::fabs(a - b) < kEps;
}

struct PairHash
{
    [[nodiscard]] std::size_t operator()(const std::pair<std::uintptr_t, std::size_t>& key) const noexcept
    {
        const std::size_t h1 = std::hash<std::uintptr_t>{}(key.first);
        const std::size_t h2 = std::hash<std::size_t>{}(key.second);
        return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6) + (h1 >> 2));
    }
};

// Fake camera memory, same contract as the game-memory accessor: reads of unseen cells fail
// (fail closed). Fault injection: fail_transaction_writes() rejects exactly one transaction
// (forward) write; fail_verification_reads() makes exactly one transaction readback return
// garbage (the engine rewriting a field we just wrote); rollback (preimage restore) reads
// and writes are always served truthfully — rollback begins when we detect the mismatch,
// and the engine cannot interleave between our mismatch detection and our rollback reads.
// Erased cells make reads fail.
class FakeCameraMemory final : public CameraMemoryAccess
{
public:
    void seed(void* camera, std::size_t offset, float value) noexcept
    {
        cells_[{reinterpret_cast<std::uintptr_t>(camera), offset}] = value;
    }

    void erase(void* camera, std::size_t offset) noexcept
    {
        cells_.erase({reinterpret_cast<std::uintptr_t>(camera), offset});
    }

    [[nodiscard]] float peek(void* camera, std::size_t offset) const noexcept
    {
        const auto it = cells_.find({reinterpret_cast<std::uintptr_t>(camera), offset});
        return it == cells_.end() ? 0.0F : it->second;
    }

    void fail_transaction_writes() noexcept { transaction_fault_budget_ = 1; }

    // Engine-rewrite fault: the next value this accessor itself writes comes back NaN on
    // its immediate readback, exactly once. It is armed lazily (on arm below) and consumed
    // on that read; preimage captures and rollback reads never see it, because they never
    // read the armed cell value.
    void fail_verification_reads() noexcept { engine_rewrite_armed_ = true; }

    void clear_faults() noexcept
    {
        transaction_fault_budget_ = 0;
        engine_rewrite_armed_ = false;
        engine_rewrite_value_ = 0.0F;
    }

    bool fail_capture = false;

    [[nodiscard]] std::uint32_t writes() const noexcept { return total_writes_; }

    [[nodiscard]] bool read(const void* camera, std::size_t offset, void* destination,
        std::size_t size) noexcept override
    {
        if (fail_capture)
        {
            return false;
        }
        if (size != sizeof(float))
        {
            return false;
        }
        const auto it = cells_.find({reinterpret_cast<std::uintptr_t>(camera), offset});
        if (it == cells_.end())
        {
            return false;
        }
        float value = it->second;
        if (engine_rewrite_armed_ && value == engine_rewrite_value_)
        {
            engine_rewrite_armed_ = false;
            value = std::nanf(""); // the engine rewrote our field under us
        }
        std::memcpy(destination, &value, sizeof(float));
        return true;
    }

    [[nodiscard]] bool write(void* camera, std::size_t offset, const void* source,
        std::size_t size) noexcept override
    {
        if (size != sizeof(float))
        {
            return false;
        }
        if (transaction_fault_budget_ > 0)
        {
            --transaction_fault_budget_;
            return false;
        }
        ++total_writes_;
        float value{};
        std::memcpy(&value, source, sizeof(float));
        cells_[{reinterpret_cast<std::uintptr_t>(camera), offset}] = value;
        if (engine_rewrite_armed_)
        {
            engine_rewrite_value_ = value; // only the armed transaction write can be poisoned
        }
        return true;
    }

private:
    std::unordered_map<std::pair<std::uintptr_t, std::size_t>, float, PairHash> cells_;
    std::uint32_t transaction_fault_budget_{};
    bool engine_rewrite_armed_{};
    float engine_rewrite_value_{};
    std::uint32_t total_writes_{};
};
};

CameraLayout make_layout() noexcept
{
    CameraLayout layout{};
    layout.offsets = {0x10, 0x14, 0x18, 0x1C, 0x20, 0x24};
    layout.object_guard_max = 0x4000;
    return layout;
}

void* camera_handle(std::uintptr_t addr = 0x12340000) noexcept
{
    return reinterpret_cast<void*>(addr);
}

// ---------------------------------------------------------------- camera_memory_model

// 1. Layout validation and float validity (fail-closed gates).
void test_layout_and_float_validation()
{
    CameraLayout layout = make_layout();
    CHECK(layout.valid());

    CameraLayout zero{}; // all offsets default to 0: invalid
    CHECK(!zero.valid());

    CameraLayout unaligned = make_layout();
    unaligned.offsets[2] = 0x17;
    CHECK(!unaligned.valid());

    CameraLayout aliased = make_layout();
    aliased.offsets[3] = aliased.offsets[0];
    CHECK(!aliased.valid());

    CameraLayout guard = make_layout();
    guard.offsets[5] = 0x4000; // boundary: offset must be strictly below the guard window
    CHECK(!guard.valid());
    guard.offsets[5] = 0x3FFC;
    CHECK(guard.valid());

    CameraLayout small_window = make_layout();
    small_window.object_guard_max = 0x28;
    CHECK(small_window.valid()); // every offset < 0x28

    CHECK(poe2tpc::valid_float(0.0F));
    CHECK(poe2tpc::valid_float(-12.5F));
    CHECK(!poe2tpc::valid_float(std::nanf("")));
    CHECK(!poe2tpc::valid_float(std::numeric_limits<float>::infinity()));
    CHECK(!poe2tpc::valid_float(-std::numeric_limits<float>::infinity()));
}

// 2. capture_camera_raw: reads all fields into the snapshot, fails closed on bad state,
// and never writes to game memory.
void test_capture_camera_raw()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    CameraRawSnapshot snapshot{};
    CHECK(poe2tpc::capture_camera_raw(access, camera, layout, snapshot));
    float distance{};
    std::memcpy(&distance, snapshot.fields[poe2tpc::field_distance].data(), sizeof(float));
    CHECK(near(distance, 10.0F));
    CHECK(snapshot.finite(layout));
    CHECK(access.writes() == 0); // capture is read-only

    CHECK(!poe2tpc::capture_camera_raw(access, nullptr, layout, snapshot));
    CameraLayout invalid = make_layout();
    invalid.offsets[0] = 0;
    CHECK(!poe2tpc::capture_camera_raw(access, camera, invalid, snapshot));

    access.erase(camera, 0x14); // unreadable field: capture fails, old snapshot untouched
    CHECK(!poe2tpc::capture_camera_raw(access, camera, layout, snapshot));
    std::memcpy(&distance, snapshot.fields[poe2tpc::field_distance].data(), sizeof(float));
    CHECK(near(distance, 10.0F)); // snapshot keeps its previous content
    access.seed(camera, 0x14, 1.0F);

    access.seed(camera, 0x18, std::nanf("")); // parked fields during an area transition
    CHECK(poe2tpc::capture_camera_raw(access, camera, layout, snapshot));
    CHECK(!snapshot.finite(layout));
}

// 3. write_camera_fields: transactions, partial applies, and both rollback paths.
void test_write_camera_fields()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    const std::array<float, poe2tpc::camera_field_count> values{18.0F, 2.0F, 0.35F, 4.0F, 5.0F, 6.0F};
    CameraWriteJournal journal{};

    // Success: every field written and verified byte-for-byte; journal counts them.
    const std::array<bool, poe2tpc::camera_field_count> all{true, true, true, true, true, true};
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, values, all, journal) ==
          CameraTransactionResult::success);
    CHECK(journal.attempted == poe2tpc::camera_field_count);
    CHECK(journal.written == poe2tpc::camera_field_count);
    CHECK(journal.verified == poe2tpc::camera_field_count);
    CHECK(near(access.peek(camera, 0x10), 18.0F));
    CHECK(near(access.peek(camera, 0x24), 6.0F));

    // Partial apply touches exactly the selected fields; others stay byte-identical.
    const std::array<bool, poe2tpc::camera_field_count> yaw_only{false, true, false, false, false, false};
    const std::array<float, poe2tpc::camera_field_count> yaw_value{0.0F, -0.5F, 0.0F, 0.0F, 0.0F, 0.0F};
    CameraWriteJournal partial{};
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, yaw_value, yaw_only, partial) ==
          CameraTransactionResult::success);
    CHECK(partial.attempted == 1 && partial.written == 1 && partial.verified == 1);
    CHECK(near(access.peek(camera, 0x14), -0.5F));
    CHECK(near(access.peek(camera, 0x10), 18.0F));

    // Invalid arguments: null camera, invalid layout, NaN in an applied value (preimage untouched).
    CameraWriteJournal bad{};
    CHECK(poe2tpc::write_camera_fields(access, nullptr, layout, values, all, bad) ==
          CameraTransactionResult::invalid_argument);
    CameraLayout invalid = make_layout();
    invalid.offsets[0] = 3;
    CHECK(poe2tpc::write_camera_fields(access, camera, invalid, values, all, bad) ==
          CameraTransactionResult::invalid_argument);
    std::array<float, poe2tpc::camera_field_count> nan_value{18.0F, 2.0F, std::nanf(""), 4.0F, 5.0F, 6.0F};
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, nan_value, all, bad) ==
          CameraTransactionResult::invalid_argument);
    // NaN applied but not selected: still valid (unselected fields are never validated or written).
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, nan_value, yaw_only, partial) ==
          CameraTransactionResult::success);

    // Capture failure (unreadable field): no writes issued, nothing rolled.
    access.erase(camera, 0x18);
    CameraWriteJournal nocap{};
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, values, all, nocap) ==
          CameraTransactionResult::capture_failed);
    access.seed(camera, 0x18, 0.35F);

    // Mid-transaction write failure: everything rolls back to the preimage and is verified;
    // the journal reports zero live writes and a complete verified restore.
    access.seed(camera, 0x10, 18.0F); // live values == target values: the rollback is byte-visible
    access.seed(camera, 0x14, 18.0F);
    access.seed(camera, 0x18, 0.35F);
    access.seed(camera, 0x1C, 4.0F);
    access.seed(camera, 0x20, 5.0F);
    access.seed(camera, 0x24, 6.0F);
    access.fail_transaction_writes();
    CameraWriteJournal rollback{};
    CHECK(poe2tpc::write_camera_fields(access, camera, layout, values, all, rollback) ==
          CameraTransactionResult::write_failed_rolled_back);
    CHECK(rollback.restore_attempted == poe2tpc::camera_field_count);
    CHECK(rollback.restored == poe2tpc::camera_field_count);
    CHECK(rollback.restore_verified == poe2tpc::camera_field_count);
    CHECK(rollback.attempted == 1 && rollback.written == 0 && rollback.verified == 0); // honest: one write attempted, none landed
    CHECK(near(access.peek(camera, 0x10), 18.0F)); // preimage bytes restored byte-exact
    access.clear_faults();

    // Verification failure (engine rewrote the value mid-transaction): the transaction
    // write lands, the readback mismatches, and the rollback runs anyway.
    access.fail_verification_reads(); // poisons the first transaction readback only (see FakeCameraMemory)
    CameraWriteJournal verify{};
    const auto verify_result = poe2tpc::write_camera_fields(access, camera, layout, values, all, verify);
    CHECK(verify_result == CameraTransactionResult::verification_failed_rolled_back);
    CHECK(verify.restore_attempted == poe2tpc::camera_field_count);
    CHECK(verify.restored == poe2tpc::camera_field_count);
    CHECK(verify.attempted == 1 && verify.written == 1 && verify.verified == 0); // honest: the write landed, its readback did not verify
    access.clear_faults();
    CHECK(near(access.peek(camera, 0x10), 18.0F)); // restored to the preimage, byte-exact
}

// 4. restore_camera_raw: exact byte-for-byte restore, honest failure reporting.
void test_restore_camera_raw()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    CameraRawSnapshot snapshot{};
    CHECK(poe2tpc::capture_camera_raw(access, camera, layout, snapshot));

    access.seed(camera, 0x10, 18.0F); // our third-person value is live
    CameraWriteJournal journal{};
    CHECK(poe2tpc::restore_camera_raw(access, camera, layout, snapshot, journal) ==
          CameraTransactionResult::success);
    CHECK(journal.restore_attempted == poe2tpc::camera_field_count);
    CHECK(journal.restored == poe2tpc::camera_field_count);
    CHECK(journal.restore_verified == poe2tpc::camera_field_count);
    CHECK(near(access.peek(camera, 0x10), 10.0F)); // native value, byte-exact

    // A native preimage can contain a NaN sentinel. Restoration preserves its exact payload.
    std::array<std::byte, sizeof(float)> nan_bytes{};
    const float nan = std::nanf("");
    std::memcpy(nan_bytes.data(), &nan, sizeof(nan));
    CameraRawSnapshot bad = snapshot;
    bad.fields[0] = nan_bytes;
    CameraWriteJournal none{};
    CHECK(poe2tpc::restore_camera_raw(access, camera, layout, bad, none) ==
          CameraTransactionResult::success);
    const float restored_nan=access.peek(camera,0x10);
    CHECK(std::memcmp(&restored_nan,nan_bytes.data(),sizeof(float))==0);

    // Null camera and invalid layout refuse too.
    CHECK(poe2tpc::restore_camera_raw(access, nullptr, layout, snapshot, none) ==
          CameraTransactionResult::restore_failed);
    CameraLayout invalid = make_layout();
    invalid.offsets[1] = 0x10; // aliased
    CHECK(poe2tpc::restore_camera_raw(access, camera, invalid, snapshot, none) ==
          CameraTransactionResult::restore_failed);

    // Partial restore: the first field cannot be restored; the shortfall is reported, never
    // hidden (restored < camera_field_count, journal reflects exactly what landed).
    access.fail_transaction_writes(); // faults the first restore write; the rest are served
    CameraWriteJournal partial{};
    CHECK(poe2tpc::restore_camera_raw(access, camera, layout, snapshot, partial) ==
          CameraTransactionResult::restore_failed);
    access.clear_faults();
    CHECK(partial.restore_attempted == poe2tpc::camera_field_count);
    CHECK(partial.restored == poe2tpc::camera_field_count - 1);
    CHECK(partial.restore_verified == poe2tpc::camera_field_count - 1);
}

// 5. write_owned_float: ownership overlay (GrimAction rule 3).
void test_write_owned_float()
{
    FakeCameraMemory access;
    void* camera = camera_handle();
    bool yielded{};

    access.seed(camera, 0x10, 18.0F);
    CHECK(poe2tpc::write_owned_float(access, camera, 0x10, 18.0F, 18.0F, 20.0F, yielded));
    CHECK(!yielded);
    CHECK(near(access.peek(camera, 0x10), 20.0F));

    // Engine clamped our value: current_expectation still counts as ours.
    access.seed(camera, 0x10, 25.0F); // engine raised our 18.0 to its 25.0 clamp
    CHECK(poe2tpc::write_owned_float(access, camera, 0x10, 18.0F, 25.0F, 21.0F, yielded));
    CHECK(!yielded);
    CHECK(near(access.peek(camera, 0x10), 21.0F));

    // Someone else owns the field now: yield honestly, write nothing.
    CHECK(poe2tpc::write_owned_float(access, camera, 0x10, 18.0F, 18.0F, 22.0F, yielded));
    CHECK(yielded);
    CHECK(near(access.peek(camera, 0x10), 21.0F)); // untouched

    // Invalid inputs refuse before any access; unreadable memory fails.
    CHECK(!poe2tpc::write_owned_float(access, nullptr, 0x10, 1.0F, 1.0F, 2.0F, yielded));
    CHECK(!poe2tpc::write_owned_float(access, camera, 0x00, 1.0F, 1.0F, 2.0F, yielded));
    CHECK(!poe2tpc::write_owned_float(access, camera, 0x12, 1.0F, 1.0F, 2.0F, yielded)); // unaligned
    CHECK(!poe2tpc::write_owned_float(access, camera, 0x10, 1.0F, 1.0F, std::nanf(""), yielded));
    CHECK(!poe2tpc::write_owned_float(access, camera, 0x90, 1.0F, 1.0F, 2.0F, yielded)); // unreadable
}

// ---------------------------------------------------------------- mouse_look_model

// 6. Mouse look settings validation.
void test_mouse_settings_validation()
{
    MouseLookSettings s{};
    CHECK(poe2tpc::valid_mouse_look_settings(s)); // shipped defaults are valid

    s.yaw_radians_per_pixel = 0.0F;
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.yaw_radians_per_pixel = 0.05F + 0.01F;
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.pitch_min = 0.5F;
    s.pitch_max = 0.5F; // min must be strictly below max
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.pitch_max = 1.41F; // past the vertical limit
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.aim_band_top = 0.0F; // band must stay on-screen with margin
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.aim_start = 0.9F; // start outside the band
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.panel_release_frames = 0;
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
    s = MouseLookSettings{};
    s.pitch_radians_per_pixel = std::nanf("");
    CHECK(!poe2tpc::valid_mouse_look_settings(s));
}

// 7. Mouse look arbitration: capture, free cursor, ineligible, debounce, warp, aim band.
void test_alt_cursor_toggle()
{
    MouseLookModel model(MouseLookSettings{});
    MouseLookInput input{};
    input.control_enabled = input.foreground = input.alt_toggle = true;
    const auto free = MouseLookArbitration::free_cursor;
    const auto captured = MouseLookArbitration::captured;
    CHECK(model.step(input).arbitration == captured);
    input.alt_held = true;
    for (int i=0; i<20; ++i) CHECK(model.step(input).arbitration == free);
    input.alt_held = false;
    CHECK(model.step(input).arbitration == free);
    input.foreground = false;
    CHECK(model.step(input).arbitration == MouseLookArbitration::ineligible);
    input.foreground = true;
    CHECK(model.step(input).arbitration == free);
    input.alt_held = true;
    CHECK(model.step(input).arbitration == free);
    input.alt_held = false;
    CHECK(model.step(input).arbitration == captured);
    input.alt_held = input.alt_tab = true;
    CHECK(model.step(input).arbitration == free);
    input.alt_held = input.alt_tab = false;
    CHECK(model.step(input).arbitration == captured);
    input.panel_open = input.alt_held = true;
    CHECK(model.step(input).arbitration == free);
    input.panel_open = input.alt_held = false;
    for (int i=0;i<4;++i) (void)model.step(input);
    CHECK(model.step(input).arbitration == captured);
    input.alt_held = true;
    (void)model.step(input);
    input.alt_held = false;
    CHECK(model.step(input).arbitration == free);
    input.control_enabled = false;
    (void)model.step(input);
    input.control_enabled = true;
    CHECK(model.step(input).arbitration == captured);
    input.alt_toggle = false;
    input.alt_held = true;
    CHECK(model.step(input).arbitration == free);
    input.alt_held = false;
    CHECK(model.step(input).arbitration == captured);
}

void test_mouse_look_arbitration()
{
    MouseLookSettings settings{};
    MouseLookModel model(settings);

    MouseLookInput base{};
    base.control_enabled = true;
    base.foreground = true;
    base.client = {0, 0, 1600, 900};

    // Not ours: background window.
    MouseLookInput background = base;
    background.foreground = false;
    CHECK(model.step(background).arbitration == MouseLookArbitration::ineligible);

    // Not ours: loading screen.
    MouseLookInput loading = base;
    loading.loading = true;
    CHECK(model.step(loading).arbitration == MouseLookArbitration::ineligible);

    // Not ours: control off (native profile / faulted).
    MouseLookInput native_mode = base;
    native_mode.control_enabled = false;
    CHECK(model.step(native_mode).arbitration == MouseLookArbitration::ineligible);

    // Alt frees the cursor while control is otherwise ours.
    MouseLookInput alt = base;
    alt.alt_held = true;
    MouseLookDecision alt_decision = model.step(alt);
    CHECK(alt_decision.arbitration == MouseLookArbitration::free_cursor);
    CHECK(alt_decision.capture_edges == 0);
    CHECK(!alt_decision.warp_cursor);

    // Released -> captured edge, deltas applied, cursor re-anchored.
    MouseLookDecision captured = model.step(base);
    CHECK(captured.arbitration == MouseLookArbitration::captured);
    CHECK(captured.capture_edges == 1);
    CHECK(model.capture_edges() == 1);

    MouseLookInput moved = base;
    moved.delta_x = 100;
    moved.delta_y = 40;
    MouseLookDecision moved_decision = model.step(moved);
    CHECK(moved_decision.arbitration == MouseLookArbitration::captured);
    CHECK(moved_decision.capture_edges == 1); // no new edge: we were already captured
    CHECK(near(moved_decision.yaw_delta, 0.25F));  // 100 * 0.0025
    CHECK(near(moved_decision.pitch_delta, 0.1F)); // 40 * 0.0025
    CHECK(moved_decision.warp_cursor && moved_decision.warp_applied);
    CHECK(moved_decision.warp_screen_x == 800);
    // input.pitch == 0 clamps to pitch_min -> aim sits at the band bottom (near).
    CHECK(near(moved_decision.aim_y, poe2tpc::MouseLookSettings{}.aim_band_bottom));
    CHECK(moved_decision.warp_screen_y == 522); // 900 * 0.58
}

// 8. Panel release debounce: the flags hold the cursor open until panel_release_frames
// clear frames pass, a flag flicker resets the counter, and an ineligible frame re-arms it.
void test_mouse_look_panel_debounce()
{
    MouseLookSettings settings{}; // panel_release_frames = 3
    MouseLookModel model(settings);

    MouseLookInput base{};
    base.control_enabled = true;
    base.foreground = true;
    base.client = {0, 0, 1600, 900};

    MouseLookInput panel = base;
    panel.panel_open = true;

    CHECK(model.step(panel).arbitration == MouseLookArbitration::free_cursor); // panel open: free

    // The panel flag itself is one frame; the clear-frame counter still owes 3 clear frames.
    MouseLookInput clear1 = base;
    CHECK(model.step(clear1).arbitration == MouseLookArbitration::free_cursor); // counter 1
    MouseLookInput clear2 = base;
    CHECK(model.step(clear2).arbitration == MouseLookArbitration::free_cursor); // counter 2
    MouseLookInput clear3 = base;
    CHECK(model.step(clear3).arbitration == MouseLookArbitration::free_cursor); // counter 3 -> panel_ clears, this frame still held
    MouseLookInput clear4 = base;
    CHECK(model.step(clear4).arbitration == MouseLookArbitration::captured); // releases on the 4th

    // A flag flicker resets the counter from scratch.
    MouseLookInput dialog = base;
    dialog.dialog_open = true;
    CHECK(model.step(dialog).arbitration == MouseLookArbitration::free_cursor); // flicker: re-held
    MouseLookInput back1 = base;
    CHECK(model.step(back1).arbitration == MouseLookArbitration::free_cursor); // counter restarts: 1
    MouseLookInput back2 = base;
    CHECK(model.step(back2).arbitration == MouseLookArbitration::free_cursor); // counter 2
    MouseLookInput back3 = base;
    CHECK(model.step(back3).arbitration == MouseLookArbitration::free_cursor); // counter 3 -> clears
    MouseLookInput back4 = base;
    CHECK(model.step(back4).arbitration == MouseLookArbitration::captured);

    // Ineligible frames reset the debounce state machine.
    MouseLookInput loading = base;
    loading.loading = true;
    CHECK(model.step(loading).arbitration == MouseLookArbitration::ineligible);
    CHECK(model.step(panel).arbitration == MouseLookArbitration::free_cursor);
    CHECK(model.step(back1).arbitration == MouseLookArbitration::free_cursor);
    CHECK(model.step(back2).arbitration == MouseLookArbitration::free_cursor);
    CHECK(model.step(back3).arbitration == MouseLookArbitration::free_cursor);
    CHECK(model.step(back4).arbitration == MouseLookArbitration::captured);

    // Cursor capture edge is counted per released->captured transition.
    CHECK(model.capture_edges() == 3);
}

// 9. Aim point placement and cursor warp geometry.
void test_mouse_look_aim_and_warp()
{
    MouseLookSettings settings{};
    MouseLookModel model(settings);

    MouseLookInput base{};
    base.control_enabled = true;
    base.foreground = true;
    base.client = {0, 0, 1600, 900};

    base.pitch = settings.pitch_min; // near: aim at the bottom of the band
    MouseLookDecision near_aim = model.step(base);
    CHECK(near(near_aim.aim_y, settings.aim_band_bottom));
    CHECK(near_aim.warp_screen_y == 522); // 900 * 0.58

    base.pitch = settings.pitch_max; // far: aim at the top of the band
    MouseLookDecision far_aim = model.step(base);
    CHECK(near(far_aim.aim_y, settings.aim_band_top));
    CHECK(far_aim.warp_screen_y == 378); // 900 * 0.42

    base.pitch = 3.0F; // clamped to pitch_max
    MouseLookDecision clamped = model.step(base);
    CHECK(near(clamped.aim_y, settings.aim_band_top));

    // Client too small to aim into: decision says captured but no warp.
    MouseLookInput tiny = base;
    tiny.client = {0, 0, 10, 10};
    MouseLookDecision tiny_decision = model.step(tiny);
    CHECK(tiny_decision.arbitration == MouseLookArbitration::captured);
    CHECK(!tiny_decision.warp_cursor);
    CHECK(!tiny_decision.warp_applied);

    // Invalid settings disarm the model entirely (fail closed).
    MouseLookSettings broken{};
    broken.yaw_radians_per_pixel = 0.0F;
    MouseLookModel disarmed(broken);
    CHECK(disarmed.step(base).arbitration == MouseLookArbitration::ineligible);
}

// 10. clamp_pitch / wrap_yaw helpers.
void test_pitch_and_yaw_helpers()
{
    MouseLookSettings s{};
    CHECK(near(poe2tpc::clamp_pitch(0.0F, s), s.pitch_min));
    CHECK(near(poe2tpc::clamp_pitch(5.0F, s), s.pitch_max));
    CHECK(near(poe2tpc::clamp_pitch(0.35F, s), 0.35F));
    CHECK(near(poe2tpc::clamp_pitch(std::nanf(""), s), s.pitch_min)); // NaN -> safe minimum
    CHECK(near(poe2tpc::clamp_pitch(-std::numeric_limits<float>::infinity(), s), s.pitch_min));

    CHECK(poe2tpc::wrap_yaw(0.0F) == 0.0F);
    CHECK(near(poe2tpc::wrap_yaw(3.2F), 3.2F - 6.2831853F)); // wraps to the negative side
    CHECK(near(poe2tpc::wrap_yaw(-7.0F), -7.0F + 6.2831853F));
    CHECK(near(poe2tpc::wrap_yaw(std::nanf("")), 0.0F));
    CHECK(near(poe2tpc::wrap_yaw(std::numeric_limits<float>::infinity()), 0.0F));
    for (float yaw : {std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()})
    {
        const float wrapped = poe2tpc::wrap_yaw(yaw);
        CHECK(std::fabs(wrapped) <= 3.1415927F);
    }
}

// ---------------------------------------------------------------- camera_collision_model

// 11. Collision settings validation and arm-length safety.
void test_collision_settings_validation()
{
    CollisionSettings s{};
    CHECK(poe2tpc::valid_collision_settings(s)); // shipped defaults

    s.skin_margin = -0.1F;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.skin_margin = 2.1F;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.extension_rate = 0.05F;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.extension_rate = 100.1F;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.extend_delay_frames = 0;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.extend_delay_frames = 121;
    CHECK(!poe2tpc::valid_collision_settings(s));
    s = CollisionSettings{};
    s.extension_rate = std::nanf("");
    CHECK(!poe2tpc::valid_collision_settings(s));
}

// 12. Spring-arm behaviour: immediate pull-in, delayed extension, query faults, skin margin.
void test_collision_spring_arm()
{
    CollisionSettings s{};
    s.extension_rate = 2.0F; // 1 unit / s at 0.5 s steps -> deterministic ramp
    s.extend_delay_frames = 10;
    CollisionModel model(s, 12.0F);
    CHECK(near(model.arm(), 12.0F));
    CHECK(!model.shortened());

    CHECK(near(model.step(true, false, 0.5F), 12.0F)); // clear and at rest
    CHECK(model.step(true, true, 0.5F) < 12.0F);       // immediate pull-in
    CHECK(model.shortened());
    CHECK(model.hit_count() == 1);
    CHECK(near(model.arm(), 9.0F)); // 12 * 0.75
    CHECK(near(model.step(true, true, 0.5F), 6.75F));  // repeated hits pull in again
    CHECK(model.hit_count() == 2);

    // Extension waits for extend_delay_frames consecutive clear queries.
    for (std::uint32_t i = 0; i < s.extend_delay_frames - 1; ++i)
    {
        CHECK(near(model.step(true, false, 0.5F), 6.75F)); // held
    }
    CHECK(model.shortened());
    CHECK(near(model.step(true, false, 0.5F), 7.75F)); // delay met: extend rate * dt
    CHECK(model.shortened());
    for (std::uint32_t i = 0; i < 5; ++i) // 7.75 -> 8.75 -> 9.75 -> 10.75 -> 11.75 -> 12.0 (capped)
    {
        static_cast<void>(model.step(true, false, 0.5F));
    }
    CHECK(near(model.arm(), 12.0F));
    CHECK(!model.shortened());
    CHECK(near(model.step(true, false, 0.5F), 12.0F)); // never past max

    // Skin margin floor: the arm can never reach the geometry.
    CHECK(model.step(true, true, 0.5F) > s.skin_margin);

    // Timing faults hold the arm and are counted (no state change from garbage dt).
    const float before = model.arm();
    CHECK(near(model.step(true, true, -0.1F), before));
    CHECK(near(model.step(true, false, std::nanf("")), before));
    CHECK(near(model.step(true, false, 0.51F), before)); // dt above the sane-frame cap is stale
    CHECK(near(model.step(true, false, 0.5F), before));  // 0.5 itself is valid: held, delay not met
    CHECK(model.fault_count() == 3);
    CHECK(model.hit_count() == 3); // the valid blocked query above still counted
    CHECK(near(model.step(true, true, 0.5F), before * 0.75F) || model.shortened());

    // Query faults relax the arm slowly so a dead query never pins the camera inside geometry.
    model.reset(12.0F);
    CHECK(near(model.arm(), 12.0F));
    CHECK(model.step(true, true, 0.5F) < 12.0F);
    CHECK(model.shortened());
    CHECK(model.step(false, true, 0.5F) > 0.0F); // query invalid: relax, do not trust `blocked`
    float relaxed = 0.0F;
    for (std::uint32_t i = 0; i < 40 && model.shortened(); ++i)
    {
        relaxed = model.step(false, false, 0.5F);
    }
    CHECK(near(relaxed, 12.0F));
    CHECK(!model.shortened());
    CHECK(near(model.step(false, false, 0.5F), 12.0F)); // at rest: invalid queries hold max

    // Invalid query while at rest does not shorten and never counts as a hit.
    model.reset(12.0F);
    const std::uint64_t hits = model.hit_count();
    model.step(false, true, 0.5F);
    CHECK(near(model.arm(), 12.0F));
    CHECK(model.hit_count() == hits);
}

// ---------------------------------------------------------------- discovery_model

// 13. Discovery: two-frame validation, latching, fail-closed scans, reset.
void test_discovery_validation()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    DiscoveryModel::Window window{};

    constexpr std::uintptr_t good_base = 0x7FF612340000;
    void* good = camera_handle(good_base);
    access.seed(good, 0x10, 10.0F);
    access.seed(good, 0x14, 1.0F);
    access.seed(good, 0x18, 0.2F);
    access.seed(good, 0x1C, 1.0F);
    access.seed(good, 0x20, 2.0F);
    access.seed(good, 0x24, 3.0F);

    std::uintptr_t bases[1] = {good_base};
    DiscoveryModel model;
    model.scan(bases, 1, access, layout, window);
    CHECK(!model.validated()); // one valid frame is not enough
    model.scan(bases, 1, access, layout, window);
    CHECK(model.validated());
    CHECK(model.camera() == good);
    CHECK(model.accepted_offset() == good_base);
    CHECK(model.fault_count() == 0);

    // Once validated, scanning is a no-op (never re-adopts a different camera).
    std::uintptr_t other = 0x7FF699990000;
    std::uintptr_t both[2] = {other, good_base};
    model.scan(both, 2, access, layout, window);
    CHECK(model.camera() == good);

    // Unreadable candidate: faults and latches off, even if it later becomes readable.
    constexpr std::uintptr_t late_base = 0x7FF611110000;
    void* late = camera_handle(late_base);
    std::uintptr_t late_bases[1] = {late_base};
    DiscoveryModel late_model;
    late_model.scan(late_bases, 1, access, layout, window);
    CHECK(late_model.fault_count() == 1);
    late_model.scan(late_bases, 1, access, layout, window);
    CHECK(late_model.fault_count() == 1); // latched off: not probed again
    for (auto offset : layout.offsets)
    {
        access.seed(late, offset, 5.0F);
    }
    access.seed(late, 0x10, 10.0F);
    late_model.scan(late_bases, 1, access, layout, window);
    CHECK(!late_model.validated()); // latched off forever

    // Out-of-window values fault; zero bases are skipped without faulting.
    constexpr std::uintptr_t bad_base = 0x7FF622220000;
    void* bad = camera_handle(bad_base);
    access.seed(bad, 0x10, 0.5F); // distance below the window
    access.seed(bad, 0x14, 1.0F);
    access.seed(bad, 0x18, 0.2F);
    access.seed(bad, 0x1C, 1.0F);
    access.seed(bad, 0x20, 2.0F);
    access.seed(bad, 0x24, 3.0F);
    std::uintptr_t mixed_bases[2] = {bad_base, 0};
    DiscoveryModel mixed;
    mixed.scan(mixed_bases, 2, access, layout, window);
    CHECK(mixed.fault_count() == 1); // bad base faulted, zero base skipped silently
    CHECK(!mixed.validated());
    access.seed(bad, 0x10, 500.0F); // above the window
    mixed.scan(mixed_bases, 2, access, layout, window);
    CHECK(mixed.fault_count() == 1); // already latched off

    // Non-finite and out-of-window pitch both reject.
    constexpr std::uintptr_t pitch_base = 0x7FF633330000;
    void* pitch_cam = camera_handle(pitch_base);
    access.seed(pitch_cam, 0x10, 10.0F);
    access.seed(pitch_cam, 0x14, 1.0F);
    access.seed(pitch_cam, 0x18, std::nanf(""));
    access.seed(pitch_cam, 0x1C, 1.0F);
    access.seed(pitch_cam, 0x20, 2.0F);
    access.seed(pitch_cam, 0x24, 3.0F);
    std::uintptr_t pitch_bases[1] = {pitch_base};
    DiscoveryModel pitch_model;
    pitch_model.scan(pitch_bases, 1, access, layout, window);
    CHECK(pitch_model.fault_count() == 1);
    access.seed(pitch_cam, 0x18, 2.0F); // pitch above the window
    pitch_model.scan(pitch_bases, 1, access, layout, window);
    CHECK(pitch_model.fault_count() == 1); // latched off

    // reset() clears camera, faults and latches: the same candidate validates again.
    model.reset();
    CHECK(!model.validated());
    CHECK(model.fault_count() == 0);
    CHECK(model.accepted_offset() == 0);
    model.scan(bases, 1, access, layout, window);
    model.scan(bases, 1, access, layout, window);
    CHECK(model.validated());
    CHECK(model.camera() == good);
}

// ---------------------------------------------------------------- profile_switch_model

// 14. F8 round trip: capture native, enter third person, hold, release, return native.
// The first frame on which a session appears adopts its identity; the hotkey acts from the
// next frame on (the same frame is inert by design).
void test_profile_toggle_round_trip()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    ThirdPersonProfile profile{};
    CHECK(profile.valid());
    ProfileSwitchModel model(profile);
    CHECK(model.mode() == ProfileMode::native);
    CHECK(model.restore_state() == ProfileRestoreState::clean);

    const poe2tpc::CameraSessionIdentity session{0x12340000, 1};
    ProfileFrame frame{};
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;

    // Adoption frame: the session first appears; the camera stays untouched.
    ProfileStepResult adopt = model.step(access, layout, frame);
    CHECK(adopt.transition == ProfileTransition::none);
    CHECK(adopt.mode == ProfileMode::native);

    frame.toggle_down = true;
    ProfileStepResult enter = model.step(access, layout, frame);
    CHECK(enter.transition == ProfileTransition::entered_third_person);
    CHECK(enter.mode == ProfileMode::third_person);
    CHECK(enter.transaction == CameraTransactionResult::success);
    CHECK(enter.control_enabled);
    CHECK(enter.dirty);
    CHECK(enter.control_write_count == 5); // distance, pitch, and the look-at point; yaw untouched
    CHECK(near(access.peek(camera, 0x10), profile.distance));
    CHECK(near(access.peek(camera, 0x18), profile.pitch));
    CHECK(near(access.peek(camera, 0x14), 1.0F)); // yaw slot keeps its game value
    CHECK(access.peek(camera, 0x1C) == 1.0F); // look-at slots carry the engine's own target (preimage)
    CHECK(access.peek(camera, 0x20) == 2.0F);
    CHECK(access.peek(camera, 0x24) == 3.0F);

    // Held key: armed, one edge, no double-enter.
    ProfileStepResult hold = model.step(access, layout, frame);
    CHECK(hold.transition == ProfileTransition::none);
    CHECK(hold.mode == ProfileMode::third_person);

    // Release, then press again: exact native restore.
    frame.toggle_down = false;
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::none);
    frame.toggle_down = true;
    ProfileStepResult exit = model.step(access, layout, frame);
    CHECK(exit.transition == ProfileTransition::returned_native);
    CHECK(exit.mode == ProfileMode::native);
    CHECK(exit.restore_state == ProfileRestoreState::verified);
    CHECK(!exit.control_enabled);
    CHECK(!exit.dirty);
    CHECK(exit.restore_write_count == 6); // all six captured bytes
    CHECK(near(access.peek(camera, 0x10), 10.0F));
    CHECK(near(access.peek(camera, 0x14), 1.0F));
    CHECK(near(access.peek(camera, 0x18), 0.2F));
    CHECK(near(access.peek(camera, 0x1C), 1.0F));
    CHECK(near(access.peek(camera, 0x20), 2.0F));
    CHECK(near(access.peek(camera, 0x24), 3.0F));

    // Third state: re-enter, then stop_requested hands the camera back immediately.
    frame.toggle_down = false;
    static_cast<void>(model.step(access, layout, frame)); // re-adopt the session after restore
    frame.toggle_down = true;
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::entered_third_person);
    frame.toggle_down = false;
    frame.stop_requested = true;
    ProfileStepResult stop = model.step(access, layout, frame);
    CHECK(stop.transition == ProfileTransition::returned_native);
    CHECK(stop.mode == ProfileMode::native);
    CHECK(stop.restore_state == ProfileRestoreState::verified);
    CHECK(!stop.dirty);
}

// 15. Invalid input frames are inert: no state, no memory access.
void test_profile_inert_frames()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);
    const std::uint32_t writes_before = access.writes();

    ThirdPersonProfile profile{};
    ProfileSwitchModel model(profile);
    ProfileFrame frame{}; // zeroed session: invalid
    frame.camera = camera;
    frame.foreground = true;
    frame.toggle_down = true;

    ProfileStepResult inert = model.step(access, layout, frame);
    CHECK(inert.transition == ProfileTransition::none);
    CHECK(model.mode() == ProfileMode::native);
    frame.camera = nullptr; // valid session fields but null camera
    frame.session = {0x12340000, 1};
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::none);
    CHECK(model.mode() == ProfileMode::native);
    CHECK(access.writes() == writes_before); // we never touched game memory
}

// 16. Focus loss while our writes are live: hand the camera back immediately.
void test_profile_focus_loss_restores()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    ThirdPersonProfile profile{};
    ProfileSwitchModel model(profile);
    const poe2tpc::CameraSessionIdentity session{0x12340000, 1};
    ProfileFrame frame{};
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;
    model.step(access, layout, frame); // adoption frame
    frame.toggle_down = true;
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::entered_third_person);

    frame.toggle_down = false;
    frame.foreground = false; // alt-tab
    ProfileStepResult loss = model.step(access, layout, frame);
    CHECK(loss.transition == ProfileTransition::returned_native);
    CHECK(loss.mode == ProfileMode::native);
    CHECK(loss.restore_state == ProfileRestoreState::verified);
    CHECK(!loss.control_enabled);
    CHECK(!loss.dirty);
    CHECK(near(access.peek(camera, 0x10), 10.0F));
}

// 17. World load mid-excursion: excursion abandoned, intent kept, third person applied on
// the new session; camera loss drops intent and the session stays inert.
void test_profile_session_change()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    ThirdPersonProfile profile{};
    ProfileSwitchModel model(profile);
    const poe2tpc::CameraSessionIdentity session{0x12340000, 1};
    ProfileFrame frame{};
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;
    model.step(access, layout, frame); // adoption frame
    frame.toggle_down = true;
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::entered_third_person);

    // New generation arrives (camera object replaced); the excursion is abandoned...
    // The new object is the engine's: it carries its own native values, not our writes.
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);
    frame.toggle_down = false;
    frame.session = {0x12340000, 2};
    ProfileStepResult reload = model.step(access, layout, frame);
    CHECK(reload.abandoned_excursion_count == 1);
    // ...intent persists: the new session is controlled again on the frame it appears...
    CHECK(reload.mode == ProfileMode::third_person);
    CHECK(reload.control_enabled);
    CHECK(near(access.peek(camera, 0x10), profile.distance));
    // ...and exiting from here hands the camera back. The engine owns this camera object
    // now (the excursion was abandoned), so we report the transition honestly without
    // claiming a byte-exact restore of bytes we never held for this object.
    frame.toggle_down = false;
    model.step(access, layout, frame); // release
    frame.toggle_down = true;
    ProfileStepResult exit = model.step(access, layout, frame);
    CHECK(exit.transition == ProfileTransition::returned_native);
    CHECK(exit.restore_state == ProfileRestoreState::verified);
    CHECK(near(access.peek(camera, 0x10), 10.0F));

    // Abandoning into an invalid session: inert, intent dropped, and it never counts again.
    ThirdPersonProfile other_profile{};
    ProfileSwitchModel model2(other_profile);
    frame.camera = camera;
    frame.foreground = true;
    frame.toggle_down = false;
    frame.session = session;
    model2.step(access, layout, frame); // adoption frame
    frame.toggle_down = true;
    CHECK(model2.step(access, layout, frame).transition == ProfileTransition::entered_third_person);
    frame.session = {}; // camera lost
    frame.camera = nullptr;
    frame.toggle_down = false;
    ProfileStepResult lost = model2.step(access, layout, frame);
    CHECK(lost.abandoned_excursion_count == 1);
    CHECK(lost.restore_state == ProfileRestoreState::abandoned);
    CHECK(lost.mode == ProfileMode::native);
    CHECK(!lost.control_enabled);
    // The lost excursion stays inert, and intent did not survive: the valid session that
    // returns is native until the player presses again.
    CHECK(model2.step(access, layout, frame).mode == ProfileMode::native);
    CHECK(model2.step(access, layout, frame).abandoned_excursion_count == 1);
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;
    CHECK(model2.step(access, layout, frame).mode == ProfileMode::native);
    frame.toggle_down = true;
    CHECK(model2.step(access, layout, frame).transition == ProfileTransition::entered_third_person);
    CHECK(near(access.peek(camera, 0x10), profile.distance));
}

// 18. Restore that cannot be verified: reported impossible, control latched off.
void test_profile_restore_impossible()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);

    ThirdPersonProfile profile{};
    ProfileSwitchModel model(profile);
    const poe2tpc::CameraSessionIdentity session{0x12340000, 1};
    ProfileFrame frame{};
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;
    model.step(access, layout, frame); // adoption frame
    frame.toggle_down = true;
    CHECK(model.step(access, layout, frame).transition == ProfileTransition::entered_third_person);

    frame.toggle_down = false;
    frame.foreground = false; // focus loss triggers restore...
    access.fail_transaction_writes(); // ...against memory that refuses our writes
    ProfileStepResult fail = model.step(access, layout, frame);
    CHECK(fail.mode == ProfileMode::native);
    CHECK(fail.restore_state == ProfileRestoreState::impossible);
    CHECK(fail.transaction == CameraTransactionResult::restore_failed);
    CHECK(!fail.control_enabled); // latched off for the session
    CHECK(fail.restore_write_count > 0);

    // Control stays latched: toggling again cannot re-enter this session.
    frame.foreground = true;
    frame.toggle_down = true;
    ProfileStepResult latched = model.step(access, layout, frame);
    CHECK(latched.mode == ProfileMode::native);
    CHECK(!latched.control_enabled);
}

// 19. Bad profile and unreadable preimage: transactions are refused, camera untouched.
void test_profile_rejections()
{
    FakeCameraMemory access;
    CameraLayout layout = make_layout();
    void* camera = camera_handle();
    access.seed(camera, 0x10, 10.0F);
    access.seed(camera, 0x14, 1.0F);
    access.seed(camera, 0x18, 0.2F);
    access.seed(camera, 0x1C, 1.0F);
    access.seed(camera, 0x20, 2.0F);
    access.seed(camera, 0x24, 3.0F);
    const std::uint32_t writes_before = access.writes();

    // Invalid profile (zero distance) is refused before any memory access.
    ThirdPersonProfile invalid{};
    invalid.distance = 0.0F;
    CHECK(!invalid.valid());
    ProfileSwitchModel bad_model(invalid);
    const poe2tpc::CameraSessionIdentity session{0x12340000, 1};
    ProfileFrame frame{};
    frame.session = session;
    frame.camera = camera;
    frame.foreground = true;
    bad_model.step(access, layout, frame); // adoption frame (toggle ignored)
    frame.toggle_down = true;
    ProfileStepResult rejected = bad_model.step(access, layout, frame);
    CHECK(rejected.transition == ProfileTransition::rejected_fault);
    CHECK(rejected.transaction == CameraTransactionResult::invalid_argument);
    CHECK(rejected.mode == ProfileMode::native);
    CHECK(!rejected.control_enabled);
    CHECK(access.writes() == writes_before);

    // Unreadable preimage: capture fails closed; the camera keeps its native bytes.
    access.erase(camera, 0x18);
    access.fail_capture = true;
    ProfileSwitchModel capture_model(ThirdPersonProfile{});
    capture_model.step(access, layout, frame); // adoption frame (toggle ignored)
    ProfileStepResult capture_fail = capture_model.step(access, layout, frame);
    CHECK(capture_fail.transition == ProfileTransition::rejected_fault);
    CHECK(capture_fail.transaction == CameraTransactionResult::capture_failed);
    CHECK(capture_fail.mode == ProfileMode::native);
    CHECK(!capture_fail.control_enabled);
    CHECK(access.writes() == writes_before);

    // Recovered memory: a fresh press after recovery enters. The failed capture consumed
    // the intent, so re-entry happens only through the hotkey.
    access.seed(camera, 0x18, 0.2F);
    access.fail_capture = false;
    access.clear_faults();
    frame.toggle_down = false;
    CHECK(capture_model.step(access, layout, frame).transition == ProfileTransition::none);
    frame.toggle_down = true;
    ProfileStepResult recovered = capture_model.step(access, layout, frame);
    CHECK(recovered.transition == ProfileTransition::entered_third_person);
    CHECK(recovered.control_enabled);
}

// ---------------------------------------------------------------- runtime_config

[[nodiscard]] std::wstring temp_path(const std::string& name)
{
    const char* temp = std::getenv("TEMP");
    std::string dir = temp != nullptr ? temp : ".";
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
    {
        dir.push_back('\\');
    }
    std::wstring w;
    for (const char c : dir + name)
    {
        w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    return w;
}

RuntimeConfig valid_config()
{
    RuntimeConfig c{};
    c.layout.offsets = {0x10, 0x14, 0x18, 0x1C, 0x20, 0x24};
    c.camera_candidates.push_back(0x7FF612340000);
    return c;
}

// 20. validate_runtime_config: accept the good, reject each broken dimension.
void test_validate_runtime_config()
{
    wchar_t error[256]{};

    RuntimeConfig defaults{};
    CHECK(!validate_runtime_config(defaults, error, 256)); // default layout is all zeros
    CHECK(error[0] != L'\0');

    CHECK(validate_runtime_config(valid_config(), error, 256));
    CHECK(error[0] == L'\0');

    RuntimeConfig aliased = valid_config();
    aliased.layout.offsets[2] = aliased.layout.offsets[0];
    CHECK(!validate_runtime_config(aliased, error, 256));
    CHECK(error[0] != L'\0');

    RuntimeConfig zero_tp = valid_config();
    zero_tp.third_person.distance = 0.0F;
    CHECK(!validate_runtime_config(zero_tp, error, 256));

    RuntimeConfig pitch_max = valid_config();
    pitch_max.mouse.pitch_max = 1.4F; // boundary: valid
    CHECK(validate_runtime_config(pitch_max, error, 256));
    pitch_max.mouse.pitch_max = 1.41F;
    CHECK(!validate_runtime_config(pitch_max, error, 256));

    RuntimeConfig zoom = valid_config();
    zoom.zoom_ratio = 2.01F;
    CHECK(!validate_runtime_config(zoom, error, 256));
    zoom = valid_config();
    zoom.virtual_zoom_min = 40.0F; // min above max
    CHECK(!validate_runtime_config(zoom, error, 256));

    RuntimeConfig window = valid_config();
    window.distance_min = 300.0F; // min >= max
    CHECK(!validate_runtime_config(window, error, 256));
    window = valid_config();
    window.pitch_radian_max = 1.61F; // above the radians cap
    CHECK(!validate_runtime_config(window, error, 256));

    RuntimeConfig cull = valid_config();
    cull.culling_offset = 0x10; // aliases a layout field
    CHECK(!validate_runtime_config(cull, error, 256));
    cull = valid_config();
    cull.culling_distance = 4097.0F;
    CHECK(!validate_runtime_config(cull, error, 256));
    cull = valid_config();
    cull.culling_offset = 0; // required while culling_fix is on
    CHECK(!validate_runtime_config(cull, error, 256));
    cull = valid_config();
    cull.culling_fix_enabled = false; // fix disabled: offset is no longer required
    CHECK(validate_runtime_config(cull, error, 256));

    RuntimeConfig gates = valid_config();
    gates.mouse_look_enabled = true;
    gates.third_person_enabled = false; // dependency violated
    CHECK(!validate_runtime_config(gates, error, 256));
    gates = valid_config();
    gates.third_person_enabled = true;
    gates.camera_candidates.clear(); // third person needs a candidate list
    CHECK(!validate_runtime_config(gates, error, 256));
    gates.collision_enabled = true; // collision needs candidates too
    gates.third_person_enabled = false;
    gates.mouse_look_enabled = false;
    CHECK(!validate_runtime_config(gates, error, 256));

    // Candidate mode: manual mode (default) requires a candidate list; auto mode may
    // run the scanner with no candidates at all.
    RuntimeConfig manual_empty = valid_config();
    manual_empty.camera_candidates_auto = false;
    manual_empty.camera_candidates.clear();
    CHECK(!validate_runtime_config(manual_empty, error, 256));
    RuntimeConfig auto_mode = valid_config();
    auto_mode.camera_candidates_auto = true;
    auto_mode.camera_candidates.clear();
    CHECK(validate_runtime_config(auto_mode, error, 256));
    CHECK(error[0] == L'\0');
}

// 21. load_runtime_config: the canonical file parses into the exact validated values.
void test_load_runtime_config_file()
{
    const std::wstring wpath = temp_path("poe2tpc_good.ini");

    const char* text =
        "[layout]\n"
        "distance=0x10\nyaw=0x14\npitch=0x18\ntarget_x=0x1C\ntarget_y=0x20\ntarget_z=0x24\n"
        "[third_person]\ndistance=18.0\npitch=0.35\nshoulder_offset=0.8\n"
        "[mouse]\nyaw_radians_per_pixel=0.0025\npitch_radians_per_pixel=0.0025\n"
        "pitch_min=0.05\npitch_max=1.2\naim_band_top=0.42\naim_band_bottom=0.58\naim_start=0.5\n"
        "panel_release_frames=3\n"
        "[collision]\nskin_margin=0.5\nextension_rate=12.0\nextend_delay_frames=10\n"
        "[virtual_zoom]\nengine_distance=30.0\nmin=6.0\nmax=30.0\nratio=1.14\n"
        "[discovery]\ndistance_min=1.0\ndistance_max=200.0\npitch_min=-0.5\npitch_max=1.57\n"
        "camera_candidates=0x7FF612340000,0x7FF612348000\n"
        "[features]\nthird_person=1\nmouse_look=1\ncollision=0\ntelemetry=1\nculling_fix=1\n"
        "[culling]\noffset=0x40\ndistance=120.0\n"
        "[hotkeys]\ntoggle=0x77\nshoulder=0x78\n";
    {
        std::string utf8;
        for (const wchar_t c : wpath)
        {
            utf8.push_back(static_cast<char>(c));
        }
        std::FILE* f = std::fopen(utf8.c_str(), "wb");
        CHECK(f != nullptr);
        if (f != nullptr)
        {
            std::fwrite(text, 1, std::strlen(text), f);
            std::fclose(f);
        }
    }

    wchar_t error[256]{};
    RuntimeConfig config{};
    CHECK(load_runtime_config(wpath.c_str(), config, error, 256));
    CHECK(error[0] == L'\0');
    CHECK(config.layout.offsets[0] == 0x10);
    CHECK(config.layout.offsets[5] == 0x24);
    CHECK(near(config.third_person.distance, 18.0F));
    CHECK(near(config.shoulder_offset, 0.8F));
    CHECK(near(config.mouse.pitch_max, 1.2F));
    CHECK(config.mouse.panel_release_frames == 3);
    CHECK(near(config.collision.skin_margin, 0.5F));
    CHECK(near(config.zoom_ratio, 1.14F));
    CHECK(near(config.distance_max, 200.0F));
    CHECK(config.camera_candidates.size() == 2);
    CHECK(config.camera_candidates[0] == 0x7FF612340000);
    CHECK(config.third_person_enabled && config.mouse_look_enabled && !config.collision_enabled);
    CHECK(config.culling_fix_enabled);
    CHECK(config.culling_offset == 0x40);
    CHECK(config.toggle_key == 0x77);
    CHECK(config.shoulder_key == 0x78);
}

// 22. load_runtime_config: every malformed input is refused, error reported, config untouched.
void test_load_runtime_config_rejections()
{
    auto write_file = [&](const std::string& suffix, const std::string& text) {
        const std::wstring wpath = temp_path("poe2tpc_" + suffix + ".ini");
        std::string utf8;
        for (const wchar_t c : wpath)
        {
            utf8.push_back(static_cast<char>(c));
        }
        std::FILE* f = std::fopen(utf8.c_str(), "wb");
        if (f != nullptr)
        {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        return wpath;
    };

    const char* good =
        "[layout]\ndistance=0x10\nyaw=0x14\npitch=0x18\ntarget_x=0x1C\ntarget_y=0x20\ntarget_z=0x24\n"
        "[third_person]\ndistance=18.0\npitch=0.35\nshoulder_offset=0.8\n"
        "[mouse]\nyaw_radians_per_pixel=0.0025\npitch_radians_per_pixel=0.0025\n"
        "pitch_min=0.05\npitch_max=1.2\naim_band_top=0.42\naim_band_bottom=0.58\naim_start=0.5\n"
        "panel_release_frames=3\n"
        "[collision]\nskin_margin=0.5\nextension_rate=12.0\nextend_delay_frames=10\n"
        "[virtual_zoom]\nengine_distance=30.0\nmin=6.0\nmax=30.0\nratio=1.14\n"
        "[discovery]\ndistance_min=1.0\ndistance_max=200.0\npitch_min=-0.5\npitch_max=1.57\n"
        "camera_candidates=0x7FF612340000\n"
        "[features]\nthird_person=1\nmouse_look=1\ncollision=0\ntelemetry=1\nculling_fix=1\n"
        "[culling]\noffset=0x40\ndistance=120.0\n"
        "[hotkeys]\ntoggle=0x77\nshoulder=0x78\n";

    for (const auto& entry : {std::pair{"elevation_min_deg=-5", -12.0F},
                              std::pair{"elevation_min_deg=-5\npitch_limit_revision=1", -5.0F},
                              std::pair{"elevation_min_deg=-3", -3.0F}})
    {
        wchar_t error[256]{};
        RuntimeConfig parsed{};
        CHECK(load_runtime_config(write_file("upward_limit", std::string(good) + "[rig]\n" + entry.first + "\n").c_str(), parsed, error, 256));
        CHECK(near(parsed.rig_elevation_min_deg, entry.second));
    }

    auto expect_rejected = [&](const std::wstring& wpath) {
        wchar_t error[256]{};
        RuntimeConfig config{};
        config.layout.offsets = {0x10, 0x14, 0x18, 0x1C, 0x20, 0x24};
        config.camera_candidates.push_back(0x1); // sentinel: must survive the failed load
        const bool ok = load_runtime_config(wpath.c_str(), config, error, 256);
        CHECK(!ok);
        CHECK(error[0] != L'\0');
        CHECK(config.camera_candidates.size() == 1 && config.camera_candidates[0] == 0x1);
    };

    expect_rejected(write_file("missing", "")); // file does not exist
    expect_rejected(write_file("nosection", "[other]\nfoo=1\n"));
    expect_rejected(write_file("badlayout",
        std::string(good).replace(std::string(good).find("distance=0x10"), 13, "distance=0x11\n")));
    expect_rejected(write_file("badbool", std::string(good).replace(
        std::string(good).find("third_person=1"), 14, "third_person=2\n")));
    expect_rejected(write_file("zerocand", std::string(good).replace(
        std::string(good).find("camera_candidates=0x7FF612340000"), 33, "camera_candidates=0\n")));
    expect_rejected(write_file("badhex", std::string(good).replace(
        std::string(good).find("camera_candidates=0x7FF612340000"), 33, "camera_candidates=zzz\n")));
    expect_rejected(write_file("negoffset", std::string(good).replace(
        std::string(good).find("distance=0x10"), 13, "distance=-0x10\n"))); // radix-0 parses, validation rejects
    expect_rejected(write_file("bigshoulder", std::string(good).replace(
        std::string(good).find("shoulder_offset=0.8"), 18, "shoulder_offset=6.0\n")));
    expect_rejected(write_file("badpitch", std::string(good).replace(
        std::string(good).find("pitch_max=1.2"), 12, "pitch_max=1.5\n"))); // > mouse pitch cap 1.4
    expect_rejected(write_file("noculling", std::string(good).replace(
        std::string(good).find("offset=0x40"), 11, ""))); // culling_fix=1 but culling.offset gone

    // camera_candidates_mode: strict values (anything but manual/auto rejects the file);
    // auto mode parses with an empty candidate list and flags the config for the scanner.
    expect_rejected(write_file("badmode", std::string(good).replace(
        std::string(good).find("camera_candidates=0x7FF612340000"), 33,
        "camera_candidates_mode=manual-ish\ncamera_candidates=0x7FF612340000\n")));
    const std::wstring auto_path = write_file("automode", std::string(good).replace(
        std::string(good).find("camera_candidates=0x7FF612340000"), 33,
        "camera_candidates_mode=auto\ncamera_candidates=\n"));
    {
        wchar_t error[256]{};
        RuntimeConfig config{};
        CHECK(load_runtime_config(auto_path.c_str(), config, error, 256));
        CHECK(config.camera_candidates_auto);
        CHECK(config.camera_candidates.empty());
    }

    // Default mode (key absent) is manual.
    {
        wchar_t error[256]{};
        RuntimeConfig config{};
        CHECK(load_runtime_config(write_file("defaultmode", std::string(good)).c_str(), config, error, 256));
        CHECK(!config.camera_candidates_auto);
    }

    // shoulder_offset boundary: exactly 5.0 is still accepted.
    const std::wstring edge = write_file("edge", std::string(good).replace(
        std::string(good).find("shoulder_offset=0.8"), 18, "shoulder_offset=5.0\n"));
    wchar_t error[256]{};
    RuntimeConfig config{};
    CHECK(load_runtime_config(edge.c_str(), config, error, 256));
    CHECK(near(config.shoulder_offset, 5.0F));
} // namespace

int main()
{
    test_layout_and_float_validation();
    test_capture_camera_raw();
    test_write_camera_fields();
    test_restore_camera_raw();
    test_write_owned_float();
    test_mouse_settings_validation();
    test_mouse_look_arbitration();
    test_alt_cursor_toggle();
    test_mouse_look_panel_debounce();
    test_mouse_look_aim_and_warp();
    test_pitch_and_yaw_helpers();
    test_collision_settings_validation();
    test_collision_spring_arm();
    test_discovery_validation();
    test_profile_toggle_round_trip();
    test_profile_inert_frames();
    test_profile_focus_loss_restores();
    test_profile_session_change();
    test_profile_restore_impossible();
    test_profile_rejections();
    test_validate_runtime_config();
    test_load_runtime_config_file();
    test_load_runtime_config_rejections();

    if (g_failures == 0)
    {
        std::printf("PASS: camera_memory_model + mouse_look_model + profile_switch_model + "
                    "camera_collision_model + discovery_model + runtime_config\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", g_failures);
    return 1;
}
