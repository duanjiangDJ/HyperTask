#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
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
#include "telemetry_service.hpp"
#include "win_compat.hpp"
#include "../theme/i18n.hpp"

#include <algorithm>
#include <atomic>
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
    cpu.logical_cores = std::max<uint32_t>(1, total_procs);
    cpu.virtualization_enabled = IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED) != 0;

    auto read_cp_reg = [](uint32_t core_idx, std::string& out_brand, uint32_t& out_mhz) {
        wchar_t path[128]{};
        ht::win::fmt_w(path, 128, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\%u", core_idx);
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) == ERROR_SUCCESS) {
            wchar_t brand[256]{};
            DWORD sz = sizeof(brand);
            if (RegQueryValueExW(key, L"ProcessorNameString", nullptr, nullptr, reinterpret_cast<LPBYTE>(brand), &sz) == ERROR_SUCCESS) {
                out_brand = trim_spaces(wide_to_utf8(brand));
            }
            DWORD mhz = 0;
            sz = sizeof(mhz);
            if (RegQueryValueExW(key, L"~MHz", nullptr, nullptr, reinterpret_cast<LPBYTE>(&mhz), &sz) == ERROR_SUCCESS) {
                out_mhz = mhz;
            }
            RegCloseKey(key);
        }
    };

    read_cp_reg(0, cpu.brand_name, cpu.base_mhz);
    cpu.current_mhz = cpu.base_mhz;
    if (cpu.brand_name.empty()) cpu.brand_name = "x64 Processor";
    cpu.short_name = shorten_cpu_brand(cpu.brand_name);

    cpu.socket_list.clear();
    cpu.numa_nodes = 1;

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
    if (len > 0) {
        std::vector<BYTE> buf(len);
        if (GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()), &len)) {
            uint32_t cores = 0, sockets = 0, numa = 0;
            uint64_t l1 = 0, l2 = 0, l3 = 0;
            std::vector<uint32_t> group_offsets(1, 0);

            // Pass 1: group logical offsets & NUMA count
            DWORD off = 0;
            while (off < len) {
                auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
                if (info->Size == 0) break;
                if (info->Relationship == RelationGroup) {
                    const WORD gcnt = info->Group.ActiveGroupCount;
                    group_offsets.assign(std::max<size_t>(1, gcnt), 0);
                    uint32_t acc = 0;
                    for (WORD g = 0; g < gcnt; ++g) {
                        group_offsets[g] = acc;
                        acc += info->Group.GroupInfo[g].ActiveProcessorCount;
                    }
                } else if (info->Relationship == RelationNumaNode) {
                    ++numa;
                }
                off += info->Size;
            }
            if (numa > 0) cpu.numa_nodes = numa;

            struct CoreMask { WORD group; KAFFINITY mask; };
            std::vector<CoreMask> core_masks;

            // Pass 2: cores, caches, and packages
            off = 0;
            while (off < len) {
                auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
                if (info->Size == 0) break;
                if (info->Relationship == RelationProcessorCore) {
                    ++cores;
                    for (WORD gi = 0; gi < info->Processor.GroupCount; ++gi) {
                        core_masks.push_back(CoreMask{info->Processor.GroupMask[gi].Group, info->Processor.GroupMask[gi].Mask});
                    }
                } else if (info->Relationship == RelationCache) {
                    const auto& c = info->Cache;
                    if (c.Level == 1) l1 += c.CacheSize;
                    else if (c.Level == 2) l2 += c.CacheSize;
                    else if (c.Level == 3) l3 += c.CacheSize;
                }
                off += info->Size;
            }

            // Pass 3: build per-socket CpuSocketInfo entries
            off = 0;
            while (off < len) {
                auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
                if (info->Size == 0) break;
                if (info->Relationship == RelationProcessorPackage) {
                    CpuSocketInfo si_sock{};
                    si_sock.socket_index = sockets++;
                    uint32_t pkg_phys = 0;
                    for (WORD gi = 0; gi < info->Processor.GroupCount; ++gi) {
                        const auto& gm = info->Processor.GroupMask[gi];
                        const uint32_t base_off = (gm.Group < group_offsets.size()) ? group_offsets[gm.Group] : (static_cast<uint32_t>(gm.Group) * 64u);
                        for (uint32_t bit = 0; bit < sizeof(KAFFINITY) * 8u; ++bit) {
                            if (gm.Mask & (KAFFINITY{1} << bit)) {
                                si_sock.core_indices.push_back(base_off + bit);
                            }
                        }
                        for (const auto& cm : core_masks) {
                            if (cm.group == gm.Group && (cm.mask & gm.Mask) != 0) {
                                ++pkg_phys;
                            }
                        }
                    }
                    si_sock.logical_cores = std::max<uint32_t>(1, static_cast<uint32_t>(si_sock.core_indices.size()));
                    si_sock.physical_cores = pkg_phys > 0 ? pkg_phys : si_sock.logical_cores;
                    const uint32_t first_c = si_sock.core_indices.empty() ? 0u : si_sock.core_indices[0];
                    read_cp_reg(first_c, si_sock.brand_name, si_sock.base_mhz);
                    if (si_sock.brand_name.empty()) si_sock.brand_name = cpu.brand_name;
                    if (si_sock.base_mhz == 0) si_sock.base_mhz = cpu.base_mhz;
                    si_sock.current_mhz = si_sock.base_mhz;
                    si_sock.short_name = shorten_cpu_brand(si_sock.brand_name);
                    cpu.socket_list.push_back(std::move(si_sock));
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

    if (cpu.socket_list.empty()) {
        CpuSocketInfo fallback{};
        fallback.socket_index = 0;
        fallback.brand_name = cpu.brand_name;
        fallback.short_name = cpu.short_name;
        fallback.base_mhz = cpu.base_mhz;
        fallback.current_mhz = cpu.current_mhz;
        fallback.physical_cores = cpu.physical_cores;
        fallback.logical_cores = cpu.logical_cores;
        fallback.core_indices.reserve(cpu.logical_cores);
        for (uint32_t i = 0; i < cpu.logical_cores; ++i) fallback.core_indices.push_back(i);
        cpu.socket_list.push_back(std::move(fallback));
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
                        case 0x0B: ram.form_factor = "On-board"; break;
                        default: ram.form_factor = "Module"; break;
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
                        else dhw.media_type = "";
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
    if (dhw.model.empty()) dhw.model = "";
}

void query_wifi_ssids_by_guid(std::vector<NetAdapterInfo>& nics) {
    bool any_wifi = false;
    for (const auto& n : nics) {
        if (n.type_label == "Wi-Fi") { any_wifi = true; break; }
    }
    if (!any_wifi) return;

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
                    const GUID& ig = list->InterfaceInfo[i].InterfaceGuid;
                    DWORD data_sz = 0;
                    PWLAN_CONNECTION_ATTRIBUTES conn = nullptr;
                    WLAN_OPCODE_VALUE_TYPE op{};
                    if (pQuery(client, &ig, wlan_intf_opcode_current_connection, nullptr,
                               &data_sz, reinterpret_cast<PVOID*>(&conn), &op) == ERROR_SUCCESS && conn) {
                        std::string ssid_str;
                        const auto& ssid = conn->wlanAssociationAttributes.dot11Ssid;
                        if (ssid.uSSIDLength > 0 && ssid.uSSIDLength <= DOT11_SSID_MAX_LENGTH) {
                            ssid_str.assign(reinterpret_cast<const char*>(ssid.ucSSID), ssid.uSSIDLength);
                        }
                        pFree(conn);
                        for (auto& n : nics) {
                            if (n.type_label == "Wi-Fi" && std::memcmp(&n.interface_guid, &ig, sizeof(GUID)) == 0) {
                                n.ssid = ssid_str;
                            }
                        }
                    }
                }
                pFree(list);
            }
            pClose(client, nullptr);
        }
    }
    FreeLibrary(hWlan);
}

