#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <tcpestats.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <powrprof.h>
#include <shellapi.h>
#include <wlanapi.h>
#include <wtsapi32.h>

#include "system_info.hpp"
#include "process_ops.hpp"
#include "win_compat.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ht::core {
namespace {

std::string wide_to_utf8(const wchar_t* src, int len = -1) {
    if (!src || len == 0) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, src, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, src, len, out.data(), needed, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::wstring utf8_to_wide(const std::string& src) {
    if (src.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, src.data(), static_cast<int>(src.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, src.data(), static_cast<int>(src.size()), out.data(), needed);
    return out;
}

std::string trim_spaces(std::string s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\0')) --b;
    return s.substr(a, b - a);
}

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (hay.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        size_t j = 0;
        for (; j < needle.size(); ++j) {
            unsigned char a = static_cast<unsigned char>(hay[i + j]);
            unsigned char b = static_cast<unsigned char>(needle[j]);
            if (a >= 'A' && a <= 'Z') a |= 0x20;
            if (b >= 'A' && b <= 'Z') b |= 0x20;
            if (a != b) break;
        }
        if (j == needle.size()) return true;
    }
    return false;
}

std::string shorten_cpu_brand(const std::string& brand) {
    std::string s = brand;
    for (const char* tok : {"Intel(R) ", "(R)", "(TM)", "CPU ", "Processor"}) {
        size_t pos = 0;
        while ((pos = s.find(tok, pos)) != std::string::npos) {
            s.erase(pos, std::strlen(tok));
        }
    }
    // Collapse double spaces
    std::string out;
    bool prev_sp = false;
    for (char c : s) {
        if (c == ' ') {
            if (!prev_sp && !out.empty()) out.push_back(' ');
            prev_sp = true;
        } else {
            out.push_back(c);
            prev_sp = false;
        }
    }
    return trim_spaces(out);
}

struct ProcessorPowerInfo {
    ULONG Number;
    ULONG MaxMhz;
    ULONG CurrentMhz;
    ULONG MhzLimit;
    ULONG MaxIdleState;
    ULONG CurrentIdleState;
};

void query_cpu_specs(CpuSpecs& cpu) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    cpu.logical_cores = std::max<uint32_t>(1, si.dwNumberOfProcessors);
    cpu.virtualization_enabled = IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED) != 0;

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t brand[256]{};
        DWORD sz = sizeof(brand);
        if (RegQueryValueExW(key, L"ProcessorNameString", nullptr, nullptr, reinterpret_cast<LPBYTE>(brand), &sz) == ERROR_SUCCESS) {
            cpu.brand_name = trim_spaces(wide_to_utf8(brand));
        }
        DWORD mhz = 0;
        sz = sizeof(mhz);
        if (RegQueryValueExW(key, L"~MHz", nullptr, nullptr, reinterpret_cast<LPBYTE>(&mhz), &sz) == ERROR_SUCCESS) {
            cpu.base_mhz = mhz;
            cpu.current_mhz = mhz;
        }
        RegCloseKey(key);
    }
    if (cpu.brand_name.empty()) cpu.brand_name = "x64 Processor";
    cpu.short_name = shorten_cpu_brand(cpu.brand_name);

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
    if (len > 0) {
        std::vector<BYTE> buf(len);
        if (GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()), &len)) {
            uint32_t cores = 0, sockets = 0;
            uint64_t l1 = 0, l2 = 0, l3 = 0;
            DWORD off = 0;
            while (off < len) {
                auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
                if (info->Size == 0) break;
                if (info->Relationship == RelationProcessorCore) ++cores;
                else if (info->Relationship == RelationProcessorPackage) ++sockets;
                else if (info->Relationship == RelationCache) {
                    const auto& c = info->Cache;
                    if (c.Level == 1) l1 += c.CacheSize;
                    else if (c.Level == 2) l2 += c.CacheSize;
                    else if (c.Level == 3) l3 += c.CacheSize;
                }
                off += info->Size;
            }
            if (cores > 0) cpu.physical_cores = cores;
            if (sockets > 0) cpu.sockets = sockets;
            cpu.l1_cache_bytes = l1;
            cpu.l2_cache_bytes = l2;
            cpu.l3_cache_bytes = l3;
        }
    }
}

void query_smbios_ram_specs(RamHardwareSpecs& ram) {
    const DWORD sig = ('R' << 24) | ('S' << 16) | ('M' << 8) | 'B';
    const UINT sz = GetSystemFirmwareTable(sig, 0, nullptr, 0);
    if (sz < 16 || sz > 1024 * 1024) return;

    std::vector<BYTE> buf(sz);
    if (GetSystemFirmwareTable(sig, 0, buf.data(), sz) != sz) return;

    const uint32_t tbl_len = *reinterpret_cast<const uint32_t*>(buf.data() + 4);
    const BYTE* ptr = buf.data() + 8;
    const BYTE* end = buf.data() + std::min<size_t>(sz, 8u + tbl_len);

    auto read_u16 = [](const BYTE* p) -> uint16_t {
        return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
    };

    while (ptr + 4 <= end) {
        const BYTE type = ptr[0];
        const BYTE length = ptr[1];
        if (length < 4 || ptr + length > end) break;

        if (type == 17 && length >= 0x17) {
            ++ram.slots_total;
            const uint16_t size_field = read_u16(ptr + 0x0C);
            if (size_field != 0 && size_field != 0xFFFF) {
                ++ram.slots_used;
                if (ram.form_factor.empty()) {
                    switch (ptr[0x0E]) {
                        case 0x09: ram.form_factor = "DIMM"; break;
                        case 0x0D: ram.form_factor = "SODIMM"; break;
                        case 0x0B: ram.form_factor = "板载芯片"; break;
                        default: ram.form_factor = "内存模块"; break;
                    }
                }
                if (ram.mem_type.empty()) {
                    switch (ptr[0x12]) {
                        case 0x18: ram.mem_type = "DDR3"; break;
                        case 0x1A: ram.mem_type = "DDR4"; break;
                        case 0x1D: ram.mem_type = "LPDDR3"; break;
                        case 0x1E: ram.mem_type = "LPDDR4"; break;
                        case 0x22: ram.mem_type = "DDR5"; break;
                        case 0x23: ram.mem_type = "LPDDR5"; break;
                        default: break;
                    }
                }
                uint32_t spd = 0;
                if (length >= 0x22) {
                    const uint16_t cfg = read_u16(ptr + 0x20);
                    if (cfg > 0 && cfg != 0xFFFF) spd = cfg;
                }
                if (spd == 0 && length >= 0x17) {
                    const uint16_t raw = read_u16(ptr + 0x15);
                    if (raw > 0 && raw != 0xFFFF) spd = raw;
                }
                if (spd > ram.speed_mts) ram.speed_mts = spd;
            }
        }
        const BYTE* next = ptr + length;
        while (next + 1 < end && !(next[0] == 0 && next[1] == 0)) ++next;
        ptr = next + 2;
    }
}

void query_disk_hardware(DiskHardwareInfo& dhw) {
    // Scan HARDWARE\DEVICEMAP\Scsi for physical NVMe/SSD model name (0 WMI, <0.05 ms!)
    HKEY scsi = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\Scsi", 0, KEY_READ, &scsi) == ERROR_SUCCESS) {
        wchar_t port_name[64];
        for (DWORD pi = 0;; ++pi) {
            DWORD plen = 64;
            if (RegEnumKeyExW(scsi, pi, port_name, &plen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            std::wstring base = std::wstring(L"HARDWARE\\DEVICEMAP\\Scsi\\") + port_name + L"\\Scsi Bus 0\\Target Id 0\\Logical Unit Id 0";
            HKEY lu = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, base.c_str(), 0, KEY_READ, &lu) == ERROR_SUCCESS) {
                wchar_t ident[256]{};
                DWORD sz = sizeof(ident);
                if (RegQueryValueExW(lu, L"Identifier", nullptr, nullptr, reinterpret_cast<LPBYTE>(ident), &sz) == ERROR_SUCCESS) {
                    std::string s = trim_spaces(wide_to_utf8(ident));
                    if (!s.empty()) {
                        if (contains_icase(s, "NVMe")) dhw.media_type = "SSD (NVMe)";
                        else if (contains_icase(s, "SSD")) dhw.media_type = "SSD";
                        else dhw.media_type = "SSD / 本地磁盘";
                        // Strip leading "NVMe    " prefix for clean model display
                        size_t pos = s.find("NVMe");
                        if (pos == 0) s = trim_spaces(s.substr(4));
                        dhw.model = s;
                        RegCloseKey(lu);
                        break;
                    }
                }
                RegCloseKey(lu);
            }
        }
        RegCloseKey(scsi);
    }
    if (dhw.media_type.empty()) dhw.media_type = "SSD";
    if (dhw.model.empty()) dhw.model = "本地固定磁盘";
}

void query_wifi_ssid(std::string& out_ssid) {
    out_ssid.clear();
    // Dynamic load + immediate FreeLibrary so wlanapi.dll does not stay resident in Working Set!
    HMODULE hWlan = LoadLibraryW(L"wlanapi.dll");
    if (!hWlan) return;

    using FnOpen = DWORD(WINAPI*)(DWORD, PVOID, PDWORD, PHANDLE);
    using FnEnum = DWORD(WINAPI*)(HANDLE, PVOID, PWLAN_INTERFACE_INFO_LIST*);
    using FnQuery = DWORD(WINAPI*)(HANDLE, const GUID*, WLAN_INTF_OPCODE, PVOID, PDWORD, PVOID*, PWLAN_OPCODE_VALUE_TYPE);
    using FnFree = VOID(WINAPI*)(PVOID);
    using FnClose = DWORD(WINAPI*)(HANDLE, PVOID);

    auto pOpen = reinterpret_cast<FnOpen>(reinterpret_cast<void*>(GetProcAddress(hWlan, "WlanOpenHandle")));
    auto pEnum = reinterpret_cast<FnEnum>(reinterpret_cast<void*>(GetProcAddress(hWlan, "WlanEnumInterfaces")));
    auto pQuery = reinterpret_cast<FnQuery>(reinterpret_cast<void*>(GetProcAddress(hWlan, "WlanQueryInterface")));
    auto pFree = reinterpret_cast<FnFree>(reinterpret_cast<void*>(GetProcAddress(hWlan, "WlanFreeMemory")));
    auto pClose = reinterpret_cast<FnClose>(reinterpret_cast<void*>(GetProcAddress(hWlan, "WlanCloseHandle")));

    if (pOpen && pEnum && pQuery && pFree && pClose) {
        DWORD negotiated = 0;
        HANDLE client = nullptr;
        if (pOpen(2, nullptr, &negotiated, &client) == ERROR_SUCCESS && client) {
            PWLAN_INTERFACE_INFO_LIST list = nullptr;
            if (pEnum(client, nullptr, &list) == ERROR_SUCCESS && list) {
                for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
                    if (list->InterfaceInfo[i].isState != wlan_interface_state_connected) continue;
                    DWORD data_sz = 0;
                    PWLAN_CONNECTION_ATTRIBUTES conn = nullptr;
                    WLAN_OPCODE_VALUE_TYPE op{};
                    if (pQuery(client, &list->InterfaceInfo[i].InterfaceGuid,
                               wlan_intf_opcode_current_connection, nullptr,
                               &data_sz, reinterpret_cast<PVOID*>(&conn), &op) == ERROR_SUCCESS && conn) {
                        const auto& ssid = conn->wlanAssociationAttributes.dot11Ssid;
                        if (ssid.uSSIDLength > 0 && ssid.uSSIDLength <= DOT11_SSID_MAX_LENGTH) {
                            out_ssid.assign(reinterpret_cast<const char*>(ssid.ucSSID), ssid.uSSIDLength);
                        }
                        pFree(conn);
                        if (!out_ssid.empty()) break;
                    }
                }
                pFree(list);
            }
            pClose(client, nullptr);
        }
    }
    FreeLibrary(hWlan);
}

