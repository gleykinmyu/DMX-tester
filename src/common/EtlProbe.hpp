#pragma once

// Temporary integration probe, shared with host tests; not a new container layer.
#include <etl/vector.h>
#include <etl/queue.h>
#include <etl/pool.h>
#include <etl/string.h>
#include <etl/circular_buffer.h>
#include <etl/error_handler.h>

#include <cstdint>

#if !defined(ETL_CHECK_PUSH_POP) || !defined(ETL_USE_ASSERT_FUNCTION) || defined(ETL_NO_CHECKS) || defined(ETL_THROW_EXCEPTIONS)
#error Unexpected ETL project profile
#endif
static_assert(ETL_USING_STL == 1);

namespace dmx {
[[nodiscard]] inline bool etlProbe() {
    etl::vector<std::uint8_t, 2> v;
    if (v.full()) return false;
    v.push_back(1);
    v.push_back(2);
    if (!v.full() || v.size() != 2 || v[1] != 2) return false;
    // A caller handles full() as an ordinary result; never issue a third push.
    v.pop_back();
    if (v.full() || v.size() != 1) return false;

    etl::queue<std::uint8_t, 2> q;
    q.push(3);
    q.push(4);
    if (!q.full() || q.front() != 3) return false;
    q.pop();
    q.push(5);
    q.pop();
    if (q.front() != 5) return false;
    q.pop();
    if (!q.empty()) return false;

    // ETL 20.48.1 pool::destroy uses is_base_of<U, T>; scalar T
    // fails that check. Exercise real object lifetime instead.
    struct Item {
        std::uint32_t value;
        std::uint32_t& destroyed;
        Item(std::uint32_t v, std::uint32_t& n) noexcept
            : value{v}, destroyed{n} {}
        ~Item() noexcept { ++destroyed; }
    };
    std::uint32_t destroyed = 0;
    etl::pool<Item, 2> p;
    auto* a = p.create(std::uint32_t{7}, destroyed);
    auto* b = p.create(std::uint32_t{9}, destroyed);
    if (a == nullptr || b == nullptr || a == b || !p.full() ||
        a->value != 7 || b->value != 9) return false;
    p.destroy(a);
    if (p.available() != 1 || destroyed != 1) return false;
    auto* c = p.create(std::uint32_t{11}, destroyed);
    if (c == nullptr || c->value != 11 || !p.full()) return false;
    p.destroy(b);
    p.destroy(c);
    if (!p.empty() || p.available() != 2 || destroyed != 3) return false;

    // Scalar pool storage uses allocate/release, not destroy().
    etl::pool<std::uint32_t, 1> scalar;
    auto* raw = scalar.allocate();
    if (raw == nullptr || !scalar.full()) return false;
    scalar.release(raw);
    if (!scalar.empty() || scalar.available() != 1) return false;

    etl::string<8> s{"DMX"};
    if (s.size() != 3 || s[0] != 'D') return false;

    etl::circular_buffer<std::uint8_t, 2> ring;
    ring.push(6);
    ring.push(7);
    if (!ring.full() || ring.front() != 6) return false;
    ring.pop();
    ring.push(8);
    if (ring.front() != 7) return false;
    ring.pop();
    return ring.front() == 8;
}
} // namespace dmx
