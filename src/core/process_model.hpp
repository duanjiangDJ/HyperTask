#pragma once
// HyperTask core: ultra-fast, allocation-free-after-warmup process filtering / sorting / tree model.
//
// Consumes a SystemSnapshot (produced by NtEngine) + ProcessQuery and produces a flat
// vector<DisplayRow> that the TUI can render directly with virtual scrolling (O(1) row access).
//
// Design notes:
//  * Flat mode: filter (ASCII case-insensitive substring on name + numeric PID prefix match)
//    then sort the reused index vector, then emit rows.
//  * Tree mode: O(N) parent linking via an open-addressing pid -> record index table,
//    PID-reuse / cycle safe via strict (create_time_100ns, pid) ordering, bottom-up
//    subtree CPU/RAM aggregation, per-parent child sorting, iterative DFS (no recursion).
//  * All scratch storage is retained between ticks: zero heap allocations after warmup.
//  * last_update_us_ is measured with QueryPerformanceCounter.

#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ht::core {

class ProcessModel {
public:
    ProcessModel();

    // Rebuilds flat or tree DisplayRow view from snapshot + query using reused internal buffers.
    void update(const SystemSnapshot& snap, const ProcessQuery& query);

    [[nodiscard]] const std::vector<DisplayRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] size_t row_count() const noexcept { return rows_.size(); }
    [[nodiscard]] double last_update_us() const noexcept { return last_update_us_; }

    // Tree collapse/expand state (pid based, survives snapshot rebuilds).
    void toggle_collapse(uint32_t pid);
    void collapse_all(const SystemSnapshot& snap);
    void expand_all();
    [[nodiscard]] bool is_collapsed(uint32_t pid) const noexcept;

    // Fast allocation-free human-readable formatters (e.g. "128.4 MB", "14.2 MB/s", "3d 04:12:09")
    static void format_bytes(uint64_t bytes, char* buf, size_t buf_size) noexcept;
    static void format_rate(uint64_t bps, char* buf, size_t buf_size) noexcept;
    static void format_uptime(uint64_t seconds, char* buf, size_t buf_size) noexcept;

private:
    std::vector<DisplayRow> rows_;
    std::vector<uint32_t> filtered_indices_;
    // Reusable scratch vectors for O(N) tree construction (CSR adjacency + DFS stack + subtree sums)
    std::vector<int32_t> head_child_;
    std::vector<int32_t> next_sibling_;
    std::vector<int32_t> parent_idx_;
    std::vector<uint16_t> child_counts_;
    std::vector<float> subtree_cpu_;
    std::vector<uint64_t> subtree_mem_;
    std::vector<uint8_t> keep_mask_;
    std::vector<uint32_t> scratch_children_;
    std::vector<std::pair<uint32_t, int32_t>> pid_slot_map_; // open-addressing hash table (pid -> record index)
    std::unordered_set<uint32_t> collapsed_pids_;
    double last_update_us_ = 0.0;
    // Iterative pre-order DFS stack (node record index, depth). Kept capacity-reserved so the
    // traversal itself never allocates; prevents call-stack recursion on deep process chains.
    std::vector<std::pair<uint32_t, uint16_t>> dfs_stack_;
};

} // namespace ht::core