void query_gpu_and_npu_registry(GpuInfo& gpu, NpuInfo& npu, uint64_t total_ram_bytes) {
    // 1. GPU from Display class {4d36e968-e325-11ce-bfc1-08002be10318} (skip Virtual display adapters!)
    const wchar_t* gpu_cls = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, gpu_cls, 0, KEY_READ, &root) == ERROR_SUCCESS) {
        wchar_t sub[32];
        for (DWORD i = 0;; ++i) {
            DWORD slen = 32;
            if (RegEnumKeyExW(root, i, sub, &slen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY sk = nullptr;
            if (RegOpenKeyExW(root, sub, 0, KEY_READ, &sk) == ERROR_SUCCESS) {
                wchar_t desc[256]{}, ver[128]{}, date[128]{};
                DWORD dsz = sizeof(desc), vsz = sizeof(ver), dtsz = sizeof(date);
                if (RegQueryValueExW(sk, L"DriverDesc", nullptr, nullptr, reinterpret_cast<LPBYTE>(desc), &dsz) == ERROR_SUCCESS) {
                    std::string name = trim_spaces(wide_to_utf8(desc));
                    if (!name.empty() && !contains_icase(name, "Virtual") && !contains_icase(name, "Basic Display")) {
                        gpu.available = true;
                        gpu.name = name;
                        if (RegQueryValueExW(sk, L"DriverVersion", nullptr, nullptr, reinterpret_cast<LPBYTE>(ver), &vsz) == ERROR_SUCCESS) {
                            gpu.driver_version = trim_spaces(wide_to_utf8(ver));
                        }
                        if (RegQueryValueExW(sk, L"DriverDate", nullptr, nullptr, reinterpret_cast<LPBYTE>(date), &dtsz) == ERROR_SUCCESS) {
                            gpu.driver_date = trim_spaces(wide_to_utf8(date));
                        }
                        uint64_t qw_mem = 0;
                        DWORD msz = sizeof(qw_mem);
                        if (RegQueryValueExW(sk, L"HardwareInformation.qwMemorySize", nullptr, nullptr, reinterpret_cast<LPBYTE>(&qw_mem), &msz) == ERROR_SUCCESS && qw_mem > 0) {
                            gpu.dedicated_total_bytes = qw_mem;
                        } else {
                            DWORD dw_mem = 0;
                            msz = sizeof(dw_mem);
                            if (RegQueryValueExW(sk, L"HardwareInformation.MemorySize", nullptr, nullptr, reinterpret_cast<LPBYTE>(&dw_mem), &msz) == ERROR_SUCCESS && dw_mem > 0) {
                                gpu.dedicated_total_bytes = dw_mem;
                            }
                        }
                        gpu.shared_total_bytes = total_ram_bytes / 2;
                        RegCloseKey(sk);
                        break;
                    }
                }
                RegCloseKey(sk);
            }
        }
        RegCloseKey(root);
    }

    // 2. NPU from ComputeAccelerator class {f01a9d53-3ff6-48d2-9f97-c8a7004be10c}
    const wchar_t* npu_cls = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{f01a9d53-3ff6-48d2-9f97-c8a7004be10c}";
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, npu_cls, 0, KEY_READ, &root) == ERROR_SUCCESS) {
        wchar_t sub[32];
        for (DWORD i = 0;; ++i) {
            DWORD slen = 32;
            if (RegEnumKeyExW(root, i, sub, &slen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY sk = nullptr;
            if (RegOpenKeyExW(root, sub, 0, KEY_READ, &sk) == ERROR_SUCCESS) {
                wchar_t desc[256]{}, ver[128]{}, date[128]{};
                DWORD dsz = sizeof(desc), vsz = sizeof(ver), dtsz = sizeof(date);
                if (RegQueryValueExW(sk, L"DriverDesc", nullptr, nullptr, reinterpret_cast<LPBYTE>(desc), &dsz) == ERROR_SUCCESS) {
                    std::string name = trim_spaces(wide_to_utf8(desc));
                    if (!name.empty()) {
                        npu.available = true;
                        npu.name = name;
                        if (RegQueryValueExW(sk, L"DriverVersion", nullptr, nullptr, reinterpret_cast<LPBYTE>(ver), &vsz) == ERROR_SUCCESS) {
                            npu.driver_version = trim_spaces(wide_to_utf8(ver));
                        }
                        if (RegQueryValueExW(sk, L"DriverDate", nullptr, nullptr, reinterpret_cast<LPBYTE>(date), &dtsz) == ERROR_SUCCESS) {
                            npu.driver_date = trim_spaces(wide_to_utf8(date));
                        }
                        npu.shared_total_bytes = total_ram_bytes / 2;
                        RegCloseKey(sk);
                        break;
                    }
                }
                RegCloseKey(sk);
            }
        }
        RegCloseKey(root);
    }
}

// Direct 10us kernel PhysicalDrive0 monitor via IOCTL_DISK_PERFORMANCE (0x00070020).
// Works for BOTH standard non-admin and admin users on Win7 SP1 - Win11 with zero PDH overhead!
struct DiskPerfMonitor {
    struct alignas(8) HT_DISK_PERFORMANCE {
        LARGE_INTEGER BytesRead;
        LARGE_INTEGER BytesWritten;
        LARGE_INTEGER ReadTime;
        LARGE_INTEGER WriteTime;
        LARGE_INTEGER IdleTime;
        DWORD ReadCount;
        DWORD WriteCount;
        DWORD QueueDepth;
        DWORD SplitCount;
        LARGE_INTEGER QueryTime;
        DWORD StorageDeviceNumber;
        WCHAR StorageManagerName[8];
    };
    static_assert(sizeof(HT_DISK_PERFORMANCE) >= 88, "HT_DISK_PERFORMANCE must match Win32 DISK_PERFORMANCE");

    static constexpr DWORD kIoctlDiskPerformance = 0x00070020u;
    static constexpr size_t kDiskRingCap = 24;
    static constexpr uint64_t kMinDiskWindowUs = 350'000ULL;
    static constexpr uint64_t kMaxGapUs = 30'000'000ULL;

    struct Slot {
        uint64_t qpc_us = 0;
        HT_DISK_PERFORMANCE perf{};
    };

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bool open_tried_ = false;
    bool available_ = false;
    double qpc_freq_us_ = 1.0;
    std::array<Slot, kDiskRingCap> ring_{};
    size_t head_ = 0;
    size_t count_ = 0;

    ~DiskPerfMonitor() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }

    uint64_t now_us() const noexcept {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / qpc_freq_us_);
    }

    void ensure_open() noexcept {
        if (open_tried_) return;
        open_tried_ = true;
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        qpc_freq_us_ = f.QuadPart > 0 ? (static_cast<double>(f.QuadPart) / 1'000'000.0) : 1.0;

        handle_ = CreateFileW(L"\\\\.\\PhysicalDrive0", 0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, 0, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            available_ = false;
            return;
        }
        BYTE buf[128]{};
        DWORD ret = 0;
        if (DeviceIoControl(handle_, kIoctlDiskPerformance, nullptr, 0, buf, sizeof(buf), &ret, nullptr) &&
            ret >= 56) {
            available_ = true;
            Slot& s = ring_[0];
            s.qpc_us = now_us();
            std::memcpy(&s.perf, buf, std::min<size_t>(ret, sizeof(HT_DISK_PERFORMANCE)));
            head_ = 0;
            count_ = 1;
        } else {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
            available_ = false;
        }
    }

    bool available() noexcept {
        ensure_open();
        return available_;
    }

    void reset_baselines() noexcept {
        head_ = 0;
        count_ = 0;
    }

    bool poll(DiskHardwareInfo& disk_hw) noexcept {
        ensure_open();
        if (!available_ || handle_ == INVALID_HANDLE_VALUE) {
            disk_hw.has_ioctl_rates = false;
            return false;
        }

        BYTE buf[128]{};
        DWORD ret = 0;
        if (!DeviceIoControl(handle_, kIoctlDiskPerformance, nullptr, 0, buf, sizeof(buf), &ret, nullptr) ||
            ret < 56) {
            disk_hw.has_ioctl_rates = false;
            return false;
        }

        HT_DISK_PERFORMANCE cur{};
        std::memcpy(&cur, buf, std::min<size_t>(ret, sizeof(HT_DISK_PERFORMANCE)));
        const uint64_t now_t = now_us();

        if (count_ == 0) {
            ring_[0] = Slot{now_t, cur};
            head_ = 0;
            count_ = 1;
            disk_hw.has_ioctl_rates = true;
            return true;
        }

        // Guard against clock rewind or huge suspend/hibernation gap
        const uint64_t last_t = ring_[head_].qpc_us;
        if (now_t < last_t || (now_t - last_t) > kMaxGapUs) {
            ring_[0] = Slot{now_t, cur};
            head_ = 0;
            count_ = 1;
            disk_hw.active_percent = 0.0f;
            disk_hw.avg_response_ms = 0.0f;
            disk_hw.read_bps = 0;
            disk_hw.write_bps = 0;
            disk_hw.has_ioctl_rates = true;
            return true;
        }

        size_t ref_idx = (head_ + kDiskRingCap - (count_ - 1)) % kDiskRingCap;
        for (size_t back = 0; back < count_; ++back) {
            const size_t idx = (head_ + kDiskRingCap - back) % kDiskRingCap;
            if (now_t >= ring_[idx].qpc_us && (now_t - ring_[idx].qpc_us) >= kMinDiskWindowUs) {
                ref_idx = idx;
                break;
            }
        }
        const auto& ref = ring_[ref_idx];
        const int64_t d_query = cur.QueryTime.QuadPart - ref.perf.QueryTime.QuadPart;
        const int64_t d_idle = cur.IdleTime.QuadPart - ref.perf.IdleTime.QuadPart;
        const double qpc_sec = (now_t > ref.qpc_us) ? (static_cast<double>(now_t - ref.qpc_us) / 1'000'000.0) : 0.0;

        if (d_query > 0) {
            const double idle_ratio = (d_idle >= 0) ? (static_cast<double>(d_idle) / static_cast<double>(d_query)) : 0.0;
            disk_hw.active_percent = static_cast<float>(std::clamp((1.0 - idle_ratio) * 100.0, 0.0, 100.0));
        }

        const uint64_t d_read_cnt = static_cast<uint64_t>(cur.ReadCount - ref.perf.ReadCount);
        const uint64_t d_write_cnt = static_cast<uint64_t>(cur.WriteCount - ref.perf.WriteCount);
        const uint64_t d_ops = d_read_cnt + d_write_cnt;
        if (d_ops > 0) {
            const int64_t d_rt = (cur.ReadTime.QuadPart >= ref.perf.ReadTime.QuadPart)
                                     ? (cur.ReadTime.QuadPart - ref.perf.ReadTime.QuadPart) : 0;
            const int64_t d_wt = (cur.WriteTime.QuadPart >= ref.perf.WriteTime.QuadPart)
                                     ? (cur.WriteTime.QuadPart - ref.perf.WriteTime.QuadPart) : 0;
            const double avg_ms = (static_cast<double>(d_rt + d_wt) / 10000.0) / static_cast<double>(d_ops);
            disk_hw.avg_response_ms = static_cast<float>(std::clamp(avg_ms, 0.0, 9999.0));
        } else {
            disk_hw.avg_response_ms = 0.0f;
        }

        const double dt_sec = (d_query > 0) ? (static_cast<double>(d_query) / 10'000'000.0) : qpc_sec;
        if (dt_sec > 0.005 && dt_sec < 30.0) {
            const uint64_t dr = (cur.BytesRead.QuadPart >= ref.perf.BytesRead.QuadPart)
                                    ? static_cast<uint64_t>(cur.BytesRead.QuadPart - ref.perf.BytesRead.QuadPart) : 0ULL;
            const uint64_t dw = (cur.BytesWritten.QuadPart >= ref.perf.BytesWritten.QuadPart)
                                    ? static_cast<uint64_t>(cur.BytesWritten.QuadPart - ref.perf.BytesWritten.QuadPart) : 0ULL;
            disk_hw.read_bps = static_cast<uint64_t>(static_cast<double>(dr) / dt_sec);
            disk_hw.write_bps = static_cast<uint64_t>(static_cast<double>(dw) / dt_sec);
        } else {
            disk_hw.read_bps = 0;
            disk_hw.write_bps = 0;
        }

        disk_hw.has_ioctl_rates = true;

        head_ = (head_ + 1) % kDiskRingCap;
        ring_[head_] = Slot{now_t, cur};
        if (count_ < kDiskRingCap) ++count_;
        return true;
    }
};

DiskPerfMonitor g_disk_perf;

