#include "process_model.hpp"
#include "win_compat.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace ht::core {
namespace {

// ---------------------------------------------------------------------------------------------
// Small, allocation-free helpers
// ---------------------------------------------------------------------------------------------

constexpr size_t kMaxNeedleLen = 256;
constexpr size_t kNameCapacity = kMaxNameLen; // 64 bytes inline per ProcessRecord
constexpr uint64_t kHighMemoryThreshold = 100ull * 1024ull * 1024ull;

inline unsigned char ascii_lower(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c | 0x20u) : c;
}

inline bool ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Case-insensitive ASCII substring search. `needle` must already be lower-cased.
inline bool ascii_contains_icase(const char* text, size_t text_len, const char* needle, size_t needle_len) noexcept {
    if (needle_len == 0) return true;
    if (text_len < needle_len) return false;
    const size_t last_start = text_len - needle_len;
    const unsigned char first = static_cast<unsigned char>(needle[0]);
    for (size_t i = 0; i <= last_start; ++i) {
        if (ascii_lower(static_cast<unsigned char>(text[i])) != first) continue;
        size_t j = 1;
        for (; j < needle_len; ++j) {
            if (ascii_lower(static_cast<unsigned char>(text[i + j])) != static_cast<unsigned char>(needle[j])) break;
        }
        if (j == needle_len) return true;
    }
    return false;
}

