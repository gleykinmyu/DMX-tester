#include "time/ms_timer.hpp"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)
using MISC::MsTimer;
using MISC::ReplyTimer;
static_assert(sizeof(MsTimer) == sizeof(MISC::time_t));
int main() {
    MsTimer t;
    CHECK(!t.isRunning() && !t.timedOut(0));
    CHECK(t.start(100, 50));
    CHECK(!t.startOnce(110, 50));
    CHECK(!t.timedOut(149) && t.timedOut(150));
    CHECK(!t.start(100, MsTimer::kHalfModulus));
    CHECK(t.timedOut(150)); // Failed start does not alter previous deadline.
    t.stop();
    CHECK(t.startOnce(200, 10) && !t.timedOut(209) && t.timedOut(210));
    constexpr auto max = std::numeric_limits<MISC::time_t>::max();
    CHECK(t.start(max - 4, 10));
    CHECK(!t.timedOut(max) && !t.timedOut(4) && t.timedOut(5));
    CHECK(t.start(max - 4, 5)); // Original zero-sentinel policy.
    CHECK(!t.timedOut(0) && t.timedOut(1));
    CHECK(t.start(10, 0) && t.timedOut(10));
    ReplyTimer r(2);
    CHECK(!r.isWaiting() && !r.extend(0, 10));
    CHECK(r.start(10, 20, false) && !r.isWaiting());
    CHECK(r.timedOut(30) && r.start(30, 20));
    CHECK(r.isWaiting() && r.attempts() == 2 && r.isAttemptsOver());
    CHECK(r.extend(40, 20) && !r.timedOut(59) && r.timedOut(60));
    CHECK(!r.start(60, 20) && r.attempts() == 2);
    r.clear();
    CHECK(!r.isRunning() && !r.isWaiting() && r.attempts() == 0);
    ReplyTimer many(255);
    for (unsigned i = 0; i < 255; ++i) CHECK(many.start(i, 1));
    CHECK(!many.start(255, 1) && many.attempts() == 255);
    ReplyTimer disabled(0);
    CHECK(!disabled.start(0, 10));
    std::puts("MsTimer/ReplyTimer wrap, bounds, attempts PASS");
}
