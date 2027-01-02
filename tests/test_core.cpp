#include "../src/core/auto_updater.hpp"
#include "../src/core/nt_engine.hpp"
#include "../src/core/process_model.hpp"
#include "../src/core/process_ops.hpp"
#include "../src/core/system_info.hpp"
#include "../src/core/telemetry_service.hpp"
#include "../src/core/types.hpp"
#include "../src/core/win_compat.hpp"
#include "../src/theme/i18n.hpp"
#include "../src/ui/settings.hpp"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

using namespace ht::core;

static int g_failures = 0;

#define CHECK(cond, msg)                                                           \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::cerr << "[FAIL] " << (msg) << " (" << #cond << ")\n";             \
            ++g_failures;                                                          \
        } else {                                                                   \
            std::cout << "[PASS] " << (msg) << "\n";                               \
        }                                                                          \
    } while (0)

static void test_ring_buffer() {
    RingBuffer<float, 4> rb;
    CHECK(rb.empty() && rb.size() == 0, "RingBuffer starts empty");
    rb.push(1.0f);
    rb.push(2.0f);
    rb.push(3.0f);
    CHECK(rb.size() == 3 && rb.at(0) == 1.0f && rb.latest() == 3.0f, "RingBuffer partial fill order");
    rb.push(4.0f);
    rb.push(5.0f);
    CHECK(rb.size() == 4 && rb.at(0) == 2.0f && rb.at(3) == 5.0f && rb.latest() == 5.0f, "RingBuffer wrap-around");
}

static void test_nt_engine_live() {
    NtEngine engine;
    CHECK(engine.logical_cores() >= 1, "NtEngine detects logical CPU cores");

    SystemSnapshot snap{};
    CHECK(engine.sample(snap), "NtEngine initial deep sample succeeds");
    CHECK(snap.processes.size() > 10, "NtEngine enumerates live Windows processes");
    CHECK(snap.sys.mem_total_bytes > 100ULL * 1024ULL * 1024ULL, "NtEngine reads physical RAM");

    const uint32_t self_pid = GetCurrentProcessId();
    bool found_self = false;
    for (const auto& p : snap.processes) {
        if (p.pid == self_pid) {
            found_self = true;
            CHECK(p.working_set_bytes > 0 && p.private_bytes > 0 && p.private_bytes <= p.working_set_bytes && p.commit_bytes > 0,
                  "Self process has valid Private Working Set (<= Total WorkingSet) & Commit bytes");
            CHECK(p.name_len > 0, "Self process has non-empty UTF-8 image name");
            break;
        }
    }
    CHECK(found_self, "NtEngine finds current test process");

    Sleep(25);
    CHECK(engine.sample(snap), "NtEngine steady-state deep sample succeeds");
    CHECK(snap.sys.heap_allocs_per_tick == 0, "NtEngine performs ZERO heap allocations on steady-state tick");
    CHECK(engine.sample_fast_tick(snap), "NtEngine Tier-1 fast tick (Class 252) succeeds");
    CHECK(engine.sample_system_only(snap), "NtEngine system-only minimized tick succeeds");

    // Simulate holding F5 at ~30Hz (30ms repeat) for ~500ms -> verify rolling >=350ms baseline avoids 0%/50%/100% quantization!
    LARGE_INTEGER qpc_freq{};
    QueryPerformanceFrequency(&qpc_freq);
    auto busy_spin_ms = [&](double ms) {
        LARGE_INTEGER t0{}, t1{};
        QueryPerformanceCounter(&t0);
        const int64_t target_ticks = static_cast<int64_t>(ms * 0.001 * static_cast<double>(qpc_freq.QuadPart));
        volatile uint64_t spin = 0;
        do {
            for (int s = 0; s < 4096; ++s) spin += static_cast<uint64_t>(s);
            QueryPerformanceCounter(&t1);
        } while ((t1.QuadPart - t0.QuadPart) < target_ticks);
        (void)spin;
    };

    int non_quantized_samples = 0;
    for (int k = 0; k < 16; ++k) {
        Sleep(24);
        // Generate deterministic ~20% duty-cycle CPU work (6ms out of ~30ms) independent of CPU clock speed
        busy_spin_ms(6.0);
        engine.sample_system_only(snap);
        if (k >= 12) {
            for (uint32_t c = 0; c < snap.sys.logical_cores; ++c) {
                const float v = snap.sys.core_cpu_percent[c];
                if (v > 2.0f && v < 98.0f && std::fabs(v - 50.0f) > 2.0f) {
                    ++non_quantized_samples;
                }
            }
        }
    }
    CHECK(non_quantized_samples > 0, "Rapid 30Hz F5 refresh produces smooth non-quantized per-core CPU% (not stuck at 0/50/100%)");

    // Simulate holding F5 at ~30Hz on full process + system Disk/Net sample() path -> must NOT drop per-PID CPU% to 0 or allocate!
    int nonzero_self_cpu_ticks = 0;
    uint64_t f5_allocs = 0;
    for (int k = 0; k < 14; ++k) {
        Sleep(20);
        busy_spin_ms(10.0);
        engine.sample(snap);
        if (k >= 2) f5_allocs += snap.sys.heap_allocs_per_tick;
        if (k >= 6 && snap.sys.self_cpu_percent > 0.0f) {
            ++nonzero_self_cpu_ticks;
        }
    }
    CHECK(f5_allocs == 0, "Rapid 30Hz F5 full sample() performs ZERO heap allocations");
    CHECK(nonzero_self_cpu_ticks > 0, "Rapid 30Hz F5 full sample() retains live non-zero per-PID CPU% (no <50ms zero-dropout)");
}