// Lightweight native PDH GPU, NPU & fallback PhysicalDisk Telemetry (exact same Windows 11 counters as Taskmgr.exe, ZERO dxgi.dll!)
// Uses zero-alloc stack/reusable-scratch parsing over a 24-slot rolling raw baseline ring (>=350ms sliding window).
struct PdhGpuNpuMonitor {
    using FnOpenQueryW = PDH_STATUS(WINAPI*)(LPCWSTR, DWORD_PTR, PDH_HQUERY*);
    using FnAddCounterW = PDH_STATUS(WINAPI*)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER*);
    using FnCollect = PDH_STATUS(WINAPI*)(PDH_HQUERY);
    using FnGetArrW = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PPDH_FMT_COUNTERVALUE_ITEM_W);
    using FnGetVal = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, DWORD, LPDWORD, PPDH_FMT_COUNTERVALUE);
    using FnGetRawVal = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, LPDWORD, PPDH_RAW_COUNTER);
    using FnGetRawArrW = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, LPDWORD, LPDWORD, PPDH_RAW_COUNTER_ITEM_W);
    using FnCalcFromRaw = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, DWORD, PPDH_RAW_COUNTER, PPDH_RAW_COUNTER, PPDH_FMT_COUNTERVALUE);

    struct GpuRawEntry {
        uint64_t hash = 0;
        int64_t first = 0;
        int64_t second = 0;
    };

    struct LuidMem {
        uint64_t luid = 0;
        uint64_t ded = 0;
        uint64_t shr = 0;
    };

    struct EngAccum {
        char key[32]{};
        double sum = 0.0;
    };

    struct PidEngSample {
        uint32_t pid = 0;
        uint16_t eng_idx = 0;
        double val = 0.0;
    };

    static constexpr size_t kPdhRingCap = 24;
    struct PdhRawSlot {
        uint64_t qpc_us = 0;
        bool has_disk_active = false;
        bool has_disk_resp = false;
        PDH_RAW_COUNTER disk_active{};
        PDH_RAW_COUNTER disk_resp{};
        std::vector<GpuRawEntry> gpu_entries; // sorted by hash, active FirstValue > 0 only (~100 entries)
    };

    FnOpenQueryW p_open = nullptr;
    FnAddCounterW p_add = nullptr;
    FnCollect p_collect = nullptr;
    FnGetArrW p_get_arr = nullptr;
    FnGetVal p_get_val = nullptr;
    FnGetRawVal p_get_raw_val = nullptr;
    FnGetRawArrW p_get_raw_arr = nullptr;
    FnCalcFromRaw p_calc_raw = nullptr;
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER c_engine = nullptr;
    PDH_HCOUNTER c_mem_ded = nullptr;
    PDH_HCOUNTER c_mem_shr = nullptr;
    PDH_HCOUNTER c_disk_active = nullptr;
    PDH_HCOUNTER c_disk_resp = nullptr;
    std::vector<BYTE> scratch;
    std::vector<PidEngSample> pid_scratch_;
    std::array<PdhRawSlot, kPdhRingCap> ring_{};
    size_t ring_head_ = 0;
    size_t ring_count_ = 0;
    bool initialized = false;
    bool primed = false;
    uint64_t last_vram_qpc_us = 0;
    uint64_t cached_gpu_luid_ = 0;
    double qpc_freq_us = 1.0;

    static uint64_t hash_wide(const wchar_t* s) noexcept {
        uint64_t h = 14695981039346656037ULL;
        if (!s) return h;
        while (*s) {
            h ^= static_cast<uint16_t>(*s++);
            h *= 1099511628211ULL;
        }
        return h;
    }

    uint64_t now_us() const noexcept {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / qpc_freq_us);
    }

    void reset_baselines() noexcept {
        ring_head_ = 0;
        ring_count_ = 0;
        last_vram_qpc_us = 0;
    }

    void capture_raw_slot(PdhRawSlot& dst, uint64_t ts_us, bool capture_gpu_items) {
        dst.qpc_us = ts_us;
        dst.has_disk_active = false;
        dst.has_disk_resp = false;
        dst.gpu_entries.clear();
        if (p_get_raw_val) {
            DWORD dtype = 0;
            if (c_disk_active && p_get_raw_val(c_disk_active, &dtype, &dst.disk_active) == ERROR_SUCCESS &&
                dst.disk_active.CStatus == ERROR_SUCCESS) {
                dst.has_disk_active = true;
            }
            if (c_disk_resp && p_get_raw_val(c_disk_resp, &dtype, &dst.disk_resp) == ERROR_SUCCESS &&
                dst.disk_resp.CStatus == ERROR_SUCCESS) {
                dst.has_disk_resp = true;
            }
        }
        if (capture_gpu_items && c_engine && p_get_raw_arr) {
            DWORD buf_sz = 0, item_cnt = 0;
            PDH_STATUS st = p_get_raw_arr(c_engine, &buf_sz, &item_cnt, nullptr);
            if (st == static_cast<PDH_STATUS>(PDH_MORE_DATA) && buf_sz > 0) {
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 8192);
                auto* items = reinterpret_cast<PPDH_RAW_COUNTER_ITEM_W>(scratch.data());
                if (p_get_raw_arr(c_engine, &buf_sz, &item_cnt, items) == ERROR_SUCCESS) {
                    if (dst.gpu_entries.capacity() < 192) dst.gpu_entries.reserve(192);
                    for (DWORD i = 0; i < item_cnt; ++i) {
                        const auto& rv = items[i].RawValue;
                        if (rv.CStatus != ERROR_SUCCESS || !items[i].szName || rv.FirstValue <= 0) continue;
                        dst.gpu_entries.push_back(GpuRawEntry{hash_wide(items[i].szName), rv.FirstValue, rv.SecondValue});
                    }
                    std::sort(dst.gpu_entries.begin(), dst.gpu_entries.end(),
                              [](const GpuRawEntry& a, const GpuRawEntry& b) { return a.hash < b.hash; });
                }
            }
        }
    }

    void ensure_init() {
        if (initialized) return;
        initialized = true;
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        qpc_freq_us = freq.QuadPart > 0 ? (static_cast<double>(freq.QuadPart) / 1'000'000.0) : 1.0;
        HMODULE pdh = LoadLibraryW(L"pdh.dll");
        if (!pdh) return;
        p_open = reinterpret_cast<FnOpenQueryW>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhOpenQueryW")));
        p_add = reinterpret_cast<FnAddCounterW>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhAddEnglishCounterW")));
        p_collect = reinterpret_cast<FnCollect>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhCollectQueryData")));
        p_get_arr = reinterpret_cast<FnGetArrW>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhGetFormattedCounterArrayW")));
        p_get_val = reinterpret_cast<FnGetVal>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhGetFormattedCounterValue")));
        p_get_raw_val = reinterpret_cast<FnGetRawVal>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhGetRawCounterValue")));
        p_get_raw_arr = reinterpret_cast<FnGetRawArrW>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhGetRawCounterArrayW")));
        p_calc_raw = reinterpret_cast<FnCalcFromRaw>(reinterpret_cast<void*>(GetProcAddress(pdh, "PdhCalculateCounterFromRawValue")));
        if (!p_open || !p_add || !p_collect || !p_get_arr) return;
        if (p_open(nullptr, 0, &query) != ERROR_SUCCESS) {
            query = nullptr;
            return;
        }
        p_add(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &c_engine);
        p_add(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &c_mem_ded);
        p_add(query, L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &c_mem_shr);
        // Skip PhysicalDisk PDH counters when direct IOCTL_DISK_PERFORMANCE is available
        if (!g_disk_perf.available()) {
            p_add(query, L"\\PhysicalDisk(_Total)\\% Disk Time", 0, &c_disk_active);
            p_add(query, L"\\PhysicalDisk(_Total)\\Avg. Disk sec/Transfer", 0, &c_disk_resp);
        }
        if (p_collect(query) == ERROR_SUCCESS) {
            capture_raw_slot(ring_[0], now_us(), true);
            ring_head_ = 0;
            ring_count_ = 1;
            primed = true;
        }
    }

    static uint32_t parse_hex_u32(const wchar_t*& p) noexcept {
        if (p[0] == L'0' && (p[1] == L'x' || p[1] == L'X')) p += 2;
        uint32_t v = 0;
        while (*p) {
            wchar_t c = *p;
            uint32_t d = 0;
            if (c >= L'0' && c <= L'9') d = static_cast<uint32_t>(c - L'0');
            else if (c >= L'a' && c <= L'f') d = static_cast<uint32_t>(c - L'a' + 10);
            else if (c >= L'A' && c <= L'F') d = static_cast<uint32_t>(c - L'A' + 10);
            else break;
            v = (v << 4) | d;
            ++p;
        }
        return v;
    }

    // Zero-alloc LUID parser: luid_0x00000000_0x0001285F_phys_0 -> packed uint64_t (high << 32 | low)
    static uint64_t parse_luid_tag(const wchar_t* inst) noexcept {
        if (!inst) return 0;
        const wchar_t* p = wcsstr(inst, L"luid_");
        if (!p) return 0;
        p += 5;
        const uint32_t hi = parse_hex_u32(p);
        if (*p == L'_') ++p;
        const uint32_t lo = parse_hex_u32(p);
        const uint64_t packed = (static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo);
        return packed == 0 ? 0ULL : packed;
    }

    static std::string prettify_engine_label(const std::string& raw_key) {
        if (raw_key == "3d") return "3D";
        if (raw_key == "copy") return "Copy";
        if (raw_key == "videodecode") return "Video Decode";
        if (raw_key == "videoprocessing") return "Video Processing";
        if (raw_key == "videoencode") return "Video Encode";
        if (raw_key == "compute") return "Compute";
        if (raw_key == "compute_0") return "Compute 0";
        if (raw_key == "compute_1") return "Compute 1";
        if (raw_key == "gsc") return "GSC";
        if (raw_key == "gdirender") return "GDI Render";
        if (raw_key == "security") return "Security";
        if (raw_key == "vr") return "VR";
        if (raw_key == "overlay") return "Overlay";
        std::string out = raw_key;
        if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 32);
        return out;
    }

    static uint32_t extract_pid_tag(const wchar_t* inst) noexcept {
        if (!inst) return 0;
        const wchar_t* p = wcsstr(inst, L"pid_");
        if (!p) return 0;
        p += 4;
        uint32_t pid = 0;
        while (*p >= L'0' && *p <= L'9') {
            pid = pid * 10u + static_cast<uint32_t>(*p - L'0');
            ++p;
        }
        return pid;
    }

    // Zero-alloc lowercase ASCII engine key parser directly into stack buffer
    static size_t parse_engtype_key(const wchar_t* inst, char* out, size_t cap) noexcept {
        if (!inst || cap < 2) return 0;
        const wchar_t* p = wcsstr(inst, L"engtype_");
        if (!p) return 0;
        p += 8;
        size_t n = 0;
        while (*p && n + 1 < cap) {
            wchar_t c = *p++;
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c | 0x20);
            out[n++] = (c < 128) ? static_cast<char>(c) : '_';
        }
        out[n] = '\0';
        return n;
    }

    static int find_or_add_eng_accum(EngAccum* arr, size_t& count, size_t cap, const char* key) noexcept {
        for (size_t i = 0; i < count; ++i) {
            if (std::strcmp(arr[i].key, key) == 0) return static_cast<int>(i);
        }
        if (count >= cap) return -1;
        std::strncpy(arr[count].key, key, sizeof(arr[count].key) - 1);
        arr[count].key[sizeof(arr[count].key) - 1] = '\0';
        arr[count].sum = 0.0;
        return static_cast<int>(count++);
    }

    void push_histories(GpuInfo& gpu, NpuInfo& npu) {
        for (auto& e : gpu.engines) {
            e.history.push(e.util_percent);
        }
        gpu.util_history.push(gpu.util_overall);
        gpu.eng_3d_history.push(gpu.util_3d);
        gpu.eng_copy_history.push(gpu.util_copy);
        gpu.eng_decode_history.push(gpu.util_video_decode);
        gpu.eng_proc_history.push(gpu.util_video_proc);
        gpu.mem_history.push(gpu.mem_usage_percent);
        if (npu.available) {
            npu.util_history.push(npu.util_percent);
            const float npu_mp = npu.shared_total_bytes > 0
                                     ? static_cast<float>(static_cast<double>(npu.shared_used_bytes) / static_cast<double>(npu.shared_total_bytes) * 100.0)
                                     : 0.0f;
            npu.mem_history.push(std::clamp(npu_mp, 0.0f, 100.0f));
        }
    }

    void poll(GpuInfo& gpu, NpuInfo& npu, DiskHardwareInfo& disk_hw,
              std::unordered_map<uint32_t, float>& pid_util,
              bool collect_pid_util = true, bool use_pdh_disk = false) {
        ensure_init();
        if (!query || !primed || !p_collect || !p_get_arr) return;

        if (p_collect(query) != ERROR_SUCCESS) {
            if (!gpu.engines.empty()) push_histories(gpu, npu);
            return;
        }

        const uint64_t now_t = now_us();

        // Guard against stale baseline after sleep/hibernation or >15s suspend gap
        if (ring_count_ > 0) {
            const uint64_t last_t = ring_[ring_head_].qpc_us;
            if (now_t < last_t || (now_t - last_t) > 15'000'000ULL) {
                capture_raw_slot(ring_[0], now_t, true);
                ring_head_ = 0;
                ring_count_ = 1;
                gpu.util_overall = 0.0f;
                gpu.util_3d = 0.0f;
                gpu.util_copy = 0.0f;
                gpu.util_video_decode = 0.0f;
                gpu.util_video_proc = 0.0f;
                if (npu.available) npu.util_percent = 0.0f;
                if (collect_pid_util) pid_util.clear();
                push_histories(gpu, npu);
                return;
            }
        }

        // Pick newest raw baseline slot aged >=350ms (falling back to oldest during initial startup <350ms)
        constexpr uint64_t kMinPdhWindowUs = 350'000ULL;
        const PdhRawSlot* ref_slot = nullptr;
        if (ring_count_ > 0) {
            size_t ref_idx = (ring_head_ + kPdhRingCap - (ring_count_ - 1)) % kPdhRingCap;
            for (size_t back = 0; back < ring_count_; ++back) {
                const size_t idx = (ring_head_ + kPdhRingCap - back) % kPdhRingCap;
                if (now_t >= ring_[idx].qpc_us && (now_t - ring_[idx].qpc_us) >= kMinPdhWindowUs) {
                    ref_idx = idx;
                    break;
                }
            }
            ref_slot = &ring_[ref_idx];
        }

        const size_t next_idx = (ring_count_ == 0) ? 0 : ((ring_head_ + 1) % kPdhRingCap);
        PdhRawSlot& cur_slot = ring_[next_idx];
        if (ref_slot == &cur_slot) {
            ref_slot = &ring_[ring_head_];
        }

        capture_raw_slot(cur_slot, now_t, false);

        // 0. Fallback PhysicalDisk Active Time (%) & Avg Response Time (ms) only when IOCTL_DISK_PERFORMANCE is unavailable
        if (use_pdh_disk && (c_disk_active || c_disk_resp)) {
            bool disk_active_ok = false;
            bool disk_resp_ok = false;
            if (ref_slot && p_calc_raw) {
                if (c_disk_active && cur_slot.has_disk_active && ref_slot->has_disk_active) {
                    PDH_FMT_COUNTERVALUE cv{};
                    PDH_RAW_COUNTER r_cur = cur_slot.disk_active;
                    PDH_RAW_COUNTER r_ref = ref_slot->disk_active;
                    if (p_calc_raw(c_disk_active, PDH_FMT_DOUBLE, &r_cur, &r_ref, &cv) == ERROR_SUCCESS &&
                        cv.CStatus == ERROR_SUCCESS && std::isfinite(cv.doubleValue)) {
                        disk_hw.active_percent = static_cast<float>(std::clamp(cv.doubleValue, 0.0, 100.0));
                        disk_active_ok = true;
                    }
                }
                if (c_disk_resp && cur_slot.has_disk_resp && ref_slot->has_disk_resp) {
                    PDH_FMT_COUNTERVALUE cv{};
                    PDH_RAW_COUNTER r_cur = cur_slot.disk_resp;
                    PDH_RAW_COUNTER r_ref = ref_slot->disk_resp;
                    if (p_calc_raw(c_disk_resp, PDH_FMT_DOUBLE, &r_cur, &r_ref, &cv) == ERROR_SUCCESS &&
                        cv.CStatus == ERROR_SUCCESS && std::isfinite(cv.doubleValue) && cv.doubleValue >= 0.0) {
                        disk_hw.avg_response_ms = static_cast<float>(std::clamp(cv.doubleValue * 1000.0, 0.0, 9999.0));
                        disk_resp_ok = true;
                    }
                }
            }
            if (p_get_val) {
                if (!disk_active_ok && c_disk_active) {
                    PDH_FMT_COUNTERVALUE cv{};
                    if (p_get_val(c_disk_active, PDH_FMT_DOUBLE, nullptr, &cv) == ERROR_SUCCESS &&
                        cv.CStatus == ERROR_SUCCESS && std::isfinite(cv.doubleValue)) {
                        disk_hw.active_percent = static_cast<float>(std::clamp(cv.doubleValue, 0.0, 100.0));
                    }
                }
                if (!disk_resp_ok && c_disk_resp) {
                    PDH_FMT_COUNTERVALUE cv{};
                    if (p_get_val(c_disk_resp, PDH_FMT_DOUBLE, nullptr, &cv) == ERROR_SUCCESS &&
                        cv.CStatus == ERROR_SUCCESS && std::isfinite(cv.doubleValue) && cv.doubleValue >= 0.0) {
                        disk_hw.avg_response_ms = static_cast<float>(std::clamp(cv.doubleValue * 1000.0, 0.0, 9999.0));
                    }
                }
            }
        }

        // 1. Read Dedicated & Shared GPU Adapter Memory per LUID (zero-alloc stack table, refresh at >=180ms)
        const bool refresh_vram = (cached_gpu_luid_ == 0 || now_t < last_vram_qpc_us || (now_t - last_vram_qpc_us) >= 180'000ULL);
        if (refresh_vram) {
            constexpr size_t kMaxLuids = 16;
            LuidMem mem_arr[kMaxLuids]{};
            size_t mem_cnt = 0;

            auto read_mem_counter = [&](PDH_HCOUNTER hc, bool is_ded) {
                if (!hc) return;
                DWORD buf_sz = 0, item_cnt = 0;
                PDH_STATUS st = p_get_arr(hc, PDH_FMT_LARGE, &buf_sz, &item_cnt, nullptr);
                if (st != static_cast<PDH_STATUS>(PDH_MORE_DATA) || buf_sz == 0) return;
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 4096);
                auto* items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(scratch.data());
                if (p_get_arr(hc, PDH_FMT_LARGE, &buf_sz, &item_cnt, items) == ERROR_SUCCESS) {
                    for (DWORD i = 0; i < item_cnt; ++i) {
                        if (items[i].FmtValue.CStatus != ERROR_SUCCESS) continue;
                        const uint64_t luid = parse_luid_tag(items[i].szName);
                        if (luid == 0) continue;
                        size_t slot = mem_cnt;
                        for (size_t j = 0; j < mem_cnt; ++j) {
                            if (mem_arr[j].luid == luid) { slot = j; break; }
                        }
                        if (slot == mem_cnt) {
                            if (mem_cnt >= kMaxLuids) continue;
                            mem_arr[mem_cnt].luid = luid;
                            ++mem_cnt;
                        }
                        const uint64_t v = items[i].FmtValue.largeValue > 0 ? static_cast<uint64_t>(items[i].FmtValue.largeValue) : 0ULL;
                        if (is_ded) mem_arr[slot].ded = v;
                        else mem_arr[slot].shr = v;
                    }
                }
            };
            read_mem_counter(c_mem_ded, true);
            read_mem_counter(c_mem_shr, false);

            size_t best_idx = mem_cnt;
            uint64_t best_mem = 0;
            for (size_t i = 0; i < mem_cnt; ++i) {
                const uint64_t tot = mem_arr[i].ded + mem_arr[i].shr;
                if (best_idx == mem_cnt || tot > best_mem) {
                    best_mem = tot;
                    best_idx = i;
                }
            }
            if (best_idx < mem_cnt) {
                cached_gpu_luid_ = mem_arr[best_idx].luid;
                gpu.dedicated_used_bytes = mem_arr[best_idx].ded;
                gpu.shared_used_bytes = mem_arr[best_idx].shr;
                const bool use_dedicated = (gpu.dedicated_total_bytes >= 512ULL * 1024ULL * 1024ULL) &&
                                           (gpu.dedicated_used_bytes > 32ULL * 1024ULL * 1024ULL || gpu.shared_used_bytes == 0);
                const uint64_t denom = use_dedicated ? gpu.dedicated_total_bytes : gpu.shared_total_bytes;
                const uint64_t numer = use_dedicated ? gpu.dedicated_used_bytes : gpu.shared_used_bytes;
                gpu.mem_usage_percent = denom > 0 ? static_cast<float>(std::clamp(static_cast<double>(numer) / static_cast<double>(denom) * 100.0, 0.0, 100.0)) : 0.0f;
            }
            if (npu.available && mem_cnt > 0) {
                uint64_t npu_shr = 0;
                for (size_t i = 0; i < mem_cnt; ++i) {
                    if (mem_arr[i].luid != cached_gpu_luid_) npu_shr = std::max(npu_shr, mem_arr[i].shr);
                }
                npu.shared_used_bytes = npu_shr;
            }
            last_vram_qpc_us = now_t;
        }
        const uint64_t gpu_luid = cached_gpu_luid_;

        // 2. Discover ALL GPU engine types + compute zero-alloc sliding-window utilization from raw PDH counters
        constexpr size_t kMaxEngines = 32;
        EngAccum eng_sums[kMaxEngines]{};
        size_t eng_sum_cnt = 0;
        double u_npu = 0.0;
        bool raw_gpu_ok = false;
        if (collect_pid_util) pid_scratch_.clear();

        if (c_engine && p_get_raw_arr && ref_slot) {
            DWORD buf_sz = 0, item_cnt = 0;
            PDH_STATUS st = p_get_raw_arr(c_engine, &buf_sz, &item_cnt, nullptr);
            if (st == static_cast<PDH_STATUS>(PDH_MORE_DATA) && buf_sz > 0) {
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 8192);
                auto* items = reinterpret_cast<PPDH_RAW_COUNTER_ITEM_W>(scratch.data());
                if (p_get_raw_arr(c_engine, &buf_sz, &item_cnt, items) == ERROR_SUCCESS && item_cnt > 0) {
                    raw_gpu_ok = true;
                    if (cur_slot.gpu_entries.capacity() < 192) cur_slot.gpu_entries.reserve(192);
                    const auto& ref_vec = ref_slot->gpu_entries;

                    for (DWORD i = 0; i < item_cnt; ++i) {
                        const auto& rv = items[i].RawValue;
                        const wchar_t* name = items[i].szName;
                        if (rv.CStatus != ERROR_SUCCESS || !name) continue;

                        double val = 0.0;
                        if (rv.FirstValue > 0) {
                            const uint64_t h = hash_wide(name);
                            cur_slot.gpu_entries.push_back(GpuRawEntry{h, rv.FirstValue, rv.SecondValue});
                            auto it = std::lower_bound(ref_vec.begin(), ref_vec.end(), h,
                                                       [](const GpuRawEntry& e, uint64_t key) { return e.hash < key; });
                            if (it != ref_vec.end() && it->hash == h &&
                                rv.SecondValue > it->second && rv.FirstValue >= it->first) {
                                const double pct = 100.0 * static_cast<double>(rv.FirstValue - it->first) /
                                                   static_cast<double>(rv.SecondValue - it->second);
                                if (std::isfinite(pct) && pct > 0.001) {
                                    val = std::min(pct, 100.0);
                                }
                            }
                        }

                        char ekey[32]{};
                        if (parse_engtype_key(name, ekey, sizeof(ekey)) == 0) continue;
                        const uint64_t luid = parse_luid_tag(name);
                        if (gpu_luid != 0 && luid != gpu_luid) {
                            u_npu += val;
                            continue;
                        }
                        const int eidx = find_or_add_eng_accum(eng_sums, eng_sum_cnt, kMaxEngines, ekey);
                        if (eidx < 0) continue;
                        eng_sums[eidx].sum += val;
                        if (collect_pid_util && val > 0.01) {
                            const uint32_t pid = extract_pid_tag(name);
                            if (pid > 4) {
                                pid_scratch_.push_back(PidEngSample{pid, static_cast<uint16_t>(eidx), val});
                            }
                        }
                    }
                    std::sort(cur_slot.gpu_entries.begin(), cur_slot.gpu_entries.end(),
                              [](const GpuRawEntry& a, const GpuRawEntry& b) { return a.hash < b.hash; });
                }
            }
        }

        // Fallback to formatted PDH array if raw counter API returned no items (e.g. legacy virtual adapter)
        if (!raw_gpu_ok && c_engine) {
            DWORD buf_sz = 0, item_cnt = 0;
            PDH_STATUS st = p_get_arr(c_engine, PDH_FMT_DOUBLE, &buf_sz, &item_cnt, nullptr);
            if (st == static_cast<PDH_STATUS>(PDH_MORE_DATA) && buf_sz > 0) {
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 8192);
                auto* items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(scratch.data());
                if (p_get_arr(c_engine, PDH_FMT_DOUBLE, &buf_sz, &item_cnt, items) == ERROR_SUCCESS) {
                    for (DWORD i = 0; i < item_cnt; ++i) {
                        if (items[i].FmtValue.CStatus != ERROR_SUCCESS) continue;
                        const wchar_t* name = items[i].szName;
                        if (!name) continue;
                        const double raw_v = items[i].FmtValue.doubleValue;
                        const double val = (std::isfinite(raw_v) && raw_v > 0.001) ? raw_v : 0.0;

                        char ekey[32]{};
                        if (parse_engtype_key(name, ekey, sizeof(ekey)) == 0) continue;
                        const uint64_t luid = parse_luid_tag(name);
                        if (gpu_luid != 0 && luid != gpu_luid) {
                            u_npu += val;
                            continue;
                        }
                        const int eidx = find_or_add_eng_accum(eng_sums, eng_sum_cnt, kMaxEngines, ekey);
                        if (eidx < 0) continue;
                        eng_sums[eidx].sum += val;
                        if (collect_pid_util && val > 0.01) {
                            const uint32_t pid = extract_pid_tag(name);
                            if (pid > 4) {
                                pid_scratch_.push_back(PidEngSample{pid, static_cast<uint16_t>(eidx), val});
                            }
                        }
                    }
                }
            }
        }

        ring_head_ = next_idx;
        if (ring_count_ < kPdhRingCap) ++ring_count_;

        auto find_eng_sum = [&](const char* key) -> double {
            for (size_t i = 0; i < eng_sum_cnt; ++i) {
                if (std::strcmp(eng_sums[i].key, key) == 0) return eng_sums[i].sum;
            }
            return -1.0;
        };

        auto find_or_add_engine = [&](const char* key) -> GpuEngineSeries& {
            for (auto& e : gpu.engines) {
                if (e.key == key) return e;
            }
            GpuEngineSeries s{};
            s.key = key;
            s.label = prettify_engine_label(s.key);
            gpu.engines.push_back(std::move(s));
            return gpu.engines.back();
        };

        if (gpu.engines.empty()) {
            const char* kCanonical[] = {"3d", "copy", "videodecode", "videoprocessing"};
            for (const char* k : kCanonical) {
                if (eng_sum_cnt == 0 || find_eng_sum(k) >= 0.0) {
                    find_or_add_engine(k);
                }
            }
        }
        for (size_t i = 0; i < eng_sum_cnt; ++i) {
            find_or_add_engine(eng_sums[i].key);
        }

        float overall = 0.0f;
        for (auto& e : gpu.engines) {
            const double sv = find_eng_sum(e.key.c_str());
            const float pct = (sv >= 0.0) ? static_cast<float>(std::clamp(sv, 0.0, 100.0)) : 0.0f;
            e.util_percent = pct;
            if (pct > overall) overall = pct;
        }

        auto get_eng = [&](const char* k) -> float {
            const double sv = find_eng_sum(k);
            return (sv >= 0.0) ? static_cast<float>(std::clamp(sv, 0.0, 100.0)) : 0.0f;
        };

        gpu.util_3d = get_eng("3d");
        gpu.util_copy = get_eng("copy");
        gpu.util_video_decode = get_eng("videodecode");
        gpu.util_video_proc = get_eng("videoprocessing");
        gpu.util_overall = overall;

        if (collect_pid_util) {
            pid_util.clear();
            if (!pid_scratch_.empty()) {
                std::sort(pid_scratch_.begin(), pid_scratch_.end(),
                          [](const PidEngSample& a, const PidEngSample& b) {
                              if (a.pid != b.pid) return a.pid < b.pid;
                              return a.eng_idx < b.eng_idx;
                          });
                size_t i = 0;
                while (i < pid_scratch_.size()) {
                    const uint32_t pid = pid_scratch_[i].pid;
                    double best = 0.0;
                    while (i < pid_scratch_.size() && pid_scratch_[i].pid == pid) {
                        const uint16_t eidx = pid_scratch_[i].eng_idx;
                        double sum = 0.0;
                        while (i < pid_scratch_.size() && pid_scratch_[i].pid == pid && pid_scratch_[i].eng_idx == eidx) {
                            sum += pid_scratch_[i].val;
                            ++i;
                        }
                        if (sum > best) best = sum;
                    }
                    if (best >= 0.05) {
                        pid_util[pid] = static_cast<float>(std::clamp(best, 0.0, 100.0));
                    }
                }
            }
        }

        if (npu.available) {
            npu.util_percent = static_cast<float>(std::clamp(u_npu, 0.0, 100.0));
        }

        push_histories(gpu, npu);
    }
};

