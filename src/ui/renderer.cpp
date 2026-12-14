#include "renderer.hpp"
#include "../core/win_compat.hpp"

#include <cpuid.h>
#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ht::ui {
namespace {

inline void blend_row_swar(uint32_t* __restrict dst, const uint32_t* __restrict s0,
                           const uint32_t* __restrict s1, int w, uint32_t a, uint32_t ia) noexcept {
    for (int x = 0; x < w; ++x) {
        const uint32_t p0 = s0[x];
        const uint32_t p1 = s1[x];
        const uint32_t rb = (((p0 & 0x00FF00FFu) * ia + (p1 & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu;
        const uint32_t g  = (((p0 & 0x0000FF00u) * ia + (p1 & 0x0000FF00u) * a) >> 8) & 0x0000FF00u;
        dst[x] = rb | g;
    }
}

__attribute__((target("avx2")))
inline void blend_row_avx2(uint32_t* __restrict dst, const uint32_t* __restrict s0,
                           const uint32_t* __restrict s1, int w, uint32_t a, uint32_t ia) noexcept {
    const __m256i zero = _mm256_setzero_si256();
    const __m256i va = _mm256_set1_epi16(static_cast<short>(a));
    const __m256i via = _mm256_set1_epi16(static_cast<short>(ia));
    int x = 0;
    for (; x + 8 <= w; x += 8) {
        const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s0 + x));
        const __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s1 + x));
        const __m256i lo0 = _mm256_unpacklo_epi8(v0, zero);
        const __m256i hi0 = _mm256_unpackhi_epi8(v0, zero);
        const __m256i lo1 = _mm256_unpacklo_epi8(v1, zero);
        const __m256i hi1 = _mm256_unpackhi_epi8(v1, zero);
        const __m256i rlo = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(lo0, via), _mm256_mullo_epi16(lo1, va)), 8);
        const __m256i rhi = _mm256_srli_epi16(_mm256_add_epi16(_mm256_mullo_epi16(hi0, via), _mm256_mullo_epi16(hi1, va)), 8);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + x), _mm256_packus_epi16(rlo, rhi));
    }
    if (x < w) {
        blend_row_swar(dst + x, s0 + x, s1 + x, w - x, a, ia);
    }
}

inline void blend_row_const(uint32_t* __restrict dst, const uint32_t* __restrict src,
                            uint32_t bg_px, int w, uint32_t src_a, uint32_t bg_a) noexcept {
    const uint32_t bg_rb = (bg_px & 0x00FF00FFu) * bg_a;
    const uint32_t bg_g  = (bg_px & 0x0000FF00u) * bg_a;
    for (int x = 0; x < w; ++x) {
        const uint32_t p = src[x];
        const uint32_t rb = (((p & 0x00FF00FFu) * src_a + bg_rb) >> 8) & 0x00FF00FFu;
        const uint32_t g  = (((p & 0x0000FF00u) * src_a + bg_g)  >> 8) & 0x0000FF00u;
        dst[x] = rb | g;
    }
}

} // namespace

inline bool detect_avx2_support() noexcept {
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx)) return false;
    // Check OSXSAVE (ECX bit 27) & AVX (ECX bit 28)
    if ((ecx & ((1u << 27) | (1u << 28))) != ((1u << 27) | (1u << 28))) return false;
    unsigned int xcr0_lo = 0, xcr0_hi = 0;
    __asm__ volatile("xgetbv" : "=a"(xcr0_lo), "=d"(xcr0_hi) : "c"(0));
    if ((xcr0_lo & 0x6u) != 0x6u) return false;
    if (!__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) return false;
    return (ebx & (1u << 5)) != 0u;
}

Renderer::Renderer() {
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    qpc_freq_us_ = freq.QuadPart > 0 ? (static_cast<double>(freq.QuadPart) / 1'000'000.0) : 1.0;
    cpu_has_avx2_ = detect_avx2_support();
}

Renderer::~Renderer() {
    discard_device_resources();
    destroy_fonts();
}

bool Renderer::init(HWND hwnd) {
    hwnd_ = hwnd;
    return ensure_device_resources();
}

int Renderer::px(float dip) const noexcept {
    return static_cast<int>(std::lround(dip * dpi_scale_));
}

void Renderer::destroy_fonts() {
    for (auto& f : fonts_) {
        if (f) {
            DeleteObject(f);
            f = nullptr;
        }
    }
    fonts_dpi_ = 0.0f;
}

void Renderer::create_fonts() {
    if (std::fabs(fonts_dpi_ - dpi_scale_) < 0.01f && fonts_[0] != nullptr) {
        return;
    }
    destroy_fonts();

    struct Spec {
        FontStyle id;
        const wchar_t* family;
        int weight;
        float dip_size;
    };

    // Compact, crisp Windows 11 Segoe UI / YaHei UI typography (~30% more compact than wide Consolas)
    const Spec specs[] = {
        {FontStyle::Title, L"Microsoft YaHei UI", FW_SEMIBOLD, 18.0f},
        {FontStyle::Heading, L"Microsoft YaHei UI", FW_SEMIBOLD, 13.5f},
        {FontStyle::Body, L"Microsoft YaHei UI", FW_NORMAL, 12.0f},
        {FontStyle::BodyMedium, L"Microsoft YaHei UI", FW_SEMIBOLD, 12.0f},
        {FontStyle::Small, L"Microsoft YaHei UI", FW_NORMAL, 10.5f},
        {FontStyle::SmallBold, L"Microsoft YaHei UI", FW_SEMIBOLD, 10.5f},
        {FontStyle::Mono, L"Segoe UI", FW_NORMAL, 12.0f},
        {FontStyle::MonoSmall, L"Segoe UI", FW_NORMAL, 10.5f},
        {FontStyle::HeroMetric, L"Segoe UI", FW_SEMIBOLD, 18.5f},
        {FontStyle::HeroCompact, L"Segoe UI", FW_SEMIBOLD, 15.0f},
    };

    HDC screen_dc = hwnd_ ? GetDC(hwnd_) : nullptr;
    for (const auto& s : specs) {
        const int height_px = -std::max(8, static_cast<int>(std::lround(s.dip_size * dpi_scale_)));
        HFONT f = CreateFontW(
            height_px, 0, 0, 0, s.weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, s.family);
        const auto idx = static_cast<size_t>(s.id);
        fonts_[idx] = f;
        font_heights_[idx] = -height_px;
        font_avg_w_[idx] = std::max(5, (-height_px) / 2);
        if (screen_dc && f) {
            HGDIOBJ old = SelectObject(screen_dc, f);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(screen_dc, &tm)) {
                font_heights_[idx] = tm.tmHeight;
                font_avg_w_[idx] = std::max(4, static_cast<int>(tm.tmAveCharWidth));
            }
            SelectObject(screen_dc, old);
        }
    }
    if (screen_dc) ReleaseDC(hwnd_, screen_dc);
    fonts_dpi_ = dpi_scale_;
}