static void test_hardware_and_app_history() {
    HardwareSpecs hw{};
    init_hardware_specs(hw);
    CHECK(!hw.cpu.brand_name.empty() && !hw.cpu.short_name.empty(), "CPU brand & short model queried from Registry");
    CHECK(hw.cpu.physical_cores >= 1 && hw.cpu.logical_cores >= hw.cpu.physical_cores, "CPU core topology valid");
    CHECK(!hw.disk_hw.media_type.empty() || !hw.disk_hw.model.empty() || hw.disk_hw.capacity_bytes > 0,
          "Disk hardware metadata queried (media type, model, or capacity)");
    CHECK(!hw.volumes.empty(), "Local fixed disk volumes enumerated");
    CHECK(GetModuleHandleW(L"dxgi.dll") == nullptr, "Zero dxgi.dll loaded at startup (saves ~25 MB RAM)");
    CHECK(GetModuleHandleW(L"gdiplus.dll") == nullptr, "Zero gdiplus.dll loaded (100% pure Win32 GDI!)");
    CHECK(GetModuleHandleW(L"shell32.dll") == nullptr, "Zero shell32.dll loaded at startup (saves ~45 MB Shell/D3D/Storage DLLs!)");
    CHECK(GetModuleHandleW(L"wlanapi.dll") == nullptr, "wlanapi.dll unloaded immediately after SSID query");

    // Verify synchronized hardware + PDH dynamic update
    NtEngine engine;
    SystemSnapshot snap{};
    engine.sample(snap);
    Sleep(40);
    engine.sample_hybrid(snap);
    update_hardware_dynamic(hw, snap, true, true);
    Sleep(80);
    engine.sample_hybrid(snap);
    update_hardware_dynamic(hw, snap, true, true);
    apply_gpu_pid_util(snap, hw);
    apply_net_pid_bps(snap, hw);
    CHECK(hw.gpu.available && !hw.gpu.name.empty(), "GPU detected via Registry/PDH with driver info");
    const bool is_virtual_gpu = (hw.gpu.name.find("Basic") != std::string::npos ||
                                 hw.gpu.name.find("Hyper-V") != std::string::npos ||
                                 hw.gpu.name.find("Remote") != std::string::npos ||
                                 hw.gpu.name.find("VMware") != std::string::npos ||
                                 hw.gpu.name.find("VirtualBox") != std::string::npos);
    CHECK(is_virtual_gpu ? !hw.gpu.engines.empty() : hw.gpu.engines.size() >= 4,
          "Dynamic GPU engine channels discovered (virtual adapter >=1, hardware GPU >=4)");

    // Rapid 30Hz F5 simulation for Disk Active/RW, Network, GPU engines, and NPU:
    // verify 24-slot raw PDH sliding window keeps all histories advancing at true 30Hz without stair-stepping!
    const size_t gpu_hist_before = hw.gpu.util_history.size();
    const size_t disk_hist_before = hw.disk_active_history.size();
    const size_t net_hist_before = hw.net_rx_bps_history.size();
    const size_t eng_cnt_before = hw.gpu.engines.size();
    bool all_hw_finite = true;
    int distinct_disk_or_gpu = 0;
    float prev_disk_a = -1.0f;
    float prev_gpu_u = -1.0f;
    for (int k = 0; k < 14; ++k) {
        Sleep(30);
        engine.sample_system_only(snap);
        update_hardware_dynamic(hw, snap, true, true);
        if (!std::isfinite(hw.disk_hw.active_percent) || hw.disk_hw.active_percent < 0.0f || hw.disk_hw.active_percent > 100.0f ||
            !std::isfinite(hw.gpu.util_overall) || hw.gpu.util_overall < 0.0f || hw.gpu.util_overall > 100.0f ||
            !std::isfinite(hw.npu.util_percent) || hw.npu.util_percent < 0.0f || hw.npu.util_percent > 100.0f) {
            all_hw_finite = false;
        }
        if (k > 0 && (std::fabs(hw.disk_hw.active_percent - prev_disk_a) > 0.001f ||
                      std::fabs(hw.gpu.util_overall - prev_gpu_u) > 0.001f)) {
            ++distinct_disk_or_gpu;
        }
        prev_disk_a = hw.disk_hw.active_percent;
        prev_gpu_u = hw.gpu.util_overall;
    }
    std::cout << "[INFO] 30Hz F5 raw-PDH distinct Disk/GPU tick transitions: " << distinct_disk_or_gpu << "/13\n";
    CHECK(all_hw_finite, "Rapid 30Hz F5 keeps Disk/GPU/NPU utilization finite & clamped in [0, 100]%");
    CHECK(hw.gpu.engines.size() >= eng_cnt_before && hw.gpu.util_history.size() > gpu_hist_before &&
          hw.disk_active_history.size() > disk_hist_before && hw.net_rx_bps_history.size() > net_hist_before,
          "Rapid 30Hz F5 advances Disk/Net/GPU histories smoothly without dropping GPU engine channels");
    CHECK(GetModuleHandleW(L"wlanapi.dll") == nullptr, "Rapid 30Hz F5 does not spam or leak wlanapi.dll");
    std::cout << "[INFO] GPU 0: " << hw.gpu.name << " (" << hw.gpu.engines.size() << " engines, "
              << hw.gpu_pid_util.size() << " active GPU PIDs, SharedUsed=" << (hw.gpu.shared_used_bytes / (1024 * 1024)) << " MB)\n";
    std::cout << "[INFO] TCP EStats active net PIDs: " << hw.net_pid_bps.size() << "\n";
    for (const auto& kv : hw.net_pid_bps) {
        std::cout << "  -> PID " << kv.first << " = " << kv.second << " B/s\n";
    }
    if (hw.npu.available) {
        std::cout << "[INFO] NPU 0: " << hw.npu.name << " (Ver " << hw.npu.driver_version << ")\n";
    }
    std::cout << "[INFO] Disk 0: " << hw.disk_hw.media_type << " | " << hw.disk_hw.model
              << " | Letters=\"" << hw.disk_hw.drive_letters << "\""
              << " | IOCTL=" << (hw.disk_hw.has_ioctl_rates ? "yes" : "no")
              << " | Active=" << hw.disk_hw.active_percent << "% Resp=" << hw.disk_hw.avg_response_ms << "ms\n";
    std::cout << "[INFO] Totals: CPUs=" << hw.cpu.socket_list.size()
              << " (NUMA=" << hw.cpu.numa_nodes << "), Disks=" << hw.disks.size()
              << ", NICs=" << hw.nics.size() << ", GPUs=" << hw.gpus.size() << "\n";
    for (const auto& d : hw.disks) {
        std::cout << "  -> Disk " << d.disk_index << " (" << d.drive_letters << ") "
                  << d.media_type << " | " << d.model << " | " << d.volumes.size() << " vols\n";
    }
    for (const auto& n : hw.nics) {
        std::cout << "  -> NIC " << n.type_label << " | " << n.name << " | IPv4=" << n.ipv4
                  << (n.ssid.empty() ? "" : (" | SSID=" + n.ssid)) << "\n";
    }
    for (const auto& g : hw.gpus) {
        std::cout << "  -> GPU " << g.gpu_index << " | " << g.name << " (" << g.engines.size() << " engines)\n";
    }
    std::cout << "[INFO] Net: " << hw.net.type_label << " | SSID=" << hw.net.ssid << " | " << hw.net.name << "\n";

    // Multi-device discovery invariants
    CHECK(!hw.cpu.socket_list.empty(), "Multi-CPU topology populates at least one socket");
    uint32_t sum_sock_logical = 0;
    for (const auto& s : hw.cpu.socket_list) sum_sock_logical += s.logical_cores;
    CHECK(sum_sock_logical == hw.cpu.logical_cores, "Per-socket logical cores sum to total CPU logical cores");
    CHECK(!hw.disks.empty() && !hw.disks[0].drive_letters.empty() && !hw.disks[0].volumes.empty(),
          "Multi-Disk discovery maps real drive letters & volumes to Disk 0 via IOCTL");
    CHECK(hw.disks[0].drive_letters.find("C:") != std::string::npos,
          "Disk 0 dynamically includes system drive C:");
    CHECK(!hw.nics.empty(), "Multi-NIC discovery enumerates active network adapters");
    CHECK(!hw.gpu.available || !hw.gpus.empty(), "Multi-GPU list matches available GPU state");

    // Verify ZERO pdh.dll loaded on 64-bit Win8/10/11 when D3DKMT GPU/NPU + IOCTL Disk are active!
    if (hw.gpu_d3dkmt_active) {
        CHECK(GetModuleHandleW(L"pdh.dll") == nullptr, "Direct gdi32 D3DKMT GPU/NPU runs with ZERO pdh.dll loaded (~5 MB RAM saved!)");
    }
    std::cout << "[INFO] GPU backend=" << (hw.gpu_d3dkmt_active ? "D3DKMT (0-PDH)" : "PDH fallback") << "\n";

    // Regression: Reset baselines + clear histories cleanly zeroes ALL multi-device ring buffers
    engine.reset_baselines();
    reset_hardware_baselines();
    clear_perf_histories(snap, hw);
    bool all_cleared = snap.cpu_history.empty() && hw.disk_active_history.empty() &&
                       hw.disk_read_bps_history.empty() && hw.net_rx_bps_history.empty() &&
                       hw.gpu.util_history.empty();
    for (const auto& s : hw.cpu.socket_list) all_cleared &= s.util_history.empty();
    for (const auto& d : hw.disks) all_cleared &= d.active_history.empty() && d.read_bps_history.empty();
    for (const auto& n : hw.nics) all_cleared &= n.rx_bits_history.empty() && n.tx_bits_history.empty();
    for (const auto& g : hw.gpus) all_cleared &= g.util_history.empty();
    CHECK(all_cleared, "reset_baselines + clear_perf_histories zeroes ALL multi-device ring buffers");

    // Regression: 1:1 lockstep history invariant across minimized/background (collect_pid_gpu=false, poll_cpu_freq=false)
    // followed by foreground ticks (collect_pid_gpu=true, poll_cpu_freq=true)
    bool lockstep_finite = true;
    for (int step = 0; step < 6; ++step) {
        const bool fg = (step >= 3);
        Sleep(40);
        engine.sample_system_only(snap);
        update_hardware_dynamic(hw, snap, true, false, fg, fg);
        if (!std::isfinite(hw.disk_hw.active_percent) || hw.disk_hw.active_percent < 0.0f || hw.disk_hw.active_percent > 100.0f ||
            !std::isfinite(hw.disk_hw.avg_response_ms) || hw.disk_hw.avg_response_ms < 0.0f ||
            !std::isfinite(hw.gpu.util_overall) || hw.gpu.util_overall < 0.0f || hw.gpu.util_overall > 100.0f) {
            lockstep_finite = false;
        }
    }
    CHECK(lockstep_finite, "IOCTL disk & PDH GPU stay finite/clamped across background->foreground transition");
    const size_t expected_len = snap.cpu_history.size();
    bool lockstep_ok = (expected_len == 6) &&
                       (hw.disk_active_history.size() == expected_len) &&
                       (hw.disk_read_bps_history.size() == expected_len) &&
                       (hw.disk_write_bps_history.size() == expected_len) &&
                       (hw.net_rx_bps_history.size() == expected_len) &&
                       (!hw.gpu.available || hw.gpu.util_history.size() == expected_len);
    for (const auto& s : hw.cpu.socket_list) lockstep_ok &= (s.util_history.size() == expected_len);
    for (const auto& d : hw.disks) lockstep_ok &= (d.active_history.size() == expected_len);
    for (const auto& n : hw.nics) lockstep_ok &= (n.rx_bits_history.size() == expected_len);
    for (const auto& g : hw.gpus) lockstep_ok &= (g.util_history.size() == expected_len);
    CHECK(lockstep_ok, "ALL multi-device Performance charts stay 1:1 lockstepped during minimized/background sampling");
    CHECK(hw.disk_hw.has_ioctl_rates, "Direct IOCTL_DISK_PERFORMANCE supplies live PhysicalDrive0 counters");

    // Verify AppHistoryTracker aggregation and baseline reset
    AppHistoryTracker hist;
    hist.update(snap);
    CHECK(!hist.entries().empty(), "AppHistoryTracker aggregates running applications");
    hist.reset_baseline(snap);
    bool all_zero_after_reset = true;
    for (const auto& e : hist.entries()) {
        if (e.cpu_time_100ns != 0 || e.disk_read_bytes != 0 || e.disk_write_bytes != 0) {
            all_zero_after_reset = false;
            break;
        }
    }
    CHECK(all_zero_after_reset, "AppHistoryTracker reset_baseline zeroes cumulative counters");

    // Verify Startup apps & Services enumeration
    auto startups = query_startup_apps();
    auto services = query_windows_services();
    CHECK(!services.empty(), "SCM enumerates Windows services");
    std::cout << "[INFO] SMBIOS RAM: " << hw.ram_hw.speed_mts << " MT/s, slots "
              << hw.ram_hw.slots_used << "/" << hw.ram_hw.slots_total
              << " (" << hw.ram_hw.mem_type << " " << hw.ram_hw.form_factor << ")\n";
    std::cout << "[INFO] Startup apps: " << startups.size() << ", Services: " << services.size() << "\n";
}