PdhGpuNpuMonitor g_pdh_gpu;

// Ultra-lightweight per-PID TCP network throughput tracker using native kernel TCP EStats (IPv4 + IPv6).
// Zero extra DLLs, skips loopback (127.x.x.x / ::1), automatically enables & prunes connections (~0.3 ms/tick).
struct TcpPidNetMonitor {
    struct ConnKey {
        uint8_t is_v6 = 0;
        uint16_t local_port = 0;
        uint16_t remote_port = 0;
        uint32_t pid = 0;
        uint8_t local_addr[16]{};
        uint8_t remote_addr[16]{};

        bool operator==(const ConnKey& o) const noexcept {
            return is_v6 == o.is_v6 && local_port == o.local_port && remote_port == o.remote_port &&
                   pid == o.pid && std::memcmp(local_addr, o.local_addr, 16) == 0 &&
                   std::memcmp(remote_addr, o.remote_addr, 16) == 0;
        }
    };

    struct ConnKeyHash {
        size_t operator()(const ConnKey& k) const noexcept {
            uint64_t h = 14695981039346656037ULL;
            auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
            mix((static_cast<uint64_t>(k.pid) << 32) | (static_cast<uint64_t>(k.local_port) << 16) | k.remote_port);
            uint64_t a0 = 0, a1 = 0, b0 = 0, b1 = 0;
            std::memcpy(&a0, k.local_addr, 8);
            std::memcpy(&a1, k.local_addr + 8, 8);
            std::memcpy(&b0, k.remote_addr, 8);
            std::memcpy(&b1, k.remote_addr + 8, 8);
            mix(a0 ^ b0);
            mix(a1 ^ b1 ^ k.is_v6);
            return static_cast<size_t>(h);
        }
    };

