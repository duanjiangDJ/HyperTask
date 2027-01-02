#pragma once
// Native Windows process control & inspection operations for HyperTask.
// Supports End Task, End Process Tree, Suspend/Resume, Efficiency Mode (Win11 EcoQoS),
// Set Priority, Set CPU Affinity (native dialog), Open File Location, File Properties,
// Online Search, and full Process Details (Publisher, Description, GDI/USER objects).

#include "types.hpp"

#include <windows.h>
#include <cstdint>
#include <string_view>

namespace ht::core {

ProcessActionResult terminate_process(uint32_t pid);
ProcessActionResult terminate_process_tree(uint32_t pid, const SystemSnapshot& snap);
ProcessActionResult restart_explorer_process(uint32_t pid);
bool is_explorer_process_name(const char* name) noexcept;
ProcessActionResult suspend_process(uint32_t pid);
ProcessActionResult resume_process(uint32_t pid);
ProcessActionResult set_process_priority(uint32_t pid, ProcessPriority priority);
ProcessActionResult set_efficiency_mode(uint32_t pid, bool enable);
ProcessActionResult set_process_affinity(uint32_t pid, uint64_t mask);
bool get_process_affinity(uint32_t pid, uint64_t& proc_mask, uint64_t& sys_mask);
ProcessActionResult show_affinity_dialog(HWND owner, uint32_t pid, const char* proc_name);
ProcessActionResult open_file_location(uint32_t pid);
ProcessActionResult show_file_properties(HWND owner, uint32_t pid);
ProcessActionResult search_process_online(const char* proc_name);
ProcessDetails query_process_details(uint32_t pid, bool query_version_info = true);

// Native zero-Shell32 icon (user32!PrivateExtractIconsW) + lazy VERSION.dll FileDescription extractor
void query_exe_identity(const wchar_t* full_path, std::string& out_desc, HICON& out_icon, int icon_px = 16);
bool query_pid_image_path_w(uint32_t pid, wchar_t* out_buf, uint32_t buf_chars) noexcept;
std::wstring resolve_system_fallback_exe_w(const char* image_name);
std::wstring extract_exe_path_w(const std::string& raw_cmd_or_path);

// Windows Task Manager IFEO replacement, silent on-demand Admin task, & UAC elevation helpers
enum class AccountElevationKind : uint8_t {
    StandardUser = 0,    // Non-admin standard account (cannot use own-SID InteractiveToken Silent Admin)
    SplitTokenAdmin = 1, // Administrators member running filtered UAC token (supports Silent Admin)
    ElevatedAdmin = 2,   // Already running with full elevated token
};

enum class TaskQueryState : uint8_t {
    Missing = 0,
    Ready = 1,
    Disabled = 2,
    Unknown = 3,
};

bool is_current_process_elevated() noexcept;
AccountElevationKind query_account_elevation_kind() noexcept;
enum class TaskManagerOwner { Windows, HyperTask, Conflict };
enum class TaskManagerEntry : uint32_t { Shortcut, Taskbar, SecurityScreen, WinX, StartMenu, Other, Count };
enum class TaskManagerLaunch { HyperTask, WindowsStarted, WindowsFailed, Cancelled };
TaskManagerOwner taskmgr_owner() noexcept;
TaskManagerEntry taskmgr_entry(std::wstring_view origin) noexcept;
uint32_t native_taskmgr_entries() noexcept;
TaskManagerLaunch dispatch_taskmgr(std::wstring_view origin, bool elevated_request = false);
inline bool is_taskmgr_replaced() noexcept { return taskmgr_owner() == TaskManagerOwner::HyperTask; }
inline uint32_t entry_bit(TaskManagerEntry entry) noexcept { return 1u << static_cast<uint32_t>(entry); }
inline bool use_windows_taskmgr(uint32_t entries, std::wstring_view origin) noexcept {
    return (entries & entry_bit(taskmgr_entry(origin))) != 0;
}
ProcessActionResult set_taskmgr_replaced_direct(bool enable);
ProcessActionResult set_taskmgr_replaced(bool enable, HWND owner);
bool is_native_taskmgr_task_installed() noexcept;
TaskQueryState query_silent_admin_task_state() noexcept;
bool is_silent_admin_task_enabled() noexcept;
ProcessActionResult set_silent_admin_task_direct(bool enable, const wchar_t* target_exe = nullptr);
bool try_launch_via_silent_admin_task() noexcept;
ProcessActionResult relaunch_self_as_admin(HWND owner, const wchar_t* extra_args = nullptr);

const char* priority_to_string(ProcessPriority p) noexcept;
const char* status_to_string(ProcessStatus s) noexcept;

} // namespace ht::core
