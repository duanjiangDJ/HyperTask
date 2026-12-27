#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <psapi.h>

#include "nt_engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace ht::core {
namespace {

using NTSTATUS = LONG;
constexpr NTSTATUS kStatusSuccess = 0x00000000L;
constexpr NTSTATUS kStatusInfoLengthMismatch = static_cast<NTSTATUS>(0xC0000004L);

constexpr ULONG kSystemPerformanceInformation = 2;
constexpr ULONG kSystemProcessInformation = 5;
constexpr ULONG kSystemProcessorPerformanceInformation = 8;
constexpr ULONG kSystemBasicProcessInformation = 252;

using FnNtQuerySystemInformation = NTSTATUS(NTAPI*)(
    ULONG SystemInformationClass,
    PVOID SystemInformation,
    ULONG SystemInformationLength,
    PULONG ReturnLength);

struct HT_UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
};
static_assert(sizeof(HT_UNICODE_STRING) == (sizeof(void*) == 8 ? 16 : 8));

struct HT_CLIENT_ID {
    uintptr_t UniqueProcess;
    uintptr_t UniqueThread;
};
static_assert(sizeof(HT_CLIENT_ID) == 2 * sizeof(void*));

struct HT_SYSTEM_THREAD_INFORMATION {
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER CreateTime;
    ULONG WaitTime;
    PVOID StartAddress;
    HT_CLIENT_ID ClientId;
    LONG Priority;
    LONG BasePriority;
    ULONG ContextSwitches;
    ULONG ThreadState;
    ULONG WaitReason;
};
static_assert(sizeof(HT_SYSTEM_THREAD_INFORMATION) == (sizeof(void*) == 8 ? 80 : 64));

struct HT_SYSTEM_PROCESS_INFORMATION {
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
    ULONG HardFaultCount;
    ULONG NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER KernelTime;
    HT_UNICODE_STRING ImageName;
    LONG BasePriority;
    uintptr_t UniqueProcessId;
    uintptr_t InheritedFromUniqueProcessId;
    ULONG HandleCount;
    ULONG SessionId;
    uintptr_t UniqueProcessKey;
    SIZE_T PeakVirtualSize;
    SIZE_T VirtualSize;
    ULONG PageFaultCount;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    SIZE_T QuotaPeakPagedPoolUsage;
    SIZE_T QuotaPagedPoolUsage;
    SIZE_T QuotaPeakNonPagedPoolUsage;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
    SIZE_T PrivatePageCount;
    LARGE_INTEGER ReadOperationCount;
    LARGE_INTEGER WriteOperationCount;
    LARGE_INTEGER OtherOperationCount;
    LARGE_INTEGER ReadTransferCount;
    LARGE_INTEGER WriteTransferCount;
    LARGE_INTEGER OtherTransferCount;
};
static_assert(sizeof(HT_SYSTEM_PROCESS_INFORMATION) == (sizeof(void*) == 8 ? 256 : 184));

struct HT_SYSTEM_BASIC_PROCESS_INFORMATION {
    ULONG NextEntryOffset;
    uintptr_t UniqueProcessId;
    uintptr_t InheritedFromUniqueProcessId;
    uint64_t SequenceNumber;
    HT_UNICODE_STRING ImageName;
};
static_assert(sizeof(HT_SYSTEM_BASIC_PROCESS_INFORMATION) == (sizeof(void*) == 8 ? 48 : 32));

struct HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
    ULONG Pad;
};
static_assert(sizeof(HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION) == 48);

struct PidPrevEntry {
    uint32_t pid = 0;
    uint32_t gen = 0;
    uint64_t create_time_100ns = 0;
    uint64_t cpu_time_100ns = 0;
    uint64_t read_bytes = 0;
    uint64_t write_bytes = 0;
};

// Compact 2048-slot open-addressing map (80 KB each -> half the RAM of 4096 slots, still O(1) for <1400 procs)
class FlatPidMap {
public:
    static constexpr size_t kSlots = 1024;
    static constexpr size_t kMask = kSlots - 1;

    FlatPidMap() : slots_(kSlots) {}

    [[nodiscard]] const PidPrevEntry* find(uint32_t pid, uint64_t create_time, uint32_t expected_gen) const noexcept {
        size_t idx = hash_pid(pid) & kMask;
        for (size_t probe = 0; probe < 64; ++probe) {
            const auto& e = slots_[idx];
            if (e.gen != expected_gen) return nullptr;
            if (e.pid == pid && e.create_time_100ns == create_time) return &e;
            idx = (idx + 1) & kMask;
        }
        return nullptr;
    }

    void insert(const PidPrevEntry& entry) noexcept {
        size_t idx = hash_pid(entry.pid) & kMask;
        for (size_t probe = 0; probe < 64; ++probe) {
            auto& e = slots_[idx];
            if (e.gen != entry.gen || (e.pid == entry.pid && e.create_time_100ns == entry.create_time_100ns)) {
                e = entry;
                return;
            }
            idx = (idx + 1) & kMask;
        }
    }

private:
    static constexpr size_t hash_pid(uint32_t x) noexcept {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return static_cast<size_t>(x);
    }

    std::vector<PidPrevEntry> slots_;
};

uint8_t utf16_to_utf8_inline(const wchar_t* src, size_t wchar_len, char* dst, size_t dst_cap) noexcept {
    if (!src || wchar_len == 0 || dst_cap <= 1) {
        if (dst && dst_cap > 0) dst[0] = '\0';
        return 0;
    }
    size_t out = 0;
    const size_t limit = dst_cap - 1;
    for (size_t i = 0; i < wchar_len && out < limit; ++i) {
        const uint32_t ch = static_cast<uint16_t>(src[i]);
        if (ch < 0x80u) {
            dst[out++] = static_cast<char>(ch);
        } else if (ch < 0x800u) {
            if (out + 2 > limit) break;
            dst[out++] = static_cast<char>(0xC0u | (ch >> 6));
            dst[out++] = static_cast<char>(0x80u | (ch & 0x3Fu));
        } else {
            if (out + 3 > limit) break;
            dst[out++] = static_cast<char>(0xE0u | (ch >> 12));
            dst[out++] = static_cast<char>(0x80u | ((ch >> 6) & 0x3Fu));
            dst[out++] = static_cast<char>(0x80u | (ch & 0x3Fu));
        }
    }
    dst[out] = '\0';
    return static_cast<uint8_t>(out);
}