bool Renderer::ensure_device_resources() {
    if (!hwnd_) return false;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const uint32_t w = static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left));
    const uint32_t h = static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top));

    const UINT dpi = ht::win::get_dpi_for_window(hwnd_);
    dpi_scale_ = dpi > 0 ? (static_cast<float>(dpi) / 96.0f) : 1.0f;
    width_dip_ = static_cast<float>(w) / dpi_scale_;
    height_dip_ = static_cast<float>(h) / dpi_scale_;

    create_fonts();

    if (!alpha_dc_) {
        HDC screen_dc = GetDC(hwnd_);
        alpha_dc_ = CreateCompatibleDC(screen_dc);
        icon_dc_ = CreateCompatibleDC(screen_dc);
        ReleaseDC(hwnd_, screen_dc);

        if (alpha_dc_) {
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = 1;
            bmi.bmiHeader.biHeight = -1;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            alpha_bmp_ = CreateDIBSection(alpha_dc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (alpha_bmp_ && bits) {
                alpha_pixel_ = static_cast<uint32_t*>(bits);
                alpha_old_bmp_ = static_cast<HBITMAP>(SelectObject(alpha_dc_, alpha_bmp_));
            }
        }
        if (icon_dc_) {
            constexpr int kSz = theme::lucide::kIconMaskSize;
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = kSz;
            bmi.bmiHeader.biHeight = -kSz;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            icon_bmp_ = CreateDIBSection(icon_dc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (icon_bmp_ && bits) {
                icon_pixels_ = static_cast<uint32_t*>(bits);
                icon_old_bmp_ = static_cast<HBITMAP>(SelectObject(icon_dc_, icon_bmp_));
            }
        }
    }

    if (!mem_dc_ || !compat_bmp_ || buf_w_px_ != w || buf_h_px_ != h) {
        if (mem_dc_ && old_bmp_) {
            SelectObject(mem_dc_, old_bmp_);
            old_bmp_ = nullptr;
        }
        if (compat_bmp_) {
            DeleteObject(compat_bmp_);
            compat_bmp_ = nullptr;
        }
        HDC screen_dc = GetDC(hwnd_);
        if (!mem_dc_) {
            mem_dc_ = CreateCompatibleDC(screen_dc);
        }
        if (mem_dc_) {
            compat_bmp_ = CreateCompatibleBitmap(screen_dc, static_cast<int>(w), static_cast<int>(h));
        }
        ReleaseDC(hwnd_, screen_dc);

        if (!mem_dc_ || !compat_bmp_) return false;
        old_bmp_ = static_cast<HBITMAP>(SelectObject(mem_dc_, compat_bmp_));
        SetBkMode(mem_dc_, TRANSPARENT);
        SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
        SelectObject(mem_dc_, GetStockObject(DC_PEN));
        buf_w_px_ = w;
        buf_h_px_ = h;
    }

    return true;
}

void Renderer::discard_device_resources() {
    release_transition_buffers();
    if (mem_dc_ && old_bmp_) {
        SelectObject(mem_dc_, old_bmp_);
        old_bmp_ = nullptr;
    }
    if (compat_bmp_) {
        DeleteObject(compat_bmp_);
        compat_bmp_ = nullptr;
    }
    if (mem_dc_) {
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
    }
    if (alpha_dc_ && alpha_old_bmp_) {
        SelectObject(alpha_dc_, alpha_old_bmp_);
        alpha_old_bmp_ = nullptr;
    }
    if (alpha_bmp_) {
        DeleteObject(alpha_bmp_);
        alpha_bmp_ = nullptr;
    }
    if (alpha_dc_) {
        DeleteDC(alpha_dc_);
        alpha_dc_ = nullptr;
    }
    if (icon_dc_ && icon_old_bmp_) {
        SelectObject(icon_dc_, icon_old_bmp_);
        icon_old_bmp_ = nullptr;
    }
    if (icon_bmp_) {
        DeleteObject(icon_bmp_);
        icon_bmp_ = nullptr;
    }
    if (icon_dc_) {
        DeleteDC(icon_dc_);
        icon_dc_ = nullptr;
    }
    alpha_pixel_ = nullptr;
    icon_pixels_ = nullptr;
    buf_w_px_ = 0;
    buf_h_px_ = 0;
    clip_depth_ = 0;
}

void Renderer::resize(uint32_t width_px, uint32_t height_px) {
    const UINT dpi = hwnd_ ? ht::win::get_dpi_for_window(hwnd_) : 96;
    dpi_scale_ = dpi > 0 ? (static_cast<float>(dpi) / 96.0f) : 1.0f;
    const uint32_t w = std::max<uint32_t>(1, width_px);
    const uint32_t h = std::max<uint32_t>(1, height_px);
    width_dip_ = static_cast<float>(w) / dpi_scale_;
    height_dip_ = static_cast<float>(h) / dpi_scale_;
}

bool Renderer::begin_draw(const theme::SemanticTheme& t) {
    if (!ensure_device_resources()) return false;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    frame_start_qpc_ = now.QuadPart;
    clip_depth_ = 0;
    current_bg_ = t.window_bg;
    current_card_bg_ = t.surface_card;

    SetBkMode(mem_dc_, TRANSPARENT);
    SetDCBrushColor(mem_dc_, t.window_bg.to_colorref());
    const RECT full{0, 0, static_cast<LONG>(buf_w_px_), static_cast<LONG>(buf_h_px_)};
    FillRect(mem_dc_, &full, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    return true;
}

bool Renderer::begin_animation_frame() {
    if (!mem_dc_ || !compat_bmp_ || buf_w_px_ == 0 || buf_h_px_ == 0) return false;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    frame_start_qpc_ = now.QuadPart;
    clip_depth_ = 0;
    return true;
}

bool Renderer::end_animation_frame(HDC target_hdc, RectF content_rect, bool full_present) {
    while (clip_depth_ > 0) {
        pop_clip();
    }

    if (target_hdc && mem_dc_ && buf_w_px_ > 0 && buf_h_px_ > 0) {
        if (full_present) {
            BitBlt(target_hdc, 0, 0, static_cast<int>(buf_w_px_), static_cast<int>(buf_h_px_), mem_dc_, 0, 0, SRCCOPY);
        } else {
            if (rail_strip_w_ > 0 && rail_strip_h_ > 0) {
                BitBlt(target_hdc, rail_strip_x_, rail_strip_y_, rail_strip_w_, rail_strip_h_,
                       mem_dc_, rail_strip_x_, rail_strip_y_, SRCCOPY);
            }
            const int dst_x = std::max(0, px(content_rect.left));
            const int dst_y = std::max(0, px(content_rect.top));
            const int w = std::min<int>(static_cast<int>(buf_w_px_) - dst_x, trans_w_px_ > 0 ? trans_w_px_ : px(content_rect.width()));
            const int h = std::min<int>(static_cast<int>(buf_h_px_) - dst_y, trans_h_px_ > 0 ? trans_h_px_ : px(content_rect.height()));
            if (w > 0 && h > 0) {
                BitBlt(target_hdc, dst_x, dst_y, w, h, mem_dc_, dst_x, dst_y, SRCCOPY);
            }
        }
    }

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    last_frame_us_ = static_cast<double>(now.QuadPart - frame_start_qpc_) / qpc_freq_us_;
    return true;
}

bool Renderer::end_draw(HDC target_hdc) {
    while (clip_depth_ > 0) {
        pop_clip();
    }

    if (target_hdc && mem_dc_ && buf_w_px_ > 0 && buf_h_px_ > 0) {
        BitBlt(target_hdc, 0, 0, static_cast<int>(buf_w_px_), static_cast<int>(buf_h_px_), mem_dc_, 0, 0, SRCCOPY);
    }

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    last_frame_us_ = static_cast<double>(now.QuadPart - frame_start_qpc_) / qpc_freq_us_;
    return true;
}

void Renderer::push_clip(RectF rect) {
    if (!mem_dc_ || clip_depth_ >= kMaxClipDepth) return;
    clip_saved_dc_[clip_depth_++] = SaveDC(mem_dc_);
    IntersectClipRect(mem_dc_, px(rect.left), px(rect.top), px(rect.right), px(rect.bottom));
}

void Renderer::pop_clip() {
    if (!mem_dc_ || clip_depth_ <= 0) return;
    RestoreDC(mem_dc_, clip_saved_dc_[--clip_depth_]);
}

void Renderer::fill_rect(RectF rect, theme::Color color) {
    if (!mem_dc_ || color.a <= 0.004f) return;
    const int l = px(rect.left);
    const int t = px(rect.top);
    const int r = px(rect.right);
    const int b = px(rect.bottom);
    if (r <= l || b <= t) return;

    if (color.a >= 0.995f || !alpha_dc_ || !alpha_pixel_) {
        SetDCBrushColor(mem_dc_, color.to_colorref());
        const RECT rc{l, t, r, b};
        FillRect(mem_dc_, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    } else {
        const uint8_t a = color.a8();
        const uint8_t pr = static_cast<uint8_t>((static_cast<uint32_t>(color.r8()) * a + 127) / 255);
        const uint8_t pg = static_cast<uint8_t>((static_cast<uint32_t>(color.g8()) * a + 127) / 255);
        const uint8_t pb = static_cast<uint8_t>((static_cast<uint32_t>(color.b8()) * a + 127) / 255);
        *alpha_pixel_ = (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(pr) << 16) |
                        (static_cast<uint32_t>(pg) << 8) | static_cast<uint32_t>(pb);
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;
        AlphaBlend(mem_dc_, l, t, r - l, b - t, alpha_dc_, 0, 0, 1, 1, bf);
    }
}

void Renderer::fill_rounded_rect(RectF rect, float radius, theme::Color color) {
    if (!mem_dc_ || color.a <= 0.004f) return;
    const int l = px(rect.left);
    const int t = px(rect.top);
    const int r = px(rect.right);
    const int b = px(rect.bottom);
    if (r <= l || b <= t) return;

    if (radius < 1.0f) {
        fill_rect(rect, color);
        return;
    }

    const theme::Color eff = (color.a >= 0.99f) ? color : theme::blend_over(color, current_card_bg_);
    const int rad = std::min(px(radius * 2.0f), std::min(r - l, b - t));
    SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
    SelectObject(mem_dc_, GetStockObject(NULL_PEN));
    SetDCBrushColor(mem_dc_, eff.to_colorref());
    RoundRect(mem_dc_, l, t, r + 1, b + 1, rad, rad);
}

void Renderer::stroke_rounded_rect(RectF rect, float radius, theme::Color color, float stroke) {
    if (!mem_dc_ || color.a <= 0.004f) return;
    const int l = px(rect.left);
    const int t = px(rect.top);
    const int r = px(rect.right);
    const int b = px(rect.bottom);
    if (r <= l || b <= t) return;

    const theme::Color eff = (color.a >= 0.99f) ? color : theme::blend_over(color, current_bg_);
    const int rad = std::min(px(radius * 2.0f), std::min(r - l, b - t));
    SelectObject(mem_dc_, GetStockObject(NULL_BRUSH));
    SelectObject(mem_dc_, GetStockObject(DC_PEN));
    SetDCPenColor(mem_dc_, eff.to_colorref());
    RoundRect(mem_dc_, l, t, r, b, rad, rad);
    if (stroke >= 1.35f && (r - l) > 4 && (b - t) > 4) {
        RoundRect(mem_dc_, l + 1, t + 1, r - 1, b - 1, std::max(0, rad - 2), std::max(0, rad - 2));
    }
}

void Renderer::draw_line(float x1, float y1, float x2, float y2, theme::Color color, float stroke) {
    if (!mem_dc_ || color.a <= 0.004f) return;
    if (stroke <= 1.25f && (std::fabs(x1 - x2) < 0.01f || std::fabs(y1 - y2) < 0.01f)) {
        if (std::fabs(x1 - x2) < 0.01f) {
            fill_rect(RectF{x1, std::min(y1, y2), x1 + std::max(1.0f / dpi_scale_, stroke), std::max(y1, y2)}, color);
        } else {
            fill_rect(RectF{std::min(x1, x2), y1, std::max(x1, x2), y1 + std::max(1.0f / dpi_scale_, stroke)}, color);
        }
        return;
    }

    const theme::Color eff = (color.a >= 0.99f) ? color : theme::blend_over(color, current_bg_);
    const int pen_w = std::max(1, px(stroke));
    HPEN pen = CreatePen(PS_SOLID, pen_w, eff.to_colorref());
    HGDIOBJ old = SelectObject(mem_dc_, pen);
    MoveToEx(mem_dc_, px(x1), px(y1), nullptr);
    LineTo(mem_dc_, px(x2), px(y2));
    SelectObject(mem_dc_, old);
    DeleteObject(pen);
}

void Renderer::draw_card(RectF rect, const theme::SemanticTheme& t, float radius, bool elevated) {
    const theme::Color fill = elevated ? t.surface_elevated : t.surface_card;
    fill_rounded_rect(rect, radius, fill);
    stroke_rounded_rect(rect, radius, t.border_subtle, 1.0f);
}

void Renderer::draw_pill(RectF rect, std::wstring_view text, theme::Color bg, theme::Color fg, FontStyle font) {
    const float radius = (rect.bottom - rect.top) * 0.5f;
    fill_rounded_rect(rect, radius, bg);
    draw_text(text, rect, fg, font, TextAlign::Center, true);
}

void Renderer::draw_bar(RectF rect, float ratio, theme::Color track, theme::Color fill, float radius) {
    ratio = std::clamp(ratio, 0.0f, 1.0f);
    fill_rounded_rect(rect, radius, track);
    const float w = (rect.right - rect.left) * ratio;
    if (w >= 1.5f) {
        fill_rounded_rect(RectF{rect.left, rect.top, rect.left + w, rect.bottom}, radius, fill);
    }
}

float Renderer::measure_text_width(std::wstring_view text, FontStyle style) {
    if (!mem_dc_ || text.empty()) return 0.0f;
    const auto idx = static_cast<size_t>(style);
    HFONT font = fonts_[idx];
    if (!font) return static_cast<float>(text.size()) * 7.0f;
    SelectObject(mem_dc_, font);
    SIZE sz{};
    if (!GetTextExtentPoint32W(mem_dc_, text.data(), static_cast<int>(text.size()), &sz)) {
        return static_cast<float>(text.size()) * 7.0f;
    }
    return static_cast<float>(sz.cx) / std::max(0.5f, dpi_scale_);
}

void Renderer::draw_chevron(RectF rect, bool expanded, theme::Color color, float stroke) {
    if (!mem_dc_ || color.a <= 0.004f) return;
    const float cx = (rect.left + rect.right) * 0.5f;
    const float cy = (rect.top + rect.bottom) * 0.5f;
    const float sz = std::clamp(std::min(rect.width(), rect.height()) * 0.28f, 3.8f, 5.4f);

    const theme::Color eff = (color.a >= 0.99f) ? color : theme::blend_over(color, current_card_bg_);
    const int pw = std::max(2, px(stroke));
    LOGBRUSH lb{};
    lb.lbStyle = BS_SOLID;
    lb.lbColor = eff.to_colorref();
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, static_cast<DWORD>(pw), &lb, 0, nullptr);
    if (!pen) return;
    HGDIOBJ old = SelectObject(mem_dc_, pen);
    POINT pts[3];
    if (expanded) {
        pts[0] = {px(cx - sz), px(cy - sz * 0.45f)};
        pts[1] = {px(cx),      px(cy + sz * 0.65f)};
        pts[2] = {px(cx + sz), px(cy - sz * 0.45f)};
    } else {
        pts[0] = {px(cx - sz * 0.45f), px(cy - sz)};
        pts[1] = {px(cx + sz * 0.65f), px(cy)};
        pts[2] = {px(cx - sz * 0.45f), px(cy + sz)};
    }
    Polyline(mem_dc_, pts, 3);
    SelectObject(mem_dc_, old);
    DeleteObject(pen);
}

void Renderer::draw_toggle_switch(RectF rect, bool on, bool hovered, bool pressed, const theme::SemanticTheme& t) {
    if (!mem_dc_) return;
    const float h = rect.height();
    const float r = h * 0.5f;

    theme::Color track_bg;
    theme::Color track_border;
    theme::Color knob_col;
    if (on) {
        track_bg = pressed ? theme::blend_over(theme::Color{0, 0, 0, 0.14f}, t.accent)
                           : (hovered ? theme::blend_over(theme::Color{1, 1, 1, 0.10f}, t.accent) : t.accent);
        track_border = track_bg;
        knob_col = t.text_on_accent;
    } else {
        track_bg = pressed ? theme::blend_over(theme::with_alpha(t.text_primary, 0.10f), t.surface_elevated)
                           : (hovered ? theme::blend_over(t.surface_hover, t.surface_elevated) : t.surface_elevated);
        track_border = hovered ? t.text_secondary : t.border_strong;
        knob_col = hovered ? t.text_primary : t.text_secondary;
    }

    fill_rounded_rect(rect, r, track_bg);
    stroke_rounded_rect(rect, r, track_border, 1.15f);

    const float pad = 3.5f;
    const float knob_d = std::max(8.0f, h - pad * 2.0f);
    const float kx = on ? (rect.right - pad - knob_d) : (rect.left + pad);
    const float ky = rect.top + pad;
    const RectF knob = make_rect(kx, ky, kx + knob_d, ky + knob_d);
    fill_rounded_rect(knob, knob_d * 0.5f, knob_col);
}

void Renderer::draw_text(std::wstring_view text, RectF rect, theme::Color color,
                         FontStyle style, TextAlign align, bool vertical_center) {
    if (!mem_dc_ || text.empty() || color.a <= 0.004f) return;
    const auto idx = static_cast<size_t>(style);
    HFONT font = fonts_[idx];
    if (!font) return;

    SelectObject(mem_dc_, font);
    const theme::Color effective = (color.a >= 0.99f) ? color : theme::blend_over(color, current_bg_);
    SetTextColor(mem_dc_, effective.to_colorref());

    RECT rc{px(rect.left), px(rect.top), px(rect.right), px(rect.bottom)};
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;

    const int rect_w = rc.right - rc.left;
    const int est_w = static_cast<int>(text.size()) * (font_avg_w_[idx] + 2);
    if (text.size() <= 18 && est_w < rect_w) {
        const int ty = vertical_center
                           ? (rc.top + (rc.bottom - rc.top - font_heights_[idx]) / 2)
                           : rc.top;
        int tx = rc.left;
        UINT ta = TA_LEFT | TA_TOP;
        if (align == TextAlign::Right) {
            tx = rc.right;
            ta = TA_RIGHT | TA_TOP;
        } else if (align == TextAlign::Center) {
            tx = (rc.left + rc.right) / 2;
            ta = TA_CENTER | TA_TOP;
        }
        SetTextAlign(mem_dc_, ta);
        ExtTextOutW(mem_dc_, tx, ty, ETO_CLIPPED, &rc, text.data(), static_cast<UINT>(text.size()), nullptr);
        if (ta != (TA_LEFT | TA_TOP)) {
            SetTextAlign(mem_dc_, TA_LEFT | TA_TOP);
        }
        return;
    }

    SetTextAlign(mem_dc_, TA_LEFT | TA_TOP);
    UINT flags = DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
    if (align == TextAlign::Center) flags |= DT_CENTER;
    else if (align == TextAlign::Right) flags |= DT_RIGHT;
    else flags |= DT_LEFT;
    if (vertical_center) flags |= DT_VCENTER;

    DrawTextW(mem_dc_, text.data(), static_cast<int>(text.size()), &rc, flags);
}

void Renderer::draw_text_utf8(std::string_view text, RectF rect, theme::Color color,
                              FontStyle style, TextAlign align, bool vertical_center) {
    if (text.empty()) return;
    wchar_t stack_buf[512];
    const int n = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        stack_buf, static_cast<int>(std::size(stack_buf)));
    if (n > 0) {
        draw_text(std::wstring_view(stack_buf, static_cast<size_t>(n)), rect, color, style, align, vertical_center);
    }
}

void Renderer::draw_icon(theme::lucide::IconId icon, RectF rect, theme::Color color, float stroke_width) {
    (void)stroke_width;
    if (!mem_dc_ || !icon_dc_ || !icon_pixels_ || color.a <= 0.004f) return;
    const auto idx = static_cast<size_t>(icon);
    if (idx >= static_cast<size_t>(theme::lucide::IconId::Count)) return;

    const int dst_x = px(rect.left);
    const int dst_y = px(rect.top);
    const int dst_w = std::max(1, px(rect.right - rect.left));
    const int dst_h = std::max(1, px(rect.bottom - rect.top));

    const uint32_t r = color.r8();
    const uint32_t g = color.g8();
    const uint32_t b = color.b8();
    const uint32_t ca = color.a8();

    constexpr int kSz = theme::lucide::kIconMaskSize;
    const uint8_t* mask = theme::lucide::kIconMasks[idx];
    for (int i = 0; i < kSz * kSz; ++i) {
        const uint32_t a = (static_cast<uint32_t>(mask[i]) * ca + 127u) / 255u;
        if (a == 0) {
            icon_pixels_[i] = 0;
        } else {
            const uint32_t pr = (r * a + 127u) / 255u;
            const uint32_t pg = (g * a + 127u) / 255u;
            const uint32_t pb = (b * a + 127u) / 255u;
            icon_pixels_[i] = (a << 24) | (pr << 16) | (pg << 8) | pb;
        }
    }

    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    AlphaBlend(mem_dc_, dst_x, dst_y, dst_w, dst_h, icon_dc_, 0, 0, kSz, kSz, bf);
}

void Renderer::draw_hicon(HICON hicon, RectF rect) {
    if (!mem_dc_ || !hicon) return;
    const int x = px(rect.left);
    const int y = px(rect.top);
    const int w = std::max(8, px(rect.right - rect.left));
    const int h = std::max(8, px(rect.bottom - rect.top));
    DrawIconEx(mem_dc_, x, y, hicon, w, h, 0, nullptr, DI_NORMAL);
}

void Renderer::fill_gradient_polygon(const POINT* pts, int count, RECT bounds, theme::Color top_col, theme::Color bot_col) {
    if (!mem_dc_ || count < 3) return;
    HRGN rgn = CreatePolygonRgn(pts, count, WINDING);
    if (!rgn) return;

    const int saved = SaveDC(mem_dc_);
    ExtSelectClipRgn(mem_dc_, rgn, RGN_AND);

    TRIVERTEX verts[2]{};
    verts[0].x = bounds.left;
    verts[0].y = bounds.top;
    verts[0].Red = static_cast<COLOR16>(top_col.r8() << 8);
    verts[0].Green = static_cast<COLOR16>(top_col.g8() << 8);
    verts[0].Blue = static_cast<COLOR16>(top_col.b8() << 8);
    verts[0].Alpha = 0xFF00;

    verts[1].x = bounds.right;
    verts[1].y = bounds.bottom;
    verts[1].Red = static_cast<COLOR16>(bot_col.r8() << 8);
    verts[1].Green = static_cast<COLOR16>(bot_col.g8() << 8);
    verts[1].Blue = static_cast<COLOR16>(bot_col.b8() << 8);
    verts[1].Alpha = 0xFF00;

    GRADIENT_RECT grect{0, 1};
    GradientFill(mem_dc_, verts, 2, &grect, 1, GRADIENT_FILL_RECT_V);

    RestoreDC(mem_dc_, saved);
    DeleteObject(rgn);
}

namespace {
void format_chart_coord_val(float raw_v, Renderer::ChartValueUnit unit, float unit_scale, wchar_t* out, size_t cap) noexcept {
    switch (unit) {
        case Renderer::ChartValueUnit::MemoryGb: {
            const float gb = std::max(0.0f, raw_v * 0.01f * unit_scale);
            ht::win::fmt_w(out, cap, L"%.1f GB (%.0f%%)", gb, std::clamp(raw_v, 0.0f, 100.0f));
            break;
        }
        case Renderer::ChartValueUnit::DiskBytesPerSec: {
            if (raw_v >= 1024.0f * 1024.0f * 1024.0f) ht::win::fmt_w(out, cap, L"%.2f GB/s", raw_v / (1024.0f * 1024.0f * 1024.0f));
            else if (raw_v >= 1024.0f * 1024.0f) ht::win::fmt_w(out, cap, L"%.1f MB/s", raw_v / (1024.0f * 1024.0f));
            else if (raw_v >= 1024.0f) ht::win::fmt_w(out, cap, L"%.0f KB/s", raw_v / 1024.0f);
            else ht::win::fmt_w(out, cap, L"%.0f B/s", std::max(0.0f, raw_v));
            break;
        }
        case Renderer::ChartValueUnit::NetBitsPerSec: {
            if (raw_v >= 1'000'000'000.0f) ht::win::fmt_w(out, cap, L"%.2f Gbps", raw_v / 1e9f);
            else if (raw_v >= 1'000'000.0f) ht::win::fmt_w(out, cap, L"%.1f Mbps", raw_v / 1e6f);
            else if (raw_v >= 1'000.0f) ht::win::fmt_w(out, cap, L"%.0f Kbps", raw_v / 1e3f);
            else ht::win::fmt_w(out, cap, L"0 Kbps");
            break;
        }
        case Renderer::ChartValueUnit::Percent:
        default:
            ht::win::fmt_w(out, cap, L"%.1f%%", std::clamp(raw_v, 0.0f, 100.0f));
            break;
    }
}
} // namespace

void Renderer::draw_area_chart(
    RectF rect,
    const core::RingBuffer<float, core::kHistoryCapacity>& primary,
    const core::RingBuffer<float, core::kHistoryCapacity>* secondary,
    float max_value,
    theme::Color line_color,
    theme::Color secondary_color,
    const theme::SemanticTheme& t,
    bool show_grid,
    std::wstring_view y_max_label,
    bool show_axis_labels,
    const ChartHoverSpec* hover) {
    if (!mem_dc_) return;

    RectF plot = rect;
    if (show_axis_labels) {
        plot.top += 16.0f;
        plot.bottom -= 16.0f;
    }

    const float w = plot.right - plot.left;
    const float h = plot.bottom - plot.top;
    if (w < 12.0f || h < 12.0f) return;

    const theme::Color plot_bg = theme::blend_over(theme::with_alpha(t.window_bg, t.is_dark ? 0.55f : 0.72f), t.surface_card);
    fill_rect(plot, plot_bg);

    if (show_grid) {
        const theme::Color grid_c = theme::blend_over(theme::with_alpha(line_color, t.is_dark ? 0.16f : 0.18f), plot_bg);
        for (int i = 1; i <= 3; ++i) {
            const float y = plot.top + (h * static_cast<float>(i)) / 4.0f;
            draw_line(plot.left, y, plot.right, y, grid_c, 1.0f);
        }
        for (int i = 1; i <= 5; ++i) {
            const float x = plot.left + (w * static_cast<float>(i)) / 6.0f;
            draw_line(x, plot.top, x, plot.bottom, grid_c, 1.0f);
        }
    }

    const float safe_max = max_value > 1e-6f ? max_value : 1.0f;
    const size_t n = primary.size();

    if (n >= 2) {
        const int px_l = px(plot.left) + 1;
        const int px_t = px(plot.top) + 1;
        const int px_r = px(plot.right) - 1;
        const int px_b = px(plot.bottom) - 1;
        const float px_w = static_cast<float>(std::max(1, px_r - px_l));
        const float px_h = static_cast<float>(std::max(1, px_b - px_t));

        POINT pts[core::kHistoryCapacity + 2];
        const size_t cap = std::min<size_t>(n, core::kHistoryCapacity);
        const float step_x = px_w / static_cast<float>(std::max<size_t>(1, core::kHistoryCapacity - 1));
        const float start_x = static_cast<float>(px_r) - step_x * static_cast<float>(cap - 1);

        for (size_t i = 0; i < cap; ++i) {
            const float v = std::clamp(primary.at(n - cap + i) / safe_max, 0.0f, 1.0f);
            pts[i].x = static_cast<LONG>(std::lround(start_x + step_x * static_cast<float>(i)));
            pts[i].y = static_cast<LONG>(std::lround(static_cast<float>(px_b) - v * (px_h - 1.0f)));
        }
        pts[cap] = POINT{pts[cap - 1].x, px_b};
        pts[cap + 1] = POINT{pts[0].x, px_b};

        const int saved = SaveDC(mem_dc_);
        IntersectClipRect(mem_dc_, px_l, px_t, px_r + 1, px_b + 1);

        const theme::Color top_grad = theme::blend_over(theme::with_alpha(line_color, t.is_dark ? 0.34f : 0.28f), plot_bg);
        const theme::Color bot_grad = theme::blend_over(theme::with_alpha(line_color, 0.05f), plot_bg);
        fill_gradient_polygon(pts, static_cast<int>(cap + 2), RECT{px_l, px_t, px_r, px_b}, top_grad, bot_grad);

        // Primary curve stroke
        const int pen_w = std::max(1, px(1.55f));
        HPEN line_pen = CreatePen(PS_SOLID, pen_w, line_color.to_colorref());
        HGDIOBJ old_pen = SelectObject(mem_dc_, line_pen);
        Polyline(mem_dc_, pts, static_cast<int>(cap));
        SelectObject(mem_dc_, old_pen);
        DeleteObject(line_pen);

        // Optional dashed secondary series (Disk Write / Net Send / CPU Kernel)
        if (secondary && secondary->size() >= 2) {
            const size_t sn = secondary->size();
            const size_t scap = std::min<size_t>(sn, core::kHistoryCapacity);
            const float s_start_x = static_cast<float>(px_r) - step_x * static_cast<float>(scap - 1);
            POINT spts[core::kHistoryCapacity];
            for (size_t i = 0; i < scap; ++i) {
                const float v = std::clamp(secondary->at(sn - scap + i) / safe_max, 0.0f, 1.0f);
                spts[i].x = static_cast<LONG>(std::lround(s_start_x + step_x * static_cast<float>(i)));
                spts[i].y = static_cast<LONG>(std::lround(static_cast<float>(px_b) - v * (px_h - 1.0f)));
            }
            LOGBRUSH lb{};
            lb.lbStyle = BS_SOLID;
            lb.lbColor = secondary_color.to_colorref();
            const DWORD dashes[2] = {static_cast<DWORD>(std::max(3, px(4.0f))), static_cast<DWORD>(std::max(2, px(3.0f)))};
            HPEN sec_pen = ExtCreatePen(PS_GEOMETRIC | PS_USERSTYLE, static_cast<DWORD>(std::max(1, px(1.25f))), &lb, 2, dashes);
            if (sec_pen) {
                HGDIOBJ old_s = SelectObject(mem_dc_, sec_pen);
                Polyline(mem_dc_, spts, static_cast<int>(scap));
                SelectObject(mem_dc_, old_s);
                DeleteObject(sec_pen);
            }
        }

        RestoreDC(mem_dc_, saved);

        // Interactive hover crosshair + highlighted curve dot(s) + coordinate tooltip
        if (hover && hover->mouse_x >= plot.left && hover->mouse_x <= plot.right &&
            hover->mouse_y >= plot.top && hover->mouse_y <= plot.bottom) {
            const float mpx = static_cast<float>(px(hover->mouse_x));
            const int idx = std::clamp(static_cast<int>(std::lround((mpx - start_x) / step_x)), 0, static_cast<int>(cap) - 1);
            const float dot_x_dip = static_cast<float>(pts[idx].x) / std::max(0.5f, dpi_scale_);
            const float dot_y_dip = static_cast<float>(pts[idx].y) / std::max(0.5f, dpi_scale_);
            const float p_val = primary.at(n - cap + static_cast<size_t>(idx));

            const theme::Color hair_c = theme::blend_over(theme::with_alpha(t.text_secondary, 0.45f), plot_bg);
            draw_line(dot_x_dip, plot.top + 1.0f, dot_x_dip, plot.bottom - 1.0f, hair_c, 1.0f);
            draw_line(plot.left + 1.0f, dot_y_dip, plot.right - 1.0f, dot_y_dip,
                      theme::blend_over(theme::with_alpha(line_color, 0.28f), plot_bg), 1.0f);

            auto draw_dot = [&](float cx_d, float cy_d, theme::Color c) {
                const int cxp = px(cx_d), cyp = px(cy_d);
                const int r_out = std::max(4, px(4.5f));
                const int r_in = std::max(2, px(2.6f));
                SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
                SelectObject(mem_dc_, GetStockObject(NULL_PEN));
                SetDCBrushColor(mem_dc_, theme::blend_over(theme::with_alpha(c, 0.35f), plot_bg).to_colorref());
                Ellipse(mem_dc_, cxp - r_out, cyp - r_out, cxp + r_out + 1, cyp + r_out + 1);
                SetDCBrushColor(mem_dc_, c.to_colorref());
                Ellipse(mem_dc_, cxp - r_in, cyp - r_in, cxp + r_in + 1, cyp + r_in + 1);
            };
            draw_dot(dot_x_dip, dot_y_dip, line_color);

            bool has_sec_pt = false;
            float s_val = 0.0f;
            if (secondary && secondary->size() >= 2) {
                const size_t sn = secondary->size();
                const size_t scap = std::min<size_t>(sn, core::kHistoryCapacity);
                const int from_right = static_cast<int>(cap) - 1 - idx;
                const int sidx = static_cast<int>(scap) - 1 - from_right;
                if (sidx >= 0 && sidx < static_cast<int>(scap)) {
                    s_val = secondary->at(sn - scap + static_cast<size_t>(sidx));
                    const float sv = std::clamp(s_val / safe_max, 0.0f, 1.0f);
                    const float sy_dip = (static_cast<float>(px_b) - sv * (px_h - 1.0f)) / std::max(0.5f, dpi_scale_);
                    draw_dot(dot_x_dip, sy_dip, secondary_color);
                    has_sec_pt = true;
                }
            }

            const float sec_ago = static_cast<float>(static_cast<int>(cap) - 1 - idx) * std::max(0.1f, hover->tick_sec);
            wchar_t v1[48]{}, v2[48]{}, tip[192]{};
            format_chart_coord_val(p_val, hover->unit, hover->unit_scale, v1, std::size(v1));
            wchar_t tbuf[24]{};
            if (sec_ago < 0.05f) ht::win::fmt_w(tbuf, 24, L"0s");
            else if (std::fabs(sec_ago - std::round(sec_ago)) < 0.05f) ht::win::fmt_w(tbuf, 24, L"-%.0fs", sec_ago);
            else ht::win::fmt_w(tbuf, 24, L"-%.1fs", sec_ago);

            if (has_sec_pt) {
                format_chart_coord_val(s_val, hover->unit, hover->unit_scale, v2, std::size(v2));
                if (hover->primary_prefix && hover->secondary_prefix) {
                    ht::win::fmt_w(tip, std::size(tip), L"%ls  |  %ls %ls  \x00B7  %ls %ls",
                                  tbuf, hover->primary_prefix, v1, hover->secondary_prefix, v2);
                } else {
                    ht::win::fmt_w(tip, std::size(tip), L"%ls  |  %ls  \x00B7  %ls", tbuf, v1, v2);
                }
            } else if (hover->primary_prefix) {
                ht::win::fmt_w(tip, std::size(tip), L"%ls  |  %ls %ls", tbuf, hover->primary_prefix, v1);
            } else {
                ht::win::fmt_w(tip, std::size(tip), L"%ls  |  %ls", tbuf, v1);
            }

            const float tw = std::ceil(measure_text_width(tip, FontStyle::MonoSmall)) + 16.0f;
            const float th = 22.0f;
            float tx = dot_x_dip + 10.0f;
            if (tx + tw > plot.right - 4.0f) tx = dot_x_dip - tw - 10.0f;
            tx = std::clamp(tx, plot.left + 4.0f, std::max(plot.left + 4.0f, plot.right - tw - 4.0f));
            float ty = dot_y_dip - th - 8.0f;
            if (ty < plot.top + 4.0f) ty = dot_y_dip + 10.0f;
            ty = std::clamp(ty, plot.top + 4.0f, std::max(plot.top + 4.0f, plot.bottom - th - 4.0f));

            const RectF tip_r = make_rect(tx, ty, tx + tw, ty + th);
            fill_rounded_rect(tip_r, 5.0f, t.surface_elevated);
            stroke_rounded_rect(tip_r, 5.0f, theme::blend_over(theme::with_alpha(line_color, 0.72f), t.border_subtle), 1.0f);
            draw_text(tip, tip_r, t.text_primary, FontStyle::MonoSmall, TextAlign::Center, true);
        }
    }

    stroke_rounded_rect(plot, 2.0f, theme::blend_over(theme::with_alpha(line_color, t.is_dark ? 0.48f : 0.55f), plot_bg), 1.0f);

    if (show_axis_labels) {
        if (!y_max_label.empty()) {
            draw_text(y_max_label, RectF{rect.left, rect.top, rect.right, plot.top - 1.0f},
                      t.text_muted, FontStyle::MonoSmall, TextAlign::Right, true);
        }
        draw_text(L"60 秒", RectF{rect.left, plot.bottom + 1.0f, rect.left + 80.0f, rect.bottom},
                  t.text_muted, FontStyle::Small, TextAlign::Left, true);
        draw_text(L"0", RectF{rect.right - 40.0f, plot.bottom + 1.0f, rect.right, rect.bottom},
                  t.text_muted, FontStyle::MonoSmall, TextAlign::Right, true);
    }
}

void Renderer::draw_sparkline(
    RectF rect,
    const core::RingBuffer<float, core::kHistoryCapacity>& series,
    float max_value,
    theme::Color color) {
    if (!mem_dc_) return;
    const float w = rect.right - rect.left;
    const float h = rect.bottom - rect.top;
    if (w < 6.0f || h < 6.0f) return;

    const theme::Color bg = theme::blend_over(theme::with_alpha(current_bg_, 0.65f), current_card_bg_);
    fill_rect(rect, bg);

    const size_t n = series.size();
    if (n >= 2) {
        const int px_l = px(rect.left) + 1;
        const int px_t = px(rect.top) + 1;
        const int px_r = px(rect.right) - 1;
        const int px_b = px(rect.bottom) - 1;
        const float px_w = static_cast<float>(std::max(1, px_r - px_l));
        const float px_h = static_cast<float>(std::max(1, px_b - px_t));
        const float safe_max = max_value > 1e-6f ? max_value : 1.0f;

        const size_t cap = std::min<size_t>(n, 40);
        const float step_x = px_w / static_cast<float>(std::max<size_t>(1, cap - 1));
        POINT pts[42];
        for (size_t i = 0; i < cap; ++i) {
            const float v = std::clamp(series.at(n - cap + i) / safe_max, 0.0f, 1.0f);
            pts[i].x = static_cast<LONG>(std::lround(static_cast<float>(px_l) + step_x * static_cast<float>(i)));
            pts[i].y = static_cast<LONG>(std::lround(static_cast<float>(px_b) - v * (px_h - 1.0f)));
        }
        pts[cap] = POINT{pts[cap - 1].x, px_b};
        pts[cap + 1] = POINT{pts[0].x, px_b};

        const int saved = SaveDC(mem_dc_);
        IntersectClipRect(mem_dc_, px_l, px_t, px_r + 1, px_b + 1);

        const theme::Color fill_c = theme::blend_over(theme::with_alpha(color, 0.24f), bg);
        SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
        SelectObject(mem_dc_, GetStockObject(NULL_PEN));
        SetDCBrushColor(mem_dc_, fill_c.to_colorref());
        Polygon(mem_dc_, pts, static_cast<int>(cap + 2));

        HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1.25f)), color.to_colorref());
        HGDIOBJ old_p = SelectObject(mem_dc_, pen);
        Polyline(mem_dc_, pts, static_cast<int>(cap));
        SelectObject(mem_dc_, old_p);
        DeleteObject(pen);

        RestoreDC(mem_dc_, saved);
    }

    stroke_rounded_rect(rect, 2.0f, theme::blend_over(theme::with_alpha(color, 0.50f), bg), 1.0f);
}

