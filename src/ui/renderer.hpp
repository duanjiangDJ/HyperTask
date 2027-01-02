#pragma once
// 100% Pure Win32 GDI ClearType + Pre-baked Lucide Mask + GradientFill Chart Renderer.
// ZERO Direct2D, ZERO DirectWrite, ZERO DXGI, ZERO GDI+ (gdiplus.dll never loaded!):
//   - Device-compatible DDB backbuffer (CreateCompatibleBitmap), released when minimized
//   - Pure Win32 GDI ExtTextOutW/DrawTextW ClearType + DC_BRUSH/RoundRect
//   - Compile-time 24x24 SDF anti-aliased Lucide icon masks (.rdata) blitted via AlphaBlend
//   - Native msimg32 GradientFill + PolygonRgn clip for smooth vertical-gradient telemetry charts

#include "../core/types.hpp"
#include "../theme/generated_lucide.hpp"
#include "../theme/theme.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ht::ui {

struct RectF {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    [[nodiscard]] constexpr float width() const noexcept { return right - left; }
    [[nodiscard]] constexpr float height() const noexcept { return bottom - top; }
};

[[nodiscard]] constexpr RectF make_rect(float l, float t, float r, float b) noexcept {
    return RectF{l, t, r, b};
}

enum class FontStyle : uint8_t {
    Title = 0,
    Heading = 1,
    Body = 2,
    BodyMedium = 3,
    Small = 4,
    SmallBold = 5,
    Mono = 6,
    MonoSmall = 7,
    HeroMetric = 8,
    HeroCompact = 9,
    Count
};

enum class TextAlign : uint8_t {
    Left = 0,
    Center = 1,
    Right = 2,
};