uint8_t copy_ascii_inline(const char* src, char* dst, size_t dst_cap) noexcept {
    size_t i = 0;
    while (src[i] && i + 1 < dst_cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
    return static_cast<uint8_t>(i);
}

} // namespace

struct NtEngine::Impl {
    FnNtQuerySystemInformation nt_query_sys_info = nullptr;
    uint32_t logical_cores = 1;
    uint32_t self_pid = 0;
    double qpc_freq_us = 1.0;

    // Lean pre-allocated buffers (minimized RAM while avoiding steady-state reallocs)
    std::vector<std::byte> proc_buf;
    std::vector<std::byte> basic_buf;
    bool basic_252_probed = false;
    bool supports_basic_252 = false;
    uint64_t hybrid_tick_counter = 0;
    std::vector<HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> cpu_cur;
    // 24-slot zero-alloc rolling baseline ring (>=350ms integration window) eliminates 15.6ms kernel-tick
    // quantization (0%/50%/100% stepping) when holding F5 at ~30Hz repeat rate!
    static constexpr size_t kCpuRingCap = 10;
    struct CpuRawSnap {
        uint64_t qpc_us = 0;
        std::vector<HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> cores;
    };
    std::array<CpuRawSnap, kCpuRingCap> cpu_ring_{};
    size_t cpu_ring_head_ = 0;
    size_t cpu_ring_count_ = 0;

    // Reused scratch for sample_fast_tick (member-owned, no thread_local bloat)
    std::vector<ProcessRecord> fast_prev_cache;
    std::array<int32_t, 2048> fast_hash{};

    // 4-slot staggered anchor ring for per-process CPU% & Disk I/O B/s:
    // commits a fresh anchor at most every 200ms, always selects a baseline aged >=350ms (falling back to oldest on startup)
    // -> eliminates 0% dropout & 0%/50%/100% quantization under rapid 30Hz F5 refresh with ZERO steady-state heap allocs!
    static constexpr size_t kPidAnchorCap = 4;
    struct PidAnchor {
        FlatPidMap map;
        uint64_t qpc_us = 0;
        uint32_t gen = 0;
    };
    std::array<PidAnchor, kPidAnchorCap> pid_anchors_;
    size_t pid_anchor_head_ = 0;
    size_t pid_anchor_count_ = 0;
    uint32_t map_gen = 1;

    // 24-slot zero-alloc rolling baseline rings (>=350ms integration window) for System Disk & Network rates
    // eliminate sawtooth spikes and micro-interval quantization under rapid F5 refresh!
    static constexpr size_t kIoRingCap = 10;
    struct PairRawSnap {
        uint64_t qpc_us = 0;
        uint64_t a = 0;
        uint64_t b = 0;
        uint64_t sig = 0;
    };
    std::array<PairRawSnap, kIoRingCap> disk_io_ring_{};
    size_t disk_io_head_ = 0;
    size_t disk_io_count_ = 0;
    std::array<PairRawSnap, kIoRingCap> net_ring_{};
    size_t net_head_ = 0;
    size_t net_count_ = 0;

    uint64_t last_sys_qpc_us = 0;
    uint64_t last_proc_qpc_us = 0;
    std::vector<NET_LUID> active_nic_luids;
    uint64_t nic_refresh_tick = 0;
    SRWLOCK eco_lock = SRWLOCK_INIT;
    std::unordered_set<uint32_t> eco_pids;

    uint64_t seq = 0;

    Impl() {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        qpc_freq_us = static_cast<double>(freq.QuadPart) / 1'000'000.0;

        DWORD total_procs = 0;
        using FnGetActiveProcCount = DWORD(WINAPI*)(WORD);
        if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll")) {
            auto p_cnt = reinterpret_cast<FnGetActiveProcCount>(
                reinterpret_cast<void*>(GetProcAddress(k32, "GetActiveProcessorCount")));
            if (p_cnt) total_procs = p_cnt(0xFFFFu /* ALL_PROCESSOR_GROUPS */);
        }
        if (total_procs == 0) {
            SYSTEM_INFO si{};
            GetSystemInfo(&si);
            total_procs = si.dwNumberOfProcessors;
        }
        logical_cores = std::clamp<uint32_t>(total_procs, 1, static_cast<uint32_t>(kMaxCores));
        self_pid = GetCurrentProcessId();

        if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
            nt_query_sys_info = reinterpret_cast<FnNtQuerySystemInformation>(
                reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQuerySystemInformation")));
        }