void Renderer::draw_mini_core_graph(
    RectF rect,
    const core::RingBuffer<float, 60>& series,
    theme::Color line_color,
    const theme::SemanticTheme& t,
    const ChartHoverSpec* hover) {
    if (!mem_dc_) return;
    const float w = rect.right - rect.left;
    const float h = rect.bottom - rect.top;
    if (w < 8.0f || h < 8.0f) return;

    const theme::Color bg = theme::blend_over(theme::with_alpha(t.window_bg, t.is_dark ? 0.55f : 0.72f), t.surface_card);
    fill_rect(rect, bg);
    draw_line(rect.left, rect.top + h * 0.5f, rect.right, rect.top + h * 0.5f,
              theme::blend_over(theme::with_alpha(line_color, 0.16f), bg), 1.0f);

    const size_t n = series.size();
    if (n >= 2) {
        const int px_l = px(rect.left) + 1;
        const int px_t = px(rect.top) + 1;
        const int px_r = px(rect.right) - 1;
        const int px_b = px(rect.bottom) - 1;
        const float px_w = static_cast<float>(std::max(1, px_r - px_l));
        const float px_h = static_cast<float>(std::max(1, px_b - px_t));

        const size_t cap = std::min<size_t>(n, 60);
        const float step_x = px_w / 59.0f;
        const float start_x = static_cast<float>(px_r) - step_x * static_cast<float>(cap - 1);
        POINT pts[62];
        for (size_t i = 0; i < cap; ++i) {
            const float v = std::clamp(series.at(n - cap + i) / 100.0f, 0.0f, 1.0f);
            pts[i].x = static_cast<LONG>(std::lround(start_x + step_x * static_cast<float>(i)));
            pts[i].y = static_cast<LONG>(std::lround(static_cast<float>(px_b) - v * (px_h - 1.0f)));
        }
        pts[cap] = POINT{pts[cap - 1].x, px_b};
        pts[cap + 1] = POINT{pts[0].x, px_b};

        const int saved = SaveDC(mem_dc_);
        IntersectClipRect(mem_dc_, px_l, px_t, px_r + 1, px_b + 1);

        const theme::Color fill_c = theme::blend_over(theme::with_alpha(line_color, t.is_dark ? 0.28f : 0.22f), bg);
        SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
        SelectObject(mem_dc_, GetStockObject(NULL_PEN));
        SetDCBrushColor(mem_dc_, fill_c.to_colorref());
        Polygon(mem_dc_, pts, static_cast<int>(cap + 2));

        HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1.2f)), line_color.to_colorref());
        HGDIOBJ old_p = SelectObject(mem_dc_, pen);
        Polyline(mem_dc_, pts, static_cast<int>(cap));
        SelectObject(mem_dc_, old_p);
        DeleteObject(pen);

        RestoreDC(mem_dc_, saved);

        if (hover && hover->mouse_x >= rect.left && hover->mouse_x <= rect.right &&
            hover->mouse_y >= rect.top && hover->mouse_y <= rect.bottom) {
            const float mpx = static_cast<float>(px(hover->mouse_x));
            const int idx = std::clamp(static_cast<int>(std::lround((mpx - start_x) / step_x)), 0, static_cast<int>(cap) - 1);
            const float dot_x_dip = static_cast<float>(pts[idx].x) / std::max(0.5f, dpi_scale_);
            const float dot_y_dip = static_cast<float>(pts[idx].y) / std::max(0.5f, dpi_scale_);
            const float val = series.at(n - cap + static_cast<size_t>(idx));

            draw_line(dot_x_dip, rect.top + 1.0f, dot_x_dip, rect.bottom - 1.0f,
                      theme::blend_over(theme::with_alpha(t.text_secondary, 0.45f), bg), 1.0f);
            const int cxp = px(dot_x_dip), cyp = px(dot_y_dip);
            const int r_in = std::max(2, px(2.5f));
            SelectObject(mem_dc_, GetStockObject(DC_BRUSH));
            SelectObject(mem_dc_, GetStockObject(NULL_PEN));
            SetDCBrushColor(mem_dc_, line_color.to_colorref());
            Ellipse(mem_dc_, cxp - r_in, cyp - r_in, cxp + r_in + 1, cyp + r_in + 1);

            const float sec_ago = static_cast<float>(static_cast<int>(cap) - 1 - idx) * std::max(0.1f, hover->tick_sec);
            wchar_t tip[48]{};
            if (sec_ago < 0.05f) ht::win::fmt_w(tip, 48, L"0s \x00B7 %.1f%%", val);
            else ht::win::fmt_w(tip, 48, L"-%.0fs \x00B7 %.1f%%", sec_ago, val);
            const float tw = std::min(rect.width() - 6.0f, std::ceil(measure_text_width(tip, FontStyle::MonoSmall)) + 10.0f);
            const float th = 17.0f;
            float tx = (dot_x_dip + 6.0f + tw <= rect.right - 3.0f) ? (dot_x_dip + 6.0f) : (dot_x_dip - tw - 6.0f);
            tx = std::clamp(tx, rect.left + 3.0f, std::max(rect.left + 3.0f, rect.right - tw - 3.0f));
            const float ty = std::max(rect.top + 18.0f, rect.bottom - th - 4.0f);
            const RectF tip_r = make_rect(tx, ty, tx + tw, ty + th);
            fill_rounded_rect(tip_r, 4.0f, t.surface_elevated);
            stroke_rounded_rect(tip_r, 4.0f, theme::blend_over(theme::with_alpha(line_color, 0.72f), t.border_subtle), 1.0f);
            draw_text(tip, tip_r, t.text_primary, FontStyle::MonoSmall, TextAlign::Center, true);
        }
    }

    stroke_rounded_rect(rect, 2.0f, theme::blend_over(theme::with_alpha(line_color, 0.45f), bg), 1.0f);
}

