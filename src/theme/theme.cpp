#include "theme.hpp"
#include "generated_catppuccin.hpp"

#include <dwmapi.h>

namespace ht::theme {
namespace {

constexpr Color from_rgb(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return Color{
        static_cast<float>(r) / 255.0f,
        static_cast<float>(g) / 255.0f,
        static_cast<float>(b) / 255.0f,
        a,
    };
}

constexpr Color from_ctp(catppuccin::Rgb c, float a = 1.0f) noexcept {
    return from_rgb(c.r, c.g, c.b, a);
}

constexpr SemanticTheme make_catppuccin_theme(
    ThemeId id,
    const wchar_t* name,
    const catppuccin::FlavorPalette& p) noexcept {
    SemanticTheme t{};
    t.id = id;
    t.display_name = name;
    t.source_credit = "GitHub: catppuccin/palette (MIT)";
    t.is_dark = p.is_dark;
    t.use_mica_backdrop = false;

    t.window_bg = from_ctp(p.crust);
    t.rail_bg = from_ctp(p.mantle);
    t.surface_card = from_ctp(p.base);
    t.surface_elevated = from_ctp(p.surface0);
    t.surface_subtle = from_ctp(p.mantle, p.is_dark ? 0.65f : 0.72f);
    t.surface_hover = from_ctp(p.surface0, p.is_dark ? 0.80f : 0.75f);
    t.surface_selected = from_ctp(p.blue, p.is_dark ? 0.22f : 0.16f);
    t.input_bg = from_ctp(p.base);
    t.border_subtle = from_ctp(p.surface1, p.is_dark ? 0.70f : 0.85f);
    t.border_strong = from_ctp(p.blue, 0.88f);

    t.text_primary = from_ctp(p.text);
    t.text_secondary = from_ctp(p.subtext1);
    t.text_muted = from_ctp(p.overlay2);
    t.text_on_accent = p.is_dark ? from_ctp(p.crust) : from_rgb(255, 255, 255);

    t.accent = from_ctp(p.blue);
    t.accent_hover = from_ctp(p.sapphire);
    t.cpu_color = from_ctp(p.blue);
    t.cpu_kernel_color = from_ctp(p.red);
    t.mem_color = from_ctp(p.mauve);
    t.disk_color = from_ctp(p.green);
    t.net_color = from_ctp(p.peach);
    t.gpu_color = from_ctp(p.sapphire);
    t.npu_color = from_ctp(p.teal);

    t.ok = from_ctp(p.green);
    t.warn = from_ctp(p.yellow);
    t.danger = from_ctp(p.red);
    t.suspended = from_ctp(p.sky);
    return t;
}

constexpr SemanticTheme make_fluent_dark_mica() noexcept {
    // Tokens sourced from microsoft/microsoft-ui-xaml Dark.xaml (WinUI 3 / Fluent 2)
    SemanticTheme t{};
    t.id = ThemeId::FluentDarkMica;
    t.display_name = L"Fluent 11 Dark";
    t.source_credit = "GitHub: microsoft/microsoft-ui-xaml (MIT)";
    t.is_dark = true;
    t.use_mica_backdrop = true;

    t.window_bg = from_rgb(0x20, 0x20, 0x20);
    t.rail_bg = from_rgb(0x1C, 0x1C, 0x1C);
    t.surface_card = from_rgb(0x2B, 0x2B, 0x2B);
    t.surface_elevated = from_rgb(0x33, 0x33, 0x33);
    t.surface_subtle = from_rgb(0x25, 0x25, 0x25, 0.85f);
    t.surface_hover = from_rgb(0x3A, 0x3A, 0x3A, 0.92f);
    t.surface_selected = from_rgb(0x60, 0xCD, 0xFF, 0.16f);
    t.input_bg = from_rgb(0x26, 0x26, 0x26);
    t.border_subtle = from_rgb(0xFF, 0xFF, 0xFF, 0.09f);
    t.border_strong = from_rgb(0x60, 0xCD, 0xFF, 0.90f);

    t.text_primary = from_rgb(0xFF, 0xFF, 0xFF);
    t.text_secondary = from_rgb(0xCE, 0xCE, 0xCE);
    t.text_muted = from_rgb(0x9A, 0x9A, 0x9A);
    t.text_on_accent = from_rgb(0x00, 0x00, 0x00);

    t.accent = from_rgb(0x60, 0xCD, 0xFF);
    t.accent_hover = from_rgb(0x78, 0xD6, 0xFF);
    t.cpu_color = from_rgb(0x60, 0xCD, 0xFF);
    t.cpu_kernel_color = from_rgb(0xFF, 0x7A, 0x90);
    t.mem_color = from_rgb(0xC2, 0x8B, 0xFF);
    t.disk_color = from_rgb(0x6C, 0xCB, 0x5F);
    t.net_color = from_rgb(0xFC, 0xE1, 0x00);
    t.gpu_color = from_rgb(0x4C, 0xC2, 0xFF);
    t.npu_color = from_rgb(0x4E, 0xDF, 0xC3);

    t.ok = from_rgb(0x6C, 0xCB, 0x5F);
    t.warn = from_rgb(0xFC, 0xE1, 0x00);
    t.danger = from_rgb(0xFF, 0x99, 0xA4);
    t.suspended = from_rgb(0x7A, 0xC1, 0xFF);
    return t;
}

constexpr SemanticTheme make_fluent_light_mica() noexcept {
    // Tokens sourced from microsoft/microsoft-ui-xaml Light.xaml (WinUI 3 / Fluent 2)
    SemanticTheme t{};
    t.id = ThemeId::FluentLightMica;
    t.display_name = L"Fluent 11 Light";
    t.source_credit = "GitHub: microsoft/microsoft-ui-xaml (MIT)";
    t.is_dark = false;
    t.use_mica_backdrop = true;

    t.window_bg = from_rgb(0xF3, 0xF3, 0xF3);
    t.rail_bg = from_rgb(0xEC, 0xEC, 0xEC);
    t.surface_card = from_rgb(0xFF, 0xFF, 0xFF);
    t.surface_elevated = from_rgb(0xF9, 0xF9, 0xF9);
    t.surface_subtle = from_rgb(0xF5, 0xF6, 0xF8, 0.92f);
    t.surface_hover = from_rgb(0x00, 0x00, 0x00, 0.05f);
    t.surface_selected = from_rgb(0x00, 0x67, 0xC0, 0.12f);
    t.input_bg = from_rgb(0xFF, 0xFF, 0xFF);
    t.border_subtle = from_rgb(0x00, 0x00, 0x00, 0.09f);
    t.border_strong = from_rgb(0x00, 0x67, 0xC0, 0.90f);

    t.text_primary = from_rgb(0x1A, 0x1A, 0x1A);
    t.text_secondary = from_rgb(0x4A, 0x4A, 0x4A);
    t.text_muted = from_rgb(0x73, 0x73, 0x73);
    t.text_on_accent = from_rgb(0xFF, 0xFF, 0xFF);

    t.accent = from_rgb(0x00, 0x67, 0xC0);
    t.accent_hover = from_rgb(0x19, 0x75, 0xC5);
    t.cpu_color = from_rgb(0x00, 0x67, 0xC0);
    t.cpu_kernel_color = from_rgb(0xC4, 0x2B, 0x1C);
    t.mem_color = from_rgb(0x7B, 0x2C, 0xBF);
    t.disk_color = from_rgb(0x0F, 0x7B, 0x0F);
    t.net_color = from_rgb(0xB8, 0x5D, 0x00);
    t.gpu_color = from_rgb(0x00, 0x78, 0xD4);
    t.npu_color = from_rgb(0x00, 0x82, 0x72);

    t.ok = from_rgb(0x0F, 0x7B, 0x0F);
    t.warn = from_rgb(0x9D, 0x5D, 0x00);
    t.danger = from_rgb(0xC4, 0x2B, 0x1C);
    t.suspended = from_rgb(0x00, 0x67, 0xC0);
    return t;
}

const SemanticTheme kThemes[static_cast<size_t>(ThemeId::Count)] = {
    make_catppuccin_theme(ThemeId::CatppuccinMocha, L"Catppuccin Mocha", catppuccin::kMocha),
    make_fluent_dark_mica(),
    make_catppuccin_theme(ThemeId::CatppuccinMacchiato, L"Catppuccin Macchiato", catppuccin::kMacchiato),
    make_catppuccin_theme(ThemeId::CatppuccinLatte, L"Catppuccin Latte", catppuccin::kLatte),
    make_fluent_light_mica(),
};

} // namespace

const SemanticTheme& get_theme(ThemeId id) noexcept {
    const auto idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ThemeId::Count)) {
        return kThemes[0];
    }
    return kThemes[idx];
}

ThemeId next_theme(ThemeId id) noexcept {
    const auto next = (static_cast<size_t>(id) + 1) % static_cast<size_t>(ThemeId::Count);
    return static_cast<ThemeId>(next);
}

void apply_window_backdrop(HWND hwnd, const SemanticTheme& theme) noexcept {
    if (!hwnd) return;

    // DWMWA_USE_IMMERSIVE_DARK_MODE = 20
    const BOOL dark = theme.is_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

    // DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND = 2
    const DWORD corner = 2;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    // Preserve native Windows 11 drop shadow & rounded corners when extending client area into titlebar
    const MARGINS shadow{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &shadow);
}

} // namespace ht::theme
