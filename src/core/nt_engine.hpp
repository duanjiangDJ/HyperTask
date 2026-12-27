#pragma once
// Lean, zero-allocation Windows NT telemetry engine for HyperTask.
// Uses dual-tier NtQuerySystemInformation (Class 252 fast path + Class 5 deep metrics)
// with compact reused buffers and O(1) generation-stamped FlatPidMap.

#include "types.hpp"

#include <cstdint>
#include <memory>

namespace ht::core {

class NtEngine {
public:
    NtEngine();
    ~NtEngine();
    NtEngine(const NtEngine&) = delete;
    NtEngine& operator=(const NtEngine&) = delete;

    // Samples full deep system + per-process telemetry (Class 5 + per-core + RAM + cached NICs).
    bool sample(SystemSnapshot& out, bool skip_net = false) noexcept;

    // Tier-1 fast tick (Class 252 + per-core CPU + RAM + cached NICs) retaining cached per-PID counters.
    bool sample_fast_tick(SystemSnapshot& out) noexcept;

    // Steady-state hybrid tick: deep Class 5 every 3rd tick, ultra-light Class 252 in between.
    bool sample_hybrid(SystemSnapshot& out, bool skip_net = false) noexcept;

    // Minimal system-only tick when window is minimized or only Performance hardware stats are needed.
    bool sample_system_only(SystemSnapshot& out, bool skip_net = false) noexcept;

    // Resets rolling telemetry baselines (e.g. after sleep/hibernation or long suspend gaps).
    void reset_baselines() noexcept;

    // Tracks/untracks EcoQoS Efficiency Mode PIDs so status column reflects real EcoQoS immediately.
    void mark_efficiency_pid(uint32_t pid, bool enabled) noexcept;

    [[nodiscard]] uint32_t logical_cores() const noexcept;

    // Advises Windows to trim cold startup pages from our own process working set.
    static void trim_self_working_set() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ht::core