float Renderer::eval_cubic_bezier(float x1, float y1, float x2, float y2, float t) noexcept {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    // Fast 5-iteration Newton-Raphson solving Bx(u) = t, then evaluate By(u)
    const float cx = 3.0f * x1;
    const float bx = 3.0f * (x2 - x1) - cx;
    const float ax = 1.0f - cx - bx;
    const float cy = 3.0f * y1;
    const float by = 3.0f * (y2 - y1) - cy;
    const float ay = 1.0f - cy - by;

    float u = t;
    for (int i = 0; i < 5; ++i) {
        const float x = ((ax * u + bx) * u + cx) * u - t;
        const float dx = (3.0f * ax * u + 2.0f * bx) * u + cx;
        if (std::fabs(dx) < 1e-5f) break;
        u = std::clamp(u - x / dx, 0.0f, 1.0f);
    }
    return ((ay * u + by) * u + cy) * u;
}

void Renderer::release_transition_buffers() {
    if (trans_from_bits_) {
        VirtualFree(trans_from_bits_, 0, MEM_RELEASE);
        trans_from_bits_ = nullptr;
    }
    if (trans_to_bits_) {
        VirtualFree(trans_to_bits_, 0, MEM_RELEASE);
        trans_to_bits_ = nullptr;
    }
    if (trans_mix_dc_ && trans_mix_old_) {
        SelectObject(trans_mix_dc_, trans_mix_old_);
        trans_mix_old_ = nullptr;
    }
    if (trans_mix_bmp_) {
        DeleteObject(trans_mix_bmp_);
        trans_mix_bmp_ = nullptr;
    }
    if (trans_mix_dc_) {
        DeleteDC(trans_mix_dc_);
        trans_mix_dc_ = nullptr;
    }
    trans_mix_bits_ = nullptr;
    if (trans_rail_dc_ && trans_rail_old_) {
        SelectObject(trans_rail_dc_, trans_rail_old_);
        trans_rail_old_ = nullptr;
    }
    if (trans_rail_bmp_) {
        DeleteObject(trans_rail_bmp_);
        trans_rail_bmp_ = nullptr;
    }
    if (trans_rail_dc_) {
        DeleteDC(trans_rail_dc_);
        trans_rail_dc_ = nullptr;
    }
    trans_x_px_ = 0;
    trans_y_px_ = 0;
    trans_w_px_ = 0;
    trans_h_px_ = 0;
    trans_region_dip_ = RectF{};
    rail_strip_x_ = 0;
    rail_strip_y_ = 0;
    rail_strip_w_ = 0;
    rail_strip_h_ = 0;
}

