#include "common/EtlProbe.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>

namespace {
bool tracking = false;
std::size_t allocations = 0;
void noteAllocation() noexcept {
    if (tracking) ++allocations;
}
[[noreturn]] void invariantFailure(const etl::exception&) {
    std::abort();
}
}

// Track ordinary C++ allocation and direct C allocator references in this
// executable. This does not intercept every allocation inside shared libs.
void* operator new(std::size_t size) {
    noteAllocation();
    if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

#if defined(DMX_TEST_WRAP_ALLOC)
extern "C" {
void* __real_malloc(std::size_t);
void* __real_calloc(std::size_t, std::size_t);
void* __real_realloc(void*, std::size_t);
void* __wrap_malloc(std::size_t n) { noteAllocation(); return __real_malloc(n); }
void* __wrap_calloc(std::size_t n, std::size_t s) { noteAllocation(); return __real_calloc(n, s); }
void* __wrap_realloc(void* p, std::size_t n) { noteAllocation(); return __real_realloc(p, n); }
}
#endif

int main() {
    etl::set_assert_function(invariantFailure);
    tracking = true;
    const bool ok = dmx::etlProbe();
    tracking = false;
    if (!ok) return 1;
    return allocations == 0 ? 0 : 2;
}
