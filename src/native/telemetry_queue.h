#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace poe2tpc
{
// Local-only telemetry (GrimAction rule: logs are local and bounded). One CSV row per camera
// frame flows through a bounded SPSC ring: the producer is the game thread, the consumer is a
// writer thread. If the ring is full the newest sample is dropped and telemetry_dropped counts
// it; the game thread is never blocked for telemetry.
struct TelemetryRow
{
    std::uint32_t mode{};
    std::uint32_t arbitration{};
    float yaw{};
    float pitch{};
    float distance{};
    float arm{};
    float cull{};
    float fps{};
    std::uint32_t fault_count{};
    std::uint32_t control_writes{};
    std::uint32_t restore_writes{};
    std::uint32_t capture_edges{};
    std::uint32_t discovery_faults{};
    std::uint32_t camera_ptr_low32{};
    std::uint32_t session_generation{};
    float frame_time_ms{};
};

// The header, the format string, and the row struct must agree on exactly 16 columns.
// The header/format check is the same rule GrimAction's build script enforces on its 98-column
// telemetry row, applied here and enforced at compile time instead of in the build script.
constexpr std::size_t telemetry_column_count = 16;

constexpr const char* telemetry_csv_header =
    "mode,arbitration,yaw,pitch,distance,arm,cull,fps,fault_count,control_writes,"
    "restore_writes,capture_edges,discovery_faults,camera_ptr_low32,session_generation,"
    "frame_time_ms\n";

constexpr const char* telemetry_row_format =
    "%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%u,%u,%u,%u,%u,%u,%.6f\n";

// Counts the comma-separated columns in the CSV header (up to the trailing newline).
[[nodiscard]] constexpr std::size_t telemetry_header_columns(const char* header) noexcept
{
    std::size_t columns = 1;
    for (std::size_t i = 0; header[i] != '\0' && header[i] != '\n'; ++i)
    {
        if (header[i] == ',')
        {
            ++columns;
        }
    }
    return columns;
}

// Counts the printf conversion specifiers in the row format (no literal % is used).
[[nodiscard]] constexpr std::size_t telemetry_format_fields(const char* format) noexcept
{
    std::size_t fields = 0;
    for (std::size_t i = 0; format[i] != '\0'; ++i)
    {
        if (format[i] == '%')
        {
            ++fields;
        }
    }
    return fields;
}

static_assert(telemetry_header_columns(telemetry_csv_header) == telemetry_column_count);
static_assert(telemetry_format_fields(telemetry_row_format) == telemetry_column_count);
static_assert(sizeof(TelemetryRow) == 16 * sizeof(std::uint32_t));

// Formats one row exactly like the file does. Returns the number of characters written,
// or 0 on truncation (a truncated row is never written).
[[nodiscard]] int format_telemetry_row(const TelemetryRow& row, char* buffer, std::size_t capacity) noexcept;

// Bounded ring: power-of-two capacity, monotonic head/tail indices, SPSC semantics.
class TelemetryQueue final
{
public:
    static constexpr std::size_t capacity = 8192;
    static_assert((capacity & (capacity - 1)) == 0); // index masking relies on this

    // Producer side (game thread). False means the row was dropped; telemetry_dropped counts it.
    [[nodiscard]] bool push(const TelemetryRow& row) noexcept;

    // Consumer side (writer thread only).
    [[nodiscard]] bool pop(TelemetryRow& row) noexcept;

    [[nodiscard]] std::size_t available() const noexcept;
    [[nodiscard]] std::uint64_t telemetry_dropped() const noexcept;

    void reset() noexcept;

private:
    std::array<TelemetryRow, capacity> slots_{};
    std::atomic<std::uint64_t> head_{0}; // producer
    std::atomic<std::uint64_t> tail_{0}; // consumer
    std::atomic<std::uint64_t> dropped_{0};
};

// Consumes the ring and writes CSV rows to a local file. File opening exists only on MSVC
// builds (the mod ships MSVC-built); the batch-drain path itself is compiler-independent so
// it stays unit-testable with plain g++.
class TelemetryWriter final
{
public:
    static constexpr std::size_t flush_batch_rows = 256;

    explicit TelemetryWriter(TelemetryQueue& queue) noexcept;
    ~TelemetryWriter();

    TelemetryWriter(const TelemetryWriter&) = delete;
    TelemetryWriter& operator=(const TelemetryWriter&) = delete;

    // Opens the CSV, writes the header row. Non-MSVC builds have no file path: returns false
    // and the writer still drains batches (formatting without persisting).
    [[nodiscard]] bool open(const wchar_t* path) noexcept;
    void close() noexcept;
    [[nodiscard]] bool file_open() const noexcept { return file_ != nullptr; }

    // Drains up to flush_batch_rows rows per call; returns how many were consumed.
    [[nodiscard]] std::size_t flush_batch() noexcept;

    // Consumer-thread main loop: flushes batches until stop is set and the ring is drained.
    void run(std::atomic<bool>& stop) noexcept;

private:
    TelemetryQueue* queue_;
    void* file_{nullptr}; // FILE*, owned while open
};
}
