#include "auto_updater.hpp"
#include "app_version.hpp"
#include "process_ops.hpp"
#include "win_compat.hpp"
#include "../theme/i18n.hpp"

#include <wincrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ht::core {
namespace {

constexpr wchar_t kSwapMutexName[] = L"Local\\HyperTaskAutoUpdateSwap";
constexpr uint64_t kAutoCheckIntervalSec = 6ULL * 3600ULL; // 6 hours
constexpr uint32_t kMaxApiBytes = 512u * 1024u;
constexpr uint32_t kMaxSumsBytes = 64u * 1024u;
constexpr uint64_t kMaxExeBytes = 32ULL * 1024ULL * 1024ULL;

struct SrwEx {
    SRWLOCK& l;
    explicit SrwEx(SRWLOCK& lk) noexcept : l(lk) { AcquireSRWLockExclusive(&l); }
    ~SrwEx() noexcept { ReleaseSRWLockExclusive(&l); }
};

std::wstring get_self_exe_path() {
    wchar_t buf[MAX_PATH * 2]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return (n > 0 && n < std::size(buf)) ? std::wstring(buf, n) : std::wstring{};
}

std::wstring get_update_dir() {
    wchar_t base[MAX_PATH * 2]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, static_cast<DWORD>(std::size(base)));
    if (n == 0 || n >= std::size(base)) {
        n = GetTempPathW(static_cast<DWORD>(std::size(base)), base);
    }
    if (n == 0 || n >= std::size(base)) return {};
    std::wstring dir(base, n);
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    dir += L"\\HyperTask";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\update";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool is_dir_writable(const std::wstring& exe_path) {
    auto slash = exe_path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    wchar_t suf[32]{};
    ht::win::fmt_w(suf, std::size(suf), L".ht_upd_%lu", static_cast<unsigned long>(GetCurrentProcessId()));
    std::wstring probe = exe_path.substr(0, slash + 1) + suf;
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

bool read_small_text_file(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[256]{};
    DWORD rd = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf) - 1, &rd, nullptr);
    CloseHandle(h);
    if (!ok || rd == 0) return false;
    out.assign(buf, rd);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ' || out.back() == '\t')) {
        out.pop_back();
    }
    return !out.empty();
}

bool write_small_text_file(const std::wstring& path, const std::string& text) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    const BOOL ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &wr, nullptr);
    CloseHandle(h);
    return ok && wr == text.size();
}

void delete_staged_files(const std::wstring& dir) {
    if (dir.empty()) return;
    DeleteFileW((dir + L"\\staged.ver").c_str());
    DeleteFileW((dir + L"\\staged.sha256").c_str());
    DeleteFileW((dir + L"\\HyperTask-staged.exe").c_str());
    DeleteFileW((dir + L"\\HyperTask-staged.part").c_str());
}

bool hex_equals_icase(const std::string& a, const std::string& b) noexcept {
    if (a.size() != 64 || b.size() != 64) return false;
    for (size_t i = 0; i < 64; ++i) {
        char ca = (a[i] >= 'A' && a[i] <= 'F') ? static_cast<char>(a[i] | 0x20) : a[i];
        char cb = (b[i] >= 'A' && b[i] <= 'F') ? static_cast<char>(b[i] | 0x20) : b[i];
        if (ca != cb) return false;
    }
    return true;
}

uint64_t current_unix_sec() noexcept {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const uint64_t t = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr uint64_t kEpochDiff = 116444736000000000ULL;
    return (t > kEpochDiff) ? ((t - kEpochDiff) / 10'000'000ULL) : 0ULL;
}