inline int ascii_ci_compare(const char* a, const char* b) noexcept {
    for (size_t i = 0; i < kNameCapacity; ++i) {
        const unsigned char ca = ascii_lower(static_cast<unsigned char>(a[i]));
        const unsigned char cb = ascii_lower(static_cast<unsigned char>(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
        if (ca == 0) return 0;
    }
    return 0;
}

inline size_t record_name_len(const ProcessRecord& rec) noexcept {
    size_t len = 0;
    while (len < kNameCapacity && rec.name[len] != '\0') ++len;
    return len;
}

inline size_t u32_to_chars(uint32_t value, char (&out)[16]) noexcept {
    char tmp[16];
    size_t n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + static_cast<int>(value % 10u));
        value /= 10u;
    } while (value != 0 && n < 10);
    for (size_t i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    return n;
}

// Numeric search queries are treated as a PID prefix (also covers exact match) OR a name substring.
inline bool pid_has_prefix(uint32_t pid, const char* digits, size_t digits_len) noexcept {
    if (digits_len == 0) return true;
    char buf[16];
    const size_t len = u32_to_chars(pid, buf);
    if (digits_len > len) return false;
    return std::memcmp(buf, digits, digits_len) == 0;
}

inline float sanitize_cpu(float value) noexcept {
    return std::isfinite(value) ? value : 0.0f;
}

inline bool passes_quick_filter(const ProcessRecord& rec, QuickFilter filter) noexcept {
    switch (filter) {
        case QuickFilter::All: return true;
        case QuickFilter::HighCpu: return sanitize_cpu(rec.cpu_percent) >= 1.0f;
        case QuickFilter::HighMemory: return rec.private_bytes >= kHighMemoryThreshold;
        case QuickFilter::ActiveIo: return (rec.io_read_bps + rec.io_write_bps) > 0;
        case QuickFilter::Suspended: return rec.status == ProcessStatus::Suspended;
    }
    return true;
}

// Pre-parsed search query: trimmed, lower-cased, numeric detection done once per update().
class SearchMatcher {
public:
    explicit SearchMatcher(const std::string& raw) noexcept { prepare(raw); }

    [[nodiscard]] bool active() const noexcept { return len_ != 0; }

    [[nodiscard]] bool matches(const ProcessRecord& rec) const noexcept {
        if (len_ == 0) return true;
        const size_t name_len = record_name_len(rec);
        if (numeric_ && pid_has_prefix(rec.pid, needle_, len_)) return true;
        return ascii_contains_icase(rec.name, name_len, needle_, len_);
    }

private:
    void prepare(const std::string& raw) noexcept {
        size_t begin = 0;
        size_t end = raw.size();
        while (begin < end && ascii_space(raw[begin])) ++begin;
        while (end > begin && ascii_space(raw[end - 1])) --end;
        len_ = std::min(end - begin, kMaxNeedleLen);
        if (len_ == 0) return;
        numeric_ = true;
        for (size_t i = 0; i < len_; ++i) {
            const char c = raw[begin + i];
            if (c < '0' || c > '9') numeric_ = false;
            needle_[i] = static_cast<char>(ascii_lower(static_cast<unsigned char>(c)));
        }
    }

    char needle_[kMaxNeedleLen]{};
    size_t len_ = 0;
    bool numeric_ = false;
};

// ---------------------------------------------------------------------------------------------
// pid -> record index open-addressing table (linear probing, power-of-two capacity)
// ---------------------------------------------------------------------------------------------

inline uint32_t pid_hash(uint32_t pid) noexcept {
    uint32_t x = pid + 0x9E3779B9u;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

inline void build_pid_map(std::vector<std::pair<uint32_t, int32_t>>& table,
                          const std::vector<ProcessRecord>& procs) {
    size_t capacity = 64;
    const size_t wanted = procs.size() * 2;
    while (capacity < wanted) capacity <<= 1;
    if (table.size() != capacity) {
        table.assign(capacity, std::pair<uint32_t, int32_t>{0u, -1});
    } else {
        std::fill(table.begin(), table.end(), std::pair<uint32_t, int32_t>{0u, -1});
    }
    const size_t mask = capacity - 1;
    for (size_t i = 0; i < procs.size(); ++i) {
        const uint32_t pid = procs[i].pid;
        size_t slot = static_cast<size_t>(pid_hash(pid)) & mask;
        while (table[slot].second >= 0) {
            if (table[slot].first == pid) break; // duplicate pid: keep first record
            slot = (slot + 1) & mask;
        }
        if (table[slot].second < 0) {
            table[slot].first = pid;
            table[slot].second = static_cast<int32_t>(i);
        }
    }
}

[[nodiscard]] inline int32_t lookup_pid(const std::vector<std::pair<uint32_t, int32_t>>& table, uint32_t pid) noexcept {
    if (table.empty()) return -1;
    const size_t mask = table.size() - 1;
    size_t slot = static_cast<size_t>(pid_hash(pid)) & mask;
    for (;;) {
        const auto& entry = table[slot];
        if (entry.second < 0) return -1;
        if (entry.first == pid) return entry.second;
        slot = (slot + 1) & mask;
    }
}

// ---------------------------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------------------------

inline int64_t qpc_ticks() noexcept {
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return static_cast<int64_t>(counter.QuadPart);
}

inline double qpc_elapsed_us(int64_t start_ticks) noexcept {
    static const double us_per_tick = []() -> double {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        return freq.QuadPart > 0 ? (1'000'000.0 / static_cast<double>(freq.QuadPart)) : 0.0;
    }();
    return static_cast<double>(qpc_ticks() - start_ticks) * us_per_tick;
}

// ---------------------------------------------------------------------------------------------
// Row comparator (flat + tree; tree sorts Cpu/Memory by subtree totals)
// ---------------------------------------------------------------------------------------------

struct RowLess {
    const ProcessRecord* procs = nullptr;
    const float* subtree_cpu = nullptr;
    const uint64_t* subtree_mem = nullptr;
    SortColumn column = SortColumn::Cpu;
    bool descending = true;
    bool tree = false;

    [[nodiscard]] static int cmp_u64(uint64_t a, uint64_t b) noexcept {
        return (a > b) - (a < b);
    }

    [[nodiscard]] static int cmp_f32(float a, float b) noexcept {
        return (a > b) - (a < b);
    }

    [[nodiscard]] bool operator()(uint32_t lhs, uint32_t rhs) const noexcept {
        const ProcessRecord& a = procs[lhs];
        const ProcessRecord& b = procs[rhs];
        int cmp = 0;
        switch (column) {
            case SortColumn::Name:
                cmp = ascii_ci_compare(a.name, b.name);
                break;
            case SortColumn::Pid:
                cmp = (a.pid > b.pid) - (a.pid < b.pid);
                break;
            case SortColumn::Cpu: {
                const float la = tree ? subtree_cpu[lhs] : sanitize_cpu(a.cpu_percent);
                const float rb = tree ? subtree_cpu[rhs] : sanitize_cpu(b.cpu_percent);
                cmp = cmp_f32(la, rb);
                break;
            }
            case SortColumn::Memory: {
                const uint64_t la = tree ? subtree_mem[lhs] : a.private_bytes;
                const uint64_t rb = tree ? subtree_mem[rhs] : b.private_bytes;
                cmp = cmp_u64(la, rb);
                break;
            }
            case SortColumn::DiskIo:
                cmp = cmp_u64(a.io_read_bps + a.io_write_bps, b.io_read_bps + b.io_write_bps);
                break;
            case SortColumn::Threads:
                cmp = cmp_u64(a.thread_count, b.thread_count);
                break;
            case SortColumn::Handles:
                cmp = cmp_u64(a.handle_count, b.handle_count);
                break;
            case SortColumn::Status:
                cmp = static_cast<int>(a.status) - static_cast<int>(b.status);
                break;
            case SortColumn::Gpu:
                cmp = cmp_f32(sanitize_cpu(a.gpu_percent), sanitize_cpu(b.gpu_percent));
                break;
            case SortColumn::Network:
                cmp = cmp_u64(a.net_bps, b.net_bps);
                break;
        }
        if (cmp != 0) return descending ? (cmp > 0) : (cmp < 0);
        // Deterministic total order: pid ascending, then record index.
        if (a.pid != b.pid) return a.pid < b.pid;
        return lhs < rhs;
    }
};

} // namespace

// ---------------------------------------------------------------------------------------------
// ProcessModel
// ---------------------------------------------------------------------------------------------

ProcessModel::ProcessModel() {
    rows_.reserve(512);
    filtered_indices_.reserve(512);
    head_child_.reserve(512);
    next_sibling_.reserve(512);
    parent_idx_.reserve(512);
    child_counts_.reserve(512);
    subtree_cpu_.reserve(512);
    subtree_mem_.reserve(512);
    keep_mask_.reserve(512);
    scratch_children_.reserve(512);
    dfs_stack_.reserve(512);
    pid_slot_map_.assign(1024, std::pair<uint32_t, int32_t>{0u, -1});
    collapsed_pids_.reserve(64);
}

void ProcessModel::update(const SystemSnapshot& snap, const ProcessQuery& query) {
    const int64_t start_ticks = qpc_ticks();
    const std::vector<ProcessRecord>& procs = snap.processes;
    const size_t n = procs.size();

    rows_.clear();
    if (n == 0) {
        filtered_indices_.clear();
        last_update_us_ = qpc_elapsed_us(start_ticks);
        return;
    }

    if (rows_.capacity() < n) rows_.reserve(n);
    if (filtered_indices_.capacity() < n) filtered_indices_.reserve(n);

    const SearchMatcher matcher(query.search_text);
    const QuickFilter quick_filter = query.quick_filter;
    const bool filter_active = matcher.active() || quick_filter != QuickFilter::All;

    // ---------------------------------------------------------------- flat mode
    if (!query.tree_mode) {
        filtered_indices_.clear();
        for (size_t i = 0; i < n; ++i) {
            const ProcessRecord& rec = procs[i];
            if (!passes_quick_filter(rec, quick_filter)) continue;
            if (!matcher.matches(rec)) continue;
            filtered_indices_.push_back(static_cast<uint32_t>(i));
        }
        const RowLess less{procs.data(), nullptr, nullptr, query.sort_column, query.sort_descending, false};
        std::sort(filtered_indices_.begin(), filtered_indices_.end(), less);

        for (const uint32_t idx : filtered_indices_) {
            const ProcessRecord& rec = procs[idx];
            DisplayRow row{};
            row.record_index = idx;
            row.pid = rec.pid;
            row.subtree_cpu_percent = sanitize_cpu(rec.cpu_percent);
            row.subtree_mem_bytes = rec.private_bytes;
            rows_.push_back(row);
        }
        last_update_us_ = qpc_elapsed_us(start_ticks);
        return;
    }

    // ---------------------------------------------------------------- tree mode
    build_pid_map(pid_slot_map_, procs);

    parent_idx_.resize(n);
    child_counts_.resize(n);
    keep_mask_.resize(n);
    subtree_cpu_.resize(n);
    subtree_mem_.resize(n);
    head_child_.resize(n);
    next_sibling_.resize(n);

    std::fill(child_counts_.begin(), child_counts_.end(), uint16_t{0});
    std::fill(keep_mask_.begin(), keep_mask_.end(), uint8_t{0});
    std::fill(subtree_cpu_.begin(), subtree_cpu_.end(), 0.0f);
    std::fill(subtree_mem_.begin(), subtree_mem_.end(), uint64_t{0});
    std::fill(head_child_.begin(), head_child_.end(), int32_t{-1});
    std::fill(next_sibling_.begin(), next_sibling_.end(), int32_t{-1});

    // 1) Parent linking. Only link child -> parent when:
    //    * the parent pid exists in this snapshot and is not the child itself,
    //    * (parent.create_time, parent.pid) < (child.create_time, child.pid) -- a strict order,
    //      which simultaneously rejects reused PIDs (parent born after child) and makes cycles
    //      impossible by construction.
    for (size_t i = 0; i < n; ++i) {
        const ProcessRecord& rec = procs[i];
        parent_idx_[i] = -1;
        const uint32_t ppid = rec.parent_pid;
        if (ppid == 0 || ppid == rec.pid) continue;
        const int32_t parent = lookup_pid(pid_slot_map_, ppid);
        if (parent < 0) continue;
        const ProcessRecord& parent_rec = procs[static_cast<size_t>(parent)];
        if (parent_rec.create_time_100ns > rec.create_time_100ns) continue;
        if (parent_rec.create_time_100ns == rec.create_time_100ns && parent_rec.pid > rec.pid) continue;
        parent_idx_[i] = parent;
        const size_t p = static_cast<size_t>(parent);
        if (child_counts_[p] != 0xFFFFu) ++child_counts_[p];
    }

    // 2) Match mask + ancestor retention (bit0 = direct match, bit1 = retained ancestor).
    if (filter_active) {
        for (size_t i = 0; i < n; ++i) {
            if (passes_quick_filter(procs[i], quick_filter) && matcher.matches(procs[i])) {
                keep_mask_[i] = 0x01u;
            }
        }
        for (size_t i = 0; i < n; ++i) {
            if ((keep_mask_[i] & 0x01u) == 0) continue;
            int32_t p = parent_idx_[i];
            // Guard is belt-and-braces only; the strict ordering above is acyclic.
            for (size_t guard = 0; p >= 0 && guard <= n; ++guard) {
                uint8_t& flags = keep_mask_[static_cast<size_t>(p)];
                if ((flags & 0x02u) != 0) break;
                flags = static_cast<uint8_t>(flags | 0x02u);
                p = parent_idx_[static_cast<size_t>(p)];
            }
        }
    } else {
        std::fill(keep_mask_.begin(), keep_mask_.end(), uint8_t{0x01u});
    }

    // 3) Drop collapse state for PIDs that vanished (bounded growth across pid churn).
    if (!collapsed_pids_.empty() && collapsed_pids_.size() > n + 8) {
        for (auto it = collapsed_pids_.begin(); it != collapsed_pids_.end();) {
            if (lookup_pid(pid_slot_map_, *it) < 0) {
                it = collapsed_pids_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 4) CSR-style sibling lists over kept nodes + seed own subtree values.
    for (size_t i = 0; i < n; ++i) {
        if (keep_mask_[i] == 0) continue;
        const ProcessRecord& rec = procs[i];
        subtree_cpu_[i] = sanitize_cpu(rec.cpu_percent);
        subtree_mem_[i] = rec.private_bytes;
        const int32_t p = parent_idx_[i];
        if (p >= 0 && keep_mask_[static_cast<size_t>(p)] != 0) {
            const size_t pi = static_cast<size_t>(p);
            next_sibling_[i] = head_child_[pi];
            head_child_[pi] = static_cast<int32_t>(i);
        }
    }

    if (dfs_stack_.capacity() < n) dfs_stack_.reserve(n);
    if (scratch_children_.capacity() < n) scratch_children_.reserve(n);

    // A kept node is a display root when it has no parent or its parent was not retained
    // (defensive: ancestor retention above makes the second case impossible, but this keeps
    // every kept node visible even if the retention pass is ever changed).
    const auto is_display_root = [&](size_t i) noexcept {
        const int32_t p = parent_idx_[i];
        return p < 0 || keep_mask_[static_cast<size_t>(p)] == 0;
    };

    // 5) Pass 1: pre-order walk to establish a parent-before-child ordering.
    dfs_stack_.clear();
    for (size_t i = n; i-- > 0;) {
        if (keep_mask_[i] != 0 && is_display_root(i)) {
            dfs_stack_.emplace_back(static_cast<uint32_t>(i), uint16_t{0});
        }
    }
    rows_.clear();
    while (!dfs_stack_.empty()) {
        const auto frame = dfs_stack_.back();
        dfs_stack_.pop_back();
        DisplayRow row{};
        row.record_index = frame.first;
        row.pid = procs[frame.first].pid;
        rows_.push_back(row);
        for (int32_t child = head_child_[frame.first]; child >= 0; child = next_sibling_[static_cast<size_t>(child)]) {
            dfs_stack_.emplace_back(static_cast<uint32_t>(child), uint16_t{0});
        }
    }

    // 6) Bottom-up subtree aggregation: reverse pre-order is a valid post-order.
    for (size_t k = rows_.size(); k-- > 0;) {
        const uint32_t node = rows_[k].record_index;
        const int32_t p = parent_idx_[node];
        if (p >= 0) {
            subtree_cpu_[static_cast<size_t>(p)] += subtree_cpu_[node];
            subtree_mem_[static_cast<size_t>(p)] += subtree_mem_[node];
        }
    }

    // 7) Sort sibling lists (roots first, then each parent's children) by the active column.
    const RowLess less{procs.data(), subtree_cpu_.data(), subtree_mem_.data(),
                       query.sort_column, query.sort_descending, true};

    scratch_children_.clear();
    for (size_t i = 0; i < n; ++i) {
        if (keep_mask_[i] != 0 && is_display_root(i)) scratch_children_.push_back(static_cast<uint32_t>(i));
    }
    std::sort(scratch_children_.begin(), scratch_children_.end(), less);
    dfs_stack_.clear();
    for (size_t k = scratch_children_.size(); k-- > 0;) {
        dfs_stack_.emplace_back(scratch_children_[k], uint16_t{0});
    }

    for (size_t i = 0; i < n; ++i) {
        if (keep_mask_[i] == 0 || head_child_[i] < 0) continue;
        scratch_children_.clear();
        for (int32_t child = head_child_[i]; child >= 0; child = next_sibling_[static_cast<size_t>(child)]) {
            scratch_children_.push_back(static_cast<uint32_t>(child));
        }
        if (scratch_children_.size() <= 1) continue; // already ordered, nothing to do
        std::sort(scratch_children_.begin(), scratch_children_.end(), less);
        // Store the sorted children in reverse visit order: pass 2 can then push them onto the
        // LIFO DFS stack by simple list traversal (no second gather / scratch buffer).
        int32_t prev = -1;
        for (const uint32_t child : scratch_children_) {
            const int32_t current = static_cast<int32_t>(child);
            next_sibling_[static_cast<size_t>(current)] = prev;
            prev = current;
        }
        head_child_[i] = prev;
    }

    // 8) Pass 2: final display order (sorted siblings, collapse-aware, iterative DFS).
    const bool has_collapsed = !collapsed_pids_.empty();
    rows_.clear();
    while (!dfs_stack_.empty()) {
        const auto frame = dfs_stack_.back();
        dfs_stack_.pop_back();
        const uint32_t node = frame.first;
        const uint32_t depth = std::min<uint32_t>(frame.second, 0xFFFFu);

        DisplayRow row{};
        row.record_index = node;
        row.pid = procs[node].pid;
        row.depth = static_cast<uint16_t>(depth);
        row.subtree_cpu_percent = subtree_cpu_[node];
        row.subtree_mem_bytes = subtree_mem_[node];

        uint32_t child_count = 0;
        const bool collapsed = has_collapsed && collapsed_pids_.contains(row.pid);
        if (child_counts_[node] != 0) {
            const uint16_t child_depth = static_cast<uint16_t>(std::min<uint32_t>(depth + 1u, 0xFFFFu));
            for (int32_t child = head_child_[node]; child >= 0; child = next_sibling_[static_cast<size_t>(child)]) {
                ++child_count;
                if (!collapsed) dfs_stack_.emplace_back(static_cast<uint32_t>(child), child_depth);
            }
        }
        row.child_count = static_cast<uint16_t>(std::min<uint32_t>(child_count, 0xFFFFu));
        row.has_children = child_count > 0;
        row.is_collapsed = collapsed && child_count > 0;
        rows_.push_back(row);
    }

    last_update_us_ = qpc_elapsed_us(start_ticks);
}

void ProcessModel::toggle_collapse(uint32_t pid) {
    const auto it = collapsed_pids_.find(pid);
    if (it == collapsed_pids_.end()) {
        collapsed_pids_.insert(pid);
    } else {
        collapsed_pids_.erase(it);
    }
}

void ProcessModel::collapse_all(const SystemSnapshot& snap) {
    const std::vector<ProcessRecord>& procs = snap.processes;
    const size_t n = procs.size();
    if (n == 0) return;

    build_pid_map(pid_slot_map_, procs);
    child_counts_.resize(n);
    std::fill(child_counts_.begin(), child_counts_.end(), uint16_t{0});

    for (size_t i = 0; i < n; ++i) {
        const ProcessRecord& rec = procs[i];
        if (rec.parent_pid == 0 || rec.parent_pid == rec.pid) continue;
        const int32_t parent = lookup_pid(pid_slot_map_, rec.parent_pid);
        if (parent < 0) continue;
        const ProcessRecord& parent_rec = procs[static_cast<size_t>(parent)];
        // Same strict (create_time, pid) validation as update(): rejects reused parent PIDs.
        if (parent_rec.create_time_100ns > rec.create_time_100ns) continue;
        if (parent_rec.create_time_100ns == rec.create_time_100ns && parent_rec.pid > rec.pid) continue;
        const size_t p = static_cast<size_t>(parent);
        if (child_counts_[p] != 0xFFFFu) ++child_counts_[p];
    }
    for (size_t i = 0; i < n; ++i) {
        if (child_counts_[i] > 0) collapsed_pids_.insert(procs[i].pid);
    }
}

void ProcessModel::expand_all() {
    collapsed_pids_.clear();
}

bool ProcessModel::is_collapsed(uint32_t pid) const noexcept {
    return collapsed_pids_.contains(pid);
}

// ---------------------------------------------------------------------------------------------
// Formatters (allocation-free, snprintf never allocates)
// ---------------------------------------------------------------------------------------------

void ProcessModel::format_bytes(uint64_t bytes, char* buf, size_t buf_size) noexcept {
    if (buf == nullptr || buf_size == 0) return;
    static constexpr const char* kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    constexpr size_t kUnitCount = sizeof(kUnits) / sizeof(kUnits[0]);
    if (bytes < 1024) {
        ht::win::fmt_a(buf, buf_size, "%I64u B", static_cast<unsigned long long>(bytes));
        return;
    }
    double value = static_cast<double>(bytes);
    size_t unit = 0;
    while (value >= 1023.95 && unit + 1 < kUnitCount) {
        value /= 1024.0;
        ++unit;
    }
    ht::win::fmt_a(buf, buf_size, "%.1f %s", value, kUnits[unit]);
}

void ProcessModel::format_rate(uint64_t bps, char* buf, size_t buf_size) noexcept {
    if (buf == nullptr || buf_size == 0) return;
    static constexpr const char* kUnits[] = {"B/s", "KB/s", "MB/s", "GB/s", "TB/s", "PB/s"};
    constexpr size_t kUnitCount = sizeof(kUnits) / sizeof(kUnits[0]);
    if (bps == 0) {
        ht::win::fmt_a(buf, buf_size, "0 B/s");
        return;
    }
    if (bps < 1024) {
        ht::win::fmt_a(buf, buf_size, "%I64u B/s", static_cast<unsigned long long>(bps));
        return;
    }
    double value = static_cast<double>(bps);
    size_t unit = 0;
    while (value >= 1023.95 && unit + 1 < kUnitCount) {
        value /= 1024.0;
        ++unit;
    }
    ht::win::fmt_a(buf, buf_size, "%.1f %s", value, kUnits[unit]);
}

void ProcessModel::format_uptime(uint64_t seconds, char* buf, size_t buf_size) noexcept {
    if (buf == nullptr || buf_size == 0) return;
    const uint64_t days = seconds / 86400;
    seconds %= 86400;
    const uint64_t hours = seconds / 3600;
    const uint64_t minutes = (seconds % 3600) / 60;
    const uint64_t secs = seconds % 60;
    if (days > 0) {
        ht::win::fmt_a(buf, buf_size, "%I64ud %02I64u:%02I64u:%02I64u",
                      static_cast<unsigned long long>(days),
                      static_cast<unsigned long long>(hours),
                      static_cast<unsigned long long>(minutes),
                      static_cast<unsigned long long>(secs));
    } else {
        ht::win::fmt_a(buf, buf_size, "%02I64u:%02I64u:%02I64u",
                      static_cast<unsigned long long>(hours),
                      static_cast<unsigned long long>(minutes),
                      static_cast<unsigned long long>(secs));
    }
}

} // namespace ht::core