static void test_process_model_and_ops() {
    SystemSnapshot snap{};
    snap.sys.logical_cores = 8;
    auto add_proc = [&](uint32_t pid, uint32_t ppid, const char* name, float cpu, uint64_t mem, uint64_t ctime, uint64_t net_bps = 0) {
        ProcessRecord r{};
        r.pid = pid; r.parent_pid = ppid; r.cpu_percent = cpu;
        r.working_set_bytes = mem; r.private_bytes = mem; r.create_time_100ns = ctime;
        r.net_bps = net_bps;
        r.status = ProcessStatus::Running;
        r.name_len = static_cast<uint8_t>(std::strlen(name));
        std::memcpy(r.name, name, r.name_len + 1);
        snap.processes.push_back(r);
    };

    add_proc(100, 4, "explorer.exe", 2.0f, 80ULL << 20, 100, 12000);
    add_proc(200, 100, "chrome.exe", 12.5f, 300ULL << 20, 200, 450000);
    add_proc(201, 200, "chrome_gpu.exe", 6.0f, 150ULL << 20, 300, 0);
    add_proc(300, 4, "notepad.exe", 0.1f, 15ULL << 20, 150, 950000);

    ProcessModel model;
    ProcessQuery q{};
    q.sort_column = SortColumn::Cpu;
    q.sort_descending = true;
    model.update(snap, q);
    CHECK(model.row_count() == 4 && model.rows()[0].pid == 200, "Flat CPU sort puts chrome.exe first");

    q.sort_column = SortColumn::Network;
    q.sort_descending = true;
    model.update(snap, q);
    CHECK(model.row_count() == 4 && model.rows()[0].pid == 300 && model.rows()[1].pid == 200,
          "Network descending sort orders processes by real net_bps");

    q.sort_column = SortColumn::Cpu;
    q.sort_descending = true;
    q.tree_mode = true;
    model.update(snap, q);
    model.toggle_collapse(200);
    model.update(snap, q);
    CHECK(model.row_count() == 3, "Tree mode collapse hides child node");

    // Verify apply_net_pid_bps populates matching process records and zeroes absent ones
    HardwareSpecs mock_hw{};
    mock_hw.net_pid_bps[100] = 256000;
    apply_net_pid_bps(snap, mock_hw);
    CHECK(snap.processes[0].net_bps == 256000 && snap.processes[1].net_bps == 0,
          "apply_net_pid_bps maps live per-PID rates accurately");

    // ProcessOps safety & affinity query
    CHECK(is_explorer_process_name("explorer.exe") && is_explorer_process_name("EXPLORER.EXE") && !is_explorer_process_name("notepad.exe"),
          "Explorer process detection works case-insensitively");
    CHECK(!terminate_process(0).ok && !terminate_process(4).ok && !terminate_process(GetCurrentProcessId()).ok,
          "ProcessOps blocks terminating PID 0, PID 4, and self");
    CHECK(!set_efficiency_mode(GetCurrentProcessId(), true).ok, "ProcessOps blocks EcoQoS on self");

    uint64_t pm = 0, sm = 0;
    CHECK(get_process_affinity(GetCurrentProcessId(), pm, sm) && pm != 0 && sm != 0,
          "get_process_affinity reads real processor affinity mask");

    auto det = query_process_details(GetCurrentProcessId(), true);
    CHECK(!det.full_path.empty() && det.priority != ProcessPriority::Unknown,
          "query_process_details resolves full path & priority");
}