    static constexpr size_t kNetAnchorCap = 4;
    struct NetAnchor {
        uint64_t qpc = 0;
        std::unordered_map<ConnKey, uint64_t, ConnKeyHash> conns;
    };

    std::array<NetAnchor, kNetAnchorCap> anchors_;
    size_t anchor_head_ = 0;
    size_t anchor_count_ = 0;
    std::unordered_map<ConnKey, uint32_t, ConnKeyHash> enabled_conns;
    std::vector<BYTE> v4_buf;
    std::vector<BYTE> v6_buf;
    double qpc_freq = 0.0;
    uint32_t gen = 0;

    static bool is_v4_loopback(DWORD addr) noexcept {
        return (addr & 0xFFu) == 127u;
    }

    static bool is_v6_loopback(const UCHAR addr[16]) noexcept {
        for (int i = 0; i < 15; ++i) if (addr[i] != 0) return false;
        return addr[15] == 1;
    }

    void reset_baselines() noexcept {
        anchor_head_ = 0;
        anchor_count_ = 0;
        enabled_conns.clear();
    }

    void poll(std::unordered_map<uint32_t, uint64_t>& out_pid_bps) {
        if (qpc_freq == 0.0) {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            qpc_freq = f.QuadPart > 0 ? static_cast<double>(f.QuadPart) : 1.0;
            v4_buf.resize(65536);
            v6_buf.resize(65536);
        }

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const uint64_t now_qpc = static_cast<uint64_t>(now.QuadPart);
        ++gen;

        // 4-slot staggered sliding anchor ring: commits a new anchor every >=150ms and diffs against
        // the newest anchor aged >=300ms (falling back to oldest during initial startup) -> true 30Hz smooth per-PID Net!
        const NetAnchor* ref_anchor = nullptr;
        if (anchor_count_ > 0) {
            size_t ref_idx = (anchor_head_ + kNetAnchorCap - (anchor_count_ - 1)) % kNetAnchorCap;
            for (size_t back = 0; back < anchor_count_; ++back) {
                const size_t idx = (anchor_head_ + kNetAnchorCap - back) % kNetAnchorCap;
                const double age_sec = (now_qpc > anchors_[idx].qpc)
                                           ? static_cast<double>(now_qpc - anchors_[idx].qpc) / qpc_freq
                                           : 0.0;
                if (age_sec >= 0.30) {
                    ref_idx = idx;
                    break;
                }
            }
            ref_anchor = &anchors_[ref_idx];
        }
        const double win_sec = (ref_anchor && now_qpc > ref_anchor->qpc)
                                   ? static_cast<double>(now_qpc - ref_anchor->qpc) / qpc_freq
                                   : 0.0;

        const double head_age_sec = (anchor_count_ > 0 && now_qpc > anchors_[anchor_head_].qpc)
                                        ? static_cast<double>(now_qpc - anchors_[anchor_head_].qpc) / qpc_freq
                                        : 1.0;
        const bool commit_new = (anchor_count_ == 0) || (head_age_sec >= 0.15);
        size_t next_idx = (anchor_count_ == 0) ? 0 : ((anchor_head_ + 1) % kNetAnchorCap);
        NetAnchor* dst_anchor = (commit_new && ref_anchor != &anchors_[next_idx]) ? &anchors_[next_idx] : nullptr;
        if (dst_anchor) {
            dst_anchor->conns.clear();
            dst_anchor->qpc = now_qpc;
        }

        out_pid_bps.clear();

        // 1. IPv4 TCP connections
        {
            ULONG sz = static_cast<ULONG>(v4_buf.size());
            DWORD st = GetExtendedTcpTable(v4_buf.data(), &sz, FALSE, AF_INET, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
            if (st == ERROR_INSUFFICIENT_BUFFER) {
                v4_buf.resize(sz + 8192);
                sz = static_cast<ULONG>(v4_buf.size());
                st = GetExtendedTcpTable(v4_buf.data(), &sz, FALSE, AF_INET, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
            }
            if (st == NO_ERROR) {
                const auto* tbl = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(v4_buf.data());
                for (DWORD i = 0; i < tbl->dwNumEntries; ++i) {
                    const auto& r = tbl->table[i];
                    if (r.dwState != MIB_TCP_STATE_ESTAB || r.dwOwningPid <= 4) continue;
                    if (is_v4_loopback(r.dwLocalAddr) && is_v4_loopback(r.dwRemoteAddr)) continue;

                    ConnKey key{};
                    key.is_v6 = 0;
                    key.pid = r.dwOwningPid;
                    key.local_port = static_cast<uint16_t>(r.dwLocalPort);
                    key.remote_port = static_cast<uint16_t>(r.dwRemotePort);
                    std::memcpy(key.local_addr, &r.dwLocalAddr, 4);
                    std::memcpy(key.remote_addr, &r.dwRemoteAddr, 4);

                    MIB_TCPROW row{};
                    row.dwState = r.dwState;
                    row.dwLocalAddr = r.dwLocalAddr;
                    row.dwLocalPort = r.dwLocalPort;
                    row.dwRemoteAddr = r.dwRemoteAddr;
                    row.dwRemotePort = r.dwRemotePort;

                    auto en_it = enabled_conns.find(key);
                    if (en_it == enabled_conns.end()) {
                        TCP_ESTATS_DATA_RW_v0 rw{};
                        rw.EnableCollection = TRUE;
                        SetPerTcpConnectionEStats(&row, TcpConnectionEstatsData, reinterpret_cast<PUCHAR>(&rw), 0, sizeof(rw), 0);
                        enabled_conns.emplace(key, gen);
                    } else {
                        en_it->second = gen;
                    }

                    TCP_ESTATS_DATA_ROD_v0 rod{};
                    if (GetPerTcpConnectionEStats(&row, TcpConnectionEstatsData, nullptr, 0, 0, nullptr, 0, 0,
                                                  reinterpret_cast<PUCHAR>(&rod), 0, sizeof(rod)) == NO_ERROR) {
                        const uint64_t cur_bytes = static_cast<uint64_t>(rod.DataBytesIn) + static_cast<uint64_t>(rod.DataBytesOut);
                        if (ref_anchor && win_sec > 0.025) {
                            auto it = ref_anchor->conns.find(key);
                            if (it != ref_anchor->conns.end() && cur_bytes > it->second) {
                                const uint64_t bps = static_cast<uint64_t>(static_cast<double>(cur_bytes - it->second) / win_sec);
                                out_pid_bps[r.dwOwningPid] += bps;
                            }
                        }
                        if (dst_anchor) {
                            dst_anchor->conns.emplace(key, cur_bytes);
                        }
                    }
                }
            }
        }

        // 2. IPv6 TCP connections
        {
            ULONG sz = static_cast<ULONG>(v6_buf.size());
            DWORD st = GetExtendedTcpTable(v6_buf.data(), &sz, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
            if (st == ERROR_INSUFFICIENT_BUFFER) {
                v6_buf.resize(sz + 8192);
                sz = static_cast<ULONG>(v6_buf.size());
                st = GetExtendedTcpTable(v6_buf.data(), &sz, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
            }
            if (st == NO_ERROR) {
                const auto* tbl = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(v6_buf.data());
                for (DWORD i = 0; i < tbl->dwNumEntries; ++i) {
                    const auto& r = tbl->table[i];
                    if (r.dwState != MIB_TCP_STATE_ESTAB || r.dwOwningPid <= 4) continue;
                    if (is_v6_loopback(r.ucLocalAddr) && is_v6_loopback(r.ucRemoteAddr)) continue;

                    ConnKey key{};
                    key.is_v6 = 1;
                    key.pid = r.dwOwningPid;
                    key.local_port = static_cast<uint16_t>(r.dwLocalPort);
                    key.remote_port = static_cast<uint16_t>(r.dwRemotePort);
                    std::memcpy(key.local_addr, r.ucLocalAddr, 16);
                    std::memcpy(key.remote_addr, r.ucRemoteAddr, 16);

                    MIB_TCP6ROW row{};
                    row.State = static_cast<MIB_TCP_STATE>(r.dwState);
                    std::memcpy(row.LocalAddr.u.Byte, r.ucLocalAddr, 16);
                    row.dwLocalScopeId = r.dwLocalScopeId;
                    row.dwLocalPort = r.dwLocalPort;
                    std::memcpy(row.RemoteAddr.u.Byte, r.ucRemoteAddr, 16);
                    row.dwRemoteScopeId = r.dwRemoteScopeId;
                    row.dwRemotePort = r.dwRemotePort;

                    auto en_it = enabled_conns.find(key);
                    if (en_it == enabled_conns.end()) {
                        TCP_ESTATS_DATA_RW_v0 rw{};
                        rw.EnableCollection = TRUE;
                        SetPerTcp6ConnectionEStats(&row, TcpConnectionEstatsData, reinterpret_cast<PUCHAR>(&rw), 0, sizeof(rw), 0);
                        enabled_conns.emplace(key, gen);
                    } else {
                        en_it->second = gen;
                    }

                    TCP_ESTATS_DATA_ROD_v0 rod{};
                    if (GetPerTcp6ConnectionEStats(&row, TcpConnectionEstatsData, nullptr, 0, 0, nullptr, 0, 0,
                                                   reinterpret_cast<PUCHAR>(&rod), 0, sizeof(rod)) == NO_ERROR) {
                        const uint64_t cur_bytes = static_cast<uint64_t>(rod.DataBytesIn) + static_cast<uint64_t>(rod.DataBytesOut);
                        if (ref_anchor && win_sec > 0.025) {
                            auto it = ref_anchor->conns.find(key);
                            if (it != ref_anchor->conns.end() && cur_bytes > it->second) {
                                const uint64_t bps = static_cast<uint64_t>(static_cast<double>(cur_bytes - it->second) / win_sec);
                                out_pid_bps[r.dwOwningPid] += bps;
                            }
                        }
                        if (dst_anchor) {
                            dst_anchor->conns.emplace(key, cur_bytes);
                        }
                    }
                }
            }
        }

        if (dst_anchor) {
            anchor_head_ = next_idx;
            if (anchor_count_ < kNetAnchorCap) ++anchor_count_;
        }

        // Prune closed connections every 8 ticks
        if ((gen & 7u) == 0u) {
            for (auto it = enabled_conns.begin(); it != enabled_conns.end();) {
                if (it->second != gen) it = enabled_conns.erase(it);
                else ++it;
            }
        }
    }
};

TcpPidNetMonitor g_tcp_net;

void update_cpu_live_mhz(CpuSpecs& cpu) {
    if (cpu.logical_cores == 0) return;
    using FnCallPower = LONG(WINAPI*)(POWER_INFORMATION_LEVEL, PVOID, ULONG, PVOID, ULONG);
    static FnCallPower p_power = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE m = LoadLibraryW(L"powrprof.dll")) {
            p_power = reinterpret_cast<FnCallPower>(reinterpret_cast<void*>(GetProcAddress(m, "CallNtPowerInformation")));
        }
    }
    if (!p_power) return;
    std::vector<ProcessorPowerInfo> ppi(cpu.logical_cores);
    const LONG st = p_power(
        ProcessorInformation, nullptr, 0,
        ppi.data(), static_cast<ULONG>(ppi.size() * sizeof(ProcessorPowerInfo)));
    if (st == 0 && !ppi.empty()) {
        uint64_t sum = 0;
        for (const auto& p : ppi) sum += p.CurrentMhz;
        cpu.current_mhz = static_cast<uint32_t>(sum / ppi.size());
        if (cpu.base_mhz == 0 && ppi[0].MaxMhz > 0) cpu.base_mhz = ppi[0].MaxMhz;
    }
}

void query_disk_volumes(std::vector<DiskVolumeInfo>& vols) {
    vols.clear();
    wchar_t drives[512]{};
    const DWORD n = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives) - 1), drives);
    const wchar_t* cur = drives;
    while (cur < drives + n && *cur) {
        if (GetDriveTypeW(cur) == DRIVE_FIXED) {
            DiskVolumeInfo v{};
            std::string root = wide_to_utf8(cur);
            if (!root.empty() && root.back() == '\\') root.pop_back();
            v.root = root;
            wchar_t lbl[128]{}, fs[64]{};
            if (GetVolumeInformationW(cur, lbl, 128, nullptr, nullptr, nullptr, fs, 64)) {
                v.label = wide_to_utf8(lbl);
                v.fs_name = wide_to_utf8(fs);
            }
            ULARGE_INTEGER avail{}, total{}, free_b{};
            if (GetDiskFreeSpaceExW(cur, &avail, &total, &free_b)) {
                v.total_bytes = total.QuadPart;
                v.free_bytes = free_b.QuadPart;
                v.used_bytes = (total.QuadPart >= free_b.QuadPart) ? (total.QuadPart - free_b.QuadPart) : 0ULL;
            }
            vols.push_back(std::move(v));
        }
        cur += wcslen(cur) + 1;
    }
}