        // Compact pre-sizing: ~224 KiB for Class 5 (auto-grows only if needed); basic_buf is lazy-allocated on demand!
        proc_buf.resize(224 * 1024);
        cpu_cur.resize(logical_cores);
        for (auto& slot : cpu_ring_) {
            slot.qpc_us = 0;
            slot.cores.resize(logical_cores);
        }
        active_nic_luids.reserve(8);
        refresh_nic_list();
    }

    void refresh_nic_list() noexcept {
        active_nic_luids.clear();
        PMIB_IF_TABLE2 table = nullptr;
        if (GetIfTable2(&table) != NO_ERROR || !table) return;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const auto& row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp) continue;
            if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
            if (row.InterfaceAndOperStatusFlags.FilterInterface) continue;
            if (!row.InterfaceAndOperStatusFlags.HardwareInterface) continue;
            active_nic_luids.push_back(row.InterfaceLuid);
        }
        FreeMibTable(table);
        nic_refresh_tick = GetTickCount64();
    }

    uint64_t now_us() const noexcept {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / qpc_freq_us);
    }

    bool query_processes_raw(ULONG& out_len, uint64_t& alloc_count) noexcept {
        if (!nt_query_sys_info) return false;
        for (int attempt = 0; attempt < 4; ++attempt) {
            ULONG ret_len = 0;
            const NTSTATUS st = nt_query_sys_info(
                kSystemProcessInformation,
                proc_buf.data(),
                static_cast<ULONG>(proc_buf.size()),
                &ret_len);
            if (st == kStatusSuccess) {
                out_len = ret_len;
                return true;
            }
            if (st == kStatusInfoLengthMismatch) {
                const size_t new_size = std::max<size_t>(proc_buf.size() + 262144, static_cast<size_t>(ret_len) + 65536);
                proc_buf.resize(new_size);
                ++alloc_count;
                continue;
            }
            return false;
        }
        return false;
    }

    bool query_basic_processes_raw(ULONG& out_len, uint64_t& alloc_count) noexcept {
        if (!nt_query_sys_info) return false;
        if (!basic_252_probed) {
            basic_252_probed = true;
            if (basic_buf.size() < 48 * 1024) {
                basic_buf.resize(48 * 1024);
                ++alloc_count;
            }
            ULONG probe_len = 0;
            const NTSTATUS st = nt_query_sys_info(
                kSystemBasicProcessInformation,
                basic_buf.data(),
                static_cast<ULONG>(basic_buf.size()),
                &probe_len);
            supports_basic_252 = (st == kStatusSuccess && probe_len >= sizeof(HT_SYSTEM_BASIC_PROCESS_INFORMATION));
        }
        if (!supports_basic_252) return false;
        for (int attempt = 0; attempt < 3; ++attempt) {
            ULONG ret_len = 0;
            const NTSTATUS st = nt_query_sys_info(
                kSystemBasicProcessInformation,
                basic_buf.data(),
                static_cast<ULONG>(basic_buf.size()),
                &ret_len);
            if (st == kStatusSuccess) {
                out_len = ret_len;
                return true;
            }
            if (st == kStatusInfoLengthMismatch) {
                const size_t new_size = std::max<size_t>(basic_buf.size() * 2, static_cast<size_t>(ret_len) + 16384);
                basic_buf.resize(new_size);
                ++alloc_count;
                continue;
            }
            supports_basic_252 = false;
            return false;
        }
        return false;
    }

    void sample_cpu(SystemTelemetry& sys) noexcept {
        sys.logical_cores = logical_cores;
        if (!nt_query_sys_info) return;

        ULONG ret_len = 0;
        const NTSTATUS st = nt_query_sys_info(
            kSystemProcessorPerformanceInformation,
            cpu_cur.data(),
            static_cast<ULONG>(cpu_cur.size() * sizeof(HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION)),
            &ret_len);
        if (st != kStatusSuccess) return;

        const uint32_t count = std::min<uint32_t>(
            logical_cores,
            static_cast<uint32_t>(ret_len / sizeof(HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION)));

        const uint64_t now_t = now_us();
        if (cpu_ring_count_ == 0 ||
            now_t < cpu_ring_[cpu_ring_head_].qpc_us ||
            (now_t - cpu_ring_[cpu_ring_head_].qpc_us) > 30'000'000ULL) {
            cpu_ring_[0].qpc_us = now_t;
            std::memcpy(cpu_ring_[0].cores.data(), cpu_cur.data(), count * sizeof(HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION));
            cpu_ring_head_ = 0;
            cpu_ring_count_ = 1;
            sys.total_cpu_percent = 0.0f;
            sys.kernel_cpu_percent = 0.0f;
            sys.user_cpu_percent = 0.0f;
            for (uint32_t i = 0; i < count; ++i) sys.core_cpu_percent[i] = 0.0f;
            return;
        }

        // Pick the newest historical snapshot at least 350 ms old (~22+ kernel clock ticks -> smooth <5% resolution),
        // falling back to the oldest snapshot during the first 350 ms after startup so Wave 1 (~45 ms) still works!
        constexpr uint64_t kMinCpuWindowUs = 350'000ULL;
        size_t ref_idx = (cpu_ring_head_ + kCpuRingCap - (cpu_ring_count_ - 1)) % kCpuRingCap; // oldest
        for (size_t back = 0; back < cpu_ring_count_; ++back) {
            const size_t idx = (cpu_ring_head_ + kCpuRingCap - back) % kCpuRingCap;
            if (now_t >= cpu_ring_[idx].qpc_us && (now_t - cpu_ring_[idx].qpc_us) >= kMinCpuWindowUs) {
                ref_idx = idx;
                break;
            }
        }
        const auto& cpu_ref = cpu_ring_[ref_idx].cores;

        double sum_total = 0.0;
        double sum_kernel = 0.0;
        double sum_user = 0.0;

        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t d_idle = (cpu_cur[i].IdleTime.QuadPart >= cpu_ref[i].IdleTime.QuadPart)
                                        ? static_cast<uint64_t>(cpu_cur[i].IdleTime.QuadPart - cpu_ref[i].IdleTime.QuadPart) : 0ULL;
            const uint64_t d_kern_incl_idle = (cpu_cur[i].KernelTime.QuadPart >= cpu_ref[i].KernelTime.QuadPart)
                                                  ? static_cast<uint64_t>(cpu_cur[i].KernelTime.QuadPart - cpu_ref[i].KernelTime.QuadPart) : 0ULL;
            const uint64_t d_user = (cpu_cur[i].UserTime.QuadPart >= cpu_ref[i].UserTime.QuadPart)
                                        ? static_cast<uint64_t>(cpu_cur[i].UserTime.QuadPart - cpu_ref[i].UserTime.QuadPart) : 0ULL;
            const uint64_t d_kern = (d_kern_incl_idle > d_idle) ? (d_kern_incl_idle - d_idle) : 0ULL;
            const uint64_t d_sys = d_kern_incl_idle + d_user;

            if (d_sys > 0) {
                const double busy = static_cast<double>(d_kern + d_user) / static_cast<double>(d_sys) * 100.0;
                const double kpct = static_cast<double>(d_kern) / static_cast<double>(d_sys) * 100.0;
                const double upct = static_cast<double>(d_user) / static_cast<double>(d_sys) * 100.0;
                sys.core_cpu_percent[i] = static_cast<float>(std::clamp(busy, 0.0, 100.0));
                sum_total += std::clamp(busy, 0.0, 100.0);
                sum_kernel += std::clamp(kpct, 0.0, 100.0);
                sum_user += std::clamp(upct, 0.0, 100.0);
            } else {
                sys.core_cpu_percent[i] = 0.0f;
            }
        }

        if (count > 0) {
            sys.total_cpu_percent = static_cast<float>(sum_total / static_cast<double>(count));
            sys.kernel_cpu_percent = static_cast<float>(sum_kernel / static_cast<double>(count));
            sys.user_cpu_percent = static_cast<float>(sum_user / static_cast<double>(count));
        }

        cpu_ring_head_ = (cpu_ring_head_ + 1) % kCpuRingCap;
        cpu_ring_[cpu_ring_head_].qpc_us = now_t;
        std::memcpy(cpu_ring_[cpu_ring_head_].cores.data(), cpu_cur.data(), count * sizeof(HT_SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION));
        if (cpu_ring_count_ < kCpuRingCap) ++cpu_ring_count_;
    }

    void sample_memory(SystemTelemetry& sys) noexcept {
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            sys.mem_total_bytes = ms.ullTotalPhys;
            sys.mem_available_bytes = ms.ullAvailPhys;
            sys.mem_used_bytes = (ms.ullTotalPhys >= ms.ullAvailPhys) ? (ms.ullTotalPhys - ms.ullAvailPhys) : 0ULL;
            sys.mem_load_percent = static_cast<float>(std::clamp(
                (ms.ullTotalPhys > 0)
                    ? (static_cast<double>(sys.mem_used_bytes) / static_cast<double>(ms.ullTotalPhys) * 100.0)
                    : static_cast<double>(ms.dwMemoryLoad),
                0.0, 100.0));
        }

        PERFORMANCE_INFORMATION pi{};
        pi.cb = sizeof(pi);
        if (GetPerformanceInfo(&pi, sizeof(pi))) {
            const uint64_t ps = static_cast<uint64_t>(pi.PageSize);
            sys.mem_commit_used_bytes = static_cast<uint64_t>(pi.CommitTotal) * ps;
            sys.mem_commit_limit_bytes = static_cast<uint64_t>(pi.CommitLimit) * ps;
            sys.mem_cached_bytes = static_cast<uint64_t>(pi.SystemCache) * ps;
            sys.mem_paged_pool_bytes = static_cast<uint64_t>(pi.KernelPaged) * ps;
            sys.mem_nonpaged_pool_bytes = static_cast<uint64_t>(pi.KernelNonpaged) * ps;
            sys.process_count = static_cast<uint32_t>(pi.ProcessCount);
            sys.thread_count = static_cast<uint32_t>(pi.ThreadCount);
            sys.handle_count = static_cast<uint32_t>(pi.HandleCount);
        }

        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
            sys.self_working_set_bytes = pmc.WorkingSetSize;
            sys.self_private_bytes = pmc.PrivateUsage;
        }
    }

    static size_t pick_rolling_ref(const std::array<PairRawSnap, kIoRingCap>& ring,
                                   size_t head, size_t count, uint64_t now_t, uint64_t min_window_us) noexcept {
        size_t ref_idx = (head + kIoRingCap - (count - 1)) % kIoRingCap; // oldest fallback on startup
        for (size_t back = 0; back < count; ++back) {
            const size_t idx = (head + kIoRingCap - back) % kIoRingCap;
            if (now_t >= ring[idx].qpc_us && (now_t - ring[idx].qpc_us) >= min_window_us) {
                ref_idx = idx;
                break;
            }
        }
        return ref_idx;
    }

    void sample_disk_io_fast(SystemTelemetry& sys) noexcept {
        if (!nt_query_sys_info) return;
        // SYSTEM_PERFORMANCE_INFORMATION begins with:
        //   [0] IdleProcessTime (8 bytes)
        //   [1] IoReadTransferCount (8 bytes)
        //   [2] IoWriteTransferCount (8 bytes)
        // Total struct size on Win10/11 x64 is ~344 bytes; pass 512 bytes aligned buffer.
        alignas(8) uint64_t perf_buf[64]{};
        ULONG ret_len = 0;
        const NTSTATUS st = nt_query_sys_info(kSystemPerformanceInformation, perf_buf, sizeof(perf_buf), &ret_len);
        if (st == kStatusSuccess && ret_len >= 24) {
            const uint64_t now_t = now_us();
            const uint64_t cur_r = perf_buf[1];
            const uint64_t cur_w = perf_buf[2];
            if (disk_io_count_ == 0) {
                disk_io_ring_[0] = PairRawSnap{now_t, cur_r, cur_w};
                disk_io_head_ = 0;
                disk_io_count_ = 1;
                return;
            }

            constexpr uint64_t kMinDiskWindowUs = 350'000ULL;
            constexpr uint64_t kMaxDiskBps = 100'000'000'000ULL; // 100 GB/s sanity ceiling
            const size_t ref_idx = pick_rolling_ref(disk_io_ring_, disk_io_head_, disk_io_count_, now_t, kMinDiskWindowUs);
            const auto& ref = disk_io_ring_[ref_idx];
            const double win_sec = (now_t > ref.qpc_us) ? static_cast<double>(now_t - ref.qpc_us) / 1'000'000.0 : 0.0;
            if (win_sec > 0.005 && win_sec < 30.0) {
                const uint64_t dr = (cur_r >= ref.a) ? (cur_r - ref.a) : 0ULL;
                const uint64_t dw = (cur_w >= ref.b) ? (cur_w - ref.b) : 0ULL;
                const uint64_t rbps = static_cast<uint64_t>(static_cast<double>(dr) / win_sec);
                const uint64_t wbps = static_cast<uint64_t>(static_cast<double>(dw) / win_sec);
                if (rbps > kMaxDiskBps || wbps > kMaxDiskBps) {
                    sys.disk_read_bps = 0;
                    sys.disk_write_bps = 0;
                    disk_io_ring_[0] = PairRawSnap{now_t, cur_r, cur_w, 0};
                    disk_io_head_ = 0;
                    disk_io_count_ = 1;
                    return;
                }
                sys.disk_read_bps = rbps;
                sys.disk_write_bps = wbps;
            } else {
                // Backward clock or huge suspend gap: re-anchor cleanly with zero spike
                sys.disk_read_bps = 0;
                sys.disk_write_bps = 0;
                disk_io_ring_[0] = PairRawSnap{now_t, cur_r, cur_w, 0};
                disk_io_head_ = 0;
                disk_io_count_ = 1;
                return;
            }

            disk_io_head_ = (disk_io_head_ + 1) % kIoRingCap;
            disk_io_ring_[disk_io_head_] = PairRawSnap{now_t, cur_r, cur_w};
            if (disk_io_count_ < kIoRingCap) ++disk_io_count_;
        }
    }

    void sample_network(SystemTelemetry& sys) noexcept {
        const uint64_t now_ms = GetTickCount64();
        if (now_ms - nic_refresh_tick > 30000ULL) {
            refresh_nic_list();
        }

        uint64_t total_rx = 0;
        uint64_t total_tx = 0;
        uint64_t total_link_bytes_sec = 0;
        uint64_t nic_sig = 14695981039346656037ULL;
        for (const auto& luid : active_nic_luids) {
            MIB_IF_ROW2 row{};
            row.InterfaceLuid = luid;
            if (GetIfEntry2(&row) == NO_ERROR && row.OperStatus == IfOperStatusUp) {
                total_rx += row.InOctets;
                total_tx += row.OutOctets;
                total_link_bytes_sec += std::max(row.ReceiveLinkSpeed, row.TransmitLinkSpeed) / 8ULL;
                nic_sig ^= static_cast<uint64_t>(luid.Value);
                nic_sig *= 1099511628211ULL;
            }
        }

        sys.net_total_rx_bytes = total_rx;
        sys.net_total_tx_bytes = total_tx;

        const uint64_t now_t = now_us();
        if (net_count_ == 0) {
            net_ring_[0] = PairRawSnap{now_t, total_rx, total_tx, nic_sig};
            net_head_ = 0;
            net_count_ = 1;
            return;
        }

        constexpr uint64_t kMinNetWindowUs = 350'000ULL;
        const size_t ref_idx = pick_rolling_ref(net_ring_, net_head_, net_count_, now_t, kMinNetWindowUs);
        const auto& ref = net_ring_[ref_idx];
        const double win_sec = (now_t > ref.qpc_us) ? static_cast<double>(now_t - ref.qpc_us) / 1'000'000.0 : 0.0;
        const uint64_t max_net_bps = std::max<uint64_t>(total_link_bytes_sec * 2ULL, 12'500'000'000ULL);
        if (nic_sig == ref.sig && win_sec > 0.005 && win_sec < 30.0) {
            const uint64_t drx = (total_rx >= ref.a) ? (total_rx - ref.a) : 0ULL;
            const uint64_t dtx = (total_tx >= ref.b) ? (total_tx - ref.b) : 0ULL;
            const uint64_t rbps = static_cast<uint64_t>(static_cast<double>(drx) / win_sec);
            const uint64_t tbps = static_cast<uint64_t>(static_cast<double>(dtx) / win_sec);
            if (rbps > max_net_bps || tbps > max_net_bps) {
                sys.net_recv_bps = 0;
                sys.net_send_bps = 0;
                net_ring_[0] = PairRawSnap{now_t, total_rx, total_tx, nic_sig};
                net_head_ = 0;
                net_count_ = 1;
                return;
            }
            sys.net_recv_bps = rbps;
            sys.net_send_bps = tbps;
        } else {
            // NIC set changed, backward clock, or huge suspend gap: re-anchor cleanly with zero spike
            sys.net_recv_bps = 0;
            sys.net_send_bps = 0;
            net_ring_[0] = PairRawSnap{now_t, total_rx, total_tx, nic_sig};
            net_head_ = 0;
            net_count_ = 1;
            return;
        }

        net_head_ = (net_head_ + 1) % kIoRingCap;
        net_ring_[net_head_] = PairRawSnap{now_t, total_rx, total_tx, nic_sig};
        if (net_count_ < kIoRingCap) ++net_count_;
    }
};

