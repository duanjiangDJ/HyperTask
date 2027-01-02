#pragma once
// Semantic Fluent 2 + GitHub Catppuccin theme system for HyperTask.
// Pure lightweight RGBA color types (zero Direct2D/DirectWrite dependency):
//   - GitHub: catppuccin/palette (MIT) via generated_catppuccin.hpp
//   - GitHub: microsoft/microsoft-ui-xaml (MIT) Fluent 2 WinUI 3 dark/light elevation tokens
//   - Windows 11 DWM Immersive Dark Mode & Rounded Corners APIs

#include <windows.h>

#include <algorithm>
#include <cstdint>

namespace ht::theme {

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    [[nodiscard]] constexpr uint8_t r8() const noexcept {
        const float v = r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
        return static_cast<uint8_t>(v * 255.0f + 0.5f);
    }
    [[nodiscard]] constexpr uint8_t g8() const noexcept {
        const float v = g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
        return static_cast<uint8_t>(v * 255.0f + 0.5f);
    }
    [[nodiscard]] constexpr uint8_t b8() const noexcept {
        const float v = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
        return static_cast<uint8_t>(v * 255.0f + 0.5f);
    }
    [[nodiscard]] constexpr uint8_t a8() const noexcept {
        const float v = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
        return static_cast<uint8_t>(v * 255.0f + 0.5f);
    }

    [[nodiscard]] constexpr COLORREF to_colorref() const noexcept {
        return RGB(r8(), g8(), b8());
    }

    [[nodiscard]] constexpr uint32_t to_argb() const noexcept {
        return (static_cast<uint32_t>(a8()) << 24) |
               (static_cast<uint32_t>(r8()) << 16) |
               (static_cast<uint32_t>(g8()) << 8) |
               static_cast<uint32_t>(b8());
    }
};

enum class ThemeId : uint8_t {
    CatppuccinMocha = 0,     // Default: GitHub Catppuccin Mocha + Fluent elevation
    FluentDarkMica = 1,      // Windows 11 Fluent 2 Dark
    CatppuccinMacchiato = 2, // GitHub Catppuccin Macchiato
    CatppuccinLatte = 3,     // GitHub Catppuccin Latte (Light)
    FluentLightMica = 4,     // Windows 11 Fluent 2 Light
    Count
};

struct SemanticTheme {
    ThemeId id;
    const wchar_t* display_name;
    const char* source_credit;
    bool is_dark;
    bool use_mica_backdrop;

    // Surface hierarchy
    Color window_bg;         // Root canvas
    Color rail_bg;           // Left navigation rail & unified titlebar
    Color surface_card;      // Elevated card / table panel
    Color surface_elevated;  // Toolbar / inspector / hovered card
    Color surface_subtle;    // Zebra row / subtle fill
    Color surface_hover;     // Row / button hover
    Color surface_selected;  // Selected row / active nav pill bg
    Color input_bg;          // Search box background
    Color border_subtle;     // 1px hairline border
    Color border_strong;     // Focused / active border

    // Typography
    Color text_primary;
    Color text_secondary;
    Color text_muted;
    Color text_on_accent;

    // Semantic accents & chart channels
    Color accent;            // Primary brand / active pill / selection
    Color accent_hover;
    Color cpu_color;         // CPU chart & gauge
    Color cpu_kernel_color;  // Kernel CPU overlay
    Color mem_color;         // Memory chart & gauge
    Color disk_color;        // Disk I/O chart & gauge
    Color net_color;         // Network chart & gauge
    Color gpu_color;         // GPU chart & gauge
    Color npu_color;         // NPU chart & gauge

    // Status & heat levels
    Color ok;
    Color warn;
    Color danger;
    Color suspended;
};

[[nodiscard]] const SemanticTheme& get_theme(ThemeId id) noexcept;
[[nodiscard]] ThemeId next_theme(ThemeId id) noexcept;

// Applies Windows 11 DWM immersive dark mode, rounded corners, and 1px frame shadow extension.
void apply_window_backdrop(HWND hwnd, const SemanticTheme& theme) noexcept;

[[nodiscard]] constexpr Color with_alpha(Color c, float a) noexcept {
    c.a = a;
    return c;
}

[[nodiscard]] constexpr Color lerp_color(Color a, Color b, float t) noexcept {
    return Color{
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t,
    };
}

[[nodiscard]] inline SemanticTheme lerp_theme(const SemanticTheme& a, const SemanticTheme& b, float t) noexcept {
    SemanticTheme out = (t >= 0.5f) ? b : a;
    out.window_bg = lerp_color(a.window_bg, b.window_bg, t);
    out.rail_bg = lerp_color(a.rail_bg, b.rail_bg, t);
    out.surface_card = lerp_color(a.surface_card, b.surface_card, t);
    out.surface_elevated = lerp_color(a.surface_elevated, b.surface_elevated, t);
    out.surface_subtle = lerp_color(a.surface_subtle, b.surface_subtle, t);
    out.surface_hover = lerp_color(a.surface_hover, b.surface_hover, t);
    out.surface_selected = lerp_color(a.surface_selected, b.surface_selected, t);
    out.input_bg = lerp_color(a.input_bg, b.input_bg, t);
    out.border_subtle = lerp_color(a.border_subtle, b.border_subtle, t);
    out.border_strong = lerp_color(a.border_strong, b.border_strong, t);
    out.text_primary = lerp_color(a.text_primary, b.text_primary, t);
    out.text_secondary = lerp_color(a.text_secondary, b.text_secondary, t);
    out.text_muted = lerp_color(a.text_muted, b.text_muted, t);
    out.text_on_accent = lerp_color(a.text_on_accent, b.text_on_accent, t);
    out.accent = lerp_color(a.accent, b.accent, t);
    out.accent_hover = lerp_color(a.accent_hover, b.accent_hover, t);
    out.cpu_color = lerp_color(a.cpu_color, b.cpu_color, t);
    out.cpu_kernel_color = lerp_color(a.cpu_kernel_color, b.cpu_kernel_color, t);
    out.mem_color = lerp_color(a.mem_color, b.mem_color, t);
    out.disk_color = lerp_color(a.disk_color, b.disk_color, t);
    out.net_color = lerp_color(a.net_color, b.net_color, t);
    out.gpu_color = lerp_color(a.gpu_color, b.gpu_color, t);
    out.npu_color = lerp_color(a.npu_color, b.npu_color, t);
    out.ok = lerp_color(a.ok, b.ok, t);
    out.warn = lerp_color(a.warn, b.warn, t);
    out.danger = lerp_color(a.danger, b.danger, t);
    out.suspended = lerp_color(a.suspended, b.suspended, t);
    return out;
}

[[nodiscard]] constexpr Color blend_over(Color fg, Color bg) noexcept {
    const float fa = fg.a < 0.0f ? 0.0f : (fg.a > 1.0f ? 1.0f : fg.a);
    const float ba = bg.a < 0.0f ? 0.0f : (bg.a > 1.0f ? 1.0f : bg.a);
    const float out_a = fa + ba * (1.0f - fa);
    if (out_a <= 1e-5f) return Color{0.0f, 0.0f, 0.0f, 0.0f};
    const float inv = (1.0f - fa) * ba;
    return Color{
        (fg.r * fa + bg.r * inv) / out_a,
        (fg.g * fa + bg.g * inv) / out_a,
        (fg.b * fa + bg.b * inv) / out_a,
        out_a,
    };
}

} // namespace ht::theme
