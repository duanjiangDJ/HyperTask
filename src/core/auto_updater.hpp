#pragma once
// Zero-static-import silent background auto-updater for HyperTask (Win7 SP1+ x86/x64/ARM64).
// - Dynamically loads winhttp.dll only during checks/downloads and unloads it immediately (0 idle RAM).
// - Verifies SHA-256 against SHA256SUMS.txt using advapi32.dll CryptoAPI (Win7 SP1+ compatible).
// - Stages verified binary under %LOCALAPPDATA%\HyperTask\update\ and swaps atomically on next launch.

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace ht::core {

enum class UpdateState : uint8_t {
    Idle = 0,
    Checking = 1,
    UpToDate = 2,
    Downloading = 3,
    ReadyToApply = 4,
    ReadyNeedsAdmin = 5,
    Failed = 6,
};

struct UpdateStatusSnapshot {
    UpdateState state = UpdateState::Idle;
    std::string target_version;
};

// Pure unit-testable helpers
[[nodiscard]] int compare_semver(const char* a, const char* b) noexcept;
[[nodiscard]] bool parse_github_release_json(const std::string& json,
                                             const char* asset_filename,
                                             std::string& out_version,
                                             std::string& out_exe_url,
                                             std::string& out_sums_url);
[[nodiscard]] bool parse_sha256sums_line(const std::string& sums_txt,
                                         const char* asset_filename,
                                         std::string& out_hex64);
[[nodiscard]] bool compute_sha256_bytes(const uint8_t* data, size_t len, std::string& out_hex64);
[[nodiscard]] bool compute_sha256_file(const std::wstring& path, std::string& out_hex64);

// Startup atomic swap hook called at the very start of main() before window creation.
// Cleans up stale .old binaries, prevents downgrades, verifies staged SHA-256, swaps current exe,
// and relaunches preserving command-line arguments. Returns true if current process should exit immediately.
[[nodiscard]] bool try_apply_staged_update_on_startup(const wchar_t* original_cmdline);

// Checks whether a verified staged update newer than kAppVersion is already waiting on disk.
[[nodiscard]] bool query_staged_update_info(std::string& out_version, bool& out_needs_admin);

// Relaunches HyperTask immediately to apply a staged update (elevates with UAC only if exe dir is write-protected).
[[nodiscard]] bool relaunch_to_apply_staged_update(HWND owner, bool needs_admin);

class AutoUpdater {
public:
    AutoUpdater() = default;
    ~AutoUpdater();
    AutoUpdater(const AutoUpdater&) = delete;
    AutoUpdater& operator=(const AutoUpdater&) = delete;

    void attach_window(HWND hwnd, UINT notify_msg) noexcept;
    void refresh_staged_state();
    void start_check(bool manual, uint32_t delay_ms = 0);
    void stop() noexcept;

    [[nodiscard]] UpdateStatusSnapshot status() const;

private:
    static DWORD WINAPI worker_proc(LPVOID param);
    void run_worker(bool manual, uint32_t delay_ms);
    void set_state(UpdateState st, const std::string& ver = {});
    void abort_active_http() noexcept;

    HWND notify_hwnd_ = nullptr;
    UINT notify_msg_ = 0;

    mutable SRWLOCK lock_ = SRWLOCK_INIT;
    UpdateState state_ = UpdateState::Idle;
    std::string target_version_;

    SRWLOCK http_lock_ = SRWLOCK_INIT;
    void* active_session_ = nullptr;
    void* active_connect_ = nullptr;
    void* active_request_ = nullptr;

    HANDLE worker_thread_ = nullptr;
    HANDLE cancel_event_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> cancel_{false};
    bool pending_manual_ = false;
    uint32_t pending_delay_ms_ = 0;
};

} // namespace ht::core
