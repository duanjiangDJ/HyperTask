#pragma once
// Native Windows 11 Task Manager UI for HyperTask:
// - Pure Win32 GDI renderer (zero Direct2D / DirectWrite / DXGI / GDI+)
// - Branded multi-resolution ICO icon + real 16x16 native app icons & MUI localized names
// - Unified Win11 titlebar (Admin badge beside title) + collapsible icon-only left navigation rail
// - Collapsible multi-process groups in BOTH Grouped & Flat modes + large vector chevron + default expand setting
// - Sortable columns on ALL tables (Processes, App History, Startup, Users, Details, Services)
// - Windows 11 style expandable Users tree matching Processes table layout
// - Fully language-adaptive controls (zh-CN / zh-TW / en-US / ja-JP, auto system default)
// - Redesigned Fluent 2 Settings with modern toggle switches, customizable hotkeys, and official TaskMgr replacement

#include "../core/auto_updater.hpp"
#include "../core/nt_engine.hpp"
#include "../core/process_model.hpp"
#include "../core/process_ops.hpp"
#include "../core/system_info.hpp"
#include "../core/telemetry_service.hpp"
#include "../core/types.hpp"
#include "../theme/i18n.hpp"
#include "../theme/theme.hpp"
#include "renderer.hpp"
#include "settings.hpp"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace ht::ui {

enum class NavPage : uint8_t {
    Processes = 0,
    Performance = 1,
    AppHistory = 2,
    Startup = 3,
    Users = 4,
    Details = 5,
    Services = 6,
    Settings = 7,
};

enum class PerfKind : uint8_t {
    Cpu = 0,
    Memory = 1,
    Disk = 2,
    Network = 3,
    Gpu = 4,
    Npu = 5,
};

struct PerfSelection {
    PerfKind kind = PerfKind::Cpu;
    int index = 0;

    bool operator==(const PerfSelection& o) const noexcept {
        return kind == o.kind && index == o.index;
    }
    bool operator!=(const PerfSelection& o) const noexcept {
        return !(*this == o);
    }
};

inline int pack_perf_sel(PerfSelection s) noexcept {
    return (static_cast<int>(s.kind) << 8) | (s.index & 0xFF);
}

inline PerfSelection unpack_perf_sel(int v) noexcept {
    return PerfSelection{static_cast<PerfKind>((v >> 8) & 0xFF), v & 0xFF};
}

enum class ProcessViewMode : uint8_t {
    Grouped = 0, // Apps / Background / Windows categories + collapsible multi-instance groups
    Flat = 1,    // Flat sorted collapsible multi-instance groups (no category headers)
};

enum class SummaryMode : uint8_t {
    None = 0,
    Overview = 1,
    Graph = 2,
};

enum class DragKind : uint8_t {
    None = 0,
    RailSplitter = 1,
    PerfSplitter = 2,
    ProcColResize = 3,
    DetColResize = 4,
    ProcColReorder = 5,
    DetColReorder = 6,
    VScrollThumb = 7,
    HScrollThumb = 8,
};

enum class ProcRowKind : uint8_t {
    CategoryHeader = 0,
    GroupParent = 1,
    SingleProcess = 2,
};

struct GroupedRowItem {
    ProcRowKind kind = ProcRowKind::SingleProcess;
    core::ProcessCategory category = core::ProcessCategory::Background;
    uint32_t group_count = 0;
    uint32_t record_index = 0;
    uint16_t depth = 0;
    bool expanded = false;
    std::string group_key;
    std::string display_title;
    float agg_cpu = 0.0f;
    float agg_gpu = 0.0f;
    uint64_t agg_mem = 0;
    uint64_t agg_disk_bps = 0;
    uint64_t agg_net_bps = 0;
    uint32_t agg_net_conns = 0;
    uint32_t agg_threads = 0;
};

struct HitTarget {
    RectF rect{};
    int kind = 0;
    int param = 0;
    uint32_t extra = 0;
};

enum class HotkeyAction : uint8_t {
    PauseResume = 0,
    RefreshNow = 1,
    ToggleRail = 2,
    ToggleOverview = 3,
    ToggleGraph = 4,
    ToggleAnim = 5,
    Count
};