std::wstring utf8_to_wide_s(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

const wchar_t* skip_first_arg(const wchar_t* cmd) noexcept {
    if (!cmd) return L"";
    const wchar_t* p = cmd;
    while (*p == L' ' || *p == L'\t') ++p;
    bool in_q = false;
    while (*p) {
        if (*p == L'"') in_q = !in_q;
        else if (!in_q && (*p == L' ' || *p == L'\t')) break;
        ++p;
    }
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

// Dynamically loaded WinHTTP function table (unloaded immediately after check/download -> 0 static imports, 0 idle RAM!)
struct WinHttpApi {
    HMODULE mod = nullptr;
    decltype(&WinHttpOpen) p_open = nullptr;
    decltype(&WinHttpConnect) p_connect = nullptr;
    decltype(&WinHttpOpenRequest) p_open_req = nullptr;
    decltype(&WinHttpSendRequest) p_send_req = nullptr;
    decltype(&WinHttpReceiveResponse) p_recv_resp = nullptr;
    decltype(&WinHttpQueryHeaders) p_query_hdr = nullptr;
    decltype(&WinHttpReadData) p_read = nullptr;
    decltype(&WinHttpCloseHandle) p_close = nullptr;
    decltype(&WinHttpSetOption) p_set_opt = nullptr;
    decltype(&WinHttpSetTimeouts) p_set_timeouts = nullptr;
    decltype(&WinHttpCrackUrl) p_crack_url = nullptr;
    decltype(&WinHttpGetIEProxyConfigForCurrentUser) p_get_ie_proxy = nullptr;

    bool load() {
        mod = LoadLibraryW(L"winhttp.dll");
        if (!mod) return false;
        auto gp = [&](const char* name) -> void* {
            return reinterpret_cast<void*>(GetProcAddress(mod, name));
        };
        p_open = reinterpret_cast<decltype(p_open)>(gp("WinHttpOpen"));
        p_connect = reinterpret_cast<decltype(p_connect)>(gp("WinHttpConnect"));
        p_open_req = reinterpret_cast<decltype(p_open_req)>(gp("WinHttpOpenRequest"));
        p_send_req = reinterpret_cast<decltype(p_send_req)>(gp("WinHttpSendRequest"));
        p_recv_resp = reinterpret_cast<decltype(p_recv_resp)>(gp("WinHttpReceiveResponse"));
        p_query_hdr = reinterpret_cast<decltype(p_query_hdr)>(gp("WinHttpQueryHeaders"));
        p_read = reinterpret_cast<decltype(p_read)>(gp("WinHttpReadData"));
        p_close = reinterpret_cast<decltype(p_close)>(gp("WinHttpCloseHandle"));
        p_set_opt = reinterpret_cast<decltype(p_set_opt)>(gp("WinHttpSetOption"));
        p_set_timeouts = reinterpret_cast<decltype(p_set_timeouts)>(gp("WinHttpSetTimeouts"));
        p_crack_url = reinterpret_cast<decltype(p_crack_url)>(gp("WinHttpCrackUrl"));
        p_get_ie_proxy = reinterpret_cast<decltype(p_get_ie_proxy)>(gp("WinHttpGetIEProxyConfigForCurrentUser"));
        return p_open && p_connect && p_open_req && p_send_req && p_recv_resp &&
               p_query_hdr && p_read && p_close && p_set_opt && p_crack_url;
    }

    ~WinHttpApi() {
        if (mod) {
            FreeLibrary(mod);
            mod = nullptr;
        }
    }
};

} // namespace

int compare_semver(const char* a, const char* b) noexcept {
    auto parse = [](const char* s, uint32_t out[3]) noexcept {
        out[0] = out[1] = out[2] = 0;
        if (!s) return;
        while (*s == ' ' || *s == 'v' || *s == 'V') ++s;
        for (int part = 0; part < 3 && *s; ++part) {
            uint32_t v = 0;
            while (*s >= '0' && *s <= '9') {
                v = v * 10u + static_cast<uint32_t>(*s - '0');
                ++s;
            }
            out[part] = v;
            if (*s == '.') ++s;
            else break;
        }
    };
    uint32_t va[3]{}, vb[3]{};
    parse(a, va);
    parse(b, vb);
    for (int i = 0; i < 3; ++i) {
        if (va[i] != vb[i]) return (va[i] > vb[i]) ? 1 : -1;
    }
    return 0;
}

namespace {
bool match_release_asset_name(std::string_view candidate, const char* asset_filename) noexcept {
    if (candidate.empty() || !asset_filename || !*asset_filename) return false;
    const std::string_view target(asset_filename);
    if (candidate.size() == target.size() && _strnicmp(candidate.data(), target.data(), target.size()) == 0) {
        return true;
    }
    // Also match CI versioned assets: "HyperTask-win-x64.exe" matches "HyperTask-v1.6.0-win-x64.exe"
    constexpr std::string_view kPrefix = "HyperTask-";
    if (target.size() > kPrefix.size() && _strnicmp(target.data(), kPrefix.data(), kPrefix.size()) == 0) {
        const std::string_view arch_suffix = target.substr(kPrefix.size() - 1); // "-win-x64.exe"
        if (candidate.size() > kPrefix.size() + arch_suffix.size() &&
            _strnicmp(candidate.data(), kPrefix.data(), kPrefix.size()) == 0 &&
            _strnicmp(candidate.data() + candidate.size() - arch_suffix.size(), arch_suffix.data(), arch_suffix.size()) == 0) {
            return true;
        }
    }
    return false;
}
} // namespace

bool parse_github_release_json(const std::string& json,
                               const char* asset_filename,
                               std::string& out_version,
                               std::string& out_exe_url,
                               std::string& out_sums_url) {
    out_version.clear();
    out_exe_url.clear();
    out_sums_url.clear();
    if (json.empty() || !asset_filename || !*asset_filename) return false;

    auto extract_json_string_after = [&](size_t start_pos, const char* key, size_t& next_pos) -> std::string {
        const size_t kp = json.find(key, start_pos);
        if (kp == std::string::npos) return {};
        size_t p = kp + std::strlen(key);
        while (p < json.size() && (json[p] == ' ' || json[p] == ':' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) ++p;
        if (p >= json.size() || json[p] != '"') return {};
        ++p;
        std::string val;
        while (p < json.size() && json[p] != '"') {
            if (json[p] == '\\' && p + 1 < json.size()) {
                ++p;
                if (json[p] == '/' || json[p] == '"' || json[p] == '\\') val.push_back(json[p]);
            } else {
                val.push_back(json[p]);
            }
            ++p;
        }
        next_pos = (p < json.size()) ? (p + 1) : json.size();
        return val;
    };

    size_t pos = 0;
    std::string tag = extract_json_string_after(0, "\"tag_name\"", pos);
    if (tag.empty()) return false;
    if (tag[0] == 'v' || tag[0] == 'V') tag.erase(0, 1);
    out_version = tag;

    const std::string want_sums_suffix = "/SHA256SUMS.txt";

    size_t scan = 0;
    while (scan < json.size()) {
        size_t nxt = 0;
        std::string url = extract_json_string_after(scan, "\"browser_download_url\"", nxt);
        if (url.empty() || nxt <= scan) break;
        scan = nxt;
        if (url.rfind("https://", 0) != 0) continue;
        const size_t slash = url.rfind('/');
        const std::string_view base = (slash != std::string::npos) ? std::string_view(url).substr(slash + 1) : std::string_view(url);
        if (out_exe_url.empty() && match_release_asset_name(base, asset_filename)) {
            out_exe_url = std::move(url);
        } else if (out_sums_url.empty() && url.size() >= want_sums_suffix.size() &&
                   url.compare(url.size() - want_sums_suffix.size(), want_sums_suffix.size(), want_sums_suffix) == 0) {
            out_sums_url = std::move(url);
        }
    }

    return !out_version.empty() && !out_exe_url.empty() && !out_sums_url.empty();
}

bool parse_sha256sums_line(const std::string& sums_txt,
                           const char* asset_filename,
                           std::string& out_hex64) {
    out_hex64.clear();
    if (sums_txt.empty() || !asset_filename || !*asset_filename) return false;

    size_t start = 0;
    while (start < sums_txt.size()) {
        size_t end = sums_txt.find('\n', start);
        if (end == std::string::npos) end = sums_txt.size();
        std::string line = sums_txt.substr(start, end - start);
        start = (end < sums_txt.size()) ? (end + 1) : sums_txt.size();
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.size() < 66) continue;

        bool valid_hex = true;
        for (size_t i = 0; i < 64; ++i) {
            const char c = line[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                valid_hex = false;
                break;
            }
        }
        if (!valid_hex) continue;
        size_t p = 64;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '*')) ++p;
        const std::string_view fname = std::string_view(line).substr(p);
        if (match_release_asset_name(fname, asset_filename)) {
            out_hex64 = line.substr(0, 64);
            for (char& c : out_hex64) if (c >= 'A' && c <= 'F') c = static_cast<char>(c | 0x20);
            return true;
        }
    }
    return false;
}