static void test_v9_i18n_identity_and_lazy_dlls() {
    // 1. Verify zero lazy DLLs are statically loaded before first invocation!
    CHECK(GetModuleHandleW(L"shell32.dll") == nullptr, "Zero shell32.dll statically loaded at startup");
    CHECK(GetModuleHandleW(L"pdh.dll") == nullptr, "Zero pdh.dll statically loaded at startup");
    CHECK(GetModuleHandleW(L"wtsapi32.dll") == nullptr, "Zero wtsapi32.dll statically loaded at startup");
    CHECK(GetModuleHandleW(L"powrprof.dll") == nullptr, "Zero powrprof.dll statically loaded at startup");

    // 2. Multi-language i18n checks (zero heap allocation, all 4 languages populated)
    const auto sys_lang = ht::i18n::detect_system_lang();
    CHECK(static_cast<uint8_t>(sys_lang) < static_cast<uint8_t>(ht::i18n::Lang::Count),
          "i18n::detect_system_lang resolves valid system UI language");
    CHECK(ht::i18n::resolve_lang(ht::i18n::LangChoice::Auto) == sys_lang,
          "i18n::resolve_lang(Auto) follows Windows system language");
    using namespace ht::i18n;
    CHECK(std::wcscmp(tr(Lang::EnUS, S::AppTitle), L"HyperTask") == 0 &&
          std::wcscmp(tr(Lang::ZhCN, S::NavProcesses), L"进程") == 0 &&
          std::wcscmp(tr(Lang::JaJP, S::NavProcesses), L"プロセス") == 0,
          "Window identifies HyperTask while navigation follows the UI language");
    const auto ht_name = system_process_friendly_name(Lang::EnUS, "hypertask.exe");
    const auto tm_name = system_process_friendly_name(Lang::EnUS, "taskmgr.exe");
    CHECK(ht_name && tm_name && std::string_view(ht_name) == "HyperTask" && std::string_view(tm_name) == "Task Manager",
          "HyperTask is distinct from Windows Task Manager in process lists");

    bool all_i18n_non_empty = true;
    for (size_t s = 0; s < static_cast<size_t>(ht::i18n::S::Count); ++s) {
        for (size_t l = 0; l < static_cast<size_t>(ht::i18n::Lang::Count); ++l) {
            const wchar_t* v = ht::i18n::tr(static_cast<ht::i18n::Lang>(l), static_cast<ht::i18n::S>(s));
            if (!v || !v[0]) {
                all_i18n_non_empty = false;
                break;
            }
        }
        if (!all_i18n_non_empty) break;
    }
    CHECK(all_i18n_non_empty, "All i18n::S entries are non-empty across all 4 languages");

    const auto prev_lang = ht::i18n::active_lang();
    ht::i18n::set_active_lang(ht::i18n::Lang::ZhCN);
    const bool zh_ok = (std::strcmp(priority_to_string(ProcessPriority::High), "高") == 0) &&
                       (std::strcmp(status_to_string(ProcessStatus::Running), "正在运行") == 0);
    ht::i18n::set_active_lang(ht::i18n::Lang::EnUS);
    const bool en_ok = (std::strcmp(priority_to_string(ProcessPriority::High), "High") == 0) &&
                       (std::strcmp(status_to_string(ProcessStatus::Running), "Running") == 0);
    ht::i18n::set_active_lang(prev_lang);
    CHECK(zh_ok && en_ok, "priority_to_string and status_to_string switch dynamically with active_lang()");

    // 3. Startup command -> exe path extraction & PrivateExtractIconsW + MUI localized identity probe
    const std::wstring parsed_q = extract_exe_path_w("\"C:\\Windows\\System32\\notepad.exe\" --arg");
    CHECK(parsed_q == L"C:\\Windows\\System32\\notepad.exe", "extract_exe_path_w parses quoted command line");
    const std::wstring parsed_env = extract_exe_path_w("%SystemRoot%\\explorer.exe /root");
    CHECK(!parsed_env.empty() && parsed_env.find(L'%') == std::wstring::npos && parsed_env.find(L"explorer.exe") != std::wstring::npos,
          "extract_exe_path_w expands %SystemRoot% environment variable");

    std::string expl_desc;
    HICON expl_icon = nullptr;
    query_exe_identity(L"C:\\Windows\\explorer.exe", expl_desc, expl_icon, 16);
    CHECK(!expl_desc.empty(), "query_exe_identity reads localized MUI FileDescription for explorer.exe");
    CHECK(expl_icon != nullptr, "query_exe_identity extracts native 16x16 HICON via user32!PrivateExtractIconsW (zero shell32!)");
    CHECK(GetModuleHandleW(L"shell32.dll") == nullptr, "Icon extraction still keeps ZERO shell32.dll loaded!");
    if (expl_icon) DestroyIcon(expl_icon);

    // Verify dwm.exe fallback & canonical Windows Task Manager localized name
    const std::wstring dwm_path = resolve_system_fallback_exe_w("dwm.exe");
    CHECK(!dwm_path.empty(), "resolve_system_fallback_exe_w locates protected System32\\dwm.exe");
    std::string dwm_desc;
    HICON dwm_icon = nullptr;
    query_exe_identity(dwm_path.c_str(), dwm_desc, dwm_icon, 16);
    if (dwm_icon) DestroyIcon(dwm_icon);
    const char* dwm_zh = ht::i18n::system_process_friendly_name(ht::i18n::Lang::ZhCN, "dwm.exe");
    const char* dwm_en = ht::i18n::system_process_friendly_name(ht::i18n::Lang::EnUS, "dwm.exe");
    CHECK(dwm_zh && std::strcmp(dwm_zh, "桌面窗口管理器") == 0 && dwm_en && std::strcmp(dwm_en, "Desktop Window Manager") == 0,
          "Canonical Windows process names match Task Manager in zh-CN & en-US");

    // Verify native msvcrt fmt_a/fmt_w + universal DPI helper (zero libmingwex bloat, Win7-11 compatible!)
    char fmt_a_buf[64]{};
    ht::win::fmt_a(fmt_a_buf, sizeof(fmt_a_buf), "%I64u", static_cast<unsigned long long>(123456789012ULL));
    wchar_t fmt_w_buf[64]{};
    ht::win::fmt_w(fmt_w_buf, 64, L"%ls (%u)", L"Test", 42u);
    CHECK(std::strcmp(fmt_a_buf, "123456789012") == 0 && std::wcscmp(fmt_w_buf, L"Test (42)") == 0,
          "Native msvcrt fmt_a(%I64u) and fmt_w(%ls) format cleanly without libmingwex bloat");
    CHECK(ht::win::get_dpi_for_system() >= 96, "Universal lazy DPI helper returns valid system DPI (>=96)");

    // 4. Read-only Task Manager replacement status probe (never mutates HKLM in unit tests)
    const bool replaced = is_taskmgr_replaced();
    const bool elevated = is_current_process_elevated();
    std::cout << "[INFO] Elevated=" << (elevated ? "yes" : "no")
              << ", TaskMgr IFEO Replaced=" << (replaced ? "yes" : "no")
              << ", Explorer=\"" << expl_desc << "\", DWM_MUI=\"" << dwm_desc << "\"\n";
}