bool Renderer::capture_transition_from(RectF region) {
    if (!mem_dc_ || !hwnd_ || buf_w_px_ == 0 || buf_h_px_ == 0) return false;
    const int x = std::max(0, px(region.left));
    const int y = std::max(0, px(region.top));
    const int w = std::min<int>(static_cast<int>(buf_w_px_) - x, px(region.width()));
    const int h = std::min<int>(static_cast<int>(buf_h_px_) - y, px(region.height()));
    if (w <= 4 || h <= 4) return false;

    release_transition_buffers();

    const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * sizeof(uint32_t);
    trans_from_bits_ = static_cast<uint32_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!trans_from_bits_) return false;

    HDC screen_dc = GetDC(hwnd_);
    trans_mix_dc_ = CreateCompatibleDC(screen_dc);
    if (trans_mix_dc_) {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // Top-down 32-bit 0x00RRGGBB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        trans_mix_bmp_ = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        trans_mix_bits_ = static_cast<uint32_t*>(bits);
    }
    ReleaseDC(hwnd_, screen_dc);

    if (!trans_mix_dc_ || !trans_mix_bmp_ || !trans_mix_bits_) {
        release_transition_buffers();
        return false;
    }

    trans_mix_old_ = static_cast<HBITMAP>(SelectObject(trans_mix_dc_, trans_mix_bmp_));
    BitBlt(trans_mix_dc_, 0, 0, w, h, mem_dc_, x, y, SRCCOPY);
    GdiFlush();
    std::memcpy(trans_from_bits_, trans_mix_bits_, bytes);

    trans_x_px_ = x;
    trans_y_px_ = y;
    trans_w_px_ = w;
    trans_h_px_ = h;
    trans_region_dip_ = region;
    return true;
}