void query_net_adapter(NetAdapterInfo& net) {
    std::string new_name;
    std::string new_type;
    uint64_t new_speed = 0;
    uint64_t new_rx = 0;
    uint64_t new_tx = 0;
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) == NO_ERROR && table) {
        uint64_t best_octets = 0;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const auto& row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp) continue;
            if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
            if (row.InterfaceAndOperStatusFlags.FilterInterface) continue;
            if (!row.InterfaceAndOperStatusFlags.HardwareInterface) continue;
            const uint64_t oct = row.InOctets + row.OutOctets;
            if (new_name.empty() || oct >= best_octets) {
                best_octets = oct;
                new_name = wide_to_utf8(row.Description);
                new_type = (row.Type == IF_TYPE_IEEE80211) ? "Wi-Fi" : "Ethernet";
                new_speed = std::max(row.ReceiveLinkSpeed, row.TransmitLinkSpeed);
                new_rx = row.InOctets;
                new_tx = row.OutOctets;
            }
        }
        FreeMibTable(table);
    }
    if (!new_name.empty()) {
        net.name = std::move(new_name);
        net.type_label = std::move(new_type);
        net.link_speed_bps = new_speed;
        net.total_rx_bytes = new_rx;
        net.total_tx_bytes = new_tx;
    }

    if (net.type_label == "Wi-Fi") {
        query_wifi_ssid(net.ssid);
    } else {
        net.ssid.clear();
    }

    std::string new_ipv4;
    ULONG sz = 16384;
    std::vector<BYTE> buf(sz);
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &sz) == ERROR_SUCCESS) {
        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (u->Address.lpSockaddr && u->Address.lpSockaddr->sa_family == AF_INET) {
                    char ip[32]{};
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                    const auto* b = reinterpret_cast<const uint8_t*>(&sin->sin_addr);
                    ht::win::fmt_a(ip, sizeof(ip), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
                    new_ipv4 = ip;
                    break;
                }
            }
            if (!new_ipv4.empty()) break;
        }
    }
    net.ipv4 = new_ipv4.empty() ? "—" : std::move(new_ipv4);

    if (net.name.empty()) net.name = "无活动硬件网卡";
    if (net.type_label.empty()) net.type_label = "Network";
}

bool read_startup_approved_enabled(HKEY root, const wchar_t* value_name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run",
                      0, KEY_READ, &key) != ERROR_SUCCESS) {
        return true;
    }
    BYTE data[16]{};
    DWORD sz = sizeof(data), type = 0;
    bool enabled = true;
    if (RegQueryValueExW(key, value_name, nullptr, &type, data, &sz) == ERROR_SUCCESS && sz >= 4) {
        enabled = ((data[0] & 0x01) == 0);
    }
    RegCloseKey(key);
    return enabled;
}

void enumerate_run_key(HKEY root, bool is_hkcu, const char* scope_label, std::vector<StartupAppEntry>& out) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    DWORD idx = 0;
    wchar_t name_buf[256];
    BYTE data_buf[1024];
    for (;;) {
        DWORD name_len = 256, data_len = sizeof(data_buf), type = 0;
        const LONG st = RegEnumValueW(key, idx++, name_buf, &name_len, nullptr, &type, data_buf, &data_len);
        if (st == ERROR_NO_MORE_ITEMS) break;
        if (st != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;

        StartupAppEntry e{};
        e.name = wide_to_utf8(name_buf, static_cast<int>(name_len));
        e.command = wide_to_utf8(reinterpret_cast<const wchar_t*>(data_buf));
        e.scope = scope_label;
        e.is_hkcu = is_hkcu;
        e.enabled = read_startup_approved_enabled(root, name_buf);

        std::string cmd = e.command;
        if (!cmd.empty() && cmd.front() == '"') {
            auto endq = cmd.find('"', 1);
            if (endq != std::string::npos) cmd = cmd.substr(1, endq - 1);
        } else {
            std::string lower = cmd;
            for (char& ch : lower) if (ch >= 'A' && ch <= 'Z') ch |= 0x20;
            auto exe_pos = lower.find(".exe");
            if (exe_pos != std::string::npos) cmd = cmd.substr(0, exe_pos + 4);
            else {
                auto sp = cmd.find(' ');
                if (sp != std::string::npos) cmd = cmd.substr(0, sp);
            }
        }
        e.exe_path = cmd;
        auto slash = cmd.find_last_of("\\/");
        e.publisher_or_dir = (slash != std::string::npos) ? cmd.substr(slash + 1) : cmd;
        out.push_back(std::move(e));
    }
    RegCloseKey(key);
}

const char* svc_state_text(DWORD s) noexcept {
    switch (s) {
        case SERVICE_RUNNING: return "正在运行";
        case SERVICE_STOPPED: return "已停止";
        case SERVICE_PAUSED: return "已暂停";
        case SERVICE_START_PENDING: return "正在启动";
        case SERVICE_STOP_PENDING: return "正在停止";
        default: return "未知";
    }
}

