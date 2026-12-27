#include "i18n.hpp"
#include "generated_i18n.hpp"

#include <cstring>
#include <vector>

namespace ht::i18n {
namespace {

constexpr size_t kTableRows = static_cast<size_t>(S::Count);
constexpr size_t kLangCols = static_cast<size_t>(Lang::Count);
constexpr size_t kProcRows = packed::kI18nProcRows;

static_assert(packed::kI18nTableRows == kTableRows,
              "generated_i18n.hpp row count must match i18n::S::Count");
static_assert(packed::kI18nRawSize < 65536,
              "i18n raw UTF-8 pool exceeds uint16_t offset range");

struct Utf8Pool {
    std::vector<char> pool;
    uint16_t table_offsets[kTableRows * kLangCols]{};
    uint16_t proc_offsets[kProcRows * 5]{};
};

struct WideCache {
    std::vector<wchar_t> pool;
    uint32_t offsets[kTableRows]{};
};

std::atomic<Utf8Pool*> g_utf8_pool{nullptr};
std::atomic<WideCache*> g_wide_caches[kLangCols]{};

Utf8Pool* ensure_utf8_pool() noexcept {
    if (Utf8Pool* p = g_utf8_pool.load(std::memory_order_acquire)) return p;

    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    Utf8Pool* p = g_utf8_pool.load(std::memory_order_relaxed);
    if (!p) {
        p = new Utf8Pool();
        p->pool.assign(packed::kI18nRawSize, '\0');
        char* out = p->pool.data();
        size_t out_pos = 0;
        size_t in_pos = 0;

        while (out_pos < packed::kI18nRawSize && in_pos < packed::kI18nLzssSize) {
            const uint8_t flags = packed::kI18nLzss[in_pos++];
            for (int bit = 0; bit < 8 && out_pos < packed::kI18nRawSize && in_pos < packed::kI18nLzssSize; ++bit) {
                if (((flags >> bit) & 1u) == 0u) {
                    out[out_pos++] = static_cast<char>(packed::kI18nLzss[in_pos++]);
                } else {
                    if (in_pos + 1 >= packed::kI18nLzssSize) break;
                    const uint8_t lo = packed::kI18nLzss[in_pos++];
                    const uint8_t hi = packed::kI18nLzss[in_pos++];
                    const size_t dist = (static_cast<size_t>(lo) | (static_cast<size_t>(hi & 0xF0u) << 4)) + 1u;
                    const size_t len = static_cast<size_t>(hi & 0x0Fu) + 3u;
                    if (dist == 0 || dist > out_pos) break;
                    for (size_t k = 0; k < len && out_pos < packed::kI18nRawSize; ++k) {
                        out[out_pos] = out[out_pos - dist];
                        ++out_pos;
                    }
                }
            }
        }

        size_t off = 0;
        for (size_t col = 0; col < kLangCols; ++col) {
            for (size_t r = 0; r < kTableRows; ++r) {
                p->table_offsets[r * kLangCols + col] = static_cast<uint16_t>(off);
                while (off < packed::kI18nRawSize && out[off] != '\0') ++off;
                if (off < packed::kI18nRawSize) ++off;
            }
        }
        for (size_t col = 0; col < 5; ++col) {
            for (size_t r = 0; r < kProcRows; ++r) {
                p->proc_offsets[r * 5 + col] = static_cast<uint16_t>(off);
                while (off < packed::kI18nRawSize && out[off] != '\0') ++off;
                if (off < packed::kI18nRawSize) ++off;
            }
        }

        g_utf8_pool.store(p, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&lock);
    return p;
}

WideCache* build_wide_cache(size_t col) noexcept {
    if (WideCache* c = g_wide_caches[col].load(std::memory_order_acquire)) return c;

    Utf8Pool* up = ensure_utf8_pool();
    const char* base = up->pool.data();

    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    WideCache* c = g_wide_caches[col].load(std::memory_order_relaxed);
    if (!c) {
        c = new WideCache();
        size_t total_wchars = 0;
        for (size_t r = 0; r < kTableRows; ++r) {
            const char* s = base + up->table_offsets[r * kLangCols + col];
            const int n = (s && s[0]) ? MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0) : 1;
            total_wchars += static_cast<size_t>(n > 0 ? n : 1);
        }
        c->pool.assign(total_wchars, L'\0');
        size_t pos = 0;
        for (size_t r = 0; r < kTableRows; ++r) {
            c->offsets[r] = static_cast<uint32_t>(pos);
            const char* s = base + up->table_offsets[r * kLangCols + col];
            if (s && s[0]) {
                const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1,
                                                  c->pool.data() + pos,
                                                  static_cast<int>(total_wchars - pos));
                pos += static_cast<size_t>(n > 0 ? n : 1);
            } else {
                c->pool[pos++] = L'\0';
            }
        }
        g_wide_caches[col].store(c, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&lock);
    return c;
}

} // namespace

const char* tr_utf8(Lang lang, S id) noexcept {
    const size_t r = static_cast<size_t>(id);
    const size_t c = static_cast<size_t>(lang);
    if (r >= kTableRows || c >= kLangCols) return "";
    Utf8Pool* up = ensure_utf8_pool();
    return up->pool.data() + up->table_offsets[r * kLangCols + c];
}

const char* tr_active_utf8(S id) noexcept {
    return tr_utf8(active_lang(), id);
}

const wchar_t* tr(Lang lang, S id) noexcept {
    const size_t r = static_cast<size_t>(id);
    const size_t c = static_cast<size_t>(lang);
    if (r >= kTableRows || c >= kLangCols) return L"";
    WideCache* wc = build_wide_cache(c);
    return wc->pool.data() + wc->offsets[r];
}

const wchar_t* tr_active(S id) noexcept {
    return tr(active_lang(), id);
}

const char* priority_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr S kKeys[6] = {
        S::PrioIdle, S::PrioBelowNormal, S::PrioNormal,
        S::PrioAboveNormal, S::PrioHigh, S::PrioRealtime
    };
    if (idx >= 6 || static_cast<size_t>(lang) >= kLangCols) return "—";
    return tr_utf8(lang, kKeys[idx]);
}

const char* proc_status_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr S kKeys[5] = {
        S::StateRunning, S::StatusSuspended, S::StatusHighUsage,
        S::StatusSystem, S::BtnEcoMode
    };
    const size_t c = static_cast<size_t>(lang) < kLangCols ? static_cast<size_t>(lang) : 0u;
    const S key = (idx < 5) ? kKeys[idx] : kKeys[0];
    return tr_utf8(static_cast<Lang>(c), key);
}

const char* svc_state_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr S kKeys[6] = {
        S::StateRunning, S::StateStopped, S::StatePaused,
        S::StateStartPending, S::StateStopPending, S::StateUnknown
    };
    const size_t c = static_cast<size_t>(lang) < kLangCols ? static_cast<size_t>(lang) : 0u;
    const S key = (idx < 6) ? kKeys[idx] : kKeys[5];
    return tr_utf8(static_cast<Lang>(c), key);
}

const char* system_process_friendly_name(Lang lang, std::string_view lower_exe) noexcept {
    const size_t li = static_cast<size_t>(lang);
    if (li >= kLangCols) return nullptr;
    Utf8Pool* up = ensure_utf8_pool();
    const char* base = up->pool.data();
    for (size_t i = 0; i < kProcRows; ++i) {
        const char* exe = base + up->proc_offsets[i * 5];
        if (lower_exe == exe) {
            return base + up->proc_offsets[i * 5 + 1 + li];
        }
    }
    return nullptr;
}

} // namespace ht::i18n