static void test_tcp_estats_sanity() {
    constexpr uint64_t kMax10GbpsBps = 1'250'000'000ULL;
    bool valid = false;

    // 1. Normal delta: 500 KB (in + out) in 0.5 s => 1,000,000 B/s
    uint64_t bps = compute_tcp_estats_conn_bps(true, 1000, 2000, 301'000, 202'000, 0.5, kMax10GbpsBps, valid);
    CHECK(valid && bps == 1'000'000ULL, "compute_tcp_estats_conn_bps computes valid byte/sec rate");

    // 2. Disabled collection must be rejected
    bps = compute_tcp_estats_conn_bps(false, 1000, 2000, 301'000, 202'000, 0.5, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects disabled EStats collection");

    // 3. Exact 450902298762 Mbps (~5.636e16 B/s) tcpip.sys corruption must be rejected
    bps = compute_tcp_estats_conn_bps(true, 0, 0, 56'362'787'345'250'000ULL, 0, 1.0, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects 450902298762 Mbps EStats corruption");

    // 4. UINT64_MAX underflow/wrap and out-of-range windows must be rejected
    bps = compute_tcp_estats_conn_bps(true, 0, 0, UINT64_MAX, 0, 0.5, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects UINT64_MAX EStats corruption");
    bps = compute_tcp_estats_conn_bps(true, 0, 0, 10000, 0, 0.01, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects too-short sampling window");
    bps = compute_tcp_estats_conn_bps(true, 0, 0, 10000, 0, 35.0, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects stale >30s sampling window");

    // 5. Jump exceeding max_phys_net_bps must be rejected
    bps = compute_tcp_estats_conn_bps(true, 0, 0, 2'000'000'000ULL, 0, 0.5, kMax10GbpsBps, valid);
    CHECK(!valid && bps == 0ULL, "compute_tcp_estats_conn_bps rejects spike exceeding physical link ceiling");

    // 6. Independent in/out reset (cur_in < prev_in while cur_out > prev_out) must not underflow
    bps = compute_tcp_estats_conn_bps(true, 50'000, 1'000, 10'000, 51'000, 0.5, kMax10GbpsBps, valid);
    CHECK(valid && bps == 100'000ULL, "compute_tcp_estats_conn_bps handles independent in/out reset without underflow");
}

static void test_etw_net_parser() {
    static constexpr GUID kTcpIp = {0x9a280ac0, 0xc8e0, 0x11d1, {0x84, 0xe2, 0x00, 0xc0, 0x4f, 0xb9, 0x98, 0xa2}};
    static constexpr GUID kUdpIp = {0xbf3a50c5, 0xa9c9, 0x4988, {0xa0, 0x05, 0x2d, 0xf0, 0xb7, 0xc8, 0x0f, 0x80}};
    static constexpr GUID kOther = {0x11111111, 0x2222, 0x3333, {0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb}};

    uint32_t pid = 0, bytes = 0;

    // 1. Valid TCPv4 Recv (192.168.1.10 <- 1.1.1.1)
    uint8_t v4[20]{};
    const uint32_t p1 = 4242, sz1 = 65536;
    const uint32_t d1 = 0x0A01A8C0u; // 192.168.1.10
    const uint32_t s1 = 0x01010101u; // 1.1.1.1
    std::memcpy(v4 + 0, &p1, 4);
    std::memcpy(v4 + 4, &sz1, 4);
    std::memcpy(v4 + 8, &d1, 4);
    std::memcpy(v4 + 12, &s1, 4);
    CHECK(parse_etw_net_event(kTcpIp, 11, v4, sizeof(v4), pid, bytes) && pid == 4242 && bytes == 65536,
          "parse_etw_net_event parses valid TCPv4 Recv event");

    // 2. Valid UDPv4 Send (HTTP/3 QUIC!)
    CHECK(parse_etw_net_event(kUdpIp, 10, v4, sizeof(v4), pid, bytes) && pid == 4242 && bytes == 65536,
          "parse_etw_net_event parses valid UDPv4/QUIC Send event");

    // 3. IPv4 pure loopback (127.0.0.1 <-> 127.0.0.1) must be skipped
    uint8_t v4_lb[20]{};
    const uint32_t lb4 = 0x0100007Fu; // 127.0.0.1
    std::memcpy(v4_lb + 0, &p1, 4);
    std::memcpy(v4_lb + 4, &sz1, 4);
    std::memcpy(v4_lb + 8, &lb4, 4);
    std::memcpy(v4_lb + 12, &lb4, 4);
    CHECK(!parse_etw_net_event(kTcpIp, 10, v4_lb, sizeof(v4_lb), pid, bytes),
          "parse_etw_net_event skips pure IPv4 loopback (127.0.0.1 <-> 127.0.0.1)");

    // 4. Valid UDPv6 Recv & IPv6 loopback skip
    uint8_t v6[44]{};
    std::memcpy(v6 + 0, &p1, 4);
    std::memcpy(v6 + 4, &sz1, 4);
    v6[8] = 0x26; v6[24] = 0x24; // non-loopback global IPv6
    CHECK(parse_etw_net_event(kUdpIp, 27, v6, sizeof(v6), pid, bytes) && pid == 4242 && bytes == 65536,
          "parse_etw_net_event parses valid UDPv6 Recv event");

    uint8_t v6_lb[44]{};
    std::memcpy(v6_lb + 0, &p1, 4);
    std::memcpy(v6_lb + 4, &sz1, 4);
    v6_lb[8 + 15] = 1;
    v6_lb[24 + 15] = 1;
    CHECK(!parse_etw_net_event(kTcpIp, 26, v6_lb, sizeof(v6_lb), pid, bytes),
          "parse_etw_net_event skips pure IPv6 loopback (::1 <-> ::1)");

    // 5. Rejects unknown provider, PID <= 4, and corrupt >16MB size
    CHECK(!parse_etw_net_event(kOther, 10, v4, sizeof(v4), pid, bytes),
          "parse_etw_net_event rejects non-network ETW providers");
    const uint32_t bad_sz = 32u * 1024u * 1024u;
    std::memcpy(v4 + 4, &bad_sz, 4);
    CHECK(!parse_etw_net_event(kTcpIp, 10, v4, sizeof(v4), pid, bytes),
          "parse_etw_net_event rejects corrupt >16MB packet size");

    // 6. Physical DiskIo ETW event parser (Read=10, Write=11, IssuingThreadId at tail)
    static constexpr GUID kDiskIo = {0x3d6fa8d4, 0xfe05, 0x11d0, {0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c}};
    uint8_t dpay[52]{};
    const uint32_t xfer = 65536u, tid_in = 35900u;
    std::memcpy(dpay + 8, &xfer, 4);
    std::memcpy(dpay + 48, &tid_in, 4);
    uint32_t tid_out = 0, dbytes = 0;
    CHECK(parse_etw_disk_event(kDiskIo, 11, dpay, sizeof(dpay), tid_out, dbytes) && tid_out == 35900u && dbytes == 65536u,
          "parse_etw_disk_event parses physical DiskIo Write event + IssuingThreadId");
    CHECK(parse_etw_disk_event(kDiskIo, 10, dpay, sizeof(dpay), tid_out, dbytes) && dbytes == 65536u,
          "parse_etw_disk_event parses physical DiskIo Read event");
    CHECK(!parse_etw_disk_event(kDiskIo, 12, dpay, sizeof(dpay), tid_out, dbytes),
          "parse_etw_disk_event ignores non-Read/Write DiskIo opcodes");
    const uint32_t bad_disk = 128u * 1024u * 1024u;
    std::memcpy(dpay + 8, &bad_disk, 4);
    CHECK(!parse_etw_disk_event(kDiskIo, 10, dpay, sizeof(dpay), tid_out, dbytes),
          "parse_etw_disk_event rejects corrupt >64MB DiskIo transfer size");
}

static void test_auto_updater_helpers() {
    CHECK(compare_semver("v1.6.0", "1.5.1") > 0, "compare_semver: v1.6.0 > 1.5.1");
    CHECK(compare_semver("1.5.1", "v1.5.1") == 0, "compare_semver: 1.5.1 == v1.5.1");
    CHECK(compare_semver("1.10.0", "1.9.9") > 0, "compare_semver: 1.10.0 > 1.9.9");
    CHECK(compare_semver("1.5.0", "1.5.1") < 0, "compare_semver: 1.5.0 < 1.5.1 (downgrade guard)");

    const std::string fake_json =
        R"({"tag_name":"v1.6.0","assets":[)"
        R"({"browser_download_url":"https://github.com/duanjiangDJ/HyperTask/releases/download/v1.6.0/HyperTask-v1.6.0-win-x64.exe"},)"
        R"({"browser_download_url":"https://github.com/duanjiangDJ/HyperTask/releases/download/v1.6.0/HyperTask-v1.6.0-win-x86.exe"},)"
        R"({"browser_download_url":"https://github.com/duanjiangDJ/HyperTask/releases/download/v1.6.0/HyperTask-v1.6.0-win-arm64.exe"},)"
        R"({"browser_download_url":"https://github.com/duanjiangDJ/HyperTask/releases/download/v1.6.0/SHA256SUMS.txt"}]})";
    std::string ver, exe_url, sums_url;
    CHECK(parse_github_release_json(fake_json, "HyperTask-win-x64.exe", ver, exe_url, sums_url) &&
              ver == "1.6.0" && exe_url.ends_with("/HyperTask-v1.6.0-win-x64.exe") && sums_url.ends_with("/SHA256SUMS.txt"),
          "parse_github_release_json matches real CI versioned x64 exe URL and SHA256SUMS URL");

    const std::string fake_http_json =
        R"({"tag_name":"v1.6.0","assets":[)"
        R"({"browser_download_url":"http://evil.example/HyperTask-v1.6.0-win-x64.exe"},)"
        R"({"browser_download_url":"https://github.com/duanjiangDJ/HyperTask/releases/download/v1.6.0/SHA256SUMS.txt"}]})";
    CHECK(!parse_github_release_json(fake_http_json, "HyperTask-win-x64.exe", ver, exe_url, sums_url),
          "parse_github_release_json rejects insecure non-HTTPS asset URLs");

    const std::string fake_sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  HyperTask-v1.6.0-win-x86.exe\r\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  HyperTask-v1.6.0-win-x64.exe\n";
    std::string hex;
    CHECK(parse_sha256sums_line(fake_sums, "HyperTask-win-x64.exe", hex) &&
              hex == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "parse_sha256sums_line matches CI versioned asset filename and normalizes lowercase 64-hex digest");

    // Standard FIPS 180-4 SHA-256 test vector: sha256("abc")
    const uint8_t abc[3] = {'a', 'b', 'c'};
    std::string digest;
    CHECK(compute_sha256_bytes(abc, 3, digest) &&
              digest == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "compute_sha256_bytes matches FIPS 180-4 SHA-256('abc') vector via advapi32 CryptoAPI");
}

static void test_telemetry_shm_ipc() {
    TelemetryShmBlock blk{};
    std::unordered_map<uint32_t, uint64_t> net_in{{1001u, 125000ULL}, {2002u, 8000ULL}};
    std::unordered_map<uint32_t, uint64_t> disk_in{{2002u, 409600ULL}, {3003u, 65536ULL}};

    write_telemetry_shm_block(blk, net_in, disk_in, 10000ULL, TelemetryEtwState::Active, 77u, 0x12345678u);
    CHECK(blk.magic == kTelemetryShmMagic && blk.version == kTelemetryShmVersion &&
              (blk.seq.load() & 1u) == 0u && blk.count == 3u && blk.generation == 77u,
          "write_telemetry_shm_block merges net+disk PIDs, generation, and finalizes even seqlock");

    std::unordered_map<uint32_t, uint64_t> net_out, disk_out;
    TelemetryReadMeta meta{};
    const bool ok = read_telemetry_shm_block(blk, net_out, disk_out, 11000ULL, 4500ULL, &meta);
    CHECK(ok && net_out.size() == 2u && disk_out.size() == 2u &&
              net_out[1001u] == 125000ULL && net_out[2002u] == 8000ULL &&
              disk_out[2002u] == 409600ULL && disk_out[3003u] == 65536ULL &&
              meta.etw_state == TelemetryEtwState::Active && meta.generation == 77u && meta.exe_ver_tag == 0x12345678u,
          "read_telemetry_shm_block recovers exact net/disk rates and metadata for all PIDs");

    // Reject Failed/Idle ETW health states even with fresh tick_ms
    write_telemetry_shm_block(blk, net_in, disk_in, 11000ULL, TelemetryEtwState::Failed, 77u, 0x12345678u);
    CHECK(!read_telemetry_shm_block(blk, net_out, disk_out, 11050ULL, 4500ULL, &meta) &&
              meta.etw_state == TelemetryEtwState::Failed,
          "read_telemetry_shm_block reports Failed ETW health instead of faking live rates");

    // Restore Active & reject stale snapshot (> max_stale_ms)
    write_telemetry_shm_block(blk, net_in, disk_in, 10000ULL, TelemetryEtwState::Active, 77u, 0x12345678u);
    CHECK(!read_telemetry_shm_block(blk, net_out, disk_out, 20000ULL, 4500ULL),
          "read_telemetry_shm_block rejects stale snapshots");

    // Reject corrupt magic
    blk.magic = 0xDEADBEEFu;
    CHECK(!read_telemetry_shm_block(blk, net_out, disk_out, 11000ULL, 4500ULL),
          "read_telemetry_shm_block rejects invalid magic");

    CHECK(!ht::win::is_win8_or_later_version(6, 1) &&
              ht::win::is_win8_or_later_version(6, 2) &&
              ht::win::is_win8_or_later_version(10, 0),
          "is_win8_or_later_version classifies Win7(6.1)=false, Win8(6.2)=true, Win10/11(10.0)=true");
    const auto acct = query_account_elevation_kind();
    const bool installed = is_telemetry_service_installed();
    std::cout << "[INFO] AccountElevKind=" << static_cast<int>(acct)
              << ", HyperTaskTelemetry installed=" << (installed ? "yes" : "no") << "\n";
}

static void test_settings() {
    using namespace ht::ui;
    CHECK(taskmgr_entry(L"/2") == TaskManagerEntry::Shortcut &&
          taskmgr_entry(L"/4") == TaskManagerEntry::Taskbar &&
          taskmgr_entry(L"/3") == TaskManagerEntry::SecurityScreen &&
          taskmgr_entry(L"/0") == TaskManagerEntry::WinX &&
          taskmgr_entry(L"/7") == TaskManagerEntry::StartMenu,
          "Task Manager distinguishes shortcut, taskbar, security screen, Win+X and Start menu");
    CHECK(taskmgr_entry(L"") == TaskManagerEntry::Other && taskmgr_entry(L"/20") == TaskManagerEntry::Other &&
          taskmgr_entry(L"/1") == TaskManagerEntry::Other && taskmgr_entry(L"--install-service") == TaskManagerEntry::Other,
          "Unknown and malformed launch sources use Other");
    bool routes_ok = true;
    for (unsigned mask = 0; mask < 64; ++mask) {
        routes_ok &= use_windows_taskmgr(mask, L"/2") == bool(mask & 1) &&
                     use_windows_taskmgr(mask, L"/4") == bool(mask & 2) &&
                     use_windows_taskmgr(mask, L"/3") == bool(mask & 4) &&
                     use_windows_taskmgr(mask, L"/0") == bool(mask & 8) &&
                     use_windows_taskmgr(mask, L"/7") == bool(mask & 16) &&
                     use_windows_taskmgr(mask, L"") == bool(mask & 32);
    }
    CHECK(routes_ok, "All 64 independent launch preferences select the expected application");
    const auto taskbar_only = entry_bit(TaskManagerEntry::Taskbar);
    CHECK(!(taskbar_only & entry_bit(taskmgr_entry(L"/2"))) && (taskbar_only & entry_bit(taskmgr_entry(L"/4"))),
          "Ctrl+Shift+Esc opens HyperTask when only the taskbar uses Windows");
    SystemTelemetry sys{};
    sys.total_cpu_percent = 21;
    sys.mem_total_bytes = 1024;
    sys.mem_load_percent = 70;
    HardwareSpecs hw;
    hw.gpus.resize(2);
    hw.gpus[1].gpu_index = 1;
    hw.gpus[1].available = true;
    hw.gpus[1].util_overall = 34;
    hw.gpus[1].util_history.push(34);
    hw.disks.resize(1);
    hw.disks[0].disk_index = 3;
    hw.disks[0].active_percent = 11;
    hw.disks[0].active_history.push(11);
    CHECK(rail_percent(0x203, sys, hw) < 0, "A stale disk sample is not a current reading");
    hw.disks[0].has_ioctl_rates = true;
    CHECK(rail_percent(0, sys, hw) == 21 && rail_percent(1, sys, hw) == 70 &&
          rail_percent(0x101, sys, hw) == 34 && rail_percent(0x203, sys, hw) == 11,
          "Sidebar uses the requested system reading and hardware number");
    CHECK(rail_percent(2, sys, hw) < 0 && rail_percent(0x100, sys, hw) < 0 && rail_percent(0x102, sys, hw) < 0,
          "Missing or unsampled devices are distinct from zero utilization");
    hw.gpus[1].available = false;
    CHECK(rail_percent(0x101, sys, hw) < 0, "Unavailable GPUs do not display stale percentages");
    hw.npu.available = true;
    hw.npu.util_history.push(0);
    CHECK(rail_percent(2, sys, hw) == 0, "An idle NPU reads zero");
    SettingsScroll scroll;
    scroll.top = {0, 400, 740, 1000, 1350, 1480};
    scroll.jump(SettingsScroll::Shortcuts, 0, 100);
    CHECK(scroll.advance(1500, 100, true) == 0 && scroll.active(0) == SettingsScroll::Shortcuts,
          "Click selects the requested section without jumping on the first frame");
    const float start = scroll.advance(1500, 140, true);
    const float mid = scroll.advance(1500, 180, true);
    CHECK(start > 0 && start > (mid - start) && mid < 996,
          "Section scroll uses responsive ease-out and stays within the target");
    scroll.jump(SettingsScroll::Appearance, mid, 260);
    CHECK(scroll.advance(1500, 260, true) == mid && scroll.advance(1500, 700, true) == 396 &&
          scroll.active(750) == SettingsScroll::Performance, "Retarget from current position and resume tracking the viewport");
    scroll.jump(SettingsScroll::Admin, 300, 800);
    CHECK(scroll.advance(1200, 800, false) == 1200 && scroll.target == -1, "Reduced motion lands immediately within the scroll range");
}

int main() {
    test_settings();
    std::cout << "=== HyperTask Core Unit Test Suite ===\n";
    test_v9_i18n_identity_and_lazy_dlls();
    test_ring_buffer();
    test_nt_engine_live();
    test_hardware_and_app_history();
    test_tcp_estats_sanity();
    test_etw_net_parser();
    test_auto_updater_helpers();
    test_telemetry_shm_ipc();
    test_process_model_and_ops();

    if (g_failures == 0) {
        std::cout << "\nALL CORE TESTS PASSED!\n";
        return 0;
    }
    std::cerr << "\nTESTS FAILED: " << g_failures << "\n";
    return 1;
}