ServiceState map_svc_state(DWORD s) noexcept {
    if (s == SERVICE_RUNNING) return ServiceState::Running;
    if (s == SERVICE_STOPPED) return ServiceState::Stopped;
    if (s == SERVICE_PAUSED) return ServiceState::Paused;
    return ServiceState::Pending;
}

bool is_known_windows_process(const char* name) noexcept {
    static const std::unordered_set<std::string> kWinSet = {
        "system", "system idle process", "registry", "secure system", "memory compression",
        "smss.exe", "csrss.exe", "wininit.exe", "services.exe", "lsass.exe", "svchost.exe",
        "winlogon.exe", "dwm.exe", "fontdrvhost.exe", "sihost.exe", "taskhostw.exe",
        "ctfmon.exe", "runtimebroker.exe", "searchhost.exe", "shellexperiencehost.exe",
        "startmenuexperiencehost.exe", "conhost.exe", "spoolsv.exe", "msmpeng.exe",
        "securityhealthservice.exe", "wmiprvse.exe", "dllhost.exe", "audiodg.exe",
    };
    char lower[64];
    size_t i = 0;
    for (; i + 1 < sizeof(lower) && name[i]; ++i) {
        char c = name[i];
        lower[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c | 0x20) : c;
    }
    lower[i] = '\0';
    return kWinSet.find(lower) != kWinSet.end();
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c |= 0x20;
    return out;
}

} // namespace

void prime_pdh_gpu_baseline() {
    g_pdh_gpu.ensure_init();
}

void prime_tcp_net_baseline() {
    std::unordered_map<uint32_t, uint64_t> dummy;
    g_tcp_net.poll(dummy);
}

void init_hardware_specs(HardwareSpecs& specs) {
    query_cpu_specs(specs.cpu);
    query_smbios_ram_specs(specs.ram_hw);
    query_disk_hardware(specs.disk_hw);

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    specs.page_size_bytes = si.dwPageSize ? si.dwPageSize : 4096;

    ULONGLONG installed_kb = 0;
    if (GetPhysicallyInstalledSystemMemory(&installed_kb) && installed_kb > 0) {
        specs.installed_ram_bytes = installed_kb * 1024ULL;
    }
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        if (specs.installed_ram_bytes == 0) specs.installed_ram_bytes = ms.ullTotalPhys;
        specs.hardware_reserved_bytes = (specs.installed_ram_bytes > ms.ullTotalPhys)
                                            ? (specs.installed_ram_bytes - ms.ullTotalPhys)
                                            : 0ULL;
    }

    query_disk_volumes(specs.volumes);
    query_net_adapter(specs.net);
    query_gpu_and_npu_registry(specs.gpu, specs.npu, ms.ullTotalPhys);
}

void reset_hardware_baselines() noexcept {
    g_disk_perf.reset_baselines();
    g_pdh_gpu.reset_baselines();
    g_tcp_net.reset_baselines();
}

void clear_perf_histories(SystemSnapshot& snap, HardwareSpecs& specs) noexcept {
    snap.cpu_history.clear();
    snap.kernel_history.clear();
    snap.mem_history.clear();
    snap.disk_mbps_history.clear();
    snap.net_mbps_history.clear();

    specs.disk_active_history.clear();
    specs.disk_read_bps_history.clear();
    specs.disk_write_bps_history.clear();
    specs.net_rx_bps_history.clear();
    specs.net_tx_bps_history.clear();
    for (auto& ch : specs.core_histories) ch.clear();

    specs.gpu.util_history.clear();
    specs.gpu.eng_3d_history.clear();
    specs.gpu.eng_copy_history.clear();
    specs.gpu.eng_decode_history.clear();
    specs.gpu.eng_proc_history.clear();
    specs.gpu.mem_history.clear();
    for (auto& e : specs.gpu.engines) e.history.clear();

    specs.npu.util_history.clear();
    specs.npu.mem_history.clear();
}

void update_hardware_dynamic(HardwareSpecs& specs, const SystemSnapshot& snap,
                             bool poll_pdh_and_freq, bool poll_proc_net,
                             bool collect_pid_gpu, bool poll_cpu_freq) {
    static uint64_t last_freq_ms = 0;
    static uint64_t last_meta_ms = GetTickCount64();
    const uint64_t now_ms = GetTickCount64();

    // Direct 10us IOCTL_DISK_PERFORMANCE runs every tick (accurate even while minimized!)
    const bool disk_ioctl_ok = g_disk_perf.poll(specs.disk_hw);

    if (poll_cpu_freq && (last_freq_ms == 0 || (now_ms - last_freq_ms) >= 250ULL)) {
        update_cpu_live_mhz(specs.cpu);
        last_freq_ms = now_ms;
    }
    if (poll_pdh_and_freq) {
        g_pdh_gpu.poll(specs.gpu, specs.npu, specs.disk_hw, specs.gpu_pid_util, collect_pid_gpu, !disk_ioctl_ok);
    }
    if (poll_proc_net) {
        g_tcp_net.poll(specs.net_pid_bps);
    }

    if (snap.sys.net_total_rx_bytes > 0 || snap.sys.net_total_tx_bytes > 0) {
        specs.net.total_rx_bytes = snap.sys.net_total_rx_bytes;
        specs.net.total_tx_bytes = snap.sys.net_total_tx_bytes;
    }

    specs.disk_active_history.push(specs.disk_hw.active_percent);
    specs.disk_read_bps_history.push(static_cast<float>(specs.disk_hw.has_ioctl_rates ? specs.disk_hw.read_bps : snap.sys.disk_read_bps));
    specs.disk_write_bps_history.push(static_cast<float>(specs.disk_hw.has_ioctl_rates ? specs.disk_hw.write_bps : snap.sys.disk_write_bps));
    specs.net_rx_bps_history.push(static_cast<float>(snap.sys.net_recv_bps) * 8.0f);
    specs.net_tx_bps_history.push(static_cast<float>(snap.sys.net_send_bps) * 8.0f);

    const uint32_t cores = std::min<uint32_t>(snap.sys.logical_cores, static_cast<uint32_t>(HardwareSpecs::kTrackedCores));
    for (uint32_t i = 0; i < cores; ++i) {
        specs.core_histories[i].push(snap.sys.core_cpu_percent[i]);
    }

    // Wall-clock 15s metadata refresh ONLY in foreground (avoids loading wlanapi.dll while minimized)
    if (poll_cpu_freq && (now_ms - last_meta_ms) >= 15000ULL) {
        last_meta_ms = now_ms;
        query_net_adapter(specs.net);
        query_disk_volumes(specs.volumes);
    }
}