NtEngine::NtEngine() : impl_(std::make_unique<Impl>()) {}
NtEngine::~NtEngine() = default;

uint32_t NtEngine::logical_cores() const noexcept {
    return impl_->logical_cores;
}

void NtEngine::reset_baselines() noexcept {
    impl_->cpu_ring_head_ = 0;
    impl_->cpu_ring_count_ = 0;
    impl_->disk_io_head_ = 0;
    impl_->disk_io_count_ = 0;
    impl_->net_head_ = 0;
    impl_->net_count_ = 0;
    impl_->pid_anchor_head_ = 0;
    impl_->pid_anchor_count_ = 0;
    impl_->last_sys_qpc_us = 0;
    impl_->last_proc_qpc_us = 0;
}

void NtEngine::mark_efficiency_pid(uint32_t pid, bool enabled) noexcept {
    AcquireSRWLockExclusive(&impl_->eco_lock);
    if (enabled) impl_->eco_pids.insert(pid);
    else impl_->eco_pids.erase(pid);
    ReleaseSRWLockExclusive(&impl_->eco_lock);
}

void NtEngine::trim_self_working_set() noexcept {
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

bool NtEngine::sample_system_only(SystemSnapshot& out, bool skip_net) noexcept {
    const uint64_t t0 = impl_->now_us();
    const double dt_sec = (impl_->last_sys_qpc_us > 0 && t0 > impl_->last_sys_qpc_us)
                              ? static_cast<double>(t0 - impl_->last_sys_qpc_us) / 1'000'000.0
                              : 0.0;
    impl_->last_sys_qpc_us = t0;

    SystemTelemetry& sys = out.sys;
    sys.timestamp_us = t0;
    sys.delta_seconds = dt_sec;
    sys.uptime_seconds = GetTickCount64() / 1000ULL;

    impl_->sample_cpu(sys);
    impl_->sample_memory(sys);
    impl_->sample_disk_io_fast(sys);
    if (!skip_net) impl_->sample_network(sys);
    sys.heap_allocs_per_tick = 0;

    const uint64_t t1 = impl_->now_us();
    sys.sample_duration_us = static_cast<double>(t1 >= t0 ? (t1 - t0) : 0ULL);

    out.sequence = ++impl_->seq;
    out.cpu_history.push(sys.total_cpu_percent);
    out.kernel_history.push(sys.kernel_cpu_percent);
    out.mem_history.push(sys.mem_load_percent);
    out.disk_mbps_history.push(static_cast<float>(static_cast<double>(sys.disk_read_bps + sys.disk_write_bps) / (1024.0 * 1024.0)));
    if (!skip_net) {
        out.net_mbps_history.push(static_cast<float>(static_cast<double>(sys.net_recv_bps + sys.net_send_bps) / (1024.0 * 1024.0)));
    }
    return true;
}

bool NtEngine::sample_fast_tick(SystemSnapshot& out) noexcept {
    const uint64_t t0 = impl_->now_us();
    uint64_t allocs = 0;
    if (out.processes.capacity() < 640) {
        out.processes.reserve(640);
        ++allocs;
    }

    const double dt_sec = (impl_->last_sys_qpc_us > 0 && t0 > impl_->last_sys_qpc_us)
                              ? static_cast<double>(t0 - impl_->last_sys_qpc_us) / 1'000'000.0
                              : 0.0;
    impl_->last_sys_qpc_us = t0;

    ULONG ret_len = 0;
    if (!impl_->query_basic_processes_raw(ret_len, allocs)) {
        return sample(out);
    }

    SystemTelemetry& sys = out.sys;
    sys.timestamp_us = t0;
    sys.delta_seconds = dt_sec;
    sys.uptime_seconds = GetTickCount64() / 1000ULL;

    impl_->sample_cpu(sys);
    impl_->sample_memory(sys);
    impl_->sample_disk_io_fast(sys);
    impl_->sample_network(sys);

    impl_->fast_hash.fill(-1);
    impl_->fast_prev_cache.swap(out.processes);
    for (size_t i = 0; i < impl_->fast_prev_cache.size(); ++i) {
        uint32_t x = impl_->fast_prev_cache[i].pid;
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
        size_t slot = x & 2047u;
        for (size_t probe = 0; probe < 32; ++probe) {
            if (impl_->fast_hash[slot] == -1) {
                impl_->fast_hash[slot] = static_cast<int32_t>(i);
                break;
            }
            slot = (slot + 1u) & 2047u;
        }
    }

    out.processes.clear();
    const auto* base = impl_->basic_buf.data();
    const size_t limit = std::min<size_t>(ret_len, impl_->basic_buf.size());
    size_t offset = 0;

    while (offset + sizeof(HT_SYSTEM_BASIC_PROCESS_INFORMATION) <= limit) {
        const auto* bp = reinterpret_cast<const HT_SYSTEM_BASIC_PROCESS_INFORMATION*>(base + offset);
        const uint32_t pid = static_cast<uint32_t>(bp->UniqueProcessId);

        ProcessRecord rec{};
        bool reused = false;
        uint32_t x = pid;
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
        size_t slot = x & 2047u;
        for (size_t probe = 0; probe < 32; ++probe) {
            const int32_t idx = impl_->fast_hash[slot];
            if (idx == -1) break;
            if (impl_->fast_prev_cache[static_cast<size_t>(idx)].pid == pid) {
                rec = impl_->fast_prev_cache[static_cast<size_t>(idx)];
                reused = true;
                break;
            }
            slot = (slot + 1u) & 2047u;
        }

        if (!reused) {
            rec.pid = pid;
            rec.parent_pid = static_cast<uint32_t>(bp->InheritedFromUniqueProcessId);
            rec.status = (pid == 0 || pid == 4) ? ProcessStatus::System : ProcessStatus::Running;
            if (pid == 0 && (!bp->ImageName.Buffer || bp->ImageName.Length == 0)) {
                rec.name_len = copy_ascii_inline("System Idle Process", rec.name, kMaxNameLen);
            } else if (bp->ImageName.Buffer && bp->ImageName.Length > 0) {
                rec.name_len = utf16_to_utf8_inline(bp->ImageName.Buffer, bp->ImageName.Length / sizeof(wchar_t), rec.name, kMaxNameLen);
            } else {
                rec.name_len = copy_ascii_inline("System", rec.name, kMaxNameLen);
            }
        }
        {
            AcquireSRWLockShared(&impl_->eco_lock);
            const bool is_eco = (impl_->eco_pids.find(pid) != impl_->eco_pids.end());
            ReleaseSRWLockShared(&impl_->eco_lock);
            if (is_eco && rec.status != ProcessStatus::Suspended) {
                rec.status = ProcessStatus::Efficiency;
            }
        }

        if (out.processes.size() == out.processes.capacity()) ++allocs;
        out.processes.push_back(rec);

        if (bp->NextEntryOffset == 0) break;
        offset += bp->NextEntryOffset;
    }

    sys.process_count = static_cast<uint32_t>(out.processes.size());
    sys.heap_allocs_per_tick = allocs;

    const uint64_t t1 = impl_->now_us();
    sys.sample_duration_us = static_cast<double>(t1 >= t0 ? (t1 - t0) : 0ULL);

    out.sequence = ++impl_->seq;
    out.cpu_history.push(sys.total_cpu_percent);
    out.kernel_history.push(sys.kernel_cpu_percent);
    out.mem_history.push(sys.mem_load_percent);
    out.disk_mbps_history.push(static_cast<float>(static_cast<double>(sys.disk_read_bps + sys.disk_write_bps) / (1024.0 * 1024.0)));
    out.net_mbps_history.push(static_cast<float>(static_cast<double>(sys.net_recv_bps + sys.net_send_bps) / (1024.0 * 1024.0)));
    return true;
}

bool NtEngine::sample_hybrid(SystemSnapshot& out, bool skip_net) noexcept {
    // Unified synchronized tick: samples hardware CPU/RAM/Net and process deltas at the exact same instant
    // so hardware totals and per-process CPU% stay 100% locked together and match Windows Task Manager.
    return sample(out, skip_net);
}

bool NtEngine::sample(SystemSnapshot& out, bool skip_net) noexcept {
    const uint64_t t0 = impl_->now_us();
    uint64_t allocs = 0;

    if (out.processes.capacity() < 640) {
        out.processes.reserve(640);
        ++allocs;
    }

    const double proc_dt_sec = (impl_->last_proc_qpc_us > 0 && t0 > impl_->last_proc_qpc_us)
                                   ? static_cast<double>(t0 - impl_->last_proc_qpc_us) / 1'000'000.0
                                   : 0.0;
    impl_->last_sys_qpc_us = t0;
    impl_->last_proc_qpc_us = t0;

    ULONG ret_len = 0;
    if (!impl_->query_processes_raw(ret_len, allocs)) {
        return false;
    }

    SystemTelemetry& sys = out.sys;
    sys.timestamp_us = t0;
    sys.delta_seconds = proc_dt_sec;
    sys.uptime_seconds = GetTickCount64() / 1000ULL;

    impl_->sample_cpu(sys);
    impl_->sample_memory(sys);
    if (!skip_net) impl_->sample_network(sys);

    // Sleep / hibernation / clock jump guard for per-PID rolling anchors
    if (impl_->pid_anchor_count_ > 0) {
        const uint64_t head_t = impl_->pid_anchors_[impl_->pid_anchor_head_].qpc_us;
        if (t0 < head_t || (t0 - head_t) > 30'000'000ULL) {
            impl_->pid_anchor_head_ = 0;
            impl_->pid_anchor_count_ = 0;
        }
    }

    // Pick rolling baseline anchor aged >=350ms (falling back to oldest during initial startup <350ms)
    constexpr uint64_t kMinProcWindowUs = 350'000ULL;
    constexpr uint64_t kAnchorCommitUs = 200'000ULL;
    const Impl::PidAnchor* ref_anchor = nullptr;
    if (impl_->pid_anchor_count_ > 0) {
        size_t ref_idx = (impl_->pid_anchor_head_ + Impl::kPidAnchorCap - (impl_->pid_anchor_count_ - 1)) % Impl::kPidAnchorCap;
        for (size_t back = 0; back < impl_->pid_anchor_count_; ++back) {
            const size_t idx = (impl_->pid_anchor_head_ + Impl::kPidAnchorCap - back) % Impl::kPidAnchorCap;
            const auto& cand = impl_->pid_anchors_[idx];
            if (t0 >= cand.qpc_us && (t0 - cand.qpc_us) >= kMinProcWindowUs) {
                ref_idx = idx;
                break;
            }
        }
        ref_anchor = &impl_->pid_anchors_[ref_idx];
    }
    const double win_sec = (ref_anchor && t0 > ref_anchor->qpc_us)
                               ? static_cast<double>(t0 - ref_anchor->qpc_us) / 1'000'000.0
                               : 0.0;
    const double win_100ns = win_sec * 10'000'000.0;

    const bool commit_new_anchor =
        (impl_->pid_anchor_count_ == 0) ||
        (t0 >= impl_->pid_anchors_[impl_->pid_anchor_head_].qpc_us &&
         (t0 - impl_->pid_anchors_[impl_->pid_anchor_head_].qpc_us) >= kAnchorCommitUs);
    size_t next_anchor_idx = 0;
    uint32_t next_gen = impl_->map_gen;
    Impl::PidAnchor* dst_anchor = nullptr;
    if (commit_new_anchor) {
        next_anchor_idx = (impl_->pid_anchor_count_ == 0) ? 0 : ((impl_->pid_anchor_head_ + 1) % Impl::kPidAnchorCap);
        if (ref_anchor != &impl_->pid_anchors_[next_anchor_idx]) {
            next_gen = (impl_->map_gen >= 0xFFFFFFFEu) ? 1u : (impl_->map_gen + 1u);
            dst_anchor = &impl_->pid_anchors_[next_anchor_idx];
        }
    }

    out.processes.clear();

    uint32_t total_threads = 0;
    uint32_t total_handles = 0;
    uint64_t total_disk_read = 0;
    uint64_t total_disk_write = 0;
    float self_cpu = 0.0f;

    const auto* base = impl_->proc_buf.data();
    const size_t buf_limit = impl_->proc_buf.size();
    size_t offset = 0;

    while (offset + sizeof(HT_SYSTEM_PROCESS_INFORMATION) <= buf_limit) {
        const auto* spi = reinterpret_cast<const HT_SYSTEM_PROCESS_INFORMATION*>(base + offset);

        ProcessRecord rec{};
        rec.pid = static_cast<uint32_t>(spi->UniqueProcessId);
        rec.parent_pid = static_cast<uint32_t>(spi->InheritedFromUniqueProcessId);
        rec.session_id = spi->SessionId;
        rec.thread_count = spi->NumberOfThreads;
        rec.handle_count = spi->HandleCount;
        rec.base_priority = spi->BasePriority;

        rec.working_set_bytes = static_cast<uint64_t>(spi->WorkingSetSize);
        // Exact Win10/11 Task Manager "Memory (Active Private Working Set)" = SYSTEM_PROCESS_INFORMATION::WorkingSetPrivateSize
        rec.private_bytes = (spi->WorkingSetPrivateSize.QuadPart > 0)
                                ? static_cast<uint64_t>(spi->WorkingSetPrivateSize.QuadPart)
                                : ((rec.pid <= 4) ? rec.working_set_bytes : 0ULL);
        rec.commit_bytes = static_cast<uint64_t>(spi->PagefileUsage);
        rec.peak_working_set_bytes = static_cast<uint64_t>(spi->PeakWorkingSetSize);
        rec.total_cpu_time_100ns = static_cast<uint64_t>(spi->KernelTime.QuadPart + spi->UserTime.QuadPart);
        rec.create_time_100ns = static_cast<uint64_t>(spi->CreateTime.QuadPart);

        const uint64_t cur_read = spi->ReadTransferCount.QuadPart > 0
                                      ? static_cast<uint64_t>(spi->ReadTransferCount.QuadPart)
                                      : 0ULL;
        const uint64_t cur_write = spi->WriteTransferCount.QuadPart > 0
                                       ? static_cast<uint64_t>(spi->WriteTransferCount.QuadPart)
                                       : 0ULL;
        rec.io_read_total_bytes = cur_read;
        rec.io_write_total_bytes = cur_write;

        if (rec.pid == 0 && (!spi->ImageName.Buffer || spi->ImageName.Length == 0)) {
            rec.name_len = copy_ascii_inline("System Idle Process", rec.name, kMaxNameLen);
        } else if (spi->ImageName.Buffer && spi->ImageName.Length > 0) {
            rec.name_len = utf16_to_utf8_inline(
                spi->ImageName.Buffer, spi->ImageName.Length / sizeof(wchar_t), rec.name, kMaxNameLen);
        } else {
            rec.name_len = copy_ascii_inline("System", rec.name, kMaxNameLen);
        }

        constexpr uint64_t kMaxPidDiskBps = 100'000'000'000ULL; // 100 GB/s sanity ceiling
        if (ref_anchor && win_sec > 0.02 && win_sec < 30.0) {
            if (const auto* prev = ref_anchor->map.find(rec.pid, rec.create_time_100ns, ref_anchor->gen)) {
                if (rec.pid != 0 && rec.total_cpu_time_100ns >= prev->cpu_time_100ns && win_100ns > 1.0) {
                    const double dcpu = static_cast<double>(rec.total_cpu_time_100ns - prev->cpu_time_100ns);
                    const double pct = (dcpu / (win_100ns * static_cast<double>(impl_->logical_cores))) * 100.0;
                    rec.cpu_percent = static_cast<float>(std::clamp(pct, 0.0, 100.0));
                }
                if (cur_read >= prev->read_bytes) {
                    const uint64_t rbps = static_cast<uint64_t>(static_cast<double>(cur_read - prev->read_bytes) / win_sec);
                    rec.io_read_bps = (rbps <= kMaxPidDiskBps) ? rbps : 0ULL;
                }
                if (cur_write >= prev->write_bytes) {
                    const uint64_t wbps = static_cast<uint64_t>(static_cast<double>(cur_write - prev->write_bytes) / win_sec);
                    rec.io_write_bps = (wbps <= kMaxPidDiskBps) ? wbps : 0ULL;
                }
            }
        }

        if (dst_anchor) {
            dst_anchor->map.insert(PidPrevEntry{
                rec.pid, next_gen, rec.create_time_100ns, rec.total_cpu_time_100ns, cur_read, cur_write,
            });
        }

        bool all_suspended = (rec.pid > 4 && spi->NumberOfThreads > 0);
        const size_t threads_offset = offset + sizeof(HT_SYSTEM_PROCESS_INFORMATION);
        const size_t threads_bytes = static_cast<size_t>(spi->NumberOfThreads) * sizeof(HT_SYSTEM_THREAD_INFORMATION);
        if (all_suspended && threads_offset + threads_bytes <= buf_limit) {
            const auto* threads = reinterpret_cast<const HT_SYSTEM_THREAD_INFORMATION*>(base + threads_offset);
            for (ULONG t = 0; t < spi->NumberOfThreads; ++t) {
                if (threads[t].ThreadState != 5 || threads[t].WaitReason != 5) {
                    all_suspended = false;
                    break;
                }
            }
        } else {
            all_suspended = false;
        }

        bool is_eco_marked = false;
        {
            AcquireSRWLockShared(&impl_->eco_lock);
            is_eco_marked = (impl_->eco_pids.find(rec.pid) != impl_->eco_pids.end());
            ReleaseSRWLockShared(&impl_->eco_lock);
        }
        if (rec.pid == 0 || rec.pid == 4) {
            rec.status = ProcessStatus::System;
        } else if (all_suspended) {
            rec.status = ProcessStatus::Suspended;
        } else if (is_eco_marked || rec.base_priority <= 4) {
            rec.status = ProcessStatus::Efficiency;
        } else if (rec.cpu_percent >= 25.0f) {
            rec.status = ProcessStatus::HighUsage;
        } else {
            rec.status = ProcessStatus::Running;
        }

        if (rec.pid == impl_->self_pid) {
            self_cpu = rec.cpu_percent;
        }

        total_threads += rec.thread_count;
        total_handles += rec.handle_count;
        if (rec.pid > 0) {
            total_disk_read += rec.io_read_bps;
            total_disk_write += rec.io_write_bps;
        }

        if (out.processes.size() == out.processes.capacity()) ++allocs;
        out.processes.push_back(rec);

        if (spi->NextEntryOffset == 0) break;
        offset += spi->NextEntryOffset;
    }

    if (dst_anchor) {
        dst_anchor->qpc_us = t0;
        dst_anchor->gen = next_gen;
        impl_->pid_anchor_head_ = next_anchor_idx;
        if (impl_->pid_anchor_count_ < Impl::kPidAnchorCap) ++impl_->pid_anchor_count_;
        impl_->map_gen = next_gen;
    }

    sys.process_count = static_cast<uint32_t>(out.processes.size());
    sys.thread_count = total_threads;
    sys.handle_count = total_handles;
    sys.disk_read_bps = total_disk_read;
    sys.disk_write_bps = total_disk_write;
    sys.self_cpu_percent = self_cpu;
    sys.heap_allocs_per_tick = allocs;

    const uint64_t t1 = impl_->now_us();
    sys.sample_duration_us = static_cast<double>(t1 >= t0 ? (t1 - t0) : 0ULL);

    out.sequence = ++impl_->seq;
    out.cpu_history.push(sys.total_cpu_percent);
    out.kernel_history.push(sys.kernel_cpu_percent);
    out.mem_history.push(sys.mem_load_percent);
    out.disk_mbps_history.push(static_cast<float>(static_cast<double>(sys.disk_read_bps + sys.disk_write_bps) / (1024.0 * 1024.0)));
    if (!skip_net) {
        out.net_mbps_history.push(static_cast<float>(static_cast<double>(sys.net_recv_bps + sys.net_send_bps) / (1024.0 * 1024.0)));
    }
    return true;
}

} // namespace ht::core