bool compute_sha256_bytes(const uint8_t* data, size_t len, std::string& out_hex64) {
    out_hex64.clear();
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    if (!CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        return false;
    }
    bool ok = false;
    if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        if ((len == 0 || CryptHashData(hash, data, static_cast<DWORD>(len), 0))) {
            BYTE digest[32]{};
            DWORD dlen = sizeof(digest);
            if (CryptGetHashParam(hash, HP_HASHVAL, digest, &dlen, 0) && dlen == 32) {
                static constexpr char kHex[] = "0123456789abcdef";
                out_hex64.resize(64);
                for (int i = 0; i < 32; ++i) {
                    out_hex64[static_cast<size_t>(i * 2)] = kHex[digest[i] >> 4];
                    out_hex64[static_cast<size_t>(i * 2 + 1)] = kHex[digest[i] & 0x0F];
                }
                ok = true;
            }
        }
        CryptDestroyHash(hash);
    }
    CryptReleaseContext(prov, 0);
    return ok;
}

bool compute_sha256_file(const std::wstring& path, std::string& out_hex64) {
    out_hex64.clear();
    HANDLE fh = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (fh == INVALID_HANDLE_VALUE) return false;

    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    bool ok = false;
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
            std::vector<BYTE> buf(65536);
            DWORD rd = 0;
            bool read_ok = true;
            for (;;) {
                const BOOL rf = ReadFile(fh, buf.data(), static_cast<DWORD>(buf.size()), &rd, nullptr);
                if (!rf) {
                    read_ok = false;
                    break;
                }
                if (rd == 0) break; // clean EOF
                if (!CryptHashData(hash, buf.data(), rd, 0)) {
                    read_ok = false;
                    break;
                }
            }
            if (read_ok) {
                BYTE digest[32]{};
                DWORD dlen = sizeof(digest);
                if (CryptGetHashParam(hash, HP_HASHVAL, digest, &dlen, 0) && dlen == 32) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out_hex64.resize(64);
                    for (int i = 0; i < 32; ++i) {
                        out_hex64[static_cast<size_t>(i * 2)] = kHex[digest[i] >> 4];
                        out_hex64[static_cast<size_t>(i * 2 + 1)] = kHex[digest[i] & 0x0F];
                    }
                    ok = true;
                }
            }
            CryptDestroyHash(hash);
        }
        CryptReleaseContext(prov, 0);
    }
    CloseHandle(fh);
    return ok;
}