bool Renderer::capture_transition_to(RectF region) {
    if (!mem_dc_ || !trans_mix_dc_ || !trans_mix_bits_ || !trans_from_bits_ || trans_w_px_ <= 0 || trans_h_px_ <= 0) {
        return false;
    }
    const int x = std::max(0, px(region.left));
    const int y = std::max(0, px(region.top));
    if (x + trans_w_px_ > static_cast<int>(buf_w_px_) || y + trans_h_px_ > static_cast<int>(buf_h_px_)) {
        release_transition_buffers();
        return false;
    }

    const size_t bytes = static_cast<size_t>(trans_w_px_) * static_cast<size_t>(trans_h_px_) * sizeof(uint32_t);
    if (!trans_to_bits_) {
        trans_to_bits_ = static_cast<uint32_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!trans_to_bits_) {
            release_transition_buffers();
            return false;
        }
    }

    BitBlt(trans_mix_dc_, 0, 0, trans_w_px_, trans_h_px_, mem_dc_, x, y, SRCCOPY);
    GdiFlush();
    std::memcpy(trans_to_bits_, trans_mix_bits_, bytes);
    trans_x_px_ = x;
    trans_y_px_ = y;
    trans_region_dip_ = region;
    return true;
}

void Renderer::capture_transition_rail_strip(RectF strip_rect) {
    if (!mem_dc_ || !hwnd_ || buf_w_px_ == 0 || buf_h_px_ == 0) return;
    const int x = std::max(0, px(strip_rect.left));
    const int y = std::max(0, px(strip_rect.top));
    const int w = std::min<int>(static_cast<int>(buf_w_px_) - x, px(strip_rect.width()));
    const int h = std::min<int>(static_cast<int>(buf_h_px_) - y, px(strip_rect.height()));
    if (w <= 0 || h <= 0) return;

    if (trans_rail_dc_ && trans_rail_old_) {
        SelectObject(trans_rail_dc_, trans_rail_old_);
        trans_rail_old_ = nullptr;
    }
    if (trans_rail_bmp_) {
        DeleteObject(trans_rail_bmp_);
        trans_rail_bmp_ = nullptr;
    }
    if (!trans_rail_dc_) {
        HDC screen_dc = GetDC(hwnd_);
        trans_rail_dc_ = CreateCompatibleDC(screen_dc);
        ReleaseDC(hwnd_, screen_dc);
    }
    if (!trans_rail_dc_) return;

    HDC screen_dc = GetDC(hwnd_);
    trans_rail_bmp_ = CreateCompatibleBitmap(screen_dc, w, h);
    ReleaseDC(hwnd_, screen_dc);
    if (!trans_rail_bmp_) return;

    trans_rail_old_ = static_cast<HBITMAP>(SelectObject(trans_rail_dc_, trans_rail_bmp_));
    BitBlt(trans_rail_dc_, 0, 0, w, h, mem_dc_, x, y, SRCCOPY);
    rail_strip_x_ = x;
    rail_strip_y_ = y;
    rail_strip_w_ = w;
    rail_strip_h_ = h;
}