class AppWindow {
public:
    AppWindow();
    ~AppWindow();
    AppWindow(const AppWindow&) = delete;
    AppWindow& operator=(const AppWindow&) = delete;

    void configure_startup_bench(int64_t start_qpc, const std::wstring& out_path) {
        bench_start_qpc_ = start_qpc;
        bench_out_path_ = out_path;
        bench_mode_ = !out_path.empty();
    }

    bool create(HINSTANCE instance, int show_cmd, int initial_tab = -1);
    int run_message_loop();

private:
    static LRESULT CALLBACK wnd_proc_thunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle_message(UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle_nchittest(POINT screen_pt) const;

    static DWORD WINAPI sampler_thread_proc(LPVOID param);
    void run_sampler_loop();
    void on_snapshot_ready();
    void start_sampler_thread();
    void stop_sampler_thread();
    static DWORD WINAPI vsync_thread_proc(LPVOID param);
    void vsync_thread_main();
    void ensure_vsync_thread();
    void stop_vsync_thread();
    void update_smooth_graph_pacer();
    [[nodiscard]] float current_smooth_frac() const noexcept;
    void on_smooth_frame();
    void trigger_immediate_sample();
    void on_paint(HDC hdc, bool full_present = false);

    void on_mouse_move(float x, float y);
    void on_left_down(float x, float y, bool double_click);
    void on_left_up();
    void on_right_down(float x, float y);
    void on_mouse_wheel(int delta, bool shift_down);
    void on_key_down(WPARAM vk);
    void on_char(wchar_t ch);
    void on_command(UINT cmd_id);

    void switch_page(NavPage p, bool allow_animate = false);
    void start_page_transition(NavPage old_page, NavPage new_page);
    void start_perf_transition(PerfSelection old_res, PerfSelection new_res);
    void finish_page_transition();
    void toggle_rail_collapsed();
    void update_anim_timer();
    [[nodiscard]] double qpc_now_ms() const noexcept;
    [[nodiscard]] bool has_active_ui_anim() const noexcept;
    void advance_ui_animations();
    void start_list_expand_anim(uint8_t kind, uint32_t id, const std::string& key, bool expand);
    void finish_list_expand_anim();
    void set_theme_id(theme::ThemeId next);
    [[nodiscard]] theme::SemanticTheme current_render_theme() const noexcept;
    [[nodiscard]] float nav_item_y(NavPage p, float h) const noexcept;
    [[nodiscard]] RectF perf_right_pane_rect(float w, float h) const noexcept;
    [[nodiscard]] bool is_pressed(int kind, int param = -1) const noexcept;
    [[nodiscard]] float measure_button_w(theme::lucide::IconId icon, const wchar_t* label, float min_w = 52.0f);
    void draw_action_button(const theme::SemanticTheme& t, RectF r, theme::lucide::IconId icon,
                            const wchar_t* label, theme::Color icon_col, int hit_kind,
                            bool enabled = true, int param = 0, bool accent_fill = false);
    struct SegItem { const wchar_t* lbl; int param; bool active; int action = 0; };
    void draw_segmented_track(const theme::SemanticTheme& t, uint8_t seg_id, RectF track,
                              const SegItem* items, size_t count,
                              const float* seg_lx, const float* seg_ly, const float* seg_w,
                              float row_h, int hit_kind);
    [[nodiscard]] const wchar_t* L(i18n::S id) const noexcept { return i18n::tr(lang_, id); }
    void set_language_choice(i18n::LangChoice choice);
    void set_expand_groups_default(bool expand);
    [[nodiscard]] bool is_group_expanded(const std::string& key) const noexcept;
    void toggle_group_expanded(const std::string& key);
    void expand_or_collapse_all_groups(bool expand_all);
    void resolve_row_identity(const std::string& key_lower, uint32_t pid, const std::string& fallback_name,
                              const std::string& window_title, bool prefer_window_title,
                              int& probe_budget, bool& more_pending, HICON& out_icon, std::string& out_label);
    void schedule_icon_probe_followup();
    void load_hotkeys();
    void save_hotkey(HotkeyAction act);
    void reset_hotkeys_to_default();
    [[nodiscard]] static std::wstring format_hotkey(uint32_t chord);
    void maybe_finish_startup_bench();

    void set_summary_mode(SummaryMode mode);
    void jump_to_details_pid(uint32_t pid);
    void rebuild_model();
    void rebuild_grouped_rows();
    void rebuild_details_sorted();
    void sort_history_indices();
    void sort_startup_indices();
    void sort_services_indices();
    void sort_users_list();
    void refresh_startup_list();
    void refresh_services_list();
    void refresh_users_list();
    void refresh_admin_settings_state();
    void select_pid(uint32_t pid);
    [[nodiscard]] bool is_selected_explorer() const noexcept;
    void show_toast(const std::string& msg, bool is_error = false);
    void reset_table_columns(bool details_table);
    void set_search_focused(bool focused) noexcept;
    [[nodiscard]] float current_rail_width() const noexcept;

    // System tray & window flags
    void set_always_on_top(bool on);
    void update_tray_icon(bool add_or_modify);
    void remove_tray_icon();
    void restore_from_tray();

    // Drawing sections
    void draw_titlebar(const theme::SemanticTheme& t, float w);
    void draw_nav_rail(const theme::SemanticTheme& t, float w, float h);
    void draw_vertical_scrollbar(const theme::SemanticTheme& t, RectF track, float content_h, float view_h);
    void draw_horizontal_scrollbar(const theme::SemanticTheme& t, RectF track, float content_w, float view_w);
    void draw_processes_page(const theme::SemanticTheme& t, RectF area);
    void draw_performance_page(const theme::SemanticTheme& t, RectF area);
    void draw_summary_view(const theme::SemanticTheme& t, float w, float h);
    void draw_perf_left_cards(const theme::SemanticTheme& t, RectF left_pane);
    void draw_perf_cpu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false, int socket_idx = 0);
    void draw_perf_memory(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false);
    void draw_perf_disk(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false, int disk_idx = 0);
    void draw_perf_network(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false, int nic_idx = 0);
    void draw_perf_gpu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false, int gpu_idx = 0);
    void draw_perf_npu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only = false);
    void draw_app_history_page(const theme::SemanticTheme& t, RectF area);
    void draw_startup_page(const theme::SemanticTheme& t, RectF area);
    void draw_users_page(const theme::SemanticTheme& t, RectF area);
    void draw_details_page(const theme::SemanticTheme& t, RectF area);
    void draw_services_page(const theme::SemanticTheme& t, RectF area);
    void draw_settings_page(const theme::SemanticTheme& t, RectF area);

    void add_hit(RectF rect, int kind, int param = 0, uint32_t extra = 0);
    bool point_in_rect(float x, float y, RectF r) const noexcept;
    void show_process_context_menu(uint32_t pid, bool from_details);
    void show_service_context_menu(uint32_t pid);
    void show_perf_context_menu();
    void show_column_header_menu(bool details_table);
    void show_gpu_engine_menu(int slot_idx);

    HWND hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;
    HICON app_icon_big_ = nullptr;
    HICON app_icon_small_ = nullptr;
    Renderer renderer_;

    core::NtEngine engine_;
    core::ProcessModel model_;
    core::SystemSnapshot snapshot_{};
    core::SystemSnapshot back_snapshot_{};
    core::ProcessQuery query_{};
    core::ProcessDetails selected_details_{};
    core::HardwareSpecs hw_specs_{};
    core::HardwareSpecs back_hw_specs_{};
    core::ProcessMetaCache meta_cache_{};
    core::AppIdentityCache id_cache_{};
    core::AppHistoryTracker app_history_{};
    core::AutoUpdater updater_{};
    bool auto_update_enabled_ = true;
    bool update_ready_toasted_ = false;

    // Collapsible process groups (used in BOTH Grouped and Flat modes!)
    ProcessViewMode proc_view_mode_ = ProcessViewMode::Grouped;
    bool group_collapsed_[3] = {false, false, false};
    bool expand_groups_by_default_ = false;
    std::unordered_set<std::string> toggled_proc_groups_; // XOR with expand_groups_by_default_
    std::vector<GroupedRowItem> grouped_rows_;

    // Details sorted indices (supports sorting ALL 10 Details columns!)
    std::vector<uint32_t> details_sorted_rec_idx_;
    int details_sort_col_ = 4; // CPU
    bool details_sort_desc_ = true;

    // On-demand tab datasets + per-tab sorting state
    std::vector<core::StartupAppEntry> startup_apps_;
    std::vector<core::UserSessionEntry> user_sessions_;
    std::vector<core::ServiceEntry> services_;
    std::vector<size_t> filtered_startup_idx_;
    std::vector<size_t> filtered_service_idx_;
    std::vector<size_t> filtered_history_idx_;
    int history_sort_col_ = 1; // CPU time
    bool history_sort_desc_ = true;
    int startup_sort_col_ = 0; // Name
    bool startup_sort_desc_ = false;
    int services_sort_col_ = 0; // Display Name
    bool services_sort_desc_ = false;
    int users_sort_col_ = 2; // CPU
    bool users_sort_desc_ = true;
    std::unordered_set<uint32_t> expanded_user_sids_;
    bool users_initialized_expand_ = false;

    int selected_startup_idx_ = -1;
    int selected_service_idx_ = -1;
    int selected_user_sid_ = -1;

    // Customizable keyboard shortcuts (packed: (mods << 16) | vk; mods bit0=Ctrl, bit1=Shift, bit2=Alt)
    uint32_t hotkeys_[static_cast<size_t>(HotkeyAction::Count)] = {
        VK_SPACE, VK_F5, 'M', 'S', 'V', 'A'
    };
    int capturing_hotkey_idx_ = -1;

    // Optional startup readiness benchmark telemetry (--bench-startup)
    bool bench_mode_ = false;
    std::wstring bench_out_path_;
    int64_t bench_start_qpc_ = 0;
    int64_t bench_window_qpc_ = 0;
    int64_t bench_first_paint_qpc_ = 0;
    int64_t bench_cpu_live_qpc_ = 0;
    int64_t bench_live_ready_qpc_ = 0;
    bool bench_done_ = false;

    // Event-driven synchronized background telemetry thread (100% native Win32 SRWLOCK + CreateThread)
    SRWLOCK snap_lock_ = SRWLOCK_INIT;
    HANDLE wake_event_ = nullptr;
    HANDLE sampler_thread_ = nullptr;
    std::atomic<bool> sampler_running_{false};

    // Zero-idle-CPU hardware VBlank (DwmFlush) pacer for smooth Performance graphs (60/120/144/165/240 Hz)
    HANDLE vsync_wake_event_ = nullptr;
    HANDLE vsync_thread_ = nullptr;
    std::atomic<bool> vsync_running_{false};
    std::atomic<bool> vsync_active_{false};
    std::atomic<bool> smooth_frame_pending_{false};
    std::atomic<bool> full_paint_pending_{false};
    int64_t last_sample_qpc_ = 0;
    double smooth_interval_ms_ = 1000.0;
    uint64_t smooth_seq_ = 0;
    std::atomic<bool> paused_{false};
    std::atomic<uint32_t> refresh_ms_{1000};
    std::atomic<bool> window_minimized_{false};
    std::atomic<bool> resume_reset_requested_{false};
    std::atomic<uint8_t> active_page_atomic_{0};
    std::atomic<uint8_t> summary_mode_atomic_{0};
    std::atomic<bool> gpu_col_visible_atomic_{true};
    std::atomic<bool> net_col_visible_atomic_{true};
    std::atomic<bool> hw_static_ready_{false};
    bool hw_static_synced_ = false;
    bool trimmed_after_warmup_ = false;
    bool first_paint_completed_ = false;

    // Preferences & view state
    theme::ThemeId theme_id_ = theme::ThemeId::FluentDarkMica;
    bool theme_anim_active_ = false;
    double theme_anim_start_ms_ = 0.0;
    theme::SemanticTheme theme_anim_from_{};
    theme::SemanticTheme theme_anim_cur_{};
    enum SegId : uint8_t {
        SegRoute0 = 0, SegRoute1, SegRoute2, SegRoute3, SegRoute4, SegRoute5,
        SegLang, SegTheme, SegStartPage, SegRailMetric, SegSpeed,
        SegProcView, SegCpuGraph,
        SegCount
    };
    struct SegAnim {
        bool initialized = false;
        bool active = false;
        int last_idx = -1;
        float from_x = 0.0f, from_y = 0.0f, from_w = 0.0f;
        float cur_x = 0.0f, cur_y = 0.0f, cur_w = 0.0f;
        float to_x = 0.0f, to_y = 0.0f, to_w = 0.0f;
        double start_ms = 0.0;
    };
    std::array<SegAnim, SegCount> seg_anims_{};
    i18n::LangChoice lang_choice_ = i18n::LangChoice::Auto;
    i18n::Lang lang_ = i18n::Lang::ZhCN;
    bool is_admin_ = false;
    core::AccountElevationKind account_elev_kind_ = core::AccountElevationKind::StandardUser;
    bool os_supports_etw_ = true;
    core::TaskManagerOwner taskmgr_owner_ = core::TaskManagerOwner::Windows;
    bool silent_admin_enabled_ = false;
    core::TaskQueryState silent_admin_task_state_ = core::TaskQueryState::Unknown;
    bool svc_installed_ = false;
    bool telemetry_svc_enabled_ = false;
    core::TelemetryEtwState svc_etw_state_ = core::TelemetryEtwState::Idle;
    bool net_admin_banner_dismissed_ = false;
    SettingsScroll settings_scroll_{};
    float settings_pill_y_ = -1.0f;
    float settings_pill_from_y_ = 0.0f;
    double settings_pill_start_ms_ = 0.0;
    int settings_pill_target_sec_ = -1;
    bool routes_expanded_ = false;
    float routes_expand_p_ = 0.0f;
    float routes_expand_from_p_ = 0.0f;
    double routes_expand_start_ms_ = 0.0;
    bool routes_anim_active_ = false;
    struct ListExpandAnim {
        bool active = false;
        bool expanding = true;
        uint8_t kind = 0; // 0=procGroup, 1=procCat, 2=user
        uint32_t id = 0;
        std::string key;
        float from_p = 0.0f;
        float p = 1.0f;
        double start_ms = 0.0;
    } list_expand_{};
    uint32_t native_entries_ = 0;
    std::atomic<uint32_t> rail_metric_{0};
    bool admin_highlight_active_ = false;
    int64_t admin_highlight_start_qpc_ = 0;
    bool icon_probe_timer_running_ = false;
    NavPage page_ = NavPage::Processes;
    NavPage default_start_page_ = NavPage::Processes;
    PerfSelection perf_sel_{};
    float perf_cards_scroll_y_ = 0.0f;
    float perf_cards_max_scroll_ = 0.0f;
    RectF perf_left_pane_rect_{};
    bool cpu_logical_grid_ = false;
    bool always_on_top_ = false;
    bool minimize_to_tray_ = false;
    bool tray_icon_added_ = false;
    bool animations_enabled_ = true;
    bool smooth_graphs_enabled_ = true;
    bool smooth_scroll_enabled_ = true;
    bool wheel_v_active_ = false;
    bool wheel_h_active_ = false;
    bool wheel_perf_active_ = false;
    float wheel_v_target_ = 0.0f;
    float wheel_h_target_ = 0.0f;
    float wheel_perf_target_ = 0.0f;
    double wheel_last_ms_ = 0.0;

    // Zero-idle-cost nonlinear animation state
    enum class TransitionKind : uint8_t { None = 0, NavPage = 1, PerfHardware = 2 };
    bool anim_active_ = false;
    bool anim_need_to_capture_ = false;
    TransitionKind anim_kind_ = TransitionKind::None;
    int64_t anim_start_qpc_ = 0;
    double anim_qpc_freq_ms_ = 1.0;
    double anim_duration_ms_ = 260.0;
    int anim_direction_ = 1;
    RectF anim_region_{};
    float anim_pill_from_y_ = 0.0f;
    float anim_pill_to_y_ = 0.0f;
    float anim_pill_cur_y_ = 0.0f;

    bool rail_anim_active_ = false;
    bool snapshot_deferred_during_anim_ = false;
    bool pending_perf_trim_ = false;
    int64_t rail_anim_start_qpc_ = 0;
    float rail_anim_from_w_ = 184.0f;
    float rail_anim_to_w_ = 184.0f;
    float rail_anim_cur_w_ = 184.0f;
    bool anim_timer_running_ = false;

    std::array<std::array<int, 4>, 8> gpu_quad_slots_{{
        {{0, 1, 2, 3}}, {{0, 1, 2, 3}}, {{0, 1, 2, 3}}, {{0, 1, 2, 3}},
        {{0, 1, 2, 3}}, {{0, 1, 2, 3}}, {{0, 1, 2, 3}}, {{0, 1, 2, 3}},
    }};
    int gpu_menu_target_slot_ = 0;

    SummaryMode summary_mode_ = SummaryMode::None;
    RECT normal_window_rect_{};
    bool normal_was_maximized_ = false;

    bool rail_collapsed_ = false;
    float rail_width_ = 192.0f;
    float perf_left_width_ = 248.0f;

    static constexpr int kProcColCount = 9;
    static constexpr int kDetColCount = 10;
    float proc_col_px_[kProcColCount] = {277.0f, 74.0f, 76.0f, 94.0f, 88.0f, 96.0f, 72.0f, 64.0f, 60.0f};
    bool proc_col_vis_[kProcColCount] = {true, true, true, true, true, true, true, true, true};
    int proc_col_order_[kProcColCount] = {0, 1, 2, 3, 4, 5, 6, 7, 8};

    float det_col_px_[kDetColCount] = {175.0f, 64.0f, 76.0f, 98.0f, 64.0f, 94.0f, 94.0f, 82.0f, 74.0f, 240.0f};
    bool det_col_vis_[kDetColCount] = {true, true, true, true, true, true, true, true, true, true};
    int det_col_order_[kDetColCount] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};

    bool mem_as_percent_ = false;
    bool disk_as_percent_ = false;
    bool net_as_percent_ = false;

    float scroll_offset_ = 0.0f;
    float horiz_scroll_ = 0.0f;
    float max_scroll_y_ = 0.0f;
    float max_scroll_x_ = 0.0f;
    RectF vscroll_track_{};
    RectF hscroll_track_{};

    DragKind drag_kind_ = DragKind::None;
    int drag_col_id_ = -1;
    int drag_order_slot_ = -1;
    int drag_drop_slot_ = -1;
    bool drag_moved_ = false;
    float drag_start_x_ = 0.0f;
    float drag_start_y_ = 0.0f;
    float drag_orig_val_ = 0.0f;
    bool hover_resize_cursor_ = false;
    bool hover_hand_cursor_ = false;
    bool hover_ibeam_cursor_ = false;
    int pressed_hit_kind_ = 0;
    int pressed_hit_param_ = -1;
    uint32_t pressed_hit_extra_ = 0;

    bool search_focused_ = false;
    bool ime_associated_ = false;
    uint32_t last_rail_proc_cnt_ = 0xFFFFFFFFu;
    int last_rail_percent_ = -1;
    int last_tray_cpu_int_ = -1;
    int last_tray_mem_int_ = -1;
    int last_tray_gpu_int_ = -1;
    uint32_t selected_pid_ = 0;
    float hover_x_ = -1.0f;
    float hover_y_ = -1.0f;
    int hovered_row_ = -1;
    int hovered_hit_idx_ = -1;
    uint64_t last_win_enum_tick_ = 0;

    std::string toast_text_;
    bool toast_is_error_ = false;
    uint64_t toast_expire_tick_ = 0;

    RectF search_rect_{};
    RectF cap_pin_rect_{};
    RectF cap_min_rect_{};
    RectF cap_max_rect_{};
    RectF cap_close_rect_{};
    RectF summary_btn1_rect_{};
    RectF summary_btn2_rect_{};

    std::vector<HitTarget> hits_;
    RectF list_viewport_{};
};

} // namespace ht::ui
