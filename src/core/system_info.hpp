#pragma once
// Extended Windows hardware & system telemetry for HyperTask.
// Zero dxgi.dll / GPU driver overhead: uses native Windows PDH (\GPU Engine, \GPU Adapter Memory),
// Registry Display/ComputeAccelerator class info, SMBIOS Type 17, SCSI disk enum, and WlanAPI SSID.

#include "types.hpp"

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ht::core {

enum class ProcessCategory : uint8_t {
    App = 0,
    Background = 1,
    Windows = 2,
};

struct CpuSocketInfo {
    uint32_t socket_index = 0;
    std::string brand_name;
    std::string short_name;
    uint32_t base_mhz = 0;
    uint32_t current_mhz = 0;
    uint32_t physical_cores = 1;
    uint32_t logical_cores = 1;
    std::vector<uint32_t> core_indices;
    float util_percent = 0.0f;
    float kernel_percent = 0.0f;
    RingBuffer<float, kHistoryCapacity> util_history;
    RingBuffer<float, kHistoryCapacity> kernel_history;
};

struct CpuSpecs {
    std::string brand_name;
    std::string short_name; // Compact model for 3-line Performance tab (e.g. "Core Ultra 7 255H")
    uint32_t base_mhz = 0;
    uint32_t current_mhz = 0;
    uint32_t sockets = 1;
    uint32_t numa_nodes = 1;
    uint32_t physical_cores = 1;
    uint32_t logical_cores = 1;
    bool virtualization_enabled = false;
    uint64_t l1_cache_bytes = 0;
    uint64_t l2_cache_bytes = 0;
    uint64_t l3_cache_bytes = 0;
    std::vector<CpuSocketInfo> socket_list;
};

struct RamHardwareSpecs {
    uint32_t speed_mts = 0;
    uint32_t slots_total = 0;
    uint32_t slots_used = 0;
    std::string form_factor;
    std::string mem_type;
};

struct DiskVolumeInfo {
    std::string root;
    std::string label;
    std::string fs_name;
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    uint64_t used_bytes = 0;
};

struct DiskHardwareInfo {
    uint32_t disk_index = 0;
    std::string model;         // e.g. "UMIS RPJYJ1T24RLS1QWY"
    std::string media_type;    // e.g. "SSD (NVMe)", "SSD (USB)", "HDD"
    std::string drive_letters; // e.g. "C: D: E:" (dynamically mapped via IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS)
    uint64_t capacity_bytes = 0;
    bool is_removable = false;
    float active_percent = 0.0f;  // Live PhysicalDriveN Active Time (0..100%)
    float avg_response_ms = 0.0f; // Live Avg. sec/Transfer (ms)
    uint64_t read_bps = 0;        // Live exact physical disk read bytes/sec (IOCTL_DISK_PERFORMANCE)
    uint64_t write_bps = 0;       // Live exact physical disk write bytes/sec (IOCTL_DISK_PERFORMANCE)
    bool has_ioctl_rates = false; // True when DiskPerfMonitor supplied exact hardware counters
    std::vector<DiskVolumeInfo> volumes;
    RingBuffer<float, kHistoryCapacity> active_history;
    RingBuffer<float, kHistoryCapacity> read_bps_history;
    RingBuffer<float, kHistoryCapacity> write_bps_history;
};

struct NetAdapterInfo {
    uint64_t luid_value = 0;
    GUID interface_guid{};
    std::string alias;      // e.g. "WLAN", "Ethernet"
    std::string name;
    std::string ssid;       // Live Wi-Fi network SSID when connected via WLAN
    std::string type_label; // "Wi-Fi" / "Ethernet"
    std::string ipv4;
    std::string ipv6;
    uint64_t link_speed_bps = 0;
    uint64_t total_rx_bytes = 0;
    uint64_t total_tx_bytes = 0;
    uint64_t rx_bps = 0;
    uint64_t tx_bps = 0;
    RingBuffer<float, kHistoryCapacity> rx_bits_history;
    RingBuffer<float, kHistoryCapacity> tx_bits_history;
};

struct GpuEngineSeries {
    std::string key;   // Normalized lowercase engtype key (e.g. "3d", "compute", "copy", "videodecode")
    std::string label; // Pretty display name (e.g. "3D", "Compute", "Copy", "Video Decode")
    float util_percent = 0.0f;
    RingBuffer<float, kHistoryCapacity> history;
};

struct GpuInfo {
    uint32_t gpu_index = 0;
    uint64_t luid = 0;
    bool available = false;
    std::string name;
    std::string driver_version;
    std::string driver_date;
    std::string directx_version = "12 (FL 12.1)";
    std::string pcie_location;
    uint64_t dedicated_total_bytes = 0;
    uint64_t dedicated_used_bytes = 0;
    uint64_t shared_total_bytes = 0;
    uint64_t shared_used_bytes = 0;

    // Live Win11 TaskMgr PDH Engine Utilization (%)
    float util_overall = 0.0f;
    float util_3d = 0.0f;
    float util_copy = 0.0f;
    float util_video_decode = 0.0f;
    float util_video_proc = 0.0f;
    float mem_usage_percent = 0.0f;

    RingBuffer<float, kHistoryCapacity> util_history;
    RingBuffer<float, kHistoryCapacity> eng_3d_history;
    RingBuffer<float, kHistoryCapacity> eng_copy_history;
    RingBuffer<float, kHistoryCapacity> eng_decode_history;
    RingBuffer<float, kHistoryCapacity> eng_proc_history;
    RingBuffer<float, kHistoryCapacity> mem_history;

    // Dynamically discovered GPU engine channels (3D, Copy, Video Decode, Video Processing, Compute, GSC, ...)
    std::vector<GpuEngineSeries> engines;
};

struct NpuInfo {
    bool available = false;
    std::string name;           // e.g. "Intel(R) AI Boost"
    std::string driver_version;
    std::string driver_date;
    float util_percent = 0.0f;
    uint64_t shared_used_bytes = 0;
    uint64_t shared_total_bytes = 0;
    RingBuffer<float, kHistoryCapacity> util_history;
    RingBuffer<float, kHistoryCapacity> mem_history;
};

struct HardwareSpecs {
    CpuSpecs cpu;
    RamHardwareSpecs ram_hw;
    DiskHardwareInfo disk_hw;
    uint64_t installed_ram_bytes = 0;
    uint64_t hardware_reserved_bytes = 0;
    uint32_t page_size_bytes = 4096;
    std::vector<DiskVolumeInfo> volumes;
    NetAdapterInfo net;

    // Multi-device collections (live per-device histories & counters)
    std::vector<DiskHardwareInfo> disks;
    std::vector<NetAdapterInfo> nics;
    std::vector<GpuInfo> gpus;

    // Legacy primary-device mirrors (always synced from disks[0] / nics[0] / gpus[0])
    GpuInfo gpu;
    NpuInfo npu;
    std::unordered_map<uint32_t, float> gpu_pid_util;    // Per-PID live GPU utilization (%) via D3DKMT (or PDH fallback)
    std::unordered_map<uint32_t, uint64_t> net_pid_bps;  // Per-PID live network bytes/sec (ETW TCP+UDP/QUIC or TCP EStats)
    std::unordered_map<uint32_t, uint64_t> net_pid_conns;// Per-PID active established TCP socket count (works non-admin!)
    std::unordered_map<uint32_t, uint64_t> disk_pid_bps; // Per-PID physical disk I/O bytes/sec (ETW DiskIo when Admin)
    bool pid_net_etw_active = false;
    bool pid_disk_etw_active = false;
    bool pid_net_requires_admin = false;
    bool gpu_d3dkmt_active = false;

    RingBuffer<float, kHistoryCapacity> disk_active_history;    // 0..100% disk active time
    RingBuffer<float, kHistoryCapacity> disk_read_bps_history;  // bytes/sec for exact auto-scaling
    RingBuffer<float, kHistoryCapacity> disk_write_bps_history;
    RingBuffer<float, kHistoryCapacity> net_rx_bps_history;     // bits/sec for exact auto-scaling
    RingBuffer<float, kHistoryCapacity> net_tx_bps_history;

    static constexpr size_t kTrackedCores = 64;
    std::array<RingBuffer<float, 60>, kTrackedCores> core_histories;
};

struct StartupAppEntry {
    std::string name;
    std::string friendly_name;
    std::string command;
    std::string exe_path;
    std::string publisher_or_dir;
    std::string scope;
    bool is_hkcu = true;
    bool enabled = true;
};

struct UserSessionEntry {
    uint32_t session_id = 0;
    std::string user_name;
    std::string status;
    uint32_t process_count = 0;
    float cpu_percent = 0.0f;
    uint64_t memory_bytes = 0;
    uint64_t disk_bps = 0;
};

enum class ServiceState : uint8_t {
    Stopped = 0,
    Running = 1,
    Paused = 2,
    Pending = 3,
};

struct ServiceEntry {
    std::string name;
    std::string display_name;
    uint32_t pid = 0;
    ServiceState state = ServiceState::Stopped;
    std::string state_text;
    std::string group_hint;
    bool is_shared_process = false;
};

enum class ServiceAction : uint8_t {
    Start = 0,
    Stop = 1,
    Restart = 2,
};

struct AppHistoryEntry {
    std::string app_name;
    uint64_t cpu_time_100ns = 0;
    uint64_t disk_read_bytes = 0;
    uint64_t disk_write_bytes = 0;
    uint64_t peak_mem_bytes = 0;
    uint32_t instances = 0;
};

struct CachedProcMeta {
    uint64_t create_time_100ns = 0;
    ProcessCategory category = ProcessCategory::Background;
    ProcessPriority priority = ProcessPriority::Normal;
    uint32_t gdi_objects = 0;
    uint32_t user_objects = 0;
    bool is_wow64 = false;
    bool is_elevated = false;
    bool is_efficiency_mode = false;
    bool probed_details = false;
    bool user_protected = false;
    std::string user_name;
    std::string full_path;
    std::string file_description;
    std::string company_name;
    std::string window_title;
};

// Queries static hardware specs (CPU, SMBIOS RAM, NVMe/SSD model, Volumes, NIC + Wi-Fi SSID, GPU/NPU Registry).
void init_hardware_specs(HardwareSpecs& specs);
// Early parallel T0 baseline priming for instant startup per-PID GPU% and TCP Network rates.
void prime_pdh_gpu_baseline();
void prime_tcp_net_baseline();

// Validates and converts per-connection TCP EStats cumulative byte deltas into bytes/sec,
// rejecting disabled collection, tcpip.sys counter corruption (>1 PB), underflow, invalid windows,
// and impossible spikes exceeding max_phys_net_bps.
[[nodiscard]] uint64_t compute_tcp_estats_conn_bps(bool collection_enabled,
                                                   uint64_t prev_in,
                                                   uint64_t prev_out,
                                                   uint64_t cur_in,
                                                   uint64_t cur_out,
                                                   double win_sec,
                                                   uint64_t max_phys_net_bps,
                                                   bool& sample_valid) noexcept;

// Parses raw kernel TcpIp/UdpIp ETW event payloads (IPv4 & IPv6 send/recv), skipping loopback & invalid frames.
[[nodiscard]] bool parse_etw_net_event(const GUID& provider_guid,
                                       uint8_t opcode,
                                       const uint8_t* user_data,
                                       uint16_t user_data_len,
                                       uint32_t& out_pid,
                                       uint32_t& out_bytes) noexcept;

// Parses raw kernel DiskIo ETW event payloads (physical disk Read/Write), returning issuing TID and byte count.
[[nodiscard]] bool parse_etw_disk_event(const GUID& provider_guid,
                                        uint8_t opcode,
                                        const uint8_t* user_data,
                                        uint16_t user_data_len,
                                        uint32_t& out_tid,
                                        uint32_t& out_bytes) noexcept;

// Cleanly shuts down background kernel telemetry sessions (e.g. private ETW network/disk logger) on process exit.
void shutdown_hardware_monitors() noexcept;

// Applies ETW physical disk I/O bytes/sec onto snap.processes when Admin ETW DiskIo is active.
void apply_disk_pid_bps(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept;

// Synchronously updates dynamic hardware metrics (IOCTL disk perf, CPU MHz, PDH GPU engines + VRAM, NPU, per-PID GPU/TCP net).
void update_hardware_dynamic(HardwareSpecs& specs,
                             const SystemSnapshot& snap,
                             bool poll_pdh_and_freq = true,
                             bool poll_proc_net = false,
                             bool collect_pid_gpu = true,
                             bool poll_cpu_freq = true);
void reset_hardware_baselines() noexcept;
void clear_perf_histories(SystemSnapshot& snap, HardwareSpecs& specs) noexcept;
void apply_gpu_pid_util(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept;
void apply_net_pid_bps(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept;

// Startup apps / Users / Services / Utilities
std::vector<StartupAppEntry> query_startup_apps();
ProcessActionResult set_startup_app_enabled(const StartupAppEntry& entry, bool enable);
std::vector<UserSessionEntry> query_user_sessions(const SystemSnapshot& snap);
std::vector<ServiceEntry> query_windows_services();
ProcessActionResult control_windows_service(const std::string& service_name, ServiceAction action);
void open_run_new_task_dialog(HWND owner);
void open_resource_monitor();
void open_services_mmc();
void format_cpu_time_100ns(uint64_t time_100ns, char* buf, size_t buf_size) noexcept;

class AppHistoryTracker {
public:
    void update(const SystemSnapshot& snap);
    void reset_baseline(const SystemSnapshot& snap);
    [[nodiscard]] const std::vector<AppHistoryEntry>& entries() const noexcept { return entries_; }

private:
    struct Baseline {
        uint64_t cpu_100ns = 0;
        uint64_t read_bytes = 0;
        uint64_t write_bytes = 0;
    };
    std::unordered_map<std::string, Baseline> baseline_;
    std::vector<AppHistoryEntry> entries_;
};

struct AppIdentity {
    std::string friendly_name; // FileDescription (e.g. "Google Chrome", "Windows Explorer")
    HICON icon = nullptr;      // Crisp 16x16 native exe icon via user32!PrivateExtractIconsW
    bool probed = false;
};

class AppIdentityCache {
public:
    ~AppIdentityCache();
    AppIdentityCache() = default;
    AppIdentityCache(const AppIdentityCache&) = delete;
    AppIdentityCache& operator=(const AppIdentityCache&) = delete;

    [[nodiscard]] const AppIdentity* find(const std::string& key_lower) const noexcept;
    const AppIdentity& probe_pid(const std::string& key_lower, uint32_t pid, const char* image_name = nullptr, int icon_px = 16);
    const AppIdentity& probe_command(const std::string& key_lower, const std::string& raw_cmd_or_path, int icon_px = 16);
    void clear();

private:
    std::unordered_map<std::string, AppIdentity> map_;
};

class ProcessMetaCache {
public:
    void refresh_visible_windows();
    [[nodiscard]] ProcessCategory classify(const ProcessRecord& rec) const noexcept;
    const CachedProcMeta& get_or_probe(const ProcessRecord& rec, bool probe_if_missing, bool with_version_info = false);
    void invalidate_pid(uint32_t pid);
    void prune(const SystemSnapshot& snap);

private:
    std::unordered_map<uint32_t, std::string> visible_window_titles_;
    std::unordered_map<uint32_t, CachedProcMeta> cache_;
};

} // namespace ht::core
