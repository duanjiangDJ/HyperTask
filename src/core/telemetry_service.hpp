#pragma once
// Opt-in local Windows Service ("HyperTaskTelemetry") + read-only shared memory IPC.
// Inspired by Process Lasso's privileged-helper pattern, but strictly opt-in and zero-idle-CPU:
//   - Only installed/started when the user explicitly confirms in Settings.
//   - Sleeps at 0.000% CPU with ETW stopped whenever no HyperTask GUI window is active.
//   - Shares PID -> (net_bps, disk_bps) via lock-free seqlock in Global\HyperTaskTelemetryV1
//     (read-only DACL for Authenticated Users).

#include "types.hpp"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <unordered_map>

namespace ht::core {

inline constexpr uint32_t kTelemetryShmMagic = 0x48545431u; // 'HTT1'
inline constexpr uint32_t kTelemetryShmVersion = 2u;
inline constexpr uint32_t kTelemetryShmMaxEntries = 512u;

enum class TelemetryEtwState : uint8_t {
    Idle = 0,
    Active = 1,
    Failed = 2,
};

struct alignas(8) TelemetryShmEntry {
    uint32_t pid = 0;
    uint32_t reserved = 0;
    uint64_t net_bps = 0;
    uint64_t disk_bps = 0;
};

struct alignas(64) TelemetryShmBlock {
    uint32_t magic = 0;
    uint32_t version = 0;
    std::atomic<uint32_t> seq{0}; // seqlock: odd = writer active, even = stable snapshot
    uint32_t generation = 0;      // unique per service instance to prevent seq wrap/restart collisions
    uint32_t exe_ver_tag = 0;     // packed (major<<16 | minor<<8 | patch)
    uint32_t count = 0;
    uint64_t tick_ms = 0;
    uint8_t etw_state = 0;        // TelemetryEtwState
    uint8_t truncated = 0;
    uint8_t pad[6]{};
    TelemetryShmEntry entries[kTelemetryShmMaxEntries]{};
};

struct TelemetryReadMeta {
    TelemetryEtwState etw_state = TelemetryEtwState::Idle;
    uint32_t exe_ver_tag = 0;
    uint32_t generation = 0;
    bool truncated = false;
};

// Pure unit-testable seqlock writer/reader helpers
void write_telemetry_shm_block(TelemetryShmBlock& blk,
                               const std::unordered_map<uint32_t, uint64_t>& net_bps,
                               const std::unordered_map<uint32_t, uint64_t>& disk_bps,
                               uint64_t now_ms,
                               TelemetryEtwState etw_state = TelemetryEtwState::Active,
                               uint32_t generation = 1u,
                               uint32_t exe_ver_tag = 0u) noexcept;

[[nodiscard]] bool read_telemetry_shm_block(const TelemetryShmBlock& blk,
                                            std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                                            std::unordered_map<uint32_t, uint64_t>& out_disk_bps,
                                            uint64_t now_ms,
                                            uint64_t max_stale_ms = 4500ULL,
                                            TelemetryReadMeta* out_meta = nullptr);

// Windows Service entry point invoked by main() when launched with --telemetry-service
int run_telemetry_service_main();

// GUI client helper: pings the running service and reads latest ETW net+disk rates from shared memory.
// Returns true if the service is active with live ETW telemetry and supplied a fresh snapshot.
[[nodiscard]] bool poll_telemetry_service_client(std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                                                 std::unordered_map<uint32_t, uint64_t>& out_disk_bps,
                                                 TelemetryReadMeta* out_meta = nullptr);
void reset_telemetry_service_client() noexcept;
void close_telemetry_service_client_now() noexcept;

// Service status & user-controlled install/uninstall (requires UAC when not already elevated)
[[nodiscard]] bool is_telemetry_service_installed() noexcept;
[[nodiscard]] bool is_telemetry_service_running() noexcept;
[[nodiscard]] TelemetryEtwState query_telemetry_service_etw_state() noexcept;
ProcessActionResult set_telemetry_service_direct(bool enable, const wchar_t* target_exe = nullptr);

// Mutually exclusive permanent privilege mode (Off / Background Telemetry Service / Silent Admin Task)
enum class PermanentAdminMode : uint8_t {
    Off = 0,
    TelemetryService = 1,
    SilentAdmin = 2,
};

ProcessActionResult set_permanent_admin_mode_direct(PermanentAdminMode mode);
ProcessActionResult set_permanent_admin_mode(PermanentAdminMode mode, HWND owner);

// Shared protected-directory staging (%ProgramFiles%\HyperTask\HyperTask.exe) for elevated services/tasks
bool stage_protected_permanent_exe(std::wstring& out_path);
void cleanup_protected_permanent_exe_if_unused() noexcept;

// Internal hooks supplied by system_info.cpp so the service reuses the exact same ETW engine
bool start_shared_etw_monitor() noexcept;
bool is_shared_etw_monitor_alive() noexcept;
void flush_shared_etw_monitor() noexcept;
void poll_shared_etw_monitor(std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                             std::unordered_map<uint32_t, uint64_t>& out_disk_bps);
void stop_shared_etw_monitor() noexcept;

} // namespace ht::core