void Renderer::restore_transition_rail_strip() {
    if (!mem_dc_ || !trans_rail_dc_ || rail_strip_w_ <= 0 || rail_strip_h_ <= 0) return;
    BitBlt(mem_dc_, rail_strip_x_, rail_strip_y_, rail_strip_w_, rail_strip_h_,
           trans_rail_dc_, 0, 0, SRCCOPY);
}

void Renderer::composite_page_transition(RectF region, float eased_p, int direction, const theme::SemanticTheme& t, bool is_final) {
    if (!mem_dc_ || !trans_mix_dc_ || !trans_mix_bits_ || !trans_from_bits_ || !trans_to_bits_) return;

    const int dst_x = std::max(0, px(region.left));
    const int dst_y = std::max(0, px(region.top));
    const int w = trans_w_px_;
    const int h = trans_h_px_;
    if (w <= 4 || h <= 4) return;

    if (is_final || eased_p >= 0.996f) {
        std::memcpy(trans_mix_bits_, trans_to_bits_, static_cast<size_t>(w) * static_cast<size_t>(h) * sizeof(uint32_t));
        BitBlt(mem_dc_, dst_x, dst_y, w, h, trans_mix_dc_, 0, 0, SRCCOPY);
        return;
    }

    const float p = std::clamp(eased_p, 0.0f, 1.0f);
    // WinUI 3 / Fluent 2 smooth simultaneous crossfade + subtle directional glide:
    //   - Outgoing fades out (1 -> 0) retreating gently (-10 DIP * dir)
    //   - Incoming fades in (0 -> 1) gliding smoothly into place (+16 DIP * dir -> 0)
    const float dir = (direction >= 0) ? 1.0f : -1.0f;
    const int out_dy = static_cast<int>(std::lround(-10.0f * dpi_scale_ * dir * p));
    const int in_dy = static_cast<int>(std::lround(16.0f * dpi_scale_ * dir * (1.0f - p)));

    const uint32_t a = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(p * 256.0f)), 0, 256));
    const uint32_t ia = 256u - a;

    const uint32_t bg_r = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(t.window_bg.r * 255.0f)), 0, 255));
    const uint32_t bg_g = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(t.window_bg.g * 255.0f)), 0, 255));
    const uint32_t bg_b = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(t.window_bg.b * 255.0f)), 0, 255));
    const uint32_t bg_px = (bg_r << 16) | (bg_g << 8) | bg_b;

    const size_t row_elems = static_cast<size_t>(w);
    const bool use_avx2 = cpu_has_avx2_;

    for (int y = 0; y < h; ++y) {
        const int sy_out = y - out_dy;
        const int sy_in = y - in_dy;
        const bool has_out = (sy_out >= 0 && sy_out < h);
        const bool has_in = (sy_in >= 0 && sy_in < h);
        uint32_t* dst = trans_mix_bits_ + static_cast<size_t>(y) * row_elems;

        if (has_out && has_in) {
            const uint32_t* s0 = trans_from_bits_ + static_cast<size_t>(sy_out) * row_elems;
            const uint32_t* s1 = trans_to_bits_ + static_cast<size_t>(sy_in) * row_elems;
            if (use_avx2) blend_row_avx2(dst, s0, s1, w, a, ia);
            else blend_row_swar(dst, s0, s1, w, a, ia);
        } else if (has_in) {
            blend_row_const(dst, trans_to_bits_ + static_cast<size_t>(sy_in) * row_elems, bg_px, w, a, ia);
        } else if (has_out) {
            blend_row_const(dst, trans_from_bits_ + static_cast<size_t>(sy_out) * row_elems, bg_px, w, ia, a);
        } else {
            for (int x = 0; x < w; ++x) dst[x] = bg_px;
        }
    }

    BitBlt(mem_dc_, dst_x, dst_y, w, h, trans_mix_dc_, 0, 0, SRCCOPY);
}

} // namespace ht::ui
