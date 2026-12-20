#pragma once
// Shared core data contract for HyperTask (Native Windows Task Manager).
// Compact POD structs designed for zero steady-state heap allocations and minimal RAM footprint.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ht::core {

inline constexpr size_t kHistoryCapacity = 60;  // 60 samples (60s @ 1s normal cadence, exact Win11 TaskMgr window)
inline constexpr size_t kMaxNameLen = 64;       // Inline fixed UTF-8 process name (zero heap alloc)
inline constexpr size_t kMaxCores = 256;

// Fixed-capacity circular ring buffer (zero heap allocations).
template <typename T, size_t N>
class RingBuffer {
public:
    void push(T value) noexcept {
        data_[head_] = value;
        head_ = (head_ + 1) % N;
        if (count_ < N) {
            ++count_;
        }
    }

    void clear() noexcept {
        head_ = 0;
        count_ = 0;
    }

    [[nodiscard]] size_t size() const noexcept { return count_; }
    [[nodiscard]] static constexpr size_t capacity() noexcept { return N; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0; }

    [[nodiscard]] T at(size_t idx) const noexcept {
        if (count_ == 0) return T{};
        const size_t start = (count_ == N) ? head_ : 0;
        return data_[(start + idx) % N];
    }

    [[nodiscard]] T latest() const noexcept {
        if (count_ == 0) return T{};
        return data_[(head_ + N - 1) % N];
    }

private:
    std::array<T, N> data_{};
    size_t head_ = 0;
    size_t count_ = 0;
};

enum class ProcessStatus : uint8_t {
    Running = 0,
    Suspended = 1,
    HighUsage = 2,
    System = 3,
    Efficiency = 4, // Windows 11 EcoQoS Efficiency Mode
};

enum class ProcessPriority : uint8_t {
    Idle = 0,
    BelowNormal = 1,
    Normal = 2,
    AboveNormal = 3,
    High = 4,
    Realtime = 5,
    Unknown = 255,
};

// Compact POD record per process (zero std::string heap allocations per tick!).
struct ProcessRecord {
    uint32_t pid = 0;
    uint32_t parent_pid = 0;
    uint32_t session_id = 0;
    uint32_t thread_count = 0;
    uint32_t handle_count = 0;
    int32_t base_priority = 8;

    float cpu_percent = 0.0f;           // 0.0 .. 100.0 (normalized across all logical cores)
    float gpu_percent = 0.0f;           // 0.0 .. 100.0 (live PDH GPU engine utilization for this PID)
    uint64_t working_set_bytes = 0;     // Resident Working Set
    uint64_t private_bytes = 0;         // Private Working Set
    uint64_t commit_bytes = 0;          // Committed virtual size (PagefileUsage)
    uint64_t peak_working_set_bytes = 0;
    uint64_t io_read_bps = 0;           // Disk/IO read bytes per second
    uint64_t io_write_bps = 0;          // Disk/IO write bytes per second
    uint64_t net_bps = 0;               // Live per-PID TCP network bytes per second (IPv4 + IPv6)
    uint64_t io_read_total_bytes = 0;   // Cumulative lifetime read bytes (for App History)
    uint64_t io_write_total_bytes = 0;  // Cumulative lifetime write bytes (for App History)
    uint64_t total_cpu_time_100ns = 0;  // Kernel + User CPU time in 100ns units
    uint64_t create_time_100ns = 0;     // FILETIME creation timestamp

    ProcessStatus status = ProcessStatus::Running;
    uint8_t name_len = 0;
    char name[kMaxNameLen]{};           // Null-terminated UTF-8 image name
};

struct SystemTelemetry {
    uint64_t timestamp_us = 0;
    double sample_duration_us = 0.0;
    double delta_seconds = 0.0;

    // CPU
    uint32_t logical_cores = 1;
    float total_cpu_percent = 0.0f;
    float kernel_cpu_percent = 0.0f;
    float user_cpu_percent = 0.0f;
    std::array<float, kMaxCores> core_cpu_percent{};

    // Memory
    uint64_t mem_total_bytes = 0;
    uint64_t mem_used_bytes = 0;
    uint64_t mem_available_bytes = 0;
    uint64_t mem_commit_used_bytes = 0;
    uint64_t mem_commit_limit_bytes = 0;
    uint64_t mem_cached_bytes = 0;
    uint64_t mem_paged_pool_bytes = 0;
    uint64_t mem_nonpaged_pool_bytes = 0;
    float mem_load_percent = 0.0f;

    // System totals
    uint32_t process_count = 0;
    uint32_t thread_count = 0;
    uint32_t handle_count = 0;
    uint64_t uptime_seconds = 0;

    // Aggregate Disk/IO & Network rates (bytes/sec) and cumulative NIC octets
    uint64_t disk_read_bps = 0;
    uint64_t disk_write_bps = 0;
    uint64_t net_recv_bps = 0;
    uint64_t net_send_bps = 0;
    uint64_t net_total_rx_bytes = 0;
    uint64_t net_total_tx_bytes = 0;

    // Self-instrumentation
    uint64_t self_working_set_bytes = 0;
    uint64_t self_private_bytes = 0;
    float self_cpu_percent = 0.0f;
    uint64_t heap_allocs_per_tick = 0;
};

struct SystemSnapshot {
    uint64_t sequence = 0;
    SystemTelemetry sys{};
    std::vector<ProcessRecord> processes;

    RingBuffer<float, kHistoryCapacity> cpu_history;
    RingBuffer<float, kHistoryCapacity> kernel_history;
    RingBuffer<float, kHistoryCapacity> mem_history;
    RingBuffer<float, kHistoryCapacity> disk_mbps_history;
    RingBuffer<float, kHistoryCapacity> net_mbps_history;
};

enum class SortColumn : uint8_t {
    Name = 0,
    Pid = 1,
    Cpu = 2,
    Memory = 3,
    DiskIo = 4,
    Threads = 5,
    Handles = 6,
    Status = 7,
    Gpu = 8,
    Network = 9,
};

enum class QuickFilter : uint8_t {
    All = 0,
    HighCpu = 1,
    HighMemory = 2,
    ActiveIo = 3,
    Suspended = 4,
};

struct ProcessQuery {
    std::string search_text;
    SortColumn sort_column = SortColumn::Cpu;
    bool sort_descending = true;
    bool tree_mode = false;
    QuickFilter quick_filter = QuickFilter::All;
};

struct DisplayRow {
    uint32_t record_index = 0;
    uint32_t pid = 0;
    uint16_t depth = 0;
    uint16_t child_count = 0;
    bool has_children = false;
    bool is_collapsed = false;
    float subtree_cpu_percent = 0.0f;
    float subtree_gpu_percent = 0.0f;
    uint64_t subtree_mem_bytes = 0;
};

struct ProcessActionResult {
    bool ok = false;
    uint32_t win32_error = 0;
    std::string message;
};

struct ProcessDetails {
    uint32_t pid = 0;
    std::string full_path;
    std::string file_description;
    std::string company_name;
    std::string user_domain;
    ProcessPriority priority = ProcessPriority::Unknown;
    uint32_t gdi_objects = 0;
    uint32_t user_objects = 0;
    bool is_elevated = false;
    bool is_wow64 = false;
    bool is_efficiency_mode = false;
};

} // namespace ht::core
