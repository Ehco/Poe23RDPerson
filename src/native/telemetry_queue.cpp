#include "telemetry_queue.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace poe2tpc
{
int format_telemetry_row(const TelemetryRow& row, char* buffer, std::size_t capacity) noexcept
{
    const int written = std::snprintf(buffer, capacity, telemetry_row_format,
        static_cast<unsigned>(row.mode), static_cast<unsigned>(row.arbitration),
        static_cast<double>(row.yaw), static_cast<double>(row.pitch),
        static_cast<double>(row.distance), static_cast<double>(row.arm),
        static_cast<double>(row.cull), static_cast<double>(row.fps),
        static_cast<unsigned>(row.fault_count), static_cast<unsigned>(row.control_writes),
        static_cast<unsigned>(row.restore_writes), static_cast<unsigned>(row.capture_edges),
        static_cast<unsigned>(row.discovery_faults), static_cast<unsigned>(row.camera_ptr_low32),
        static_cast<unsigned>(row.session_generation), static_cast<double>(row.frame_time_ms));
    if (written < 0 || static_cast<std::size_t>(written) >= capacity)
    {
        return 0; // truncated rows are never emitted
    }
    return written;
}

bool TelemetryQueue::push(const TelemetryRow& row) noexcept
{
    const std::uint64_t head = head_.load(std::memory_order_relaxed);
    const std::uint64_t tail = tail_.load(std::memory_order_acquire);
    if (head - tail >= capacity)
    {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    slots_[head & (capacity - 1)] = row;
    head_.store(head + 1, std::memory_order_release);
    return true;
}

bool TelemetryQueue::pop(TelemetryRow& row) noexcept
{
    const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    if (tail == head)
    {
        return false;
    }
    row = slots_[tail & (capacity - 1)];
    tail_.store(tail + 1, std::memory_order_release);
    return true;
}

std::size_t TelemetryQueue::available() const noexcept
{
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    const std::uint64_t tail = tail_.load(std::memory_order_acquire);
    return static_cast<std::size_t>(head - tail);
}

std::uint64_t TelemetryQueue::telemetry_dropped() const noexcept
{
    return dropped_.load(std::memory_order_relaxed);
}

void TelemetryQueue::reset() noexcept
{
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    dropped_.store(0, std::memory_order_relaxed);
}

TelemetryWriter::TelemetryWriter(TelemetryQueue& queue) noexcept : queue_(&queue)
{
}

TelemetryWriter::~TelemetryWriter()
{
    close();
}

bool TelemetryWriter::open(const wchar_t* path) noexcept
{
#ifdef _MSC_VER
    if (path == nullptr || file_ != nullptr)
    {
        return false;
    }
    void* file = _wfopen(path, L"w");
    if (file == nullptr)
    {
        return false;
    }
    const std::size_t header_length = std::strlen(telemetry_csv_header);
    if (std::fwrite(telemetry_csv_header, 1, header_length, static_cast<FILE*>(file)) != header_length)
    {
        std::fclose(static_cast<FILE*>(file));
        return false;
    }
    file_ = file;
    return true;
#else
    // No file path on non-MSVC builds; drain-only mode stays testable.
    (void)path;
    return false;
#endif
}

void TelemetryWriter::close() noexcept
{
    if (file_ != nullptr)
    {
        std::fclose(static_cast<FILE*>(file_));
        file_ = nullptr;
    }
}

std::size_t TelemetryWriter::flush_batch() noexcept
{
    std::size_t flushed = 0;
    TelemetryRow row{};
    while (flushed < flush_batch_rows && queue_->pop(row))
    {
        char line[256];
        const int written = format_telemetry_row(row, line, sizeof(line));
        if (written > 0 && file_ != nullptr)
        {
            std::fwrite(line, 1, static_cast<std::size_t>(written), static_cast<FILE*>(file_));
        }
        ++flushed;
    }
    if (flushed > 0 && file_ != nullptr)
    {
        std::fflush(static_cast<FILE*>(file_));
    }
    return flushed;
}

void TelemetryWriter::run(std::atomic<bool>& stop) noexcept
{
    while (true)
    {
        const std::size_t flushed = flush_batch();
        if (flushed == 0)
        {
            if (stop.load(std::memory_order_acquire) && queue_->available() == 0)
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    static_cast<void>(flush_batch()); // final drain before the thread exits
}
}