void query_gpu_and_npu_registry(std::vector<GpuInfo>& gpus, NpuInfo& npu, uint64_t total_ram_bytes) {
    gpus.clear();
    // 1. Enumerate ALL GPUs from Display class {4d36e968-e325-11ce-bfc1-08002be10318}
    const wchar_t* gpu_cls = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    std::vector<GpuInfo> phys_gpus;
    std::vector<GpuInfo> fallback_gpus;
    std::vector<std::string> seen_ids;

    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, gpu_cls, 0, KEY_READ, &root) == ERROR_SUCCESS) {
        wchar_t sub[32];
        for (DWORD i = 0;; ++i) {
            DWORD slen = 32;
            if (RegEnumKeyExW(root, i, sub, &slen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            if (sub[0] < L'0' || sub[0] > L'9') continue;
            HKEY sk = nullptr;
            if (RegOpenKeyExW(root, sub, 0, KEY_READ, &sk) == ERROR_SUCCESS) {
                wchar_t desc[256]{}, ver[128]{}, date[128]{}, loc[128]{}, mid[256]{};
                DWORD dsz = sizeof(desc), vsz = sizeof(ver), dtsz = sizeof(date), lsz = sizeof(loc), midsz = sizeof(mid);
                if (RegQueryValueExW(sk, L"DriverDesc", nullptr, nullptr, reinterpret_cast<LPBYTE>(desc), &dsz) == ERROR_SUCCESS) {
                    std::string name = trim_spaces(wide_to_utf8(desc));
                    if (!name.empty()) {
                        GpuInfo g{};
                        g.available = true;
                        g.name = name;
                        if (RegQueryValueExW(sk, L"DriverVersion", nullptr, nullptr, reinterpret_cast<LPBYTE>(ver), &vsz) == ERROR_SUCCESS) {
                            g.driver_version = trim_spaces(wide_to_utf8(ver));
                        }
                        if (RegQueryValueExW(sk, L"DriverDate", nullptr, nullptr, reinterpret_cast<LPBYTE>(date), &dtsz) == ERROR_SUCCESS) {
                            g.driver_date = trim_spaces(wide_to_utf8(date));
                        }
                        if (RegQueryValueExW(sk, L"LocationInformation", nullptr, nullptr, reinterpret_cast<LPBYTE>(loc), &lsz) == ERROR_SUCCESS) {
                            std::string loc_s = trim_spaces(wide_to_utf8(loc));
                            if (!loc_s.empty()) g.pcie_location = std::move(loc_s);
                        }
                        std::string match_id;
                        if (RegQueryValueExW(sk, L"MatchingDeviceId", nullptr, nullptr, reinterpret_cast<LPBYTE>(mid), &midsz) == ERROR_SUCCESS) {
                            match_id = trim_spaces(wide_to_utf8(mid));
                            for (char& ch : match_id) if (ch >= 'A' && ch <= 'Z') ch |= 0x20;
                        }
                        uint64_t qw_mem = 0;
                        DWORD msz = sizeof(qw_mem);
                        if (RegQueryValueExW(sk, L"HardwareInformation.qwMemorySize", nullptr, nullptr, reinterpret_cast<LPBYTE>(&qw_mem), &msz) == ERROR_SUCCESS && qw_mem > 0) {
                            g.dedicated_total_bytes = qw_mem;
                        } else {
                            DWORD dw_mem = 0;
                            msz = sizeof(dw_mem);
                            if (RegQueryValueExW(sk, L"HardwareInformation.MemorySize", nullptr, nullptr, reinterpret_cast<LPBYTE>(&dw_mem), &msz) == ERROR_SUCCESS && dw_mem > 0) {
                                g.dedicated_total_bytes = dw_mem;
                            }
                        }
                        g.shared_total_bytes = total_ram_bytes / 2;

                        const bool is_virtual = contains_icase(name, "Virtual") || contains_icase(name, "Basic Display") ||
                                                contains_icase(name, "Remote Display") || contains_icase(name, "Mirage");
                        // Deduplicate identical driver entries with same MatchingDeviceId + location
                        const std::string dedup_key = g.name + "|" + match_id + "|" + g.pcie_location;
                        bool dup = false;
                        for (const auto& s : seen_ids) {
                            if (s == dedup_key) { dup = true; break; }
                        }
                        if (!dup) {
                            seen_ids.push_back(dedup_key);
                            if (is_virtual) fallback_gpus.push_back(std::move(g));
                            else phys_gpus.push_back(std::move(g));
                        }
                    }
                }
                RegCloseKey(sk);
            }
        }
        RegCloseKey(root);
    }

    if (!phys_gpus.empty()) gpus = std::move(phys_gpus);
    else if (!fallback_gpus.empty()) gpus = std::move(fallback_gpus);

    for (size_t i = 0; i < gpus.size(); ++i) {
        gpus[i].gpu_index = static_cast<uint32_t>(i);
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

// Direct 10us kernel multi-disk monitor via IOCTL_DISK_PERFORMANCE (0x00070020).
// Works for BOTH standard non-admin and admin users on Win7 SP1 - Win11 across ALL physical drives!
struct MultiDiskPerfMonitor {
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

    struct SnapSlot {
        uint64_t qpc_us = 0;
        HT_DISK_PERFORMANCE perf{};
    };

    struct PerDiskState {
        uint32_t disk_index = 0;
        HANDLE handle = INVALID_HANDLE_VALUE;
        bool open_tried = false;
        bool available = false;
        std::array<SnapSlot, kDiskRingCap> ring{};
        size_t head = 0;
        size_t count = 0;
    };

    double qpc_freq_us_ = 0.0;
    std::vector<PerDiskState> states_;

    ~MultiDiskPerfMonitor() {
        for (auto& st : states_) {
            if (st.handle != INVALID_HANDLE_VALUE) {
                CloseHandle(st.handle);
                st.handle = INVALID_HANDLE_VALUE;
            }
        }
    }

    uint64_t now_us() noexcept {
        if (qpc_freq_us_ <= 0.0) {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            qpc_freq_us_ = f.QuadPart > 0 ? (static_cast<double>(f.QuadPart) / 1'000'000.0) : 1.0;
        }
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / qpc_freq_us_);
    }

    PerDiskState& get_or_open(uint32_t disk_index) noexcept {
        for (auto& st : states_) {
            if (st.disk_index == disk_index) return st;
        }
        PerDiskState st{};
        st.disk_index = disk_index;
        st.open_tried = true;
        wchar_t path[64]{};
        ht::win::fmt_w(path, 64, L"\\\\.\\PhysicalDrive%u", disk_index);
        st.handle = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (st.handle != INVALID_HANDLE_VALUE) {
            BYTE buf[128]{};
            DWORD ret = 0;
            if (DeviceIoControl(st.handle, kIoctlDiskPerformance, nullptr, 0, buf, sizeof(buf), &ret, nullptr) && ret >= 56) {
                st.available = true;
                st.ring[0].qpc_us = now_us();
                std::memcpy(&st.ring[0].perf, buf, std::min<size_t>(ret, sizeof(HT_DISK_PERFORMANCE)));
                st.head = 0;
                st.count = 1;
            } else {
                CloseHandle(st.handle);
                st.handle = INVALID_HANDLE_VALUE;
            }
        }
        states_.push_back(st);
        return states_.back();
    }

    bool any_available() noexcept {
        for (const auto& st : states_) {
            if (st.available) return true;
        }
        return get_or_open(0).available;
    }

    void reset_baselines() noexcept {
        for (auto& st : states_) {
            st.head = 0;
            st.count = 0;
        }
    }

    void prune_removed(const std::vector<DiskHardwareInfo>& disks) noexcept {
        for (size_t i = states_.size(); i > 0; --i) {
            const uint32_t idx = states_[i - 1].disk_index;
            bool found = false;
            for (const auto& d : disks) {
                if (d.disk_index == idx) { found = true; break; }
            }
            if (!found) {
                if (states_[i - 1].handle != INVALID_HANDLE_VALUE) {
                    CloseHandle(states_[i - 1].handle);
                }
                states_.erase(states_.begin() + static_cast<ptrdiff_t>(i - 1));
            }
        }
    }

    bool poll_one(PerDiskState& st, DiskHardwareInfo& disk_hw) noexcept {
        if (!st.available || st.handle == INVALID_HANDLE_VALUE) {
            disk_hw.has_ioctl_rates = false;
            return false;
        }

        BYTE buf[128]{};
        DWORD ret = 0;
        if (!DeviceIoControl(st.handle, kIoctlDiskPerformance, nullptr, 0, buf, sizeof(buf), &ret, nullptr) || ret < 56) {
            disk_hw.has_ioctl_rates = false;
            return false;
        }

        HT_DISK_PERFORMANCE cur{};
        std::memcpy(&cur, buf, std::min<size_t>(ret, sizeof(HT_DISK_PERFORMANCE)));
        const uint64_t now_t = now_us();

        if (st.count == 0) {
            st.ring[0] = SnapSlot{now_t, cur};
            st.head = 0;
            st.count = 1;
            disk_hw.has_ioctl_rates = true;
            return true;
        }

        const uint64_t last_t = st.ring[st.head].qpc_us;
        if (now_t < last_t || (now_t - last_t) > kMaxGapUs) {
            st.ring[0] = SnapSlot{now_t, cur};
            st.head = 0;
            st.count = 1;
            disk_hw.active_percent = 0.0f;
            disk_hw.avg_response_ms = 0.0f;
            disk_hw.read_bps = 0;
            disk_hw.write_bps = 0;
            disk_hw.has_ioctl_rates = true;
            return true;
        }

        size_t ref_idx = (st.head + kDiskRingCap - (st.count - 1)) % kDiskRingCap;
        for (size_t back = 0; back < st.count; ++back) {
            const size_t idx = (st.head + kDiskRingCap - back) % kDiskRingCap;
            if (now_t >= st.ring[idx].qpc_us && (now_t - st.ring[idx].qpc_us) >= kMinDiskWindowUs) {
                ref_idx = idx;
                break;
            }
        }
        const auto& ref = st.ring[ref_idx];
        const int64_t d_query = cur.QueryTime.QuadPart - ref.perf.QueryTime.QuadPart;
        const int64_t d_idle = cur.IdleTime.QuadPart - ref.perf.IdleTime.QuadPart;
        const double qpc_sec = (now_t > ref.qpc_us) ? (static_cast<double>(now_t - ref.qpc_us) / 1'000'000.0) : 0.0;

        if (d_query > 0) {
            const double idle_ratio = (d_idle >= 0) ? (static_cast<double>(d_idle) / static_cast<double>(d_query)) : 0.0;
            disk_hw.active_percent = static_cast<float>(std::clamp((1.0 - idle_ratio) * 100.0, 0.0, 100.0));
        } else {
            disk_hw.active_percent = 0.0f;
        }

        const uint64_t d_read_cnt = (cur.ReadCount >= ref.perf.ReadCount) ? static_cast<uint64_t>(cur.ReadCount - ref.perf.ReadCount) : 0ULL;
        const uint64_t d_write_cnt = (cur.WriteCount >= ref.perf.WriteCount) ? static_cast<uint64_t>(cur.WriteCount - ref.perf.WriteCount) : 0ULL;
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

        constexpr uint64_t kMaxDiskBps = 100'000'000'000ULL; // 100 GB/s sanity ceiling
        const double dt_sec = (d_query > 0) ? (static_cast<double>(d_query) / 10'000'000.0) : qpc_sec;
        if (dt_sec > 0.005 && dt_sec < 30.0) {
            const uint64_t dr = (cur.BytesRead.QuadPart >= ref.perf.BytesRead.QuadPart)
                                    ? static_cast<uint64_t>(cur.BytesRead.QuadPart - ref.perf.BytesRead.QuadPart) : 0ULL;
            const uint64_t dw = (cur.BytesWritten.QuadPart >= ref.perf.BytesWritten.QuadPart)
                                    ? static_cast<uint64_t>(cur.BytesWritten.QuadPart - ref.perf.BytesWritten.QuadPart) : 0ULL;
            const uint64_t rbps = static_cast<uint64_t>(static_cast<double>(dr) / dt_sec);
            const uint64_t wbps = static_cast<uint64_t>(static_cast<double>(dw) / dt_sec);
            if (rbps > kMaxDiskBps || wbps > kMaxDiskBps) {
                disk_hw.read_bps = 0;
                disk_hw.write_bps = 0;
                disk_hw.active_percent = 0.0f;
                st.ring[0] = SnapSlot{now_t, cur};
                st.head = 0;
                st.count = 1;
                return true;
            }
            disk_hw.read_bps = rbps;
            disk_hw.write_bps = wbps;
        } else {
            disk_hw.read_bps = 0;
            disk_hw.write_bps = 0;
        }

        disk_hw.has_ioctl_rates = true;
        st.head = (st.head + 1) % kDiskRingCap;
        st.ring[st.head] = SnapSlot{now_t, cur};
        if (st.count < kDiskRingCap) ++st.count;
        return true;
    }

    bool poll_all(std::vector<DiskHardwareInfo>& disks) noexcept {
        bool any_ok = false;
        for (auto& d : disks) {
            PerDiskState& st = get_or_open(d.disk_index);
            if (poll_one(st, d)) any_ok = true;
        }
        return any_ok;
    }
};

MultiDiskPerfMonitor g_disk_perf;

// Per-NIC 24-slot rolling monitor using native GetIfEntry2 (zero extra DLLs, ~5us/NIC!)
struct MultiNicMonitor {
    static constexpr size_t kNicRingCap = 24;
    static constexpr uint64_t kMinNicWindowUs = 350'000ULL;
    static constexpr uint64_t kMaxGapUs = 30'000'000ULL;

    struct SnapSlot {
        uint64_t qpc_us = 0;
        uint64_t rx = 0;
        uint64_t tx = 0;
    };

    struct PerNicState {
        uint64_t luid_value = 0;
        std::array<SnapSlot, kNicRingCap> ring{};
        size_t head = 0;
        size_t count = 0;
    };

    double qpc_freq_us_ = 0.0;
    std::vector<PerNicState> states_;

    uint64_t now_us() noexcept {
        if (qpc_freq_us_ <= 0.0) {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            qpc_freq_us_ = f.QuadPart > 0 ? (static_cast<double>(f.QuadPart) / 1'000'000.0) : 1.0;
        }
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / qpc_freq_us_);
    }

    void reset_baselines() noexcept {
        for (auto& st : states_) {
            st.head = 0;
            st.count = 0;
        }
    }

    void poll_all(std::vector<NetAdapterInfo>& nics) noexcept {
        const uint64_t now_t = now_us();
        for (auto& n : nics) {
            if (n.luid_value == 0) continue;
            MIB_IF_ROW2 row{};
            row.InterfaceLuid.Value = n.luid_value;
            if (GetIfEntry2(&row) != NO_ERROR || row.OperStatus != IfOperStatusUp) {
                n.rx_bps = 0;
                n.tx_bps = 0;
                continue;
            }
            n.link_speed_bps = std::max(row.ReceiveLinkSpeed, row.TransmitLinkSpeed);
            n.total_rx_bytes = row.InOctets;
            n.total_tx_bytes = row.OutOctets;

            PerNicState* st = nullptr;
            for (auto& s : states_) {
                if (s.luid_value == n.luid_value) { st = &s; break; }
            }
            if (!st) {
                states_.push_back(PerNicState{});
                st = &states_.back();
                st->luid_value = n.luid_value;
                st->ring[0] = SnapSlot{now_t, row.InOctets, row.OutOctets};
                st->head = 0;
                st->count = 1;
                n.rx_bps = 0;
                n.tx_bps = 0;
                continue;
            }
            if (st->count == 0 || now_t < st->ring[st->head].qpc_us || (now_t - st->ring[st->head].qpc_us) > kMaxGapUs) {
                st->ring[0] = SnapSlot{now_t, row.InOctets, row.OutOctets};
                st->head = 0;
                st->count = 1;
                n.rx_bps = 0;
                n.tx_bps = 0;
                continue;
            }

            size_t ref_idx = (st->head + kNicRingCap - (st->count - 1)) % kNicRingCap;
            for (size_t back = 0; back < st->count; ++back) {
                const size_t idx = (st->head + kNicRingCap - back) % kNicRingCap;
                if (now_t >= st->ring[idx].qpc_us && (now_t - st->ring[idx].qpc_us) >= kMinNicWindowUs) {
                    ref_idx = idx;
                    break;
                }
            }
            const auto& ref = st->ring[ref_idx];
            const double win_sec = (now_t > ref.qpc_us) ? (static_cast<double>(now_t - ref.qpc_us) / 1'000'000.0) : 0.0;
            const uint64_t max_nic_bps = std::max<uint64_t>(n.link_speed_bps / 4ULL, 12'500'000'000ULL);
            if (win_sec > 0.005 && win_sec < 30.0) {
                const uint64_t drx = (row.InOctets >= ref.rx) ? (row.InOctets - ref.rx) : 0ULL;
                const uint64_t dtx = (row.OutOctets >= ref.tx) ? (row.OutOctets - ref.tx) : 0ULL;
                const uint64_t rbps = static_cast<uint64_t>(static_cast<double>(drx) / win_sec);
                const uint64_t tbps = static_cast<uint64_t>(static_cast<double>(dtx) / win_sec);
                if (rbps > max_nic_bps || tbps > max_nic_bps) {
                    n.rx_bps = 0;
                    n.tx_bps = 0;
                    st->ring[0] = SnapSlot{now_t, row.InOctets, row.OutOctets};
                    st->head = 0;
                    st->count = 1;
                    continue;
                }
                n.rx_bps = rbps;
                n.tx_bps = tbps;
            } else {
                n.rx_bps = 0;
                n.tx_bps = 0;
            }
            st->head = (st->head + 1) % kNicRingCap;
            st->ring[st->head] = SnapSlot{now_t, row.InOctets, row.OutOctets};
            if (st->count < kNicRingCap) ++st->count;
        }
    }
};

MultiNicMonitor g_nic_mon;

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

    static constexpr size_t kPdhRingCap = 8;
    struct PdhInstMeta {
        uint64_t hash = 0;
        uint64_t luid = 0;
        uint32_t pid = 0;
        bool is_gfx = false;
        char ekey[32]{};
    };
    struct PdhRawSlot {
        uint64_t qpc_us = 0;
        bool has_disk_active = false;
        bool has_disk_resp = false;
        PDH_RAW_COUNTER disk_active{};
        PDH_RAW_COUNTER disk_resp{};
        std::vector<GpuRawEntry> gpu_entries; // sorted by hash, active FirstValue > 0 only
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
    static constexpr size_t kInstCacheSlots = 512;
    std::vector<PdhInstMeta> inst_cache_;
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
        auto pdh_cstatus_ok = [](DWORD st) noexcept -> bool {
            return st == ERROR_SUCCESS || st == 1u; // PDH_CSTATUS_VALID_DATA (0) or PDH_CSTATUS_NEW_DATA (1)
        };
        if (p_get_raw_val) {
            DWORD dtype = 0;
            if (c_disk_active && p_get_raw_val(c_disk_active, &dtype, &dst.disk_active) == ERROR_SUCCESS &&
                pdh_cstatus_ok(dst.disk_active.CStatus)) {
                dst.has_disk_active = true;
            }
            if (c_disk_resp && p_get_raw_val(c_disk_resp, &dtype, &dst.disk_resp) == ERROR_SUCCESS &&
                pdh_cstatus_ok(dst.disk_resp.CStatus)) {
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
                    if (dst.gpu_entries.capacity() < 64) dst.gpu_entries.reserve(64);
                    for (DWORD i = 0; i < item_cnt; ++i) {
                        const auto& rv = items[i].RawValue;
                        if (!pdh_cstatus_ok(rv.CStatus) || !items[i].szName || rv.FirstValue <= 0) continue;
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
        // Never load perfdisk.dll / PhysicalDisk PDH counters unless IOCTL_DISK_PERFORMANCE is truly unavailable
        bool ioctl_ok = g_disk_perf.any_available();
        if (!ioctl_ok) {
            HANDLE dh = CreateFileW(L"\\\\.\\PhysicalDrive0", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, 0, nullptr);
            if (dh != INVALID_HANDLE_VALUE) {
                BYTE dp[128]{};
                DWORD ret = 0;
                if (DeviceIoControl(dh, 0x00070020u /* IOCTL_DISK_PERFORMANCE */, nullptr, 0, dp, sizeof(dp), &ret, nullptr) && ret >= 72) {
                    ioctl_ok = true;
                }
                CloseHandle(dh);
            }
        }
        if (!ioctl_ok) {
            p_add(query, L"\\PhysicalDisk(_Total)\\% Disk Time", 0, &c_disk_active);
            p_add(query, L"\\PhysicalDisk(_Total)\\Avg. Disk sec/Transfer", 0, &c_disk_resp);
        }
        inst_cache_.assign(kInstCacheSlots, PdhInstMeta{});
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

    static constexpr size_t kMaxAdapters = 8;
    struct AdapterAccum {
        uint64_t luid = 0;
        uint64_t ded = 0;
        uint64_t shr = 0;
        bool has_3d_or_vid = false;
        EngAccum eng_sums[24]{};
        size_t eng_cnt = 0;
    };

    static int find_or_add_adapter(AdapterAccum* arr, size_t& count, uint64_t luid) noexcept {
        if (luid == 0) return -1;
        for (size_t i = 0; i < count; ++i) {
            if (arr[i].luid == luid) return static_cast<int>(i);
        }
        if (count >= kMaxAdapters) return -1;
        arr[count] = AdapterAccum{};
        arr[count].luid = luid;
        return static_cast<int>(count++);
    }

    static bool is_gfx_engine_key(const char* k) noexcept {
        return std::strcmp(k, "3d") == 0 || std::strcmp(k, "videodecode") == 0 ||
               std::strcmp(k, "videoprocessing") == 0 || std::strcmp(k, "videoencode") == 0;
    }

    void push_gpu_histories(GpuInfo& gpu) {
        for (auto& e : gpu.engines) {
            e.history.push(e.util_percent);
        }
        gpu.util_history.push(gpu.util_overall);
        gpu.eng_3d_history.push(gpu.util_3d);
        gpu.eng_copy_history.push(gpu.util_copy);
        gpu.eng_decode_history.push(gpu.util_video_decode);
        gpu.eng_proc_history.push(gpu.util_video_proc);
        gpu.mem_history.push(gpu.mem_usage_percent);
    }

    void push_npu_histories(NpuInfo& npu) {
        if (!npu.available) return;
        npu.util_history.push(npu.util_percent);
        const float npu_mp = npu.shared_total_bytes > 0
                                 ? static_cast<float>(static_cast<double>(npu.shared_used_bytes) / static_cast<double>(npu.shared_total_bytes) * 100.0)
                                 : 0.0f;
        npu.mem_history.push(std::clamp(npu_mp, 0.0f, 100.0f));
    }

    void poll(std::vector<GpuInfo>& gpus, NpuInfo& npu, DiskHardwareInfo* fallback_disk,
              std::unordered_map<uint32_t, float>& pid_util,
              bool collect_pid_util = true, bool use_pdh_disk = false, uint64_t total_ram_bytes = 0) {
        ensure_init();
        if (!query || !primed || !p_collect || !p_get_arr) return;

        if (p_collect(query) != ERROR_SUCCESS) {
            for (auto& g : gpus) if (!g.engines.empty()) push_gpu_histories(g);
            push_npu_histories(npu);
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
                for (auto& g : gpus) {
                    g.util_overall = g.util_3d = g.util_copy = g.util_video_decode = g.util_video_proc = 0.0f;
                    push_gpu_histories(g);
                }
                if (npu.available) npu.util_percent = 0.0f;
                push_npu_histories(npu);
                if (collect_pid_util) pid_util.clear();
                return;
            }
        }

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
        if (use_pdh_disk && fallback_disk && (c_disk_active || c_disk_resp)) {
            bool disk_active_ok = false;
            bool disk_resp_ok = false;
            if (ref_slot && p_calc_raw) {
                auto pdh_cstatus_ok = [](DWORD st) noexcept -> bool {
                    return st == ERROR_SUCCESS || st == 1u;
                };
                if (c_disk_active && cur_slot.has_disk_active && ref_slot->has_disk_active) {
                    PDH_FMT_COUNTERVALUE cv{};
                    PDH_RAW_COUNTER r_cur = cur_slot.disk_active;
                    PDH_RAW_COUNTER r_ref = ref_slot->disk_active;
                    if (p_calc_raw(c_disk_active, PDH_FMT_DOUBLE, &r_cur, &r_ref, &cv) == ERROR_SUCCESS &&
                        pdh_cstatus_ok(cv.CStatus) && std::isfinite(cv.doubleValue)) {
                        fallback_disk->active_percent = static_cast<float>(std::clamp(cv.doubleValue, 0.0, 100.0));
                        disk_active_ok = true;
                    }
                }
                if (c_disk_resp && cur_slot.has_disk_resp && ref_slot->has_disk_resp) {
                    PDH_FMT_COUNTERVALUE cv{};
                    PDH_RAW_COUNTER r_cur = cur_slot.disk_resp;
                    PDH_RAW_COUNTER r_ref = ref_slot->disk_resp;
                    if (p_calc_raw(c_disk_resp, PDH_FMT_DOUBLE, &r_cur, &r_ref, &cv) == ERROR_SUCCESS &&
                        pdh_cstatus_ok(cv.CStatus) && std::isfinite(cv.doubleValue) && cv.doubleValue >= 0.0) {
                        fallback_disk->avg_response_ms = static_cast<float>(std::clamp(cv.doubleValue * 1000.0, 0.0, 9999.0));
                        disk_resp_ok = true;
                    }
                }
            }
            if (p_get_val) {
                if (!disk_active_ok && c_disk_active) {
                    PDH_FMT_COUNTERVALUE cv{};
                    if (p_get_val(c_disk_active, PDH_FMT_DOUBLE, nullptr, &cv) == ERROR_SUCCESS &&
                        (cv.CStatus == ERROR_SUCCESS || cv.CStatus == 1u) && std::isfinite(cv.doubleValue)) {
                        fallback_disk->active_percent = static_cast<float>(std::clamp(cv.doubleValue, 0.0, 100.0));
                    }
                }
                if (!disk_resp_ok && c_disk_resp) {
                    PDH_FMT_COUNTERVALUE cv{};
                    if (p_get_val(c_disk_resp, PDH_FMT_DOUBLE, nullptr, &cv) == ERROR_SUCCESS &&
                        (cv.CStatus == ERROR_SUCCESS || cv.CStatus == 1u) && std::isfinite(cv.doubleValue) && cv.doubleValue >= 0.0) {
                        fallback_disk->avg_response_ms = static_cast<float>(std::clamp(cv.doubleValue * 1000.0, 0.0, 9999.0));
                    }
                }
            }
        }

        // 1. Read Dedicated & Shared GPU Adapter Memory per LUID (zero-alloc stack table, refresh at >=600ms)
        static LuidMem s_cached_mem[kMaxAdapters]{};
        static size_t s_cached_mem_cnt = 0;
        const bool refresh_vram = (s_cached_mem_cnt == 0 || now_t < last_vram_qpc_us || (now_t - last_vram_qpc_us) >= 600'000ULL);
        if (refresh_vram) {
            s_cached_mem_cnt = 0;
            auto read_mem_counter = [&](PDH_HCOUNTER hc, bool is_ded) {
                if (!hc) return;
                DWORD buf_sz = 0, item_cnt = 0;
                PDH_STATUS st = p_get_arr(hc, PDH_FMT_LARGE, &buf_sz, &item_cnt, nullptr);
                if (st != static_cast<PDH_STATUS>(PDH_MORE_DATA) || buf_sz == 0) return;
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 4096);
                auto* items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(scratch.data());
                if (p_get_arr(hc, PDH_FMT_LARGE, &buf_sz, &item_cnt, items) == ERROR_SUCCESS) {
                    for (DWORD i = 0; i < item_cnt; ++i) {
                        if (items[i].FmtValue.CStatus != ERROR_SUCCESS && items[i].FmtValue.CStatus != 1u) continue;
                        const uint64_t luid = parse_luid_tag(items[i].szName);
                        if (luid == 0) continue;
                        size_t slot = s_cached_mem_cnt;
                        for (size_t j = 0; j < s_cached_mem_cnt; ++j) {
                            if (s_cached_mem[j].luid == luid) { slot = j; break; }
                        }
                        if (slot == s_cached_mem_cnt) {
                            if (s_cached_mem_cnt >= kMaxAdapters) continue;
                            s_cached_mem[s_cached_mem_cnt] = LuidMem{luid, 0, 0};
                            ++s_cached_mem_cnt;
                        }
                        constexpr LONGLONG kMaxVramBytes = (1LL << 46); // 64 TB sanity ceiling
                        const LONGLONG raw_v = items[i].FmtValue.largeValue;
                        const uint64_t v = (raw_v > 0 && raw_v < kMaxVramBytes) ? static_cast<uint64_t>(raw_v) : 0ULL;
                        if (is_ded) s_cached_mem[slot].ded = v;
                        else s_cached_mem[slot].shr = v;
                    }
                }
            };
            read_mem_counter(c_mem_ded, true);
            read_mem_counter(c_mem_shr, false);
            last_vram_qpc_us = now_t;
        }

        // 2. Accumulate ALL engines per PDH LUID on stack (zero heap allocations!)
        AdapterAccum adapters[kMaxAdapters]{};
        size_t ad_cnt = 0;
        for (size_t i = 0; i < s_cached_mem_cnt; ++i) {
            const int ai = find_or_add_adapter(adapters, ad_cnt, s_cached_mem[i].luid);
            if (ai >= 0) {
                adapters[ai].ded = s_cached_mem[i].ded;
                adapters[ai].shr = s_cached_mem[i].shr;
            }
        }

        if (collect_pid_util) pid_scratch_.clear();

        if (c_engine && p_get_raw_arr && ref_slot) {
            DWORD buf_sz = 0, item_cnt = 0;
            PDH_STATUS st = p_get_raw_arr(c_engine, &buf_sz, &item_cnt, nullptr);
            if (st == static_cast<PDH_STATUS>(PDH_MORE_DATA) && buf_sz > 0) {
                if (scratch.size() < buf_sz) scratch.resize(buf_sz + 8192);
                auto* items = reinterpret_cast<PPDH_RAW_COUNTER_ITEM_W>(scratch.data());
                if (p_get_raw_arr(c_engine, &buf_sz, &item_cnt, items) == ERROR_SUCCESS && item_cnt > 0) {
                    if (cur_slot.gpu_entries.capacity() < 64) cur_slot.gpu_entries.reserve(64);
                    const auto& ref_vec = ref_slot->gpu_entries;

                    for (DWORD i = 0; i < item_cnt; ++i) {
                        const auto& rv = items[i].RawValue;
                        const wchar_t* name = items[i].szName;
                        if ((rv.CStatus != ERROR_SUCCESS && rv.CStatus != 1u) || !name) continue;

                        const uint64_t h = hash_wide(name);
                        double val = 0.0;
                        if (rv.FirstValue > 0) {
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

                        // O(1) direct-mapped instance metadata cache (avoids 300+ wcsstr parses per tick!)
                        if (inst_cache_.size() != kInstCacheSlots) inst_cache_.assign(kInstCacheSlots, PdhInstMeta{});
                        PdhInstMeta& cm = inst_cache_[static_cast<size_t>(h) & (kInstCacheSlots - 1)];
                        if (cm.hash != h) {
                            cm.hash = h;
                            cm.ekey[0] = '\0';
                            if (parse_engtype_key(name, cm.ekey, sizeof(cm.ekey)) > 0) {
                                cm.luid = parse_luid_tag(name);
                                cm.pid = extract_pid_tag(name);
                                cm.is_gfx = is_gfx_engine_key(cm.ekey);
                            } else {
                                cm.luid = 0;
                                cm.pid = 0;
                                cm.is_gfx = false;
                            }
                        }
                        if (cm.ekey[0] == '\0' || cm.luid == 0) continue;
                        const int ai = find_or_add_adapter(adapters, ad_cnt, cm.luid);
                        if (ai < 0) continue;
                        if (cm.is_gfx) adapters[ai].has_3d_or_vid = true;
                        const int eidx = find_or_add_eng_accum(adapters[ai].eng_sums, adapters[ai].eng_cnt, 24, cm.ekey);
                        if (eidx < 0) continue;
                        adapters[ai].eng_sums[eidx].sum += val;
                        if (collect_pid_util && val > 0.01 && cm.pid > 4) {
                            pid_scratch_.push_back(PidEngSample{cm.pid, static_cast<uint16_t>((ai << 5) | (eidx & 31)), val});
                        }
                    }
                    std::sort(cur_slot.gpu_entries.begin(), cur_slot.gpu_entries.end(),
                              [](const GpuRawEntry& a, const GpuRawEntry& b) { return a.hash < b.hash; });
                }
            }
        }

        ring_head_ = next_idx;
        if (ring_count_ < kPdhRingCap) ++ring_count_;

        // 3. Classify PDH LUIDs into GPU LUIDs vs NPU LUID cleanly
        bool is_npu_adapter[kMaxAdapters]{};
        size_t gpu_ad_idx[kMaxAdapters]{};
        size_t gpu_ad_cnt = 0;
        double u_npu = 0.0;
        uint64_t npu_shr = 0;

        for (size_t ai = 0; ai < ad_cnt; ++ai) {
            const auto& ad = adapters[ai];
            const bool looks_like_npu = npu.available && !ad.has_3d_or_vid && ad.ded == 0 && (ad_cnt > gpus.size() || ad.eng_cnt > 0);
            if (looks_like_npu && gpu_ad_cnt + (ad_cnt - ai - 1) >= gpus.size()) {
                is_npu_adapter[ai] = true;
                for (size_t k = 0; k < ad.eng_cnt; ++k) u_npu += ad.eng_sums[k].sum;
                npu_shr = std::max(npu_shr, ad.shr);
            } else {
                gpu_ad_idx[gpu_ad_cnt++] = ai;
            }
        }

        // 4 & 5. Bind PDH LUIDs and update every GPU/NPU via shared helper
        apply_gpu_adapter_accums(gpus, npu, adapters, is_npu_adapter, ad_cnt,
                                 gpu_ad_idx, gpu_ad_cnt, u_npu, npu_shr, total_ram_bytes);

        // 6. Per-PID GPU aggregation across ALL GPU LUIDs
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
                        const size_t ai = (eidx >> 5) & 7u;
                        double sum = 0.0;
                        while (i < pid_scratch_.size() && pid_scratch_[i].pid == pid && pid_scratch_[i].eng_idx == eidx) {
                            if (ai < ad_cnt && !is_npu_adapter[ai]) sum += pid_scratch_[i].val;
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
    }

    void apply_gpu_adapter_accums(std::vector<GpuInfo>& gpus, NpuInfo& npu,
                                  const AdapterAccum* adapters, const bool* is_npu_adapter, size_t ad_cnt,
                                  const size_t* gpu_ad_idx, size_t gpu_ad_cnt,
                                  double u_npu, uint64_t npu_shr, uint64_t total_ram_bytes) {
        bool ad_used[kMaxAdapters]{};
        for (auto& g : gpus) {
            if (g.luid == 0) continue;
            for (size_t k = 0; k < gpu_ad_cnt; ++k) {
                const size_t ai = gpu_ad_idx[k];
                if (!ad_used[ai] && adapters[ai].luid == g.luid) { ad_used[ai] = true; break; }
            }
        }
        for (auto& g : gpus) {
            if (g.luid != 0) continue;
            size_t best_ai = kMaxAdapters;
            uint64_t best_score = 0;
            const bool pref_ded = (g.dedicated_total_bytes >= 512ULL * 1024ULL * 1024ULL);
            for (size_t k = 0; k < gpu_ad_cnt; ++k) {
                const size_t ai = gpu_ad_idx[k];
                if (ad_used[ai]) continue;
                const auto& ad = adapters[ai];
                const uint64_t score = (pref_ded ? (ad.ded * 4ULL) : 0ULL) + ad.shr + (static_cast<uint64_t>(ad.eng_cnt) << 20);
                if (best_ai == kMaxAdapters || score > best_score) { best_ai = ai; best_score = score; }
            }
            if (best_ai < kMaxAdapters) { g.luid = adapters[best_ai].luid; ad_used[best_ai] = true; }
        }
        if (gpus.empty()) {
            for (size_t k = 0; k < gpu_ad_cnt; ++k) {
                const size_t ai = gpu_ad_idx[k];
                if (!ad_used[ai] && (adapters[ai].has_3d_or_vid || k == 0)) {
                    GpuInfo extra{};
                    extra.available = true;
                    extra.gpu_index = 0;
                    extra.luid = adapters[ai].luid;
                    extra.name = "GPU 0";
                    extra.shared_total_bytes = total_ram_bytes / 2;
                    gpus.push_back(std::move(extra));
                    break;
                }
            }
        }
        for (auto& g : gpus) {
            const AdapterAccum* matched = nullptr;
            for (size_t ai = 0; ai < ad_cnt; ++ai) {
                if (!is_npu_adapter[ai] && g.luid != 0 && adapters[ai].luid == g.luid) { matched = &adapters[ai]; break; }
            }
            if (matched) {
                g.dedicated_used_bytes = matched->ded;
                g.shared_used_bytes = matched->shr;
                const bool use_ded = (g.dedicated_total_bytes >= 512ULL * 1024ULL * 1024ULL) &&
                                     (g.dedicated_used_bytes > 32ULL * 1024ULL * 1024ULL || g.shared_used_bytes == 0);
                const uint64_t denom = use_ded ? g.dedicated_total_bytes : g.shared_total_bytes;
                const uint64_t numer = use_ded ? g.dedicated_used_bytes : g.shared_used_bytes;
                g.mem_usage_percent = denom > 0 ? static_cast<float>(std::clamp(static_cast<double>(numer) / static_cast<double>(denom) * 100.0, 0.0, 100.0)) : 0.0f;

                auto find_eng_sum = [&](const char* key) -> double {
                    for (size_t i = 0; i < matched->eng_cnt; ++i) {
                        if (std::strcmp(matched->eng_sums[i].key, key) == 0) return matched->eng_sums[i].sum;
                    }
                    return -1.0;
                };
                auto find_or_add_engine = [&](const char* key) -> GpuEngineSeries& {
                    for (auto& e : g.engines) if (e.key == key) return e;
                    GpuEngineSeries s{};
                    s.key = key;
                    s.label = prettify_engine_label(s.key);
                    g.engines.push_back(std::move(s));
                    return g.engines.back();
                };
                if (g.engines.empty()) {
                    const char* kCanonical[] = {"3d", "copy", "videodecode", "videoprocessing"};
                    for (const char* ck : kCanonical) {
                        if (matched->eng_cnt == 0 || find_eng_sum(ck) >= 0.0) find_or_add_engine(ck);
                    }
                }
                for (size_t i = 0; i < matched->eng_cnt; ++i) find_or_add_engine(matched->eng_sums[i].key);

                float overall = 0.0f;
                for (auto& e : g.engines) {
                    const double sv = find_eng_sum(e.key.c_str());
                    const float pct = (sv >= 0.0) ? static_cast<float>(std::clamp(sv, 0.0, 100.0)) : 0.0f;
                    e.util_percent = pct;
                    if (pct > overall) overall = pct;
                }
                auto get_eng = [&](const char* k) -> float {
                    const double sv = find_eng_sum(k);
                    return (sv >= 0.0) ? static_cast<float>(std::clamp(sv, 0.0, 100.0)) : 0.0f;
                };
                g.util_3d = get_eng("3d");
                g.util_copy = get_eng("copy");
                g.util_video_decode = get_eng("videodecode");
                g.util_video_proc = get_eng("videoprocessing");
                g.util_overall = overall;
            }
            push_gpu_histories(g);
        }
        if (npu.available) {
            npu.util_percent = static_cast<float>(std::clamp(u_npu, 0.0, 100.0));
            npu.shared_used_bytes = npu_shr;
        }
        push_npu_histories(npu);
    }
};

PdhGpuNpuMonitor g_pdh_gpu;

// Direct zero-PDH WDDM GPU & NPU telemetry via gdi32.dll D3DKMTQueryStatistics (System Informer / Win11 TaskMgr method).
// Eliminates pdh.dll + combase.dll + ~5 MB Private Commit heap and runs ~50x faster (~40us per Performance tick)!
// Falls back cleanly to PdhGpuNpuMonitor on Windows 7 SP1 or 32-bit x86 builds.
struct D3dkmtGpuNpuMonitor {
    using D3DKMT_HANDLE = uint32_t;
    using NTSTATUS_T = LONG;

    struct D3DKMT_ADAPTERINFO {
        D3DKMT_HANDLE hAdapter;
        LUID AdapterLuid;
        ULONG NumOfSources;
        BOOL bPresentMoveRegionsPreferred;
    };
    struct D3DKMT_ENUMADAPTERS2 {
        ULONG NumAdapters;
        D3DKMT_ADAPTERINFO* pAdapters;
    };
    struct D3DKMT_ENUMADAPTERS3 {
        union {
            struct {
                uint64_t IncludeComputeOnly : 1;
                uint64_t IncludeDisplayOnly : 1;
                uint64_t Reserved : 62;
            };
            uint64_t Value;
        } Filter;
        ULONG NumAdapters;
        D3DKMT_ADAPTERINFO* pAdapters;
    };
    struct D3DKMT_QUERYADAPTERINFO {
        D3DKMT_HANDLE hAdapter;
        UINT Type;
        VOID* pPrivateDriverData;
        UINT PrivateDriverDataSize;
    };
#pragma pack(push, 1)
    struct D3DKMT_NODEMETADATA_P1 {
        UINT NodeOrdinalAndAdapterIndex;
        UINT EngineType;
        WCHAR FriendlyName[32];
        UINT Flags;
        BOOLEAN GpuMmuSupported;
        BOOLEAN IoMmuSupported;
    };
#pragma pack(pop)
    static_assert(sizeof(D3DKMT_NODEMETADATA_P1) == 78);

    struct D3DKMT_QUERYSTATISTICS {
        uint32_t Type;
        LUID AdapterLuid;
        HANDLE hProcess;
        BYTE QueryResult[776];
        union {
            struct { ULONG SegmentId; } QuerySegment;
            struct { ULONG NodeId; } QueryNode;
            BYTE Raw[32];
        };
    };

    using FnEnum2 = NTSTATUS_T(APIENTRY*)(D3DKMT_ENUMADAPTERS2*);
    using FnEnum3 = NTSTATUS_T(APIENTRY*)(D3DKMT_ENUMADAPTERS3*);
    using FnQueryStats = NTSTATUS_T(APIENTRY*)(D3DKMT_QUERYSTATISTICS*);
    using FnQueryAdapter = NTSTATUS_T(APIENTRY*)(const D3DKMT_QUERYADAPTERINFO*);
    using FnCloseAdapter = NTSTATUS_T(APIENTRY*)(const D3DKMT_HANDLE*);

    static constexpr size_t kMaxAdapters = 8;
    static constexpr size_t kMaxNodes = 24;
    static constexpr size_t kRingCap = 8;
    static constexpr size_t kPidAnchorCap = 4;

    struct NodeDesc {
        uint32_t node_id = 0;
        char ekey[32]{};
    };
    struct TrackedAdapter {
        LUID luid{};
        uint64_t luid_u64 = 0;
        uint32_t nb_segments = 0;
        bool is_compute_only = false; // NPU / MCDM compute-only accelerator
        bool has_3d_or_vid = false;
        uint64_t ded_used = 0;
        uint64_t shr_used = 0;
        uint32_t node_count = 0;
        NodeDesc nodes[kMaxNodes]{};
    };
    struct RingSlot {
        uint64_t qpc_us = 0;
        int64_t run_100ns[kMaxAdapters][kMaxNodes]{};
    };
    struct PidNodeSample {
        uint64_t key = 0;
        int64_t rt = 0;
    };
    struct PidAnchor {
        uint64_t qpc_us = 0;
        std::vector<PidNodeSample> samples;
    };

    FnEnum2 p_enum2 = nullptr;
    FnEnum3 p_enum3 = nullptr;
    FnQueryStats p_stats = nullptr;
    FnQueryAdapter p_qai = nullptr;
    FnCloseAdapter p_close = nullptr;

    std::vector<TrackedAdapter> adapters_; // heap-allocated on init -> 0 bytes in PE .data!
    size_t ad_cnt_ = 0;
    std::vector<RingSlot> ring_; // heap-allocated on init -> 0 bytes in PE .data!
    size_t ring_head_ = 0;
    size_t ring_count_ = 0;
    std::array<PidAnchor, kPidAnchorCap> pid_anchors_{};
    size_t pid_anchor_head_ = 0;
    size_t pid_anchor_count_ = 0;
    uint64_t last_vram_us_ = 0;
    double qpc_freq_us_ = 0.0;
    bool tried_ = false;
    bool available_ = false;

    static uint64_t pack_luid(LUID l) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(l.HighPart)) << 32) |
               static_cast<uint64_t>(static_cast<uint32_t>(l.LowPart));
    }

    static void map_engine_key(UINT eng_type, const WCHAR* friendly, char out[32]) noexcept {
        const char* fixed = nullptr;
        switch (eng_type) {
            case 1: fixed = "3d"; break;
            case 2: fixed = "videodecode"; break;
            case 3: fixed = "videoencode"; break;
            case 4: fixed = "videoprocessing"; break;
            case 5: fixed = "sceneassembly"; break;
            case 6: fixed = "copy"; break;
            case 7: fixed = "overlay"; break;
            case 8: fixed = "crypto"; break;
            default: break;
        }
        if (fixed) {
            std::strncpy(out, fixed, 31);
            out[31] = '\0';
            return;
        }
        size_t n = 0;
        if (friendly) {
            while (friendly[n] && n < 31) {
                wchar_t c = friendly[n];
                if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c | 0x20);
                out[n] = (c < 128 && c != L' ') ? static_cast<char>(c) : '_';
                ++n;
            }
        }
        out[n] = '\0';
    }

    uint64_t now_us() const noexcept {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<uint64_t>(static_cast<double>(now.QuadPart) / (qpc_freq_us_ > 0.0 ? qpc_freq_us_ : 1.0));
    }

    void reset_baselines() noexcept {
        ring_head_ = 0;
        ring_count_ = 0;
        pid_anchor_head_ = 0;
        pid_anchor_count_ = 0;
        last_vram_us_ = 0;
    }

    void sample_all_nodes(RingSlot& dst, uint64_t ts_us) noexcept {
        dst.qpc_us = ts_us;
        for (size_t ai = 0; ai < ad_cnt_; ++ai) {
            const auto& ad = adapters_[ai];
            for (uint32_t ni = 0; ni < ad.node_count; ++ni) {
                D3DKMT_QUERYSTATISTICS qn{};
                qn.Type = 5; // NODE
                qn.AdapterLuid = ad.luid;
                qn.QueryNode.NodeId = ad.nodes[ni].node_id;
                int64_t rt = 0;
                if (p_stats(&qn) == 0) {
                    std::memcpy(&rt, qn.QueryResult, 8);
                }
                dst.run_100ns[ai][ni] = (rt > 0) ? rt : 0;
            }
        }
    }

    bool ensure_init() {
        if (tried_) return available_;
        tried_ = true;
        // 64-bit Win8/10/11 exact D3DKMT segment layout (32-bit x86 & Win7 fall back cleanly to PDH)
        if constexpr (sizeof(void*) != 8) {
            return false;
        }
        HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
        if (!gdi) gdi = LoadLibraryW(L"gdi32.dll");
        if (!gdi) return false;

        p_enum3 = reinterpret_cast<FnEnum3>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTEnumAdapters3")));
        p_enum2 = reinterpret_cast<FnEnum2>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTEnumAdapters2")));
        p_stats = reinterpret_cast<FnQueryStats>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTQueryStatistics")));
        p_qai = reinterpret_cast<FnQueryAdapter>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo")));
        p_close = reinterpret_cast<FnCloseAdapter>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTCloseAdapter")));
        if (!p_stats || !p_qai || !p_close || (!p_enum3 && !p_enum2)) return false;

        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        qpc_freq_us_ = freq.QuadPart > 0 ? (static_cast<double>(freq.QuadPart) / 1'000'000.0) : 1.0;

        std::vector<D3DKMT_ADAPTERINFO> raw_ads;
        if (p_enum3) {
            D3DKMT_ENUMADAPTERS3 e3{};
            e3.Filter.IncludeComputeOnly = 1;
            if (p_enum3(&e3) == 0 && e3.NumAdapters > 0) {
                raw_ads.resize(e3.NumAdapters);
                e3.pAdapters = raw_ads.data();
                if (p_enum3(&e3) != 0) raw_ads.clear();
                else raw_ads.resize(e3.NumAdapters);
            }
        }
        if (raw_ads.empty() && p_enum2) {
            D3DKMT_ENUMADAPTERS2 e2{};
            if (p_enum2(&e2) == 0 && e2.NumAdapters > 0) {
                raw_ads.resize(e2.NumAdapters);
                e2.pAdapters = raw_ads.data();
                if (p_enum2(&e2) != 0) raw_ads.clear();
                else raw_ads.resize(e2.NumAdapters);
            }
        }
        if (raw_ads.empty()) return false;

        adapters_.clear();
        ad_cnt_ = 0;
        for (const auto& ra : raw_ads) {
            uint32_t atype = 0;
            D3DKMT_QUERYADAPTERINFO qa_t{ra.hAdapter, 15 /* KMTQAITYPE_ADAPTERTYPE */, &atype, sizeof(atype)};
            const bool has_type = (p_qai(&qa_t) == 0);
            const bool is_sw = has_type && ((atype & 0x4u) != 0u); // SoftwareDevice (WARP / Basic Render)
            const bool is_comp = has_type && ((atype & 0x800u) != 0u); // ComputeOnly (NPU / MCDM)

            if (!is_sw && ad_cnt_ < kMaxAdapters) {
                D3DKMT_QUERYSTATISTICS qs{};
                qs.Type = 0; // ADAPTER
                qs.AdapterLuid = ra.AdapterLuid;
                if (p_stats(&qs) == 0) {
                    ULONG nb_seg = 0, n_nodes = 0;
                    std::memcpy(&nb_seg, qs.QueryResult + 0, 4);
                    std::memcpy(&n_nodes, qs.QueryResult + 4, 4);

                    TrackedAdapter ta{};
                    ta.luid = ra.AdapterLuid;
                    ta.luid_u64 = pack_luid(ra.AdapterLuid);
                    ta.nb_segments = std::min<uint32_t>(nb_seg, 16u);
                    ta.is_compute_only = is_comp;

                    const uint32_t lim_nodes = std::min<uint32_t>(n_nodes, static_cast<uint32_t>(kMaxNodes));
                    for (uint32_t n = 0; n < lim_nodes; ++n) {
                        D3DKMT_NODEMETADATA_P1 nm{};
                        nm.NodeOrdinalAndAdapterIndex = n;
                        D3DKMT_QUERYADAPTERINFO qa_n{ra.hAdapter, 25 /* KMTQAITYPE_NODEMETADATA */, &nm, sizeof(nm)};
                        char ekey[32]{};
                        if (p_qai(&qa_n) == 0) {
                            map_engine_key(nm.EngineType, nm.FriendlyName, ekey);
                        }
                        if (ekey[0] == '\0') {
                            // Check if unnamed node actually has running time; skip dormant internal/reserved nodes
                            D3DKMT_QUERYSTATISTICS qn{};
                            qn.Type = 5;
                            qn.AdapterLuid = ra.AdapterLuid;
                            qn.QueryNode.NodeId = n;
                            int64_t rt = 0;
                            if (p_stats(&qn) == 0) std::memcpy(&rt, qn.QueryResult, 8);
                            if (rt <= 0 && ta.node_count > 0) continue;
                            std::strncpy(ekey, ta.is_compute_only ? "compute" : "3d", sizeof(ekey) - 1);
                        }
                        if (PdhGpuNpuMonitor::is_gfx_engine_key(ekey)) ta.has_3d_or_vid = true;
                        NodeDesc& nd = ta.nodes[ta.node_count++];
                        nd.node_id = n;
                        std::strncpy(nd.ekey, ekey, sizeof(nd.ekey) - 1);
                    }
                    if (ta.node_count > 0) {
                        adapters_.push_back(ta);
                        ad_cnt_ = adapters_.size();
                    }
                }
            }
            p_close(&ra.hAdapter);
        }

        if (ad_cnt_ == 0) return false;
        ring_.assign(kRingCap, RingSlot{});
        sample_all_nodes(ring_[0], now_us());
        ring_head_ = 0;
        ring_count_ = 1;
        available_ = true;
        return true;
    }

    void poll(std::vector<GpuInfo>& gpus, NpuInfo& npu,
              const SystemSnapshot& snap,
              std::unordered_map<uint32_t, float>& pid_util,
              bool collect_pid_util, uint64_t total_ram_bytes) {
        if (!ensure_init()) return;

        const uint64_t now_t = now_us();
        if (ring_count_ > 0) {
            const uint64_t last_t = ring_[ring_head_].qpc_us;
            if (now_t < last_t || (now_t - last_t) > 15'000'000ULL) {
                sample_all_nodes(ring_[0], now_t);
                ring_head_ = 0;
                ring_count_ = 1;
                pid_anchor_head_ = 0;
                pid_anchor_count_ = 0;
                for (auto& g : gpus) {
                    g.util_overall = g.util_3d = g.util_copy = g.util_video_decode = g.util_video_proc = 0.0f;
                    g_pdh_gpu.push_gpu_histories(g);
                }
                if (npu.available) npu.util_percent = 0.0f;
                g_pdh_gpu.push_npu_histories(npu);
                if (collect_pid_util) pid_util.clear();
                return;
            }
        }

        constexpr uint64_t kMinWinUs = 350'000ULL;
        const RingSlot* ref = nullptr;
        if (ring_count_ > 0) {
            size_t ref_idx = (ring_head_ + kRingCap - (ring_count_ - 1)) % kRingCap;
            for (size_t back = 0; back < ring_count_; ++back) {
                const size_t idx = (ring_head_ + kRingCap - back) % kRingCap;
                if (now_t >= ring_[idx].qpc_us && (now_t - ring_[idx].qpc_us) >= kMinWinUs) {
                    ref_idx = idx;
                    break;
                }
            }
            ref = &ring_[ref_idx];
        }

        const size_t next_idx = (ring_count_ == 0) ? 0 : ((ring_head_ + 1) % kRingCap);
        RingSlot& cur = ring_[next_idx];
        if (ref == &cur) ref = &ring_[ring_head_];
        sample_all_nodes(cur, now_t);

        const double dt_100ns = (ref && now_t > ref->qpc_us) ? static_cast<double>(now_t - ref->qpc_us) * 10.0 : 0.0;

        // 1. Refresh Dedicated & Shared VRAM per adapter every >=600ms (zero heap alloc!)
        if (last_vram_us_ == 0 || now_t < last_vram_us_ || (now_t - last_vram_us_) >= 600'000ULL) {
            // Exact Windows 8+ WDDM _D3DKMT_QUERYSTATISTICS_SEGMENT_INFORMATION prefix (d3dkmthk.h)
            struct D3dkmtSegmentInfoPrefix {
                uint64_t commit_limit;        // offset 0
                uint64_t bytes_committed;     // offset 8
                uint64_t bytes_resident;      // offset 16
                uint64_t total_bytes_evicted; // offset 24
                uint32_t allocs_committed;    // offset 32
                uint32_t allocs_resident;     // offset 36
                uint32_t aperture;            // offset 40 (Boolean: aperture/shared segment)
                uint32_t pad0;                // offset 44
                uint64_t evicted_by_prio[5];  // offset 48..87
                uint64_t sys_mem_end_addr;    // offset 88
                uint64_t power_flags;         // offset 96
                uint64_t segment_flags;       // offset 104 (bit 0 = WDDM 2.9+ SystemMemory)
            };
            static_assert(offsetof(D3dkmtSegmentInfoPrefix, bytes_resident) == 16);
            static_assert(offsetof(D3dkmtSegmentInfoPrefix, aperture) == 40);
            static_assert(offsetof(D3dkmtSegmentInfoPrefix, segment_flags) == 104);

            constexpr uint64_t kMaxVram = (1ULL << 46);
            for (size_t ai = 0; ai < ad_cnt_; ++ai) {
                auto& ad = adapters_[ai];
                uint64_t ded = 0, shr = 0;
                for (uint32_t s = 0; s < ad.nb_segments; ++s) {
                    D3DKMT_QUERYSTATISTICS qseg{};
                    qseg.Type = 3; // SEGMENT
                    qseg.AdapterLuid = ad.luid;
                    qseg.QuerySegment.SegmentId = s;
                    if (p_stats(&qseg) == 0) {
                        D3dkmtSegmentInfoPrefix seg{};
                        std::memcpy(&seg, qseg.QueryResult, sizeof(seg));
                        const uint64_t res = (seg.bytes_resident < kMaxVram) ? seg.bytes_resident : 0ULL;
                        const bool is_shared = (seg.aperture != 0u) || ((seg.segment_flags & 1ULL) != 0ULL);
                        if (is_shared) shr += res;
                        else ded += res;
                    }
                }
                ad.ded_used = ded;
                ad.shr_used = shr;
            }
            last_vram_us_ = now_t;
        }

        // 2. Accumulate engine utilization per adapter
        PdhGpuNpuMonitor::AdapterAccum acc[kMaxAdapters]{};
        bool is_npu_ad[kMaxAdapters]{};
        size_t gpu_ad_idx[kMaxAdapters]{};
        size_t gpu_ad_cnt = 0;
        double u_npu = 0.0;
        uint64_t npu_shr = 0;

        for (size_t ai = 0; ai < ad_cnt_; ++ai) {
            const auto& ad = adapters_[ai];
            acc[ai].luid = ad.luid_u64;
            acc[ai].ded = ad.ded_used;
            acc[ai].shr = ad.shr_used;
            acc[ai].has_3d_or_vid = ad.has_3d_or_vid;

            for (uint32_t ni = 0; ni < ad.node_count; ++ni) {
                double pct = 0.0;
                if (ref && dt_100ns > 1000.0 && cur.run_100ns[ai][ni] >= ref->run_100ns[ai][ni]) {
                    const double d = static_cast<double>(cur.run_100ns[ai][ni] - ref->run_100ns[ai][ni]);
                    pct = std::clamp((d / dt_100ns) * 100.0, 0.0, 100.0);
                }
                const int eidx = PdhGpuNpuMonitor::find_or_add_eng_accum(acc[ai].eng_sums, acc[ai].eng_cnt, 24, ad.nodes[ni].ekey);
                if (eidx >= 0) {
                    acc[ai].eng_sums[eidx].sum = std::min(100.0, acc[ai].eng_sums[eidx].sum + pct);
                }
            }

            if (ad.is_compute_only || (npu.available && !ad.has_3d_or_vid && ad.ded_used == 0 && ad_cnt_ > gpus.size())) {
                is_npu_ad[ai] = true;
                for (size_t k = 0; k < acc[ai].eng_cnt; ++k) u_npu = std::max(u_npu, acc[ai].eng_sums[k].sum);
                npu_shr = std::max(npu_shr, ad.shr_used);
            } else {
                gpu_ad_idx[gpu_ad_cnt++] = ai;
            }
        }

        ring_head_ = next_idx;
        if (ring_count_ < kRingCap) ++ring_count_;

        // 3 & 4. Bind D3DKMT LUIDs and push GPU/NPU engine metrics & histories via shared helper
        g_pdh_gpu.apply_gpu_adapter_accums(gpus, npu, acc, is_npu_ad, ad_cnt_,
                                           gpu_ad_idx, gpu_ad_cnt, u_npu, npu_shr, total_ram_bytes);

        // 5. Per-PID GPU utilization via QS_PROCESS + QS_PROCESS_NODE (only when Processes GPU column is visible!)
        if (collect_pid_util && !snap.processes.empty() && gpu_ad_cnt > 0) {
            const PidAnchor* pref = nullptr;
            if (pid_anchor_count_ > 0) {
                size_t ridx = (pid_anchor_head_ + kPidAnchorCap - (pid_anchor_count_ - 1)) % kPidAnchorCap;
                for (size_t back = 0; back < pid_anchor_count_; ++back) {
                    const size_t idx = (pid_anchor_head_ + kPidAnchorCap - back) % kPidAnchorCap;
                    if (now_t >= pid_anchors_[idx].qpc_us && (now_t - pid_anchors_[idx].qpc_us) >= 300'000ULL) {
                        ridx = idx;
                        break;
                    }
                }
                pref = &pid_anchors_[ridx];
            }
            const double p_dt_100ns = (pref && now_t > pref->qpc_us) ? static_cast<double>(now_t - pref->qpc_us) * 10.0 : 0.0;
            const double head_age_us = (pid_anchor_count_ > 0 && now_t > pid_anchors_[pid_anchor_head_].qpc_us)
                                           ? static_cast<double>(now_t - pid_anchors_[pid_anchor_head_].qpc_us)
                                           : 1'000'000.0;
            const bool commit_p = (pid_anchor_count_ == 0) || (head_age_us >= 150'000.0);
            const size_t pnext = (pid_anchor_count_ == 0) ? 0 : ((pid_anchor_head_ + 1) % kPidAnchorCap);
            PidAnchor* pdst = (commit_p && pref != &pid_anchors_[pnext]) ? &pid_anchors_[pnext] : nullptr;
            if (pdst) {
                pdst->qpc_us = now_t;
                pdst->samples.clear();
            }

            pid_util.clear();
            for (const auto& proc : snap.processes) {
                if (proc.pid <= 4) continue;
                HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, proc.pid);
                if (!hp) continue;

                double best_pid_pct = 0.0;
                for (size_t gk = 0; gk < gpu_ad_cnt; ++gk) {
                    const size_t ai = gpu_ad_idx[gk];
                    const auto& ad = adapters_[ai];
                    D3DKMT_QUERYSTATISTICS qp{};
                    qp.Type = 1; // QS_PROCESS
                    qp.AdapterLuid = ad.luid;
                    qp.hProcess = hp;
                    if (p_stats(&qp) != 0) continue;

                    for (uint32_t ni = 0; ni < ad.node_count; ++ni) {
                        D3DKMT_QUERYSTATISTICS qpn{};
                        qpn.Type = 6; // QS_PROCESS_NODE
                        qpn.AdapterLuid = ad.luid;
                        qpn.hProcess = hp;
                        qpn.QueryNode.NodeId = ad.nodes[ni].node_id;
                        if (p_stats(&qpn) != 0) continue;
                        int64_t rt = 0;
                        std::memcpy(&rt, qpn.QueryResult, 8);
                        if (rt <= 0) continue;

                        const uint64_t key = (static_cast<uint64_t>(proc.pid) << 16) |
                                             (static_cast<uint64_t>(ai & 0xFFu) << 8) |
                                             static_cast<uint64_t>(ni & 0xFFu);
                        if (pdst) pdst->samples.push_back(PidNodeSample{key, rt});
                        if (pref && p_dt_100ns > 1000.0) {
                            auto it = std::lower_bound(pref->samples.begin(), pref->samples.end(), key,
                                                       [](const PidNodeSample& s, uint64_t k) { return s.key < k; });
                            if (it != pref->samples.end() && it->key == key && rt > it->rt) {
                                const double pct = std::clamp(static_cast<double>(rt - it->rt) / p_dt_100ns * 100.0, 0.0, 100.0);
                                if (pct > best_pid_pct) best_pid_pct = pct;
                            }
                        }
                    }
                }
                CloseHandle(hp);
                if (best_pid_pct >= 0.05) {
                    pid_util[proc.pid] = static_cast<float>(best_pid_pct);
                }
            }

            if (pdst) {
                std::sort(pdst->samples.begin(), pdst->samples.end(),
                          [](const PidNodeSample& a, const PidNodeSample& b) { return a.key < b.key; });
                pid_anchor_head_ = pnext;
                if (pid_anchor_count_ < kPidAnchorCap) ++pid_anchor_count_;
            }
        }
    }
};

D3dkmtGpuNpuMonitor g_d3dkmt_gpu;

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
    static constexpr uint64_t kMaxConnCounterBytes = (1ULL << 50); // 1 PB sanity ceiling per connection
    struct ConnBytes {
        uint64_t in_bytes = 0;
        uint64_t out_bytes = 0;
    };
    struct EnabledState {
        uint32_t gen = 0;
        bool active = false;
    };
    struct NetAnchor {
        uint64_t qpc = 0;
        std::unordered_map<ConnKey, ConnBytes, ConnKeyHash> conns;
    };

    std::array<NetAnchor, kNetAnchorCap> anchors_;
    size_t anchor_head_ = 0;
    size_t anchor_count_ = 0;
    std::unordered_map<ConnKey, EnabledState, ConnKeyHash> enabled_conns;
    std::vector<BYTE> v4_buf;
    std::vector<BYTE> v6_buf;
    double qpc_freq = 0.0;
    uint32_t gen = 0;
    bool saw_access_denied_ = false;
    bool any_readable_ = false;

    static bool is_v4_loopback(DWORD addr) noexcept {
        return (addr & 0xFFu) == 127u;
    }

    static bool is_v6_loopback(const UCHAR addr[16]) noexcept {
        for (int i = 0; i < 15; ++i) if (addr[i] != 0) return false;
        return addr[15] == 1;
    }

    [[nodiscard]] bool any_readable() const noexcept { return any_readable_; }
    [[nodiscard]] bool saw_access_denied() const noexcept { return saw_access_denied_; }

    void reset_baselines() noexcept {
        anchor_head_ = 0;
        anchor_count_ = 0;
        enabled_conns.clear();
    }

    void poll(std::unordered_map<uint32_t, uint64_t>& out_pid_bps,
              std::unordered_map<uint32_t, uint64_t>* out_pid_conns = nullptr,
              uint64_t max_phys_net_bps = 1'250'000'000ULL) {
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

        // Sleep / hibernation / clock jump guard: discard stale anchors cleanly
        if (anchor_count_ > 0) {
            const uint64_t head_qpc = anchors_[anchor_head_].qpc;
            const double head_gap = (now_qpc >= head_qpc) ? static_cast<double>(now_qpc - head_qpc) / qpc_freq : 999.0;
            if (now_qpc < head_qpc || head_gap > 30.0) {
                anchor_head_ = 0;
                anchor_count_ = 0;
            }
        }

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
        if (out_pid_conns) out_pid_conns->clear();
        any_readable_ = false;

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
                    if (out_pid_conns) (*out_pid_conns)[r.dwOwningPid]++;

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
                        const DWORD set_rc = SetPerTcpConnectionEStats(
                            &row, TcpConnectionEstatsData, reinterpret_cast<PUCHAR>(&rw), 0, sizeof(rw), 0);
                        if (set_rc == ERROR_ACCESS_DENIED) saw_access_denied_ = true;
                        enabled_conns.emplace(key, EnabledState{gen, set_rc == NO_ERROR});
                    } else {
                        en_it->second.gen = gen;
                    }

                    // Always attempt opportunistic read (even when SetPerTcpConnectionEStats returned ACCESS_DENIED),
                    // strictly gating on rw_out.EnableCollection != 0 so uninitialized kernel data is NEVER read!
                    TCP_ESTATS_DATA_RW_v0 rw_out{};
                    TCP_ESTATS_DATA_ROD_v0 rod{};
                    if (GetPerTcpConnectionEStats(&row, TcpConnectionEstatsData,
                                                  reinterpret_cast<PUCHAR>(&rw_out), 0, sizeof(rw_out),
                                                  nullptr, 0, 0,
                                                  reinterpret_cast<PUCHAR>(&rod), 0, sizeof(rod)) == NO_ERROR) {
                        const bool col_on = (rw_out.EnableCollection != 0);
                        const uint64_t cur_in = static_cast<uint64_t>(rod.DataBytesIn);
                        const uint64_t cur_out = static_cast<uint64_t>(rod.DataBytesOut);
                        if (!col_on || cur_in >= kMaxConnCounterBytes || cur_out >= kMaxConnCounterBytes) continue;
                        any_readable_ = true;

                        bool store_ok = true;
                        if (ref_anchor) {
                            auto it = ref_anchor->conns.find(key);
                            if (it != ref_anchor->conns.end()) {
                                bool valid = false;
                                const uint64_t bps = compute_tcp_estats_conn_bps(
                                    col_on, it->second.in_bytes, it->second.out_bytes,
                                    cur_in, cur_out, win_sec, max_phys_net_bps, valid);
                                if (valid) {
                                    uint64_t& slot = out_pid_bps[r.dwOwningPid];
                                    slot = std::min(max_phys_net_bps, slot + bps);
                                } else {
                                    store_ok = false;
                                }
                            }
                        }
                        if (dst_anchor && store_ok) {
                            dst_anchor->conns.emplace(key, ConnBytes{cur_in, cur_out});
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
                    if (out_pid_conns) (*out_pid_conns)[r.dwOwningPid]++;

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
                        const DWORD set_rc = SetPerTcp6ConnectionEStats(
                            &row, TcpConnectionEstatsData, reinterpret_cast<PUCHAR>(&rw), 0, sizeof(rw), 0);
                        if (set_rc == ERROR_ACCESS_DENIED) saw_access_denied_ = true;
                        enabled_conns.emplace(key, EnabledState{gen, set_rc == NO_ERROR});
                    } else {
                        en_it->second.gen = gen;
                    }

                    TCP_ESTATS_DATA_RW_v0 rw_out{};
                    TCP_ESTATS_DATA_ROD_v0 rod{};
                    if (GetPerTcp6ConnectionEStats(&row, TcpConnectionEstatsData,
                                                   reinterpret_cast<PUCHAR>(&rw_out), 0, sizeof(rw_out),
                                                   nullptr, 0, 0,
                                                   reinterpret_cast<PUCHAR>(&rod), 0, sizeof(rod)) == NO_ERROR) {
                        const bool col_on = (rw_out.EnableCollection != 0);
                        const uint64_t cur_in = static_cast<uint64_t>(rod.DataBytesIn);
                        const uint64_t cur_out = static_cast<uint64_t>(rod.DataBytesOut);
                        if (!col_on || cur_in >= kMaxConnCounterBytes || cur_out >= kMaxConnCounterBytes) continue;
                        any_readable_ = true;

                        bool store_ok = true;
                        if (ref_anchor) {
                            auto it = ref_anchor->conns.find(key);
                            if (it != ref_anchor->conns.end()) {
                                bool valid = false;
                                const uint64_t bps = compute_tcp_estats_conn_bps(
                                    col_on, it->second.in_bytes, it->second.out_bytes,
                                    cur_in, cur_out, win_sec, max_phys_net_bps, valid);
                                if (valid) {
                                    uint64_t& slot = out_pid_bps[r.dwOwningPid];
                                    slot = std::min(max_phys_net_bps, slot + bps);
                                } else {
                                    store_ok = false;
                                }
                            }
                        }
                        if (dst_anchor && store_ok) {
                            dst_anchor->conns.emplace(key, ConnBytes{cur_in, cur_out});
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
                if (it->second.gen != gen) it = enabled_conns.erase(it);
                else ++it;
            }
        }
    }
};

TcpPidNetMonitor g_tcp_net;

// Real-time kernel ETW per-PID network monitor (TCPv4 + TCPv6 + UDPv4 + UDPv6 / HTTP/3 QUIC).
// Uses private System Logger session ("HyperTaskNetEtw") on Win8/10/11 Admin -> never conflicts with
// NT Kernel Logger or Resource Monitor, 0 extra DLL imports (advapi32.dll only), ~32 KB kernel buffer!
struct EtwPidNetMonitor {
    static constexpr wchar_t kSessionName[] = L"HyperTaskNetEtw";
    static constexpr size_t kAnchorCap = 8;

    struct SessionBuf {
        EVENT_TRACE_PROPERTIES props;
        wchar_t name[64];
    };

    struct Anchor {
        uint64_t qpc = 0;
        std::unordered_map<uint32_t, uint64_t> net_bytes;
        std::unordered_map<uint32_t, uint64_t> disk_bytes;
    };
    struct TidCacheEntry {
        uint32_t tid = 0;
        uint32_t pid = 0;
    };
    static constexpr size_t kTidCacheSlots = 512;

    SRWLOCK lock_ = SRWLOCK_INIT;
    std::unordered_map<uint32_t, uint64_t> totals_;
    std::unordered_map<uint32_t, uint64_t> disk_totals_;
    std::vector<TidCacheEntry> tid_cache_; // heap-allocated on start -> 0 bytes in PE .data!
    std::array<Anchor, kAnchorCap> anchors_;
    size_t anchor_head_ = 0;
    size_t anchor_count_ = 0;
    double qpc_freq_ = 0.0;

    TRACEHANDLE session_handle_ = 0;
    TRACEHANDLE trace_handle_ = INVALID_PROCESSTRACE_HANDLE;
    HANDLE thread_ = nullptr;
    std::atomic<bool> started_{false};
    std::atomic<bool> permanent_unsupported_{false};
    std::atomic<bool> stopping_{false};
    uint64_t next_retry_ms_ = 0;
    uint64_t last_tid_prune_ms_ = 0;

    uint32_t resolve_tid_to_pid(uint32_t tid) noexcept {
        if (tid == 0) return 0;
        const uint64_t now_ms = GetTickCount64();
        if (tid_cache_.size() != kTidCacheSlots || (now_ms > last_tid_prune_ms_ && (now_ms - last_tid_prune_ms_) > 30000ULL)) {
            tid_cache_.assign(kTidCacheSlots, TidCacheEntry{});
            last_tid_prune_ms_ = now_ms;
        }
        const size_t slot = (static_cast<size_t>(tid) * 2654435761u) & (kTidCacheSlots - 1);
        if (tid_cache_[slot].tid == tid && tid_cache_[slot].pid > 0) return tid_cache_[slot].pid;
        uint32_t pid = 0;
        if (HANDLE ht = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid)) {
            pid = GetProcessIdOfThread(ht);
            CloseHandle(ht);
        }
        if (pid > 0) {
            tid_cache_[slot] = TidCacheEntry{tid, pid};
        }
        return pid;
    }

    static void WINAPI on_event_record(PEVENT_RECORD rec) {
        if (!rec || !rec->UserContext) return;
        auto* self = static_cast<EtwPidNetMonitor*>(rec->UserContext);
        if (self->stopping_.load(std::memory_order_relaxed)) return;

        const auto* udata = static_cast<const uint8_t*>(rec->UserData);
        const uint16_t ulen = rec->UserDataLength;
        const uint8_t op = rec->EventHeader.EventDescriptor.Opcode;

        uint32_t pid = 0;
        uint32_t bytes = 0;
        if (parse_etw_net_event(rec->EventHeader.ProviderId, op, udata, ulen, pid, bytes)) {
            AcquireSRWLockExclusive(&self->lock_);
            self->totals_[pid] += bytes;
            ReleaseSRWLockExclusive(&self->lock_);
            return;
        }

        uint32_t tid = 0;
        if (parse_etw_disk_event(rec->EventHeader.ProviderId, op, udata, ulen, tid, bytes)) {
            uint32_t dpid = (rec->EventHeader.ProcessId != 0xFFFFFFFFu && rec->EventHeader.ProcessId > 4)
                                ? rec->EventHeader.ProcessId
                                : self->resolve_tid_to_pid(tid);
            if (dpid > 4) {
                AcquireSRWLockExclusive(&self->lock_);
                self->disk_totals_[dpid] += bytes;
                ReleaseSRWLockExclusive(&self->lock_);
            }
        }
    }

    static DWORD WINAPI thread_proc(LPVOID param) {
        auto* self = static_cast<EtwPidNetMonitor*>(param);
        TRACEHANDLE h = self->trace_handle_;
        if (h != INVALID_PROCESSTRACE_HANDLE && h != 0) {
            ProcessTrace(&h, 1, nullptr, nullptr);
        }
        // Mark dead if ProcessTrace exits (e.g., external tool stopped the session) so owner can self-heal
        self->started_.store(false, std::memory_order_release);
        return 0;
    }

    static void init_props(SessionBuf& buf) noexcept {
        std::memset(&buf, 0, sizeof(buf));
        buf.props.Wnode.BufferSize = sizeof(SessionBuf);
        buf.props.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        buf.props.Wnode.ClientContext = 1; // QPC
        buf.props.LogFileMode = EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_SYSTEM_LOGGER_MODE;
        buf.props.EnableFlags = EVENT_TRACE_FLAG_NETWORK_TCPIP | EVENT_TRACE_FLAG_DISK_IO;
        buf.props.BufferSize = 4; // 4 KB kernel buffers -> ultra-low RAM & rapid real-time flush
        buf.props.MinimumBuffers = 2;
        buf.props.MaximumBuffers = 8;
        buf.props.FlushTimer = 1;
        buf.props.LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
        wcscpy_s(buf.name, std::size(buf.name), kSessionName);
    }

    [[nodiscard]] bool is_alive() const noexcept {
        return started_.load(std::memory_order_acquire);
    }

    bool ensure_started() noexcept {
        if (started_.load(std::memory_order_acquire)) return true;
        if (permanent_unsupported_.load(std::memory_order_acquire)) return false;

        if (!ht::win::is_win8_or_later() || !is_current_process_elevated()) {
            permanent_unsupported_.store(true, std::memory_order_release);
            return false;
        }

        const uint64_t now_ms = GetTickCount64();
        if (next_retry_ms_ != 0 && now_ms < next_retry_ms_) {
            return false;
        }

        // Clean up any finished prior consumer thread handle before restarting
        if (thread_) {
            WaitForSingleObject(thread_, 500);
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        if (trace_handle_ != INVALID_PROCESSTRACE_HANDLE && trace_handle_ != 0) {
            CloseTrace(trace_handle_);
            trace_handle_ = INVALID_PROCESSTRACE_HANDLE;
        }

        // Stop any stale session left over from a prior crash before starting fresh
        SessionBuf stop_buf{};
        init_props(stop_buf);
        ControlTraceW(0, kSessionName, &stop_buf.props, EVENT_TRACE_CONTROL_STOP);

        SessionBuf start_buf{};
        init_props(start_buf);
        TRACEHANDLE sh = 0;
        const ULONG st = StartTraceW(&sh, kSessionName, &start_buf.props);
        if (st != ERROR_SUCCESS) {
            if (st == ERROR_INVALID_PARAMETER || st == ERROR_NOT_SUPPORTED) {
                permanent_unsupported_.store(true, std::memory_order_release);
            } else {
                next_retry_ms_ = now_ms + 5000ULL;
            }
            return false;
        }

        EVENT_TRACE_LOGFILEW log{};
        log.LoggerName = const_cast<LPWSTR>(kSessionName);
        log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
        log.EventRecordCallback = &EtwPidNetMonitor::on_event_record;
        log.Context = this;
        const TRACEHANDLE th = OpenTraceW(&log);
        if (th == INVALID_PROCESSTRACE_HANDLE || th == 0) {
            init_props(stop_buf);
            ControlTraceW(sh, kSessionName, &stop_buf.props, EVENT_TRACE_CONTROL_STOP);
            next_retry_ms_ = now_ms + 5000ULL;
            return false;
        }

        session_handle_ = sh;
        trace_handle_ = th;
        stopping_.store(false, std::memory_order_release);
        started_.store(true, std::memory_order_release);
        thread_ = CreateThread(nullptr, 65536, &EtwPidNetMonitor::thread_proc, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (!thread_) {
            started_.store(false, std::memory_order_release);
            CloseTrace(trace_handle_);
            trace_handle_ = INVALID_PROCESSTRACE_HANDLE;
            init_props(stop_buf);
            ControlTraceW(session_handle_, kSessionName, &stop_buf.props, EVENT_TRACE_CONTROL_STOP);
            session_handle_ = 0;
            next_retry_ms_ = now_ms + 5000ULL;
            return false;
        }

        next_retry_ms_ = 0;
        return true;
    }

    void flush() noexcept {
        if (!started_.load(std::memory_order_acquire) || session_handle_ == 0) return;
        SessionBuf flush_buf{};
        init_props(flush_buf);
        ControlTraceW(session_handle_, kSessionName, &flush_buf.props, EVENT_TRACE_CONTROL_FLUSH);
    }

    void stop() noexcept {
        const bool was_started = started_.exchange(false, std::memory_order_acq_rel);
        if (!was_started && !thread_ && session_handle_ == 0) return;
        stopping_.store(true, std::memory_order_release);
        if (session_handle_ != 0) {
            SessionBuf stop_buf{};
            init_props(stop_buf);
            ControlTraceW(session_handle_, kSessionName, &stop_buf.props, EVENT_TRACE_CONTROL_STOP);
            session_handle_ = 0;
        }
        if (trace_handle_ != INVALID_PROCESSTRACE_HANDLE && trace_handle_ != 0) {
            CloseTrace(trace_handle_);
            trace_handle_ = INVALID_PROCESSTRACE_HANDLE;
        }
        if (thread_) {
            WaitForSingleObject(thread_, 3500);
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        AcquireSRWLockExclusive(&lock_);
        totals_.clear();
        disk_totals_.clear();
        ReleaseSRWLockExclusive(&lock_);
        tid_cache_.clear();
        anchor_head_ = 0;
        anchor_count_ = 0;
        next_retry_ms_ = 0;
    }

    void reset_baselines() noexcept {
        anchor_head_ = 0;
        anchor_count_ = 0;
    }

    void poll(std::unordered_map<uint32_t, uint64_t>& out_pid_bps,
              std::unordered_map<uint32_t, uint64_t>* out_disk_bps,
              uint64_t max_phys_net_bps,
              double min_window_sec = 0.30) {
        if (qpc_freq_ == 0.0) {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            qpc_freq_ = f.QuadPart > 0 ? static_cast<double>(f.QuadPart) : 1.0;
        }

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const uint64_t now_qpc = static_cast<uint64_t>(now.QuadPart);

        if (anchor_count_ > 0) {
            const uint64_t head_qpc = anchors_[anchor_head_].qpc;
            const double head_gap = (now_qpc >= head_qpc) ? static_cast<double>(now_qpc - head_qpc) / qpc_freq_ : 999.0;
            if (now_qpc < head_qpc || head_gap > 30.0) {
                anchor_head_ = 0;
                anchor_count_ = 0;
            }
        }

        const Anchor* ref_anchor = nullptr;
        if (anchor_count_ > 0) {
            size_t ref_idx = (anchor_head_ + kAnchorCap - (anchor_count_ - 1)) % kAnchorCap;
            for (size_t back = 0; back < anchor_count_; ++back) {
                const size_t idx = (anchor_head_ + kAnchorCap - back) % kAnchorCap;
                const double age_sec = (now_qpc > anchors_[idx].qpc)
                                           ? static_cast<double>(now_qpc - anchors_[idx].qpc) / qpc_freq_
                                           : 0.0;
                if (age_sec >= min_window_sec) {
                    ref_idx = idx;
                    break;
                }
            }
            ref_anchor = &anchors_[ref_idx];
        }
        const double win_sec = (ref_anchor && now_qpc > ref_anchor->qpc)
                                   ? static_cast<double>(now_qpc - ref_anchor->qpc) / qpc_freq_
                                   : 0.0;
        const double head_age_sec = (anchor_count_ > 0 && now_qpc > anchors_[anchor_head_].qpc)
                                        ? static_cast<double>(now_qpc - anchors_[anchor_head_].qpc) / qpc_freq_
                                        : 1.0;
        const bool commit_new = (anchor_count_ == 0) || (head_age_sec >= 0.15);
        const size_t next_idx = (anchor_count_ == 0) ? 0 : ((anchor_head_ + 1) % kAnchorCap);
        Anchor* dst_anchor = (commit_new && ref_anchor != &anchors_[next_idx]) ? &anchors_[next_idx] : nullptr;

        out_pid_bps.clear();
        if (out_disk_bps) out_disk_bps->clear();

        AcquireSRWLockExclusive(&lock_);
        if (dst_anchor) {
            dst_anchor->qpc = now_qpc;
            dst_anchor->net_bytes = totals_;
            dst_anchor->disk_bytes = disk_totals_;
        }
        if (ref_anchor && win_sec > 0.025 && win_sec < 30.0) {
            for (const auto& [pid, cur_b] : totals_) {
                auto it = ref_anchor->net_bytes.find(pid);
                const uint64_t prev_b = (it != ref_anchor->net_bytes.end()) ? it->second : 0ULL;
                if (cur_b > prev_b) {
                    const double rate = static_cast<double>(cur_b - prev_b) / win_sec;
                    if (std::isfinite(rate) && rate >= 1.0) {
                        out_pid_bps[pid] = std::min<uint64_t>(max_phys_net_bps, static_cast<uint64_t>(rate));
                    }
                }
            }
            if (out_disk_bps) {
                constexpr uint64_t kMaxPhysDiskBps = 100'000'000'000ULL;
                for (const auto& [pid, cur_b] : disk_totals_) {
                    auto it = ref_anchor->disk_bytes.find(pid);
                    const uint64_t prev_b = (it != ref_anchor->disk_bytes.end()) ? it->second : 0ULL;
                    if (cur_b > prev_b) {
                        const double rate = static_cast<double>(cur_b - prev_b) / win_sec;
                        if (std::isfinite(rate) && rate >= 1.0) {
                            (*out_disk_bps)[pid] = std::min<uint64_t>(kMaxPhysDiskBps, static_cast<uint64_t>(rate));
                        }
                    }
                }
            }
        }
        // Compact dormant PID entries if maps ever grow large
        if (totals_.size() > 1024 && ref_anchor) {
            for (auto it = totals_.begin(); it != totals_.end();) {
                auto rit = ref_anchor->net_bytes.find(it->first);
                if (rit != ref_anchor->net_bytes.end() && rit->second == it->second && out_pid_bps.find(it->first) == out_pid_bps.end()) {
                    it = totals_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        if (disk_totals_.size() > 1024 && ref_anchor) {
            for (auto it = disk_totals_.begin(); it != disk_totals_.end();) {
                auto rit = ref_anchor->disk_bytes.find(it->first);
                if (rit != ref_anchor->disk_bytes.end() && rit->second == it->second &&
                    (!out_disk_bps || out_disk_bps->find(it->first) == out_disk_bps->end())) {
                    it = disk_totals_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        ReleaseSRWLockExclusive(&lock_);

        if (dst_anchor) {
            anchor_head_ = next_idx;
            if (anchor_count_ < kAnchorCap) ++anchor_count_;
        }
    }
};

EtwPidNetMonitor g_etw_net;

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
        for (auto& sock : cpu.socket_list) {
            uint64_t ssum = 0;
            uint32_t scnt = 0;
            for (uint32_t ci : sock.core_indices) {
                if (ci < ppi.size()) {
                    ssum += ppi[ci].CurrentMhz;
                    ++scnt;
                }
            }
            if (scnt > 0) sock.current_mhz = static_cast<uint32_t>(ssum / scnt);
        }
    }
}

void query_all_disks(std::vector<DiskHardwareInfo>& disks, std::vector<DiskVolumeInfo>& all_vols) {
    struct OwnedVol {
        uint32_t disk_num = 0xFFFFFFFFu;
        DiskVolumeInfo info;
    };
    std::vector<OwnedVol> owned;
    std::vector<uint32_t> discovered_nums;
    auto add_disk_num = [&](uint32_t n) {
        for (uint32_t x : discovered_nums) if (x == n) return;
        discovered_nums.push_back(n);
    };

    // 1. Enumerate all fixed & removable mounted volumes and map each to its owning PhysicalDrive via IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS
    all_vols.clear();
    wchar_t drives[512]{};
    const DWORD n = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives) - 1), drives);
    const wchar_t* cur = drives;
    while (cur < drives + n && *cur) {
        const UINT dtype = GetDriveTypeW(cur);
        if (dtype == DRIVE_FIXED || dtype == DRIVE_REMOVABLE) {
            OwnedVol ov{};
            std::string root = wide_to_utf8(cur);
            if (!root.empty() && root.back() == '\\') root.pop_back();
            ov.info.root = root;
            wchar_t lbl[128]{}, fs[64]{};
            if (GetVolumeInformationW(cur, lbl, 128, nullptr, nullptr, nullptr, fs, 64)) {
                ov.info.label = wide_to_utf8(lbl);
                ov.info.fs_name = wide_to_utf8(fs);
            }
            ULARGE_INTEGER avail{}, total{}, free_b{};
            if (GetDiskFreeSpaceExW(cur, &avail, &total, &free_b)) {
                ov.info.total_bytes = total.QuadPart;
                ov.info.free_bytes = free_b.QuadPart;
                ov.info.used_bytes = (total.QuadPart >= free_b.QuadPart) ? (total.QuadPart - free_b.QuadPart) : 0ULL;
            }
            // Query owning physical disk number (works for non-admin & admin on Win7-11!)
            wchar_t vpath[16]{};
            ht::win::fmt_w(vpath, 16, L"\\\\.\\%lc:", cur[0]);
            HANDLE vh = CreateFileW(vpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (vh != INVALID_HANDLE_VALUE) {
                BYTE ext_buf[256]{};
                DWORD ret = 0;
                // IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS = 0x00560000
                if (DeviceIoControl(vh, 0x00560000u, nullptr, 0, ext_buf, sizeof(ext_buf), &ret, nullptr) && ret >= 16) {
                    uint32_t ext_cnt = 0;
                    std::memcpy(&ext_cnt, ext_buf, 4);
                    if (ext_cnt > 0) {
                        uint32_t dnum = 0;
                        std::memcpy(&dnum, ext_buf + 8, 4);
                        ov.disk_num = dnum;
                        add_disk_num(dnum);
                    }
                }
                CloseHandle(vh);
            }
            all_vols.push_back(ov.info);
            owned.push_back(std::move(ov));
        }
        cur += wcslen(cur) + 1;
    }

    // 2. Probe PhysicalDrive0..15 to catch unmounted or extra physical drives
    std::vector<DiskHardwareInfo> fresh;
    for (uint32_t pi = 0; pi < 16; ++pi) add_disk_num(pi);
    std::sort(discovered_nums.begin(), discovered_nums.end());

    for (uint32_t dnum : discovered_nums) {
        wchar_t dpath[64]{};
        ht::win::fmt_w(dpath, 64, L"\\\\.\\PhysicalDrive%u", dnum);
        HANDLE dh = CreateFileW(dpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (dh == INVALID_HANDLE_VALUE) continue;

        DiskHardwareInfo info{};
        info.disk_index = dnum;

        // StorageDeviceProperty (PropertyId=0, QueryType=0) via IOCTL_STORAGE_QUERY_PROPERTY (0x002D1400)
        struct StoragePropQuery { DWORD prop_id; DWORD query_type; BYTE extra[4]; };
        StoragePropQuery q_dev{0, 0, {}};
        BYTE out_buf[1024]{};
        DWORD ret = 0;
        BYTE bus_type = 0;
        if (DeviceIoControl(dh, 0x002D1400u, &q_dev, sizeof(q_dev), out_buf, sizeof(out_buf), &ret, nullptr) && ret >= 36) {
            info.is_removable = (out_buf[9] != 0);
            DWORD ven_off = 0, prod_off = 0;
            std::memcpy(&ven_off, out_buf + 12, 4);
            std::memcpy(&prod_off, out_buf + 16, 4);
            bus_type = out_buf[28];

            auto read_cstr = [&](DWORD off) -> std::string {
                if (off == 0 || off >= ret) return {};
                size_t e = off;
                while (e < ret && out_buf[e] != 0) ++e;
                return trim_spaces(std::string(reinterpret_cast<const char*>(out_buf + off), e - off));
            };
            const std::string ven = read_cstr(ven_off);
            const std::string prod = read_cstr(prod_off);
            if (!ven.empty() && !prod.empty()) {
                if (contains_icase(prod, ven)) info.model = prod;
                else info.model = ven + " " + prod;
            } else {
                info.model = !prod.empty() ? prod : ven;
            }
        }

        // StorageDeviceSeekPenaltyProperty (PropertyId=7, QueryType=0) to distinguish SSD vs HDD accurately
        StoragePropQuery q_seek{7, 0, {}};
        BYTE sp_buf[32]{};
        bool has_seek_penalty = false;
        bool incurs_seek = false;
        if (DeviceIoControl(dh, 0x002D1400u, &q_seek, sizeof(q_seek), sp_buf, sizeof(sp_buf), &ret, nullptr) && ret >= 9) {
            has_seek_penalty = true;
            incurs_seek = (sp_buf[8] != 0);
        }

        if (bus_type == 17) info.media_type = "SSD (NVMe)";
        else if (has_seek_penalty && !incurs_seek) info.media_type = (bus_type == 7) ? "SSD (USB)" : "SSD";
        else if (has_seek_penalty && incurs_seek) info.media_type = (bus_type == 7) ? "HDD (USB)" : "HDD";
        else if (contains_icase(info.model, "NVMe")) info.media_type = "SSD (NVMe)";
        else if (contains_icase(info.model, "SSD")) info.media_type = "SSD";
        else if (bus_type == 7) info.media_type = info.is_removable ? "USB" : "Disk (USB)";
        else info.media_type = "SSD / HDD";

        // IOCTL_DISK_GET_LENGTH_INFO (0x0007405C)
        LARGE_INTEGER len_info{};
        if (DeviceIoControl(dh, 0x0007405Cu, nullptr, 0, &len_info, sizeof(len_info), &ret, nullptr) && ret >= 8 && len_info.QuadPart > 0) {
            info.capacity_bytes = static_cast<uint64_t>(len_info.QuadPart);
        }
        CloseHandle(dh);

        // Attach volumes owned by this physical disk
        for (const auto& ov : owned) {
            if (ov.disk_num == dnum) info.volumes.push_back(ov.info);
        }
        std::sort(info.volumes.begin(), info.volumes.end(), [](const DiskVolumeInfo& a, const DiskVolumeInfo& b) {
            return _stricmp(a.root.c_str(), b.root.c_str()) < 0;
        });
        // Skip empty unmounted removable card-reader slots with 0 capacity
        if (info.capacity_bytes == 0 && info.volumes.empty() && info.is_removable) continue;

        for (size_t vi = 0; vi < info.volumes.size(); ++vi) {
            if (vi > 0) info.drive_letters.push_back(' ');
            info.drive_letters += info.volumes[vi].root;
        }
        if (info.model.empty()) {
            DiskHardwareInfo reg_fb{};
            query_disk_hardware(reg_fb);
            info.model = reg_fb.model;
        }
        fresh.push_back(std::move(info));
    }

    if (fresh.empty()) {
        DiskHardwareInfo fb{};
        fb.disk_index = 0;
        query_disk_hardware(fb);
        fb.volumes = all_vols;
        for (size_t vi = 0; vi < fb.volumes.size(); ++vi) {
            if (vi > 0) fb.drive_letters.push_back(' ');
            fb.drive_letters += fb.volumes[vi].root;
        }
        fresh.push_back(std::move(fb));
    }

    // Preserve live counters & ring buffers for existing disks across 15s hot-plug refreshes!
    for (auto& nf : fresh) {
        for (const auto& old : disks) {
            if (old.disk_index == nf.disk_index) {
                nf.active_percent = old.active_percent;
                nf.avg_response_ms = old.avg_response_ms;
                nf.read_bps = old.read_bps;
                nf.write_bps = old.write_bps;
                nf.has_ioctl_rates = old.has_ioctl_rates;
                nf.active_history = old.active_history;
                nf.read_bps_history = old.read_bps_history;
                nf.write_bps_history = old.write_bps_history;
                break;
            }
        }
    }
    disks = std::move(fresh);
    g_disk_perf.prune_removed(disks);
}

void query_all_net_adapters(std::vector<NetAdapterInfo>& nics) {
    std::vector<NetAdapterInfo> fresh;
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) == NO_ERROR && table) {
        auto collect_rows = [&](bool require_hw_flag) {
            for (ULONG i = 0; i < table->NumEntries; ++i) {
                const auto& row = table->Table[i];
                if (row.OperStatus != IfOperStatusUp) continue;
                if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
                if (row.InterfaceAndOperStatusFlags.FilterInterface) continue;
                if (require_hw_flag && !row.InterfaceAndOperStatusFlags.HardwareInterface) continue;
                if (!require_hw_flag && row.Type != IF_TYPE_ETHERNET_CSMACD && row.Type != IF_TYPE_IEEE80211) continue;

                NetAdapterInfo n{};
                n.luid_value = row.InterfaceLuid.Value;
                n.interface_guid = row.InterfaceGuid;
                n.alias = wide_to_utf8(row.Alias);
                n.name = wide_to_utf8(row.Description);
                n.type_label = (row.Type == IF_TYPE_IEEE80211) ? "Wi-Fi" : "Ethernet";
                n.link_speed_bps = std::max(row.ReceiveLinkSpeed, row.TransmitLinkSpeed);
                n.total_rx_bytes = row.InOctets;
                n.total_tx_bytes = row.OutOctets;
                n.ipv4 = "—";
                fresh.push_back(std::move(n));
            }
        };
        collect_rows(true);
        if (fresh.empty()) collect_rows(false);
        FreeMibTable(table);
    }

    // Sort highest cumulative traffic first for a stable primary adapter
    std::sort(fresh.begin(), fresh.end(), [](const NetAdapterInfo& a, const NetAdapterInfo& b) {
        const uint64_t ta = a.total_rx_bytes + a.total_tx_bytes;
        const uint64_t tb = b.total_rx_bytes + b.total_tx_bytes;
        if (ta != tb) return ta > tb;
        return a.luid_value < b.luid_value;
    });

    // Map IPv4 & IPv6 addresses to each NIC by exact InterfaceLuid.Value
    ULONG sz = 32768;
    std::vector<BYTE> buf(sz);
    DWORD addr_rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                         nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &sz);
    if (addr_rc == ERROR_BUFFER_OVERFLOW && sz > 0) {
        buf.resize(sz + 4096);
        addr_rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                       nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &sz);
    }
    if (addr_rc == ERROR_SUCCESS) {
        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next) {
            NetAdapterInfo* target = nullptr;
            for (auto& n : fresh) {
                if (n.luid_value == a->Luid.Value) { target = &n; break; }
            }
            if (!target) continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (!u->Address.lpSockaddr) continue;
                if (u->Address.lpSockaddr->sa_family == AF_INET && target->ipv4 == "—") {
                    char ip[32]{};
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                    const auto* b = reinterpret_cast<const uint8_t*>(&sin->sin_addr);
                    ht::win::fmt_a(ip, sizeof(ip), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
                    target->ipv4 = ip;
                } else if (u->Address.lpSockaddr->sa_family == AF_INET6 && target->ipv6.empty()) {
                    const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(u->Address.lpSockaddr);
                    // Skip link-local fe80::; format directly without linking ws2_32.dll!
                    if (!(sin6->sin6_addr.u.Byte[0] == 0xFE && (sin6->sin6_addr.u.Byte[1] & 0xC0) == 0x80)) {
                        const uint8_t* b = sin6->sin6_addr.u.Byte;
                        uint16_t words[8]{};
                        for (int wi = 0; wi < 8; ++wi) {
                            words[wi] = static_cast<uint16_t>((static_cast<uint16_t>(b[wi * 2]) << 8) | b[wi * 2 + 1]);
                        }
                        int best_s = -1, best_len = 0, cur_s = -1, cur_len = 0;
                        for (int wi = 0; wi < 8; ++wi) {
                            if (words[wi] == 0) {
                                if (cur_s < 0) { cur_s = wi; cur_len = 1; }
                                else ++cur_len;
                                if (cur_len > best_len) { best_s = cur_s; best_len = cur_len; }
                            } else {
                                cur_s = -1; cur_len = 0;
                            }
                        }
                        if (best_len < 2) best_s = -1;
                        char ip6[64]{};
                        size_t pos = 0;
                        for (int wi = 0; wi < 8;) {
                            if (wi == best_s) {
                                ip6[pos++] = ':';
                                ip6[pos++] = ':';
                                wi += best_len;
                                continue;
                            }
                            if (wi > 0 && !(wi == best_s + best_len)) ip6[pos++] = ':';
                            pos += static_cast<size_t>(std::max(0, ht::win::fmt_a(ip6 + pos, sizeof(ip6) - pos, "%x", words[wi])));
                            ++wi;
                        }
                        ip6[pos] = '\0';
                        target->ipv6 = ip6;
                    }
                }
            }
        }
    }

    query_wifi_ssids_by_guid(fresh);

    if (fresh.empty()) {
        NetAdapterInfo none{};
        none.name = "";
        none.type_label = "Network";
        none.ipv4 = "—";
        fresh.push_back(std::move(none));
    }

    // Preserve live rates & ring buffers for existing NICs across 15s refreshes!
    for (auto& nf : fresh) {
        for (const auto& old : nics) {
            if (old.luid_value != 0 && old.luid_value == nf.luid_value) {
                nf.rx_bps = old.rx_bps;
                nf.tx_bps = old.tx_bps;
                nf.rx_bits_history = old.rx_bits_history;
                nf.tx_bits_history = old.tx_bits_history;
                break;
            }
        }
    }
    nics = std::move(fresh);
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
    const ht::i18n::Lang lang = ht::i18n::active_lang();
    switch (s) {
        case SERVICE_RUNNING: return ht::i18n::svc_state_utf8(lang, 0);
        case SERVICE_STOPPED: return ht::i18n::svc_state_utf8(lang, 1);
        case SERVICE_PAUSED: return ht::i18n::svc_state_utf8(lang, 2);
        case SERVICE_START_PENDING: return ht::i18n::svc_state_utf8(lang, 3);
        case SERVICE_STOP_PENDING: return ht::i18n::svc_state_utf8(lang, 4);
        default: return ht::i18n::svc_state_utf8(lang, 5);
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
    if (!g_d3dkmt_gpu.ensure_init()) {
        g_pdh_gpu.ensure_init();
    }
}

uint64_t compute_tcp_estats_conn_bps(bool collection_enabled,
                                   uint64_t prev_in,
                                   uint64_t prev_out,
                                   uint64_t cur_in,
                                   uint64_t cur_out,
                                   double win_sec,
                                   uint64_t max_phys_net_bps,
                                   bool& sample_valid) noexcept {
    sample_valid = false;
    constexpr uint64_t kMaxConnCounterBytes = (1ULL << 50); // 1 PB sanity ceiling per connection
    if (!collection_enabled || !std::isfinite(win_sec) || win_sec <= 0.025 || win_sec >= 30.0) {
        return 0;
    }
    if (prev_in >= kMaxConnCounterBytes || prev_out >= kMaxConnCounterBytes ||
        cur_in >= kMaxConnCounterBytes || cur_out >= kMaxConnCounterBytes) {
        return 0;
    }
    const uint64_t d_in = (cur_in >= prev_in) ? (cur_in - prev_in) : 0ULL;
    const uint64_t d_out = (cur_out >= prev_out) ? (cur_out - prev_out) : 0ULL;
    const double rate = static_cast<double>(d_in + d_out) / win_sec;
    if (!std::isfinite(rate) || rate < 0.0 || rate > static_cast<double>(max_phys_net_bps)) {
        return 0;
    }
    sample_valid = true;
    return static_cast<uint64_t>(rate);
}

bool parse_etw_net_event(const GUID& provider_guid,
                         uint8_t opcode,
                         const uint8_t* user_data,
                         uint16_t user_data_len,
                         uint32_t& out_pid,
                         uint32_t& out_bytes) noexcept {
    static constexpr GUID kTcpIpGuid = {0x9a280ac0, 0xc8e0, 0x11d1, {0x84, 0xe2, 0x00, 0xc0, 0x4f, 0xb9, 0x98, 0xa2}};
    static constexpr GUID kUdpIpGuid = {0xbf3a50c5, 0xa9c9, 0x4988, {0xa0, 0x05, 0x2d, 0xf0, 0xb7, 0xc8, 0x0f, 0x80}};
    if (!user_data) return false;
    const bool is_net = (std::memcmp(&provider_guid, &kTcpIpGuid, sizeof(GUID)) == 0) ||
                        (std::memcmp(&provider_guid, &kUdpIpGuid, sizeof(GUID)) == 0);
    if (!is_net) return false;

    const bool is_v4 = (opcode == 10 || opcode == 11);
    const bool is_v6 = (opcode == 26 || opcode == 27);
    if (!is_v4 && !is_v6) return false;

    const uint16_t min_len = is_v4 ? 16u : 40u;
    if (user_data_len < min_len) return false;

    uint32_t pid = 0;
    uint32_t sz = 0;
    std::memcpy(&pid, user_data, 4);
    std::memcpy(&sz, user_data + 4, 4);
    if (pid <= 4 || sz == 0 || sz > (16u * 1024u * 1024u)) return false;

    if (is_v4) {
        uint32_t daddr = 0, saddr = 0;
        std::memcpy(&daddr, user_data + 8, 4);
        std::memcpy(&saddr, user_data + 12, 4);
        // Skip pure local loopback (127.x.x.x <-> 127.x.x.x) to match Task Manager & prevent local-proxy double counting
        if ((daddr & 0xFFu) == 127u && (saddr & 0xFFu) == 127u) return false;
    } else {
        auto is_v6_lb = [](const uint8_t* a) noexcept {
            for (int i = 0; i < 15; ++i) if (a[i] != 0) return false;
            return a[15] == 1;
        };
        if (is_v6_lb(user_data + 8) && is_v6_lb(user_data + 24)) return false;
    }

    out_pid = pid;
    out_bytes = sz;
    return true;
}

bool parse_etw_disk_event(const GUID& provider_guid,
                          uint8_t opcode,
                          const uint8_t* user_data,
                          uint16_t user_data_len,
                          uint32_t& out_tid,
                          uint32_t& out_bytes) noexcept {
    static constexpr GUID kDiskIoGuid = {0x3d6fa8d4, 0xfe05, 0x11d0, {0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c}};
    if (!user_data || (opcode != 10 && opcode != 11)) return false;
    if (std::memcmp(&provider_guid, &kDiskIoGuid, sizeof(GUID)) != 0) return false;
    if (user_data_len < 12) return false;

    uint32_t xfer = 0;
    std::memcpy(&xfer, user_data + 8, 4);
    if (xfer == 0 || xfer > (64u * 1024u * 1024u)) return false;

    uint32_t tid = 0;
    if (user_data_len >= 44) {
        std::memcpy(&tid, user_data + (user_data_len - 4), 4);
    }
    out_tid = tid;
    out_bytes = xfer;
    return true;
}

void shutdown_hardware_monitors() noexcept {
    g_etw_net.stop();
}

bool start_shared_etw_monitor() noexcept {
    return g_etw_net.ensure_started();
}

bool is_shared_etw_monitor_alive() noexcept {
    return g_etw_net.is_alive();
}

void flush_shared_etw_monitor() noexcept {
    g_etw_net.flush();
}

void poll_shared_etw_monitor(std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                             std::unordered_map<uint32_t, uint64_t>& out_disk_bps) {
    // Use a ~1.0s sliding window in the 500ms service loop so rates match Task Manager and never drop to 0 between flushes.
    g_etw_net.poll(out_net_bps, &out_disk_bps, 125'000'000'000ULL, 0.95);
}

void stop_shared_etw_monitor() noexcept {
    g_etw_net.stop();
}

void prime_tcp_net_baseline() {
    std::unordered_map<uint32_t, uint64_t> dummy_net, dummy_disk;
    // Respect service-first ETW ownership during startup warmup too (never hijack HyperTaskTelemetry's session!)
    if (is_telemetry_service_running()) {
        (void)poll_telemetry_service_client(dummy_net, dummy_disk);
        return;
    }
    if (g_etw_net.ensure_started()) {
        g_etw_net.poll(dummy_net, nullptr, 1'250'000'000ULL);
    } else {
        g_tcp_net.poll(dummy_net, nullptr, 1'250'000'000ULL);
    }
}

void init_hardware_specs(HardwareSpecs& specs) {
    query_cpu_specs(specs.cpu);
    query_smbios_ram_specs(specs.ram_hw);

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

    query_all_disks(specs.disks, specs.volumes);
    if (!specs.disks.empty()) {
        specs.disk_hw = specs.disks[0];
    }

    query_all_net_adapters(specs.nics);
    if (!specs.nics.empty()) {
        specs.net = specs.nics[0];
    }

    query_gpu_and_npu_registry(specs.gpus, specs.npu, ms.ullTotalPhys);
    if (!specs.gpus.empty()) {
        specs.gpu = specs.gpus[0];
    }
}

void reset_hardware_baselines() noexcept {
    g_disk_perf.reset_baselines();
    g_nic_mon.reset_baselines();
    g_d3dkmt_gpu.reset_baselines();
    g_pdh_gpu.reset_baselines();
    g_etw_net.reset_baselines();
    g_tcp_net.reset_baselines();
}

void clear_perf_histories(SystemSnapshot& snap, HardwareSpecs& specs) noexcept {
    snap.cpu_history.clear();
    snap.kernel_history.clear();
    snap.mem_history.clear();
    snap.disk_mbps_history.clear();
    snap.net_mbps_history.clear();

    for (auto& s : specs.cpu.socket_list) {
        s.util_history.clear();
        s.kernel_history.clear();
    }
    for (auto& d : specs.disks) {
        d.active_history.clear();
        d.read_bps_history.clear();
        d.write_bps_history.clear();
    }
    for (auto& n : specs.nics) {
        n.rx_bits_history.clear();
        n.tx_bits_history.clear();
    }
    for (auto& g : specs.gpus) {
        g.util_history.clear();
        g.eng_3d_history.clear();
        g.eng_copy_history.clear();
        g.eng_decode_history.clear();
        g.eng_proc_history.clear();
        g.mem_history.clear();
        for (auto& e : g.engines) e.history.clear();
    }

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

    // Direct 10us IOCTL_DISK_PERFORMANCE across ALL physical drives (accurate even while minimized!)
    const bool disk_ioctl_ok = g_disk_perf.poll_all(specs.disks);
    g_nic_mon.poll_all(specs.nics);

    if (poll_cpu_freq && (last_freq_ms == 0 || (now_ms - last_freq_ms) >= 250ULL)) {
        update_cpu_live_mhz(specs.cpu);
        last_freq_ms = now_ms;
    }
    if (poll_pdh_and_freq) {
        if (disk_ioctl_ok && g_d3dkmt_gpu.ensure_init()) {
            g_d3dkmt_gpu.poll(specs.gpus, specs.npu, snap, specs.gpu_pid_util,
                              collect_pid_gpu, snap.sys.mem_total_bytes);
            specs.gpu_d3dkmt_active = true;
        } else {
            DiskHardwareInfo* fb_disk = specs.disks.empty() ? &specs.disk_hw : &specs.disks[0];
            g_pdh_gpu.poll(specs.gpus, specs.npu, fb_disk, specs.gpu_pid_util,
                           collect_pid_gpu, !disk_ioctl_ok, snap.sys.mem_total_bytes);
            specs.gpu_d3dkmt_active = false;
        }
    }
    if (poll_proc_net) {
        uint64_t total_link_bytes_sec = 0;
        for (const auto& n : specs.nics) {
            total_link_bytes_sec += (n.link_speed_bps / 8ULL);
        }
        const uint64_t max_phys_net_bps = std::clamp<uint64_t>(
            total_link_bytes_sec, 1'250'000'000ULL /* 10 Gbps */, 125'000'000'000ULL /* 1 Tbps */);
        // Priority 1: Always prefer a healthy running HyperTaskTelemetry service (even from elevated GUIs)
        // so elevated and non-elevated instances never fight over the shared HyperTaskNetEtw kernel session!
        if (poll_telemetry_service_client(specs.net_pid_bps, specs.disk_pid_bps)) {
            if (g_etw_net.is_alive()) g_etw_net.stop();
            specs.net_pid_conns.clear();
            specs.pid_net_etw_active = true;
            specs.pid_disk_etw_active = true;
            specs.pid_net_requires_admin = false;
        } else if (g_etw_net.ensure_started()) {
            g_etw_net.poll(specs.net_pid_bps, &specs.disk_pid_bps, max_phys_net_bps);
            specs.net_pid_conns.clear();
            specs.pid_net_etw_active = true;
            specs.pid_disk_etw_active = true;
            specs.pid_net_requires_admin = false;
        } else {
            g_tcp_net.poll(specs.net_pid_bps, &specs.net_pid_conns, max_phys_net_bps);
            specs.disk_pid_bps.clear();
            specs.pid_net_etw_active = false;
            specs.pid_disk_etw_active = false;
            static const bool s_elev = is_current_process_elevated();
            specs.pid_net_requires_admin = !s_elev;
        }
    } else {
        // Clear cached per-PID rates when on tabs that do not poll ETW so stale values never linger
        specs.net_pid_bps.clear();
        specs.net_pid_conns.clear();
        specs.disk_pid_bps.clear();
        specs.pid_net_etw_active = false;
        specs.pid_disk_etw_active = false;
    }

    // Per-socket CPU utilization & lockstep histories
    for (auto& sock : specs.cpu.socket_list) {
        double sum = 0.0;
        uint32_t cnt = 0;
        for (uint32_t ci : sock.core_indices) {
            if (ci < snap.sys.logical_cores) {
                sum += snap.sys.core_cpu_percent[ci];
                ++cnt;
            }
        }
        sock.util_percent = cnt > 0 ? static_cast<float>(sum / static_cast<double>(cnt)) : snap.sys.total_cpu_percent;
        sock.kernel_percent = snap.sys.kernel_cpu_percent;
        sock.util_history.push(sock.util_percent);
        sock.kernel_history.push(sock.kernel_percent);
    }

    // Per-disk lockstep histories
    for (auto& d : specs.disks) {
        const uint64_t rb = d.has_ioctl_rates ? d.read_bps : snap.sys.disk_read_bps;
        const uint64_t wb = d.has_ioctl_rates ? d.write_bps : snap.sys.disk_write_bps;
        d.active_history.push(d.active_percent);
        d.read_bps_history.push(static_cast<float>(rb));
        d.write_bps_history.push(static_cast<float>(wb));
    }
    if (!specs.disks.empty()) {
        const auto& d0 = specs.disks[0];
        specs.disk_hw.disk_index = d0.disk_index;
        specs.disk_hw.model = d0.model;
        specs.disk_hw.media_type = d0.media_type;
        specs.disk_hw.drive_letters = d0.drive_letters;
        specs.disk_hw.capacity_bytes = d0.capacity_bytes;
        specs.disk_hw.active_percent = d0.active_percent;
        specs.disk_hw.avg_response_ms = d0.avg_response_ms;
        specs.disk_hw.read_bps = d0.read_bps;
        specs.disk_hw.write_bps = d0.write_bps;
        specs.disk_hw.has_ioctl_rates = d0.has_ioctl_rates;
        specs.disk_active_history = d0.active_history;
        specs.disk_read_bps_history = d0.read_bps_history;
        specs.disk_write_bps_history = d0.write_bps_history;
    }

    // Per-NIC lockstep histories
    for (auto& n : specs.nics) {
        const bool fallback_rates = (n.luid_value == 0);
        const uint64_t rx = fallback_rates ? snap.sys.net_recv_bps : n.rx_bps;
        const uint64_t tx = fallback_rates ? snap.sys.net_send_bps : n.tx_bps;
        n.rx_bits_history.push(static_cast<float>(rx) * 8.0f);
        n.tx_bits_history.push(static_cast<float>(tx) * 8.0f);
    }
    if (!specs.nics.empty()) {
        const auto& n0 = specs.nics[0];
        specs.net.luid_value = n0.luid_value;
        specs.net.name = n0.name;
        specs.net.alias = n0.alias;
        specs.net.ssid = n0.ssid;
        specs.net.type_label = n0.type_label;
        specs.net.ipv4 = n0.ipv4;
        specs.net.ipv6 = n0.ipv6;
        specs.net.link_speed_bps = n0.link_speed_bps;
        specs.net.total_rx_bytes = n0.total_rx_bytes;
        specs.net.total_tx_bytes = n0.total_tx_bytes;
        specs.net.rx_bps = n0.rx_bps;
        specs.net.tx_bps = n0.tx_bps;
        specs.net_rx_bps_history = n0.rx_bits_history;
        specs.net_tx_bps_history = n0.tx_bits_history;
    }

    // Mirror primary GPU into legacy specs.gpu
    if (!specs.gpus.empty()) {
        const auto& g0 = specs.gpus[0];
        specs.gpu.available = g0.available;
        specs.gpu.gpu_index = g0.gpu_index;
        specs.gpu.luid = g0.luid;
        specs.gpu.name = g0.name;
        specs.gpu.driver_version = g0.driver_version;
        specs.gpu.driver_date = g0.driver_date;
        specs.gpu.directx_version = g0.directx_version;
        specs.gpu.pcie_location = g0.pcie_location;
        specs.gpu.dedicated_total_bytes = g0.dedicated_total_bytes;
        specs.gpu.dedicated_used_bytes = g0.dedicated_used_bytes;
        specs.gpu.shared_total_bytes = g0.shared_total_bytes;
        specs.gpu.shared_used_bytes = g0.shared_used_bytes;
        specs.gpu.util_overall = g0.util_overall;
        specs.gpu.util_3d = g0.util_3d;
        specs.gpu.util_copy = g0.util_copy;
        specs.gpu.util_video_decode = g0.util_video_decode;
        specs.gpu.util_video_proc = g0.util_video_proc;
        specs.gpu.mem_usage_percent = g0.mem_usage_percent;
        specs.gpu.util_history = g0.util_history;
        specs.gpu.eng_3d_history = g0.eng_3d_history;
        specs.gpu.eng_copy_history = g0.eng_copy_history;
        specs.gpu.eng_decode_history = g0.eng_decode_history;
        specs.gpu.eng_proc_history = g0.eng_proc_history;
        specs.gpu.mem_history = g0.mem_history;
        if (specs.gpu.engines.size() == g0.engines.size()) {
            for (size_t i = 0; i < g0.engines.size(); ++i) {
                specs.gpu.engines[i].util_percent = g0.engines[i].util_percent;
                specs.gpu.engines[i].history = g0.engines[i].history;
            }
        } else {
            specs.gpu.engines = g0.engines;
        }
    }

    const uint32_t cores = std::min<uint32_t>(snap.sys.logical_cores, static_cast<uint32_t>(HardwareSpecs::kTrackedCores));
    for (uint32_t i = 0; i < cores; ++i) {
        specs.core_histories[i].push(snap.sys.core_cpu_percent[i]);
    }

    // Wall-clock 15s hot-plug & metadata refresh ONLY in foreground (avoids loading wlanapi.dll while minimized)
    if (poll_cpu_freq && (now_ms - last_meta_ms) >= 15000ULL) {
        last_meta_ms = now_ms;
        query_all_net_adapters(specs.nics);
        query_all_disks(specs.disks, specs.volumes);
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

void apply_disk_pid_bps(SystemSnapshot& snap, const HardwareSpecs& specs) noexcept {
    if (!specs.pid_disk_etw_active) return;
    // When Admin ETW DiskIo is active, align per-process Disk column with Windows 11 Task Manager
    // (true physical disk bytes/sec, excluding memory-cached file/pipe I/O!).
    uint64_t total_phys = 0;
    for (auto& p : snap.processes) {
        auto it = specs.disk_pid_bps.find(p.pid);
        const uint64_t phys = (it != specs.disk_pid_bps.end()) ? it->second : 0ULL;
        p.io_read_bps = phys;
        p.io_write_bps = 0;
        total_phys += phys;
    }
    // Also align Processes header Disk rate with physical IOCTL disk rates if available
    uint64_t ioctl_r = 0, ioctl_w = 0;
    bool any_ioctl = false;
    for (const auto& d : specs.disks) {
        if (d.has_ioctl_rates) {
            ioctl_r += d.read_bps;
            ioctl_w += d.write_bps;
            any_ioctl = true;
        }
    }
    if (any_ioctl) {
        snap.sys.disk_read_bps = ioctl_r;
        snap.sys.disk_write_bps = ioctl_w;
    } else if (total_phys > 0) {
        snap.sys.disk_read_bps = total_phys;
        snap.sys.disk_write_bps = 0;
    }
}

std::vector<StartupAppEntry> query_startup_apps() {
    std::vector<StartupAppEntry> out;
    enumerate_run_key(HKEY_CURRENT_USER, true, "Current user", out);
    enumerate_run_key(HKEY_LOCAL_MACHINE, false, "All users", out);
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
        return {false, static_cast<uint32_t>(open_rc), ht::i18n::tr_active_utf8(ht::i18n::S::MsgStartupAdmin)};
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
    if (set_rc != ERROR_SUCCESS) return {false, static_cast<uint32_t>(set_rc), ht::i18n::tr_active_utf8(ht::i18n::S::MsgStartupWriteFail)};
    const char* fmt = ht::i18n::tr_active_utf8(enable ? ht::i18n::S::MsgStartupEnabledFmt : ht::i18n::S::MsgStartupDisabledFmt);
    char msg[512];
    ht::win::fmt_a(msg, sizeof(msg), fmt, entry.name.c_str());
    return {true, 0, msg};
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
    for (auto& kv : by_sid) {
        kv.second.cpu_percent = std::clamp(kv.second.cpu_percent, 0.0f, 100.0f);
        out.push_back(std::move(kv.second));
    }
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
                e.is_shared_process = (arr[i].ServiceStatusProcess.dwServiceType & SERVICE_WIN32_SHARE_PROCESS) != 0;
                e.group_hint = e.is_shared_process ? "Shared process" : "Own process";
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
    if (!scm) return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgScmOpenFail)};
    const DWORD access = (action == ServiceAction::Start) ? SERVICE_START : (SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    const std::wstring wname = utf8_to_wide(service_name);
    SC_HANDLE svc = OpenServiceW(scm, wname.c_str(), access);
    if (!svc) {
        const DWORD err = GetLastError();
        CloseServiceHandle(scm);
        return {false, err, ht::i18n::tr_active_utf8(err == ERROR_ACCESS_DENIED ? ht::i18n::S::MsgSvcAdmin : ht::i18n::S::MsgSvcOpenFail)};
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
        if (err == ERROR_ACCESS_DENIED) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcDeniedAdmin)};
        }
        const char* fmt = ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcOpFailFmt);
        char msg[256];
        ht::win::fmt_a(msg, sizeof(msg), fmt, static_cast<unsigned long>(err));
        return {false, err, msg};
    }
    const ht::i18n::S key = (action == ServiceAction::Start) ? ht::i18n::S::MsgSvcStartedFmt
                            : (action == ServiceAction::Stop ? ht::i18n::S::MsgSvcStoppedFmt : ht::i18n::S::MsgSvcRestartedFmt);
    const char* fmt = ht::i18n::tr_active_utf8(key);
    char msg[512];
    ht::win::fmt_a(msg, sizeof(msg), fmt, service_name.c_str());
    return {true, 0, msg};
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
            fn(owner, nullptr, nullptr, ht::i18n::tr_active(ht::i18n::S::DlgRunTitle),
               ht::i18n::tr_active(ht::i18n::S::DlgRunDesc), 0);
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
        if (meta.user_name.empty()) {
            if (rec.session_id == 0) {
                meta.user_name = "SYSTEM";
                meta.user_protected = false;
            } else {
                meta.user_name.clear();
                meta.user_protected = true;
            }
        } else {
            meta.user_protected = false;
        }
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