void apply_gpu_pid_util(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept {
    if (specs.gpu_pid_util.empty()) {
        for (auto& p : snap.processes) p.gpu_percent = 0.0f;
        return;
    }
    for (auto& p : snap.processes) {
        auto it = specs.gpu_pid_util.find(p.pid);
        p.gpu_percent = (it != specs.gpu_pid_util.end()) ? it->second : 0.0f;
    }
}

void apply_net_pid_bps(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept {
    if (specs.net_pid_bps.empty()) {
        for (auto& p : snap.processes) p.net_bps = 0;
        return;
    }
    for (auto& p : snap.processes) {
        auto it = specs.net_pid_bps.find(p.pid);
        p.net_bps = (it != specs.net_pid_bps.end()) ? it->second : 0ULL;
    }
}

std::vector<StartupAppEntry> query_startup_apps() {
    std::vector<StartupAppEntry> out;
    enumerate_run_key(HKEY_CURRENT_USER, true, "当前用户", out);
    enumerate_run_key(HKEY_LOCAL_MACHINE, false, "所有用户", out);
    std::sort(out.begin(), out.end(), [](const StartupAppEntry& a, const StartupAppEntry& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

ProcessActionResult set_startup_app_enabled(const StartupAppEntry& entry, bool enable) {
    const HKEY root = entry.is_hkcu ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    HKEY key = nullptr;
    const LONG open_rc = RegCreateKeyExW(
        root,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run",
        0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (open_rc != ERROR_SUCCESS) {
        return {false, static_cast<uint32_t>(open_rc), "修改系统级启动项需要管理员权限。"};
    }
    BYTE blob[12]{};
    blob[0] = enable ? 0x02 : 0x03;
    if (!enable) {
        FILETIME ft{};
        GetSystemTimeAsFileTime(&ft);
        std::memcpy(blob + 4, &ft, sizeof(ft));
    }
    const std::wstring wname = utf8_to_wide(entry.name);
    const LONG set_rc = RegSetValueExW(key, wname.c_str(), 0, REG_BINARY, blob, sizeof(blob));
    RegCloseKey(key);
    if (set_rc != ERROR_SUCCESS) return {false, static_cast<uint32_t>(set_rc), "写入启动项状态失败。"};
    return {true, 0, std::string(enable ? "已启用启动项：" : "已禁用启动项：") + entry.name};
}

std::vector<UserSessionEntry> query_user_sessions(const SystemSnapshot& snap) {
    using FnWtsEnum = BOOL(WINAPI*)(HANDLE, DWORD, DWORD, PWTS_SESSION_INFOW*, DWORD*);
    using FnWtsQuery = BOOL(WINAPI*)(HANDLE, DWORD, WTS_INFO_CLASS, LPWSTR*, DWORD*);
    using FnWtsFree = void(WINAPI*)(PVOID);
    static FnWtsEnum p_enum = nullptr;
    static FnWtsQuery p_query = nullptr;
    static FnWtsFree p_free = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE m = LoadLibraryW(L"wtsapi32.dll")) {
            p_enum = reinterpret_cast<FnWtsEnum>(reinterpret_cast<void*>(GetProcAddress(m, "WTSEnumerateSessionsW")));
            p_query = reinterpret_cast<FnWtsQuery>(reinterpret_cast<void*>(GetProcAddress(m, "WTSQuerySessionInformationW")));
            p_free = reinterpret_cast<FnWtsFree>(reinterpret_cast<void*>(GetProcAddress(m, "WTSFreeMemory")));
        }
    }

    std::unordered_map<uint32_t, UserSessionEntry> by_sid;
    PWTS_SESSION_INFOW sessions = nullptr;
    DWORD count = 0;
    if (p_enum && p_query && p_free && p_enum(WTS_CURRENT_SERVER_HANDLE, 0, 1, &sessions, &count) && sessions) {
        for (DWORD i = 0; i < count; ++i) {
            const DWORD sid = sessions[i].SessionId;
            LPWSTR user_buf = nullptr;
            DWORD user_bytes = 0;
            std::string uname;
            if (p_query(WTS_CURRENT_SERVER_HANDLE, sid, WTSUserName, &user_buf, &user_bytes) && user_buf) {
                uname = wide_to_utf8(user_buf);
                p_free(user_buf);
            }
            if (uname.empty()) continue;

            UserSessionEntry e{};
            e.session_id = sid;
            e.user_name = uname;
            switch (sessions[i].State) {
                case WTSActive: e.status = "Active"; break;
                case WTSConnected: e.status = "Connected"; break;
                case WTSDisconnected: e.status = "Disconnected"; break;
                default: e.status = "Idle"; break;
            }
            by_sid[sid] = std::move(e);
        }
        p_free(sessions);
    }

    for (const auto& p : snap.processes) {
        auto it = by_sid.find(p.session_id);
        if (it != by_sid.end()) {
            it->second.process_count++;
            it->second.cpu_percent += p.cpu_percent;
            it->second.memory_bytes += p.private_bytes;
            it->second.disk_bps += (p.io_read_bps + p.io_write_bps);
        }
    }

    std::vector<UserSessionEntry> out;
    out.reserve(by_sid.size());
    for (auto& kv : by_sid) out.push_back(std::move(kv.second));
    std::sort(out.begin(), out.end(), [](const UserSessionEntry& a, const UserSessionEntry& b) {
        return a.session_id < b.session_id;
    });
    return out;
}

std::vector<ServiceEntry> query_windows_services() {
    std::vector<ServiceEntry> out;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) return out;

    DWORD needed = 0, count = 0, resume = 0;
    EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                          nullptr, 0, &needed, &count, &resume, nullptr);

    if (needed > 0) {
        std::vector<BYTE> buf(needed + 4096);
        if (EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                                  buf.data(), static_cast<DWORD>(buf.size()), &needed, &count, &resume, nullptr)) {
            const auto* arr = reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(buf.data());
            out.reserve(count);
            for (DWORD i = 0; i < count; ++i) {
                ServiceEntry e{};
                e.name = wide_to_utf8(arr[i].lpServiceName);
                e.display_name = wide_to_utf8(arr[i].lpDisplayName);
                e.pid = arr[i].ServiceStatusProcess.dwProcessId;
                e.state = map_svc_state(arr[i].ServiceStatusProcess.dwCurrentState);
                e.state_text = svc_state_text(arr[i].ServiceStatusProcess.dwCurrentState);
                e.group_hint = (arr[i].ServiceStatusProcess.dwServiceType & SERVICE_WIN32_SHARE_PROCESS) ? "共享进程" : "独立进程";
                out.push_back(std::move(e));
            }
        }
    }
    CloseServiceHandle(scm);

    std::sort(out.begin(), out.end(), [](const ServiceEntry& a, const ServiceEntry& b) {
        const bool ra = (a.state == ServiceState::Running);
        const bool rb = (b.state == ServiceState::Running);
        if (ra != rb) return ra > rb;
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

ProcessActionResult control_windows_service(const std::string& service_name, ServiceAction action) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return {false, GetLastError(), "无法打开服务控制管理器。"};
    const DWORD access = (action == ServiceAction::Start) ? SERVICE_START : (SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    const std::wstring wname = utf8_to_wide(service_name);
    SC_HANDLE svc = OpenServiceW(scm, wname.c_str(), access);
    if (!svc) {
        const DWORD err = GetLastError();
        CloseServiceHandle(scm);
        return {false, err, err == ERROR_ACCESS_DENIED ? "控制服务需要管理员权限。" : "无法打开目标服务。"};
    }
    BOOL ok = FALSE;
    DWORD err = 0;
    if (action == ServiceAction::Start) {
        ok = StartServiceW(svc, 0, nullptr);
        if (!ok) err = GetLastError();
    } else if (action == ServiceAction::Stop) {
        SERVICE_STATUS st{};
        ok = ControlService(svc, SERVICE_CONTROL_STOP, &st);
        if (!ok) err = GetLastError();
    } else {
        SERVICE_STATUS st{};
        ControlService(svc, SERVICE_CONTROL_STOP, &st);
        Sleep(400);
        ok = StartServiceW(svc, 0, nullptr);
        if (!ok) err = GetLastError();
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    if (!ok) {
        return {false, err, err == ERROR_ACCESS_DENIED ? "拒绝访问（需要管理员权限）。"
                                                       : "服务操作失败（错误码 " + std::to_string(err) + "）。"};
    }
    const char* verb = (action == ServiceAction::Start) ? "已启动服务：" : (action == ServiceAction::Stop ? "已停止服务：" : "已重启服务：");
    return {true, 0, std::string(verb) + service_name};
}

static void lazy_shell_open(HWND owner, LPCWSTR file, LPCWSTR params) {
    using FnShellExecW = HINSTANCE(WINAPI*)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);
    static FnShellExecW fn = nullptr;
    if (!fn) {
        HMODULE sh = LoadLibraryW(L"shell32.dll");
        if (sh) fn = reinterpret_cast<FnShellExecW>(reinterpret_cast<void*>(GetProcAddress(sh, "ShellExecuteW")));
    }
    if (fn) fn(owner, L"open", file, params, nullptr, SW_SHOWNORMAL);
}

void open_run_new_task_dialog(HWND owner) {
    using FnRunFileDlg = void(WINAPI*)(HWND, HICON, LPCWSTR, LPCWSTR, LPCWSTR, UINT);
    if (HMODULE sh = LoadLibraryW(L"shell32.dll")) {
        auto fn = reinterpret_cast<FnRunFileDlg>(reinterpret_cast<void*>(GetProcAddress(sh, MAKEINTRESOURCEA(61))));
        if (fn) {
            fn(owner, nullptr, nullptr, L"新建任务",
               L"请键入程序、文件夹、文档或 Internet 资源的名称，Windows 将为您打开它。", 0);
            return;
        }
    }
    lazy_shell_open(owner, L"cmd.exe", nullptr);
}

void open_resource_monitor() { lazy_shell_open(nullptr, L"perfmon.exe", L"/res"); }
void open_services_mmc() { lazy_shell_open(nullptr, L"services.msc", nullptr); }

void format_cpu_time_100ns(uint64_t time_100ns, char* buf, size_t buf_size) noexcept {
    const uint64_t total_sec = time_100ns / 10'000'000ULL;
    const uint64_t h = total_sec / 3600ULL;
    const uint64_t m = (total_sec % 3600ULL) / 60ULL;
    const uint64_t s = total_sec % 60ULL;
    ht::win::fmt_a(buf, buf_size, "%I64u:%02I64u:%02I64u",
                  static_cast<unsigned long long>(h),
                  static_cast<unsigned long long>(m),
                  static_cast<unsigned long long>(s));
}

void AppHistoryTracker::update(const SystemSnapshot& snap) {
    std::unordered_map<std::string, AppHistoryEntry> agg;
    agg.reserve(128);
    for (const auto& p : snap.processes) {
        if (p.pid == 0 || p.pid == 4 || p.name_len == 0) continue;
        std::string key = to_lower_ascii(std::string_view(p.name, p.name_len));
        auto& e = agg[key];
        if (e.app_name.empty()) e.app_name.assign(p.name, p.name_len);
        e.cpu_time_100ns += p.total_cpu_time_100ns;
        e.disk_read_bytes += p.io_read_total_bytes;
        e.disk_write_bytes += p.io_write_total_bytes;
        e.peak_mem_bytes += p.peak_working_set_bytes;
        ++e.instances;
    }
    entries_.clear();
    entries_.reserve(agg.size());
    for (auto& kv : agg) {
        auto& e = kv.second;
        auto bit = baseline_.find(kv.first);
        if (bit != baseline_.end()) {
            e.cpu_time_100ns = (e.cpu_time_100ns >= bit->second.cpu_100ns) ? (e.cpu_time_100ns - bit->second.cpu_100ns) : e.cpu_time_100ns;
            e.disk_read_bytes = (e.disk_read_bytes >= bit->second.read_bytes) ? (e.disk_read_bytes - bit->second.read_bytes) : e.disk_read_bytes;
            e.disk_write_bytes = (e.disk_write_bytes >= bit->second.write_bytes) ? (e.disk_write_bytes - bit->second.write_bytes) : e.disk_write_bytes;
        }
        entries_.push_back(std::move(e));
    }
    std::sort(entries_.begin(), entries_.end(), [](const AppHistoryEntry& a, const AppHistoryEntry& b) {
        if (a.cpu_time_100ns != b.cpu_time_100ns) return a.cpu_time_100ns > b.cpu_time_100ns;
        return (a.disk_read_bytes + a.disk_write_bytes) > (b.disk_read_bytes + b.disk_write_bytes);
    });
}

void AppHistoryTracker::reset_baseline(const SystemSnapshot& snap) {
    baseline_.clear();
    for (const auto& p : snap.processes) {
        if (p.pid == 0 || p.pid == 4 || p.name_len == 0) continue;
        std::string key = to_lower_ascii(std::string_view(p.name, p.name_len));
        auto& b = baseline_[key];
        b.cpu_100ns += p.total_cpu_time_100ns;
        b.read_bytes += p.io_read_total_bytes;
        b.write_bytes += p.io_write_total_bytes;
    }
    update(snap);
}

static BOOL CALLBACK enum_visible_windows_proc(HWND hwnd, LPARAM lp) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    wchar_t title[128]{};
    // InternalGetWindowText reads directly from kernel WND without cross-process WM_GETTEXT overhead
    const int len = InternalGetWindowText(hwnd, title, 128);
    if (len <= 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4) {
        auto* map = reinterpret_cast<std::unordered_map<uint32_t, std::string>*>(lp);
        map->try_emplace(pid, wide_to_utf8(title, len));
    }
    return TRUE;
}

void ProcessMetaCache::refresh_visible_windows() {
    visible_window_titles_.clear();
    EnumWindows(&enum_visible_windows_proc, reinterpret_cast<LPARAM>(&visible_window_titles_));
}

ProcessCategory ProcessMetaCache::classify(const ProcessRecord& rec) const noexcept {
    if (visible_window_titles_.find(rec.pid) != visible_window_titles_.end()) return ProcessCategory::App;
    if (rec.pid == 0 || rec.pid == 4 || rec.session_id == 0 || is_known_windows_process(rec.name)) return ProcessCategory::Windows;
    return ProcessCategory::Background;
}

const CachedProcMeta& ProcessMetaCache::get_or_probe(const ProcessRecord& rec, bool probe_if_missing, bool with_version_info) {
    auto it = cache_.find(rec.pid);
    if (it != cache_.end() && it->second.create_time_100ns == rec.create_time_100ns) {
        it->second.category = classify(rec);
        auto wt = visible_window_titles_.find(rec.pid);
        if (wt != visible_window_titles_.end()) it->second.window_title = wt->second;
        if (it->second.probed_details || !probe_if_missing) return it->second;
    }
    auto& meta = cache_[rec.pid];
    meta.create_time_100ns = rec.create_time_100ns;
    meta.category = classify(rec);
    auto wt = visible_window_titles_.find(rec.pid);
    if (wt != visible_window_titles_.end()) meta.window_title = wt->second;

    if (probe_if_missing && !meta.probed_details) {
        meta.probed_details = true;
        auto det = query_process_details(rec.pid, with_version_info);
        meta.full_path = std::move(det.full_path);
        meta.file_description = std::move(det.file_description);
        meta.company_name = std::move(det.company_name);
        meta.priority = det.priority;
        meta.gdi_objects = det.gdi_objects;
        meta.user_objects = det.user_objects;
        meta.is_wow64 = det.is_wow64;
        meta.is_elevated = det.is_elevated;
        meta.is_efficiency_mode = det.is_efficiency_mode;
        auto slash = det.user_domain.find('\\');
        meta.user_name = (slash != std::string::npos) ? det.user_domain.substr(slash + 1) : det.user_domain;
        if (meta.user_name.empty()) meta.user_name = (rec.session_id == 0) ? "SYSTEM" : "受保护";
    }
    return meta;
}

void ProcessMetaCache::invalidate_pid(uint32_t pid) { cache_.erase(pid); }

void ProcessMetaCache::prune(const SystemSnapshot& snap) {
    if (cache_.size() < snap.processes.size() + 64) return;
    std::unordered_set<uint32_t> alive;
    alive.reserve(snap.processes.size() * 2);
    for (const auto& p : snap.processes) alive.insert(p.pid);
    for (auto it = cache_.begin(); it != cache_.end();) {
        if (alive.find(it->first) == alive.end()) it = cache_.erase(it);
        else ++it;
    }
}

AppIdentityCache::~AppIdentityCache() {
    clear();
}

void AppIdentityCache::clear() {
    for (auto& kv : map_) {
        if (kv.second.icon) {
            DestroyIcon(kv.second.icon);
            kv.second.icon = nullptr;
        }
    }
    map_.clear();
}

const AppIdentity* AppIdentityCache::find(const std::string& key_lower) const noexcept {
    auto it = map_.find(key_lower);
    return (it != map_.end() && it->second.probed) ? &it->second : nullptr;
}

const AppIdentity& AppIdentityCache::probe_pid(const std::string& key_lower, uint32_t pid, const char* image_name, int icon_px) {
    auto& entry = map_[key_lower];
    if (entry.probed) return entry;
    entry.probed = true;
    wchar_t path_buf[MAX_PATH * 4]{};
    if (query_pid_image_path_w(pid, path_buf, static_cast<uint32_t>(std::size(path_buf)))) {
        query_exe_identity(path_buf, entry.friendly_name, entry.icon, icon_px);
    } else if (image_name && image_name[0]) {
        const std::wstring fallback_w = resolve_system_fallback_exe_w(image_name);
        if (!fallback_w.empty()) {
            query_exe_identity(fallback_w.c_str(), entry.friendly_name, entry.icon, icon_px);
        }
    }
    return entry;
}

const AppIdentity& AppIdentityCache::probe_command(const std::string& key_lower, const std::string& raw_cmd_or_path, int icon_px) {
    auto& entry = map_[key_lower];
    if (entry.probed) return entry;
    entry.probed = true;
    const std::wstring exe_w = extract_exe_path_w(raw_cmd_or_path);
    if (!exe_w.empty()) {
        query_exe_identity(exe_w.c_str(), entry.friendly_name, entry.icon, icon_px);
    }
    return entry;
}

} // namespace ht::core
