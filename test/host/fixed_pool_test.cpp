#include "memory/FixedObjectPool.hpp"
#include <etl/error_handler.h>
#include <etl/queue.h>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <type_traits>
#include <utility>

namespace {
bool tracking = false;
std::size_t allocations = 0;
void noteAllocation() noexcept { if (tracking) ++allocations; }
[[noreturn]] void invariantFailure(const etl::exception&) { std::abort(); }

struct Item {
    std::uint32_t value{};
    std::uint32_t* destroyed{};
    Item() noexcept = default;
    ~Item() noexcept { if (destroyed != nullptr) ++*destroyed; }
};
}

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
    using Pool = util::FixedObjectPool<Item, 2>;
    using Lease = Pool::Lease;
    static_assert(!std::is_copy_constructible_v<Lease>);
    static_assert(!std::is_copy_assignable_v<Lease>);
    static_assert(std::is_nothrow_move_constructible_v<Lease>);
    static_assert(std::is_nothrow_move_assignable_v<Lease>);

    Pool pool;
    CHECK:
    if (pool.available() != 2 || pool.inUse() != 0 || pool.highWatermark() != 0) return 1;

    tracking = true;
    std::uint32_t destroyed = 0;
    auto a = pool.tryAcquire();
    auto b = pool.tryAcquire();
    auto exhausted = pool.tryAcquire();
    if (!a || !b || exhausted || pool.available() != 0 || pool.inUse() != 2) return 2;
    if (pool.failedAcquires() != 1 || pool.highWatermark() != 2) return 3;
    a->value = 17; a->destroyed = &destroyed;
    b->value = 29; b->destroyed = &destroyed;

    Lease moved{std::move(a)};
    if (a || !moved || moved->value != 17) return 4;
    Lease assigned;
    assigned = std::move(moved);
    if (moved || !assigned || assigned->value != 17) return 5;

    // ETL's fixed queue supports move-only values. The queue transfers the
    // lease; it never duplicates ownership.
    etl::queue<Lease, 2> queue;
    queue.push(std::move(assigned));
    if (assigned || queue.empty() || pool.inUse() != 2) return 6;
    Lease received;
    received = std::move(queue.front());
    queue.pop();
    if (!queue.empty() || !received || received->value != 17) return 7;

    received.reset();
    if (pool.available() != 1 || destroyed != 1) return 8;
    auto c = pool.tryAcquire();
    if (!c || pool.inUse() != 2 || c->value != 0) return 9;
    c->destroyed = &destroyed;
    b.reset();
    c.reset();
    if (!pool.available() || pool.inUse() != 0 || destroyed != 3) return 10;
    if (pool.highWatermark() != 2 || pool.failedAcquires() != 1) return 11;

    tracking = false;
    if (allocations != 0) return 12;
    std::puts("FixedObjectPool: bounded capacity, move-only lease, ETL queue transfer, destruction and zero allocations PASS");
}