bool query_staged_update_info(std::string& out_version, bool& out_needs_admin) {
    out_version.clear();
    out_needs_admin = false;
    const std::wstring dir = get_update_dir();
    if (dir.empty()) return false;

    std::string staged_ver, staged_sha;
    if (!read_small_text_file(dir + L"\\staged.ver", staged_ver)) return false;
    if (compare_semver(staged_ver.c_str(), kAppVersion) <= 0) {
        delete_staged_files(dir);
        return false;
    }
    const std::wstring staged_exe = dir + L"\\HyperTask-staged.exe";
    if (GetFileAttributesW(staged_exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        delete_staged_files(dir);
        return false;
    }
    if (!read_small_text_file(dir + L"\\staged.sha256", staged_sha) || staged_sha.size() != 64) {
        delete_staged_files(dir);
        return false;
    }
    out_version = std::move(staged_ver);
    const std::wstring self = get_self_exe_path();
    out_needs_admin = !self.empty() && !is_dir_writable(self);
    return true;
}

bool try_apply_staged_update_on_startup(const wchar_t* original_cmdline) {
    const std::wstring self = get_self_exe_path();
    if (self.empty()) return false;

    // Step 1: Always attempt cleanup of leftover .old binary from prior update
    const std::wstring old_exe = self + L".old";
    if (GetFileAttributesW(old_exe.c_str()) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(old_exe.c_str());
    }

    const std::wstring dir = get_update_dir();
    if (dir.empty()) return false;
    const std::wstring ver_path = dir + L"\\staged.ver";
    if (GetFileAttributesW(ver_path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    std::string staged_ver, expected_sha;
    if (!read_small_text_file(ver_path, staged_ver)) {
        delete_staged_files(dir);
        return false;
    }
    // Strict downgrade guard: if user manually installed >= staged version, discard stale staging
    if (compare_semver(staged_ver.c_str(), kAppVersion) <= 0) {
        delete_staged_files(dir);
        return false;
    }

    const std::wstring staged_exe = dir + L"\\HyperTask-staged.exe";
    if (GetFileAttributesW(staged_exe.c_str()) == INVALID_FILE_ATTRIBUTES ||
        !read_small_text_file(dir + L"\\staged.sha256", expected_sha) || expected_sha.size() != 64) {
        delete_staged_files(dir);
        return false;
    }

    // Multi-instance guard: never race two startups attempting the same swap
    HANDLE mtx = CreateMutexW(nullptr, FALSE, kSwapMutexName);
    if (!mtx) return false;
    if (WaitForSingleObject(mtx, 0) != WAIT_OBJECT_0) {
        CloseHandle(mtx);
        return false;
    }

    auto release_mtx = [&]() {
        ReleaseMutex(mtx);
        CloseHandle(mtx);
    };

    // Re-verify SHA-256 right before swapping so tampered or truncated staged files are never executed
    std::string actual_sha;
    if (!compute_sha256_file(staged_exe, actual_sha) || !hex_equals_icase(actual_sha, expected_sha)) {
        delete_staged_files(dir);
        release_mtx();
        return false;
    }

    // Rename running exe -> .old (works on Windows while running if directory is writable!)
    // If write-protected (e.g. Program Files without Admin), skip silently without unsolicited UAC;
    // Settings UI will show "Ready (click to apply as Admin)".
    if (!MoveFileExW(self.c_str(), old_exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        release_mtx();
        return false;
    }

    // Move/copy staged binary into place; roll back cleanly on any failure
    if (!MoveFileExW(staged_exe.c_str(), self.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old_exe.c_str(), self.c_str(), MOVEFILE_REPLACE_EXISTING);
        release_mtx();
        return false;
    }

    DeleteFileW(ver_path.c_str());
    DeleteFileW((dir + L"\\staged.sha256").c_str());

    // Relaunch updated binary preserving original command-line arguments (IFEO --replaced, --tab, etc.)
    const wchar_t* tail = skip_first_arg(original_cmdline);
    std::wstring cmd = L"\"" + self + L"\" --force-new";
    if (tail && *tail) {
        cmd += L" ";
        cmd += tail;
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
    cmd_mut.push_back(L'\0');
    if (!CreateProcessW(self.c_str(), cmd_mut.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        // Rollback if launching new binary failed for any reason
        MoveFileExW(old_exe.c_str(), self.c_str(), MOVEFILE_REPLACE_EXISTING);
        release_mtx();
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    release_mtx();
    return true;
}

bool relaunch_to_apply_staged_update(HWND owner, bool needs_admin) {
    const std::wstring self = get_self_exe_path();
    if (self.empty()) return false;
    if (needs_admin && !is_current_process_elevated()) {
        using FnShellExecW = HINSTANCE(WINAPI*)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);
        HMODULE sh = LoadLibraryW(L"shell32.dll");
        if (!sh) return false;
        auto p_exec = reinterpret_cast<FnShellExecW>(reinterpret_cast<void*>(GetProcAddress(sh, "ShellExecuteW")));
        bool ok = false;
        if (p_exec) {
            const INT_PTR rc = reinterpret_cast<INT_PTR>(
                p_exec(owner, L"runas", self.c_str(), L"--force-new", nullptr, SW_SHOWNORMAL));
            ok = (rc > 32);
        }
        FreeLibrary(sh);
        return ok;
    }
    std::wstring cmd = L"\"" + self + L"\" --force-new";
    std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
    cmd_mut.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(self.c_str(), cmd_mut.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

AutoUpdater::~AutoUpdater() {
    stop();
}

void AutoUpdater::attach_window(HWND hwnd, UINT notify_msg) noexcept {
    notify_hwnd_ = hwnd;
    notify_msg_ = notify_msg;
}

void AutoUpdater::refresh_staged_state() {
    std::string ver;
    bool needs_admin = false;
    if (query_staged_update_info(ver, needs_admin)) {
        set_state(needs_admin ? UpdateState::ReadyNeedsAdmin : UpdateState::ReadyToApply, ver);
    }
}

void AutoUpdater::set_state(UpdateState st, const std::string& ver) {
    {
        SrwEx lk(lock_);
        state_ = st;
        if (!ver.empty() || st == UpdateState::Idle || st == UpdateState::UpToDate || st == UpdateState::Failed) {
            target_version_ = ver;
        }
    }
    if (notify_hwnd_ && notify_msg_) {
        PostMessageW(notify_hwnd_, notify_msg_, static_cast<WPARAM>(st), 0);
    }
}

UpdateStatusSnapshot AutoUpdater::status() const {
    AcquireSRWLockShared(&lock_);
    UpdateStatusSnapshot s{state_, target_version_};
    ReleaseSRWLockShared(&lock_);
    return s;
}

void AutoUpdater::abort_active_http() noexcept {
    SrwEx lk(http_lock_);
    if (HMODULE m = GetModuleHandleW(L"winhttp.dll")) {
        auto p_close = reinterpret_cast<decltype(&WinHttpCloseHandle)>(
            reinterpret_cast<void*>(GetProcAddress(m, "WinHttpCloseHandle")));
        if (p_close) {
            if (active_request_) { p_close(active_request_); active_request_ = nullptr; }
            if (active_connect_) { p_close(active_connect_); active_connect_ = nullptr; }
            if (active_session_) { p_close(active_session_); active_session_ = nullptr; }
        }
    }
}

void AutoUpdater::start_check(bool manual, uint32_t delay_ms) {
    if (running_.exchange(true, std::memory_order_acq_rel)) return;
    if (worker_thread_) {
        CloseHandle(worker_thread_);
        worker_thread_ = nullptr;
    }
    if (!cancel_event_) {
        cancel_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    } else {
        ResetEvent(cancel_event_);
    }
    cancel_.store(false, std::memory_order_release);
    pending_manual_ = manual;
    pending_delay_ms_ = delay_ms;
    worker_thread_ = CreateThread(nullptr, 65536, &AutoUpdater::worker_proc, this,
                                  STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!worker_thread_) {
        running_.store(false, std::memory_order_release);
    }
}

void AutoUpdater::stop() noexcept {
    cancel_.store(true, std::memory_order_release);
    if (cancel_event_) SetEvent(cancel_event_);
    abort_active_http();
    if (worker_thread_) {
        WaitForSingleObject(worker_thread_, 2000);
        CloseHandle(worker_thread_);
        worker_thread_ = nullptr;
    }
    if (cancel_event_) {
        CloseHandle(cancel_event_);
        cancel_event_ = nullptr;
    }
    running_.store(false, std::memory_order_release);
}

DWORD WINAPI AutoUpdater::worker_proc(LPVOID param) {
    auto* self = static_cast<AutoUpdater*>(param);
    self->run_worker(self->pending_manual_, self->pending_delay_ms_);
    self->running_.store(false, std::memory_order_release);
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    return 0;
}

void AutoUpdater::run_worker(bool manual, uint32_t delay_ms) {
    // Delay startup check so launch TTFP / Wave 0-2 telemetry has 0% interference
    if (delay_ms > 0) {
        if (cancel_event_) {
            if (WaitForSingleObject(cancel_event_, delay_ms) == WAIT_OBJECT_0) return;
        } else {
            Sleep(delay_ms);
        }
    }
    if (cancel_.load(std::memory_order_acquire)) return;

    // If a verified update is already staged, report Ready immediately on auto-check (manual still checks for newer)
    std::string existing_ver;
    bool existing_needs_admin = false;
    const bool has_staged = query_staged_update_info(existing_ver, existing_needs_admin);
    if (has_staged && !manual) {
        set_state(existing_needs_admin ? UpdateState::ReadyNeedsAdmin : UpdateState::ReadyToApply, existing_ver);
        return;
    }

    // Rate-limit silent background checks to once every 6 hours (manual button bypasses)
    const uint64_t now_sec = current_unix_sec();
    if (!manual) {
        const uint32_t last_chk = ht::i18n::load_pref_u32(L"LastUpdateCheck", 0);
        if (last_chk > 0 && now_sec >= last_chk && (now_sec - last_chk) < kAutoCheckIntervalSec) {
            return;
        }
    }

    set_state(UpdateState::Checking);

    WinHttpApi http;
    if (!http.load()) {
        set_state(UpdateState::Failed);
        return;
    }

    // Open session with automatic system proxy (Win8.1+) and Win7 IE-proxy fallback
    wchar_t ua[64]{};
    ht::win::fmt_w(ua, std::size(ua), L"HyperTask/%hs", kAppVersion);
    HINTERNET h_sess = http.p_open(ua, 4 /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY */,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h_sess) {
        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
        if (http.p_get_ie_proxy && http.p_get_ie_proxy(&ie) && ie.lpszProxy && ie.lpszProxy[0]) {
            h_sess = http.p_open(ua, WINHTTP_ACCESS_TYPE_NAMED_PROXY, ie.lpszProxy,
                                 ie.lpszProxyBypass ? ie.lpszProxyBypass : WINHTTP_NO_PROXY_BYPASS, 0);
        }
        if (ie.lpszAutoConfigUrl) GlobalFree(ie.lpszAutoConfigUrl);
        if (ie.lpszProxy) GlobalFree(ie.lpszProxy);
        if (ie.lpszProxyBypass) GlobalFree(ie.lpszProxyBypass);
        if (!h_sess) {
            h_sess = http.p_open(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        }
    }
    if (!h_sess) {
        set_state(UpdateState::Failed);
        return;
    }

    {
        SrwEx lk(http_lock_);
        active_session_ = h_sess;
    }

    if (http.p_set_timeouts) {
        http.p_set_timeouts(h_sess, 8000, 8000, 15000, 20000);
    }
    // Enable TLS 1.2 + TLS 1.3 (fallback to TLS 1.2 alone on Win7 SP1)
    DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000u;
    if (!http.p_set_opt(h_sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos))) {
        protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        http.p_set_opt(h_sess, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));
    }

    auto close_req_and_conn = [&]() {
        SrwEx lk(http_lock_);
        if (active_request_) { http.p_close(active_request_); active_request_ = nullptr; }
        if (active_connect_) { http.p_close(active_connect_); active_connect_ = nullptr; }
    };

    using FnChunkSink = bool(*)(const uint8_t*, DWORD, void*);
    auto https_get_stream = [&](const std::wstring& url, const wchar_t* extra_hdrs,
                                FnChunkSink on_chunk, void* sink_ctx, uint64_t max_bytes) -> bool {
        URL_COMPONENTSW uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t host[256]{};
        wchar_t path[1024]{};
        uc.lpszHostName = host;
        uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
        uc.lpszUrlPath = path;
        uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
        if (!http.p_crack_url(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
            return false;
        }
        HINTERNET h_conn = http.p_connect(h_sess, host, uc.nPort, 0);
        if (!h_conn) return false;
        {
            SrwEx lk(http_lock_);
            if (cancel_.load(std::memory_order_acquire)) { http.p_close(h_conn); return false; }
            active_connect_ = h_conn;
        }

        HINTERNET h_req = http.p_open_req(h_conn, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!h_req) {
            close_req_and_conn();
            return false;
        }
        {
            SrwEx lk(http_lock_);
            if (cancel_.load(std::memory_order_acquire)) {
                http.p_close(h_req);
                if (active_connect_) { http.p_close(active_connect_); active_connect_ = nullptr; }
                return false;
            }
            active_request_ = h_req;
        }

        DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        http.p_set_opt(h_req, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

        bool ok = false;
        if (http.p_send_req(h_req, extra_hdrs ? extra_hdrs : WINHTTP_NO_ADDITIONAL_HEADERS,
                            extra_hdrs ? static_cast<DWORD>(-1L) : 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            http.p_recv_resp(h_req, nullptr)) {
            DWORD status = 0, st_sz = sizeof(status);
            if (http.p_query_hdr(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &st_sz, WINHTTP_NO_HEADER_INDEX) &&
                status == 200) {
                std::vector<uint8_t> chunk(32768);
                uint64_t total = 0;
                ok = true;
                while (!cancel_.load(std::memory_order_acquire)) {
                    DWORD rd = 0;
                    if (!http.p_read(h_req, chunk.data(), static_cast<DWORD>(chunk.size()), &rd)) {
                        ok = false;
                        break;
                    }
                    if (rd == 0) break;
                    total += rd;
                    if (total > max_bytes || !on_chunk(chunk.data(), rd, sink_ctx)) {
                        ok = false;
                        break;
                    }
                }
                if (cancel_.load(std::memory_order_acquire)) ok = false;
            }
        }
        close_req_and_conn();
        return ok;
    };

    auto append_str_sink = [](const uint8_t* p, DWORD n, void* ctx) -> bool {
        static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(p), n);
        return true;
    };
    auto write_file_sink = [](const uint8_t* p, DWORD n, void* ctx) -> bool {
        DWORD wr = 0;
        return WriteFile(static_cast<HANDLE>(ctx), p, n, &wr, nullptr) && wr == n;
    };

    // 1. Fetch GitHub latest release metadata
    std::string api_json;
    const bool api_ok = https_get_stream(
        L"https://api.github.com/repos/duanjiangDJ/HyperTask/releases/latest",
        L"Accept: application/vnd.github+json\r\n",
        append_str_sink, &api_json, kMaxApiBytes);

    auto cleanup_session = [&]() {
        SrwEx lk(http_lock_);
        if (active_request_) { http.p_close(active_request_); active_request_ = nullptr; }
        if (active_connect_) { http.p_close(active_connect_); active_connect_ = nullptr; }
        if (active_session_) { http.p_close(active_session_); active_session_ = nullptr; }
    };

    if (cancel_.load(std::memory_order_acquire)) {
        cleanup_session();
        return;
    }
    if (!api_ok) {
        cleanup_session();
        set_state(has_staged ? (existing_needs_admin ? UpdateState::ReadyNeedsAdmin : UpdateState::ReadyToApply)
                             : UpdateState::Failed,
                  has_staged ? existing_ver : std::string{});
        return;
    }

    // Record successful check timestamp
    ht::i18n::save_pref_u32(L"LastUpdateCheck", static_cast<uint32_t>(now_sec));

    std::string latest_ver, exe_url, sums_url;
    if (!parse_github_release_json(api_json, kReleaseAssetName, latest_ver, exe_url, sums_url)) {
        cleanup_session();
        set_state(UpdateState::Failed);
        return;
    }

    if (compare_semver(latest_ver.c_str(), kAppVersion) <= 0) {
        cleanup_session();
        set_state(UpdateState::UpToDate);
        return;
    }

    // Already staged this exact (or newer) version?
    if (has_staged && compare_semver(existing_ver.c_str(), latest_ver.c_str()) >= 0) {
        cleanup_session();
        set_state(existing_needs_admin ? UpdateState::ReadyNeedsAdmin : UpdateState::ReadyToApply, existing_ver);
        return;
    }

    set_state(UpdateState::Downloading, latest_ver);

    // 2. Fetch SHA256SUMS.txt first (mandatory cryptographic verification)
    std::string sums_txt;
    const bool sums_ok = https_get_stream(
        utf8_to_wide_s(sums_url), nullptr,
        append_str_sink, &sums_txt, kMaxSumsBytes);
    std::string expected_sha;
    if (!sums_ok || !parse_sha256sums_line(sums_txt, kReleaseAssetName, expected_sha)) {
        cleanup_session();
        if (!cancel_.load(std::memory_order_acquire)) set_state(UpdateState::Failed);
        return;
    }

    // 3. Stream matching architecture binary to .part file while hashing/checking cancel flag
    const std::wstring dir = get_update_dir();
    if (dir.empty()) {
        cleanup_session();
        set_state(UpdateState::Failed);
        return;
    }
    const std::wstring part_path = dir + L"\\HyperTask-staged.part";
    HANDLE fh = CreateFileW(part_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        cleanup_session();
        set_state(UpdateState::Failed);
        return;
    }

    const bool dl_ok = https_get_stream(
        utf8_to_wide_s(exe_url), nullptr,
        write_file_sink, fh, kMaxExeBytes);
    CloseHandle(fh);
    cleanup_session();

    if (!dl_ok || cancel_.load(std::memory_order_acquire)) {
        DeleteFileW(part_path.c_str());
        if (!cancel_.load(std::memory_order_acquire)) set_state(UpdateState::Failed);
        return;
    }

    // 4. Verify SHA-256 of downloaded .part before promoting to staged binary
    std::string actual_sha;
    if (!compute_sha256_file(part_path, actual_sha) || !hex_equals_icase(actual_sha, expected_sha)) {
        DeleteFileW(part_path.c_str());
        set_state(UpdateState::Failed);
        return;
    }

    const std::wstring staged_exe = dir + L"\\HyperTask-staged.exe";
    if (!MoveFileExW(part_path.c_str(), staged_exe.c_str(), MOVEFILE_REPLACE_EXISTING) ||
        !write_small_text_file(dir + L"\\staged.sha256", actual_sha) ||
        !write_small_text_file(dir + L"\\staged.ver", latest_ver)) {
        DeleteFileW(part_path.c_str());
        set_state(UpdateState::Failed);
        return;
    }

    const std::wstring self = get_self_exe_path();
    const bool needs_admin = !self.empty() && !is_dir_writable(self);
    set_state(needs_admin ? UpdateState::ReadyNeedsAdmin : UpdateState::ReadyToApply, latest_ver);
}

} // namespace ht::core
