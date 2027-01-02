#pragma once

#include "../core/system_info.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ht::ui {

struct SettingsScroll {
    enum Section { General, Appearance, Performance, Shortcuts, Tools, Admin, Count };
    std::array<float, Count> top{};
    int target = -1;
    float from = 0;
    double started = 0;

    void jump(int section, float offset, double now) {
        target = section;
        from = offset;
        started = now;
    }

    float advance(float limit, double now, bool animate) {
        const float end = std::clamp(top[target] - 4.0f, 0.0f, limit);
        const float duration = std::clamp(210.0f + std::fabs(end - from) * 0.12f, 210.0f, 320.0f);
        const float x = static_cast<float>(now - started) / duration;
        if (!animate || x >= 1.0f || std::fabs(end - from) < 0.75f) {
            target = -1;
            return end;
        }
        if (x <= 0.0f) return from;
        // Strong quartic ease-out (matches cubic-bezier(0.23, 1, 0.32, 1) without root finding)
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        return from + (end - from) * e;
    }

    int active(float offset) const {
        if (target >= 0) return target;
        int current = General;
        while (current + 1 < Count && top[current + 1] <= offset + 6.0f) ++current;
        return current;
    }
};

enum class RailMetric : uint32_t { Cpu, Memory, Npu, Gpu = 0x100, Disk = 0x200 };

inline float rail_percent(uint32_t id, const core::SystemTelemetry& sys, const core::HardwareSpecs& hw) {
    if (id == uint32_t(RailMetric::Cpu)) return sys.total_cpu_percent;
    if (id == uint32_t(RailMetric::Memory)) return sys.mem_total_bytes ? sys.mem_load_percent : -1;
    if (id == uint32_t(RailMetric::Npu)) return hw.npu.available && !hw.npu.util_history.empty() ? hw.npu.util_percent : -1;
    for (const auto& gpu : hw.gpus)
        if (id == uint32_t(RailMetric::Gpu) + gpu.gpu_index && gpu.available && !gpu.util_history.empty()) return gpu.util_overall;
    for (const auto& disk : hw.disks)
        if (id == uint32_t(RailMetric::Disk) + disk.disk_index && disk.has_ioctl_rates && !disk.active_history.empty()) return disk.active_percent;
    return -1;
}

} // namespace ht::ui
