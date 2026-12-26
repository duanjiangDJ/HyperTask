// Ultra-lean -fno-exceptions -fno-rtti C++ runtime overrides for HyperTask.exe.
// Prevents GNU libstdc++ functexcept/vterminate/cp-demangle/eh_alloc/libwinpthread/mingw_pformat
// (~150+ KB of dead exception & demangling machinery) from being linked into our pure Win32 binary.
#include <windows.h>

#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

[[noreturn]] void fatal_oom_or_contract() noexcept {
    ExitProcess(STATUS_FATAL_APP_EXIT);
}

} // namespace

void* operator new(std::size_t n) {
    void* p = std::malloc(n ? n : 1);
    if (!p) fatal_oom_or_contract();
    return p;
}

void* operator new[](std::size_t n) {
    return ::operator new(n);
}

void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    return std::malloc(n ? n : 1);
}

void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
    return std::malloc(n ? n : 1);
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete[](void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

void operator delete(void* p, const std::nothrow_t&) noexcept {
    std::free(p);
}

void operator delete[](void* p, const std::nothrow_t&) noexcept {
    std::free(p);
}

#if defined(__cpp_aligned_new)
void* operator new(std::size_t n, std::align_val_t al) {
    const std::size_t a = static_cast<std::size_t>(al);
    void* p = _aligned_malloc(n ? n : 1, a < sizeof(void*) ? sizeof(void*) : a);
    if (!p) fatal_oom_or_contract();
    return p;
}

void* operator new[](std::size_t n, std::align_val_t al) {
    return ::operator new(n, al);
}

void operator delete(void* p, std::align_val_t) noexcept {
    _aligned_free(p);
}

void operator delete[](void* p, std::align_val_t) noexcept {
    _aligned_free(p);
}

void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
    _aligned_free(p);
}

void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
    _aligned_free(p);
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#define HT_USED __attribute__((used))
#else
#define HT_USED
#endif

extern "C" HT_USED [[noreturn]] void __cxa_pure_virtual() {
    fatal_oom_or_contract();
}

extern "C" HT_USED [[noreturn]] void __cxa_deleted_virtual() {
    fatal_oom_or_contract();
}

#if defined(__GLIBCXX__)
namespace __gnu_cxx {
HT_USED [[noreturn]] void __verbose_terminate_handler() {
    fatal_oom_or_contract();
}
} // namespace __gnu_cxx

namespace std {
HT_USED [[noreturn]] void __throw_bad_alloc() { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_bad_array_new_length() { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_length_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_logic_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_domain_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_invalid_argument(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_out_of_range(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_out_of_range_fmt(const char*, ...) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_runtime_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_overflow_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_underflow_error(const char*) { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void __throw_bad_function_call() { fatal_oom_or_contract(); }
HT_USED [[noreturn]] void terminate() noexcept { fatal_oom_or_contract(); }
} // namespace std

extern "C" HT_USED void* __cxa_allocate_exception(std::size_t) noexcept {
    fatal_oom_or_contract();
}
extern "C" HT_USED void __cxa_free_exception(void*) noexcept {}
extern "C" HT_USED [[noreturn]] void __cxa_throw(void*, void*, void (*)(void*)) {
    fatal_oom_or_contract();
}
extern "C" HT_USED void* __cxa_begin_catch(void*) noexcept {
    fatal_oom_or_contract();
}
extern "C" HT_USED void __cxa_end_catch() noexcept {}
extern "C" HT_USED [[noreturn]] void __cxa_rethrow() {
    fatal_oom_or_contract();
}

#if defined(_WIN64) && !defined(__aarch64__)
extern "C" HT_USED int __gxx_personality_seh0(void*, void*, void*, void*) {
    return 1; // ExceptionContinueSearch
}
#else
extern "C" HT_USED int __gxx_personality_v0(int, int, unsigned long long, void*, void*) {
    return 1;
}
#endif
#endif