class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(HWND hwnd);
    void resize(uint32_t width_px, uint32_t height_px);
    void discard_device_resources();

    bool begin_draw(const theme::SemanticTheme& t);
    bool begin_animation_frame();
    bool end_draw(HDC target_hdc, bool force_gdi_present = false);
    bool end_animation_frame(HDC target_hdc, RectF content_rect, bool full_present = false);

    // Smooth VSync constant-speed scrolling graphs + lazy Direct2D hardware GPU path with auto CPU GDI fallback
    void set_smooth_graph_state(bool enabled, float scroll_frac, uint64_t sample_seq) noexcept;
    void set_gpu_graphs_wanted(bool want_gpu, bool release_now = false) noexcept;
    void mark_gpu_base_dirty() noexcept { gpu_base_dirty_ = true; }
    void release_gpu_resources() noexcept;
    [[nodiscard]] bool is_gpu_active() const noexcept { return gpu_active_; }
    [[nodiscard]] bool is_gpu_available() const noexcept { return gpu_available_; }
    [[nodiscard]] bool is_gpu_probed() const noexcept { return gpu_probed_; }
    [[nodiscard]] bool would_use_gpu_present(bool want_gpu) const noexcept { return want_gpu && (!gpu_probed_ || gpu_available_); }
    [[nodiscard]] bool can_fast_smooth_present() const noexcept;
    bool present_smooth_charts_only(float new_frac, HDC target_hdc);

    [[nodiscard]] float width() const noexcept { return width_dip_; }
    [[nodiscard]] float height() const noexcept { return height_dip_; }
    [[nodiscard]] float dpi_scale() const noexcept { return dpi_scale_; }
    [[nodiscard]] double last_frame_us() const noexcept { return last_frame_us_; }

    void push_clip(RectF rect);
    void pop_clip();

    void fill_rect(RectF rect, theme::Color color);
    void fill_rounded_rect(RectF rect, float radius, theme::Color color);
    void stroke_rounded_rect(RectF rect, float radius, theme::Color color, float stroke = 1.0f);
    void draw_line(float x1, float y1, float x2, float y2, theme::Color color, float stroke = 1.0f);

    void draw_card(RectF rect, const theme::SemanticTheme& t, float radius = 8.0f, bool elevated = false);
    void draw_pill(RectF rect, std::wstring_view text, theme::Color bg, theme::Color fg, FontStyle font = FontStyle::SmallBold);
    void draw_bar(RectF rect, float ratio, theme::Color track, theme::Color fill, float radius = 3.0f);
    void draw_chevron(RectF rect, bool expanded, theme::Color color, float stroke = 1.9f);
    void draw_chevron_p(RectF rect, float expand_p, theme::Color color, float stroke = 1.9f);
    void draw_toggle_switch(RectF rect, bool on, bool hovered, bool pressed, const theme::SemanticTheme& t);

    [[nodiscard]] float measure_text_width(std::wstring_view text, FontStyle style);
    void draw_text(std::wstring_view text, RectF rect, theme::Color color,
                   FontStyle style = FontStyle::Body, TextAlign align = TextAlign::Left, bool vertical_center = true);
    void draw_text_utf8(std::string_view text, RectF rect, theme::Color color,
                        FontStyle style = FontStyle::Body, TextAlign align = TextAlign::Left, bool vertical_center = true);

    void draw_icon(theme::lucide::IconId icon, RectF rect, theme::Color color, float stroke_width = 1.75f);
    void draw_hicon(HICON hicon, RectF rect);

    enum class ChartValueUnit : uint8_t {
        Percent = 0,
        MemoryGb = 1,
        DiskBytesPerSec = 2,
        NetBitsPerSec = 3,
    };

    struct ChartHoverSpec {
        float mouse_x = -1.0f;
        float mouse_y = -1.0f;
        float tick_sec = 1.0f;
        ChartValueUnit unit = ChartValueUnit::Percent;
        float unit_scale = 1.0f; // e.g., total_ram_gb for MemoryGb
        const wchar_t* primary_prefix = nullptr;
        const wchar_t* secondary_prefix = nullptr;
    };

    void draw_area_chart(
        RectF rect,
        const core::RingBuffer<float, core::kHistoryCapacity>& primary,
        const core::RingBuffer<float, core::kHistoryCapacity>* secondary,
        float max_value,
        theme::Color line_color,
        theme::Color secondary_color,
        const theme::SemanticTheme& t,
        bool show_grid = true,
        std::wstring_view y_max_label = L"",
        bool show_axis_labels = false,
        const ChartHoverSpec* hover = nullptr);

    void draw_sparkline(
        RectF rect,
        const core::RingBuffer<float, core::kHistoryCapacity>& series,
        float max_value,
        theme::Color color);

    void draw_mini_core_graph(
        RectF rect,
        const core::RingBuffer<float, 60>& series,
        theme::Color line_color,
        const theme::SemanticTheme& t,
        const ChartHoverSpec* hover = nullptr);

    // Zero-idle-cost simultaneous crossfade + subtle directional slide compositor:
    //   - Main backbuffer stays GPU DDB (0 extra idle RAM!)
    //   - Transition buffers use VirtualAlloc + single ephemeral DIBSection ONLY during the 240-260ms flight
    //   - Runtime CPUID AVX2 dispatch (8 px/iter) with 100% compatible x86-64 SWAR fallback
    //   - VirtualFree(MEM_RELEASE) returns 100.0% of physical RAM to Windows immediately on completion!
    bool capture_transition_from(RectF region);
    bool capture_transition_to(RectF region);
    void capture_transition_rail_strip(RectF strip_rect);
    void restore_transition_rail_strip();
    void composite_page_transition(RectF region, float eased_p, int direction, const theme::SemanticTheme& t, bool is_final = false);
    void release_transition_buffers();
    [[nodiscard]] bool has_transition_buffers() const noexcept { return trans_from_bits_ != nullptr && trans_to_bits_ != nullptr && trans_mix_dc_ != nullptr; }
    [[nodiscard]] RectF transition_region() const noexcept { return trans_region_dip_; }

    // Exact Newton-Raphson CSS cubic-bezier(x1, y1, x2, y2) solver (~20 ns)
    [[nodiscard]] static float eval_cubic_bezier(float x1, float y1, float x2, float y2, float t) noexcept;

private:
    struct SmoothChartCmd {
        RECT px_bounds{};
        float px_l = 0.0f;
        float px_t = 0.0f;
        float px_r = 0.0f;
        float px_b = 0.0f;
        theme::Color plot_bg{};
        theme::Color grid_color{};
        theme::Color border_color{};
        theme::Color top_grad{};
        theme::Color bot_grad{};
        theme::Color line_color{};
        theme::Color secondary_color{};
        float stroke_px = 1.5f;
        float sec_stroke_px = 1.25f;
        uint16_t visible_intervals = 58;
        uint16_t count = 0;
        uint16_t sec_count = 0;
        uint8_t flags = 0; // bit0=show_grid, bit1=is_sparkline, bit2=is_mini_core, bit3=has_secondary, bit4=has_tooltip
        float norm_vals[core::kHistoryCapacity]{};
        float sec_norm_vals[core::kHistoryCapacity]{};
        RECT tooltip_px{};
    };

    struct CachedChartGeo {
        void* area_geo = nullptr;
        void* line_geo = nullptr;
        void* sec_geo = nullptr;
        float step_x = 0.0f;
    };

    bool ensure_device_resources();
    bool ensure_gpu_target();
    void clear_cached_chart_geos() noexcept;
    void render_chart_cmd_cpu(const SmoothChartCmd& cmd, float frac);
    void render_chart_cmd_gpu(size_t cmd_idx, const SmoothChartCmd& cmd, float frac);
    bool present_gpu_frame(float frac, bool upload_base_gdi);
    void create_fonts();
    void destroy_fonts();
    void fill_gradient_polygon(const POINT* pts, int count, RECT bounds, theme::Color top_col, theme::Color bot_col);

    [[nodiscard]] int px(float dip) const noexcept;

    HWND hwnd_ = nullptr;

    HDC mem_dc_ = nullptr;
    HBITMAP compat_bmp_ = nullptr;
    HBITMAP old_bmp_ = nullptr;
    uint32_t buf_w_px_ = 0;
    uint32_t buf_h_px_ = 0;

    HDC alpha_dc_ = nullptr;
    HBITMAP alpha_bmp_ = nullptr;
    HBITMAP alpha_old_bmp_ = nullptr;
    uint32_t* alpha_pixel_ = nullptr;

    HDC icon_dc_ = nullptr;
    HBITMAP icon_bmp_ = nullptr;
    HBITMAP icon_old_bmp_ = nullptr;
    uint32_t* icon_pixels_ = nullptr;

    // Ephemeral transition buffers (0 bytes when idle; VirtualFree'd immediately on transition end!)
    uint32_t* trans_from_bits_ = nullptr;
    uint32_t* trans_to_bits_ = nullptr;
    HDC trans_mix_dc_ = nullptr;
    HBITMAP trans_mix_bmp_ = nullptr;
    HBITMAP trans_mix_old_ = nullptr;
    uint32_t* trans_mix_bits_ = nullptr;
    int trans_x_px_ = 0;
    int trans_y_px_ = 0;
    int trans_w_px_ = 0;
    int trans_h_px_ = 0;
    RectF trans_region_dip_{};
    HDC trans_rail_dc_ = nullptr;
    HBITMAP trans_rail_bmp_ = nullptr;
    HBITMAP trans_rail_old_ = nullptr;
    int rail_strip_x_ = 0;
    int rail_strip_y_ = 0;
    int rail_strip_w_ = 0;
    int rail_strip_h_ = 0;
    bool cpu_has_avx2_ = false;

    HFONT fonts_[static_cast<size_t>(FontStyle::Count)]{};
    int font_heights_[static_cast<size_t>(FontStyle::Count)]{};
    int font_avg_w_[static_cast<size_t>(FontStyle::Count)]{};
    float fonts_dpi_ = 0.0f;

    static constexpr int kMaxClipDepth = 16;
    int clip_saved_dc_[kMaxClipDepth]{};
    int clip_depth_ = 0;

    theme::Color current_bg_{0.12f, 0.12f, 0.14f, 1.0f};
    theme::Color current_card_bg_{0.17f, 0.17f, 0.17f, 1.0f};
    float width_dip_ = 1280.0f;
    float height_dip_ = 800.0f;
    float dpi_scale_ = 1.0f;
    int64_t frame_start_qpc_ = 0;
    double qpc_freq_us_ = 1.0;
    double last_frame_us_ = 0.0;

    // Smooth VSync scrolling & lazy GPU Direct2D hardware state (0 bytes & 0 DLLs when unused!)
    bool smooth_graphs_enabled_ = true;
    float smooth_scroll_frac_ = 0.0f;
    uint64_t smooth_seq_ = 0;
    bool want_gpu_ = false;
    bool gpu_probed_ = false;
    bool gpu_available_ = false;
    bool gpu_active_ = false;
    bool gpu_frame_active_ = false;
    bool gpu_base_dirty_ = true;
    void* d2d_factory_ = nullptr;
    void* d2d_rt_ = nullptr;
    void* d2d_gdi_interop_ = nullptr;
    void* d2d_brush_ = nullptr;
    void* d2d_dash_style_ = nullptr;
    void* d2d_grad_brush_ = nullptr;
    uint32_t d2d_grad_top_key_ = 0;
    uint32_t d2d_grad_bot_key_ = 0;
    float d2d_grad_t_ = 0.0f;
    float d2d_grad_b_ = 0.0f;
    float last_spark_frac_ = -1.0f;
    float last_presented_frac_ = -1.0f;
    uint32_t gpu_w_px_ = 0;
    uint32_t gpu_h_px_ = 0;
    std::vector<SmoothChartCmd> smooth_charts_;
    std::vector<CachedChartGeo> d2d_chart_geos_;
};

} // namespace ht::ui
