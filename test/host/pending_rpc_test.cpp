#include "intercpu/PendingRpcTable.hpp"
#include <cstdio>
#include <cstdlib>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)
int main() {
    PendingRpcTable<1> single;
    CHECK(single.start(0, 500).status == RpcStartStatus::LinkDown);
    CHECK(single.openSession(77, 1));
    CHECK(!single.openSession(78, 1));
    CHECK(single.start(0, 0).status == RpcStartStatus::InvalidTimeout);
    auto a = single.start(100, 500);
    CHECK(a.status == RpcStartStatus::Ok);
    CHECK(single.start(100, 500).status == RpcStartStatus::WindowFull);
    CHECK(single.matchReply(a.key, 600) == RpcReplyMatch::TimedOut);
    CHECK(single.start(600, 500).status == RpcStartStatus::TableFull);
    CHECK(single.take(a.key) == RpcCallState::TimedOut);
    auto b = single.start(600, 500);
    CHECK(b.status == RpcStartStatus::Ok && b.key != a.key);
    CHECK(single.matchReply(a.key, 601) == RpcReplyMatch::Unknown);
    CHECK(single.acceptReply(b.key, 601) == RpcReplyMatch::Matched);
    CHECK(single.acceptReply(b.key, 602) == RpcReplyMatch::NoLongerPending);
    CHECK(single.take(b.key) == RpcCallState::ReplyAccepted);

    PendingRpcTable<3> multi;
    CHECK(multi.openSession(99, 3));
    auto x = multi.start(1000, 100);
    auto y = multi.start(1000, 500);
    auto z = multi.start(1000, 500);
    CHECK(x.status == RpcStartStatus::Ok && y.status == RpcStartStatus::Ok && z.status == RpcStartStatus::Ok);
    CHECK(multi.pendingCount() == 3 && multi.start(1000, 500).status == RpcStartStatus::WindowFull);
    CHECK(multi.acceptReply(z.key, 1020) == RpcReplyMatch::Matched);
    CHECK(multi.acceptReply(y.key, 1030) == RpcReplyMatch::Matched);
    CHECK(multi.expire(1100) == 1);
    CHECK(multi.matchReply(x.key, 1101) == RpcReplyMatch::TimedOut);
    CHECK(multi.take(y.key) == RpcCallState::ReplyAccepted);
    CHECK(multi.take(z.key) == RpcCallState::ReplyAccepted);
    CHECK(multi.take(x.key) == RpcCallState::TimedOut);
    auto c = multi.start(1101, 100);
    auto d = multi.start(1101, 100);
    CHECK(c.status == RpcStartStatus::Ok && d.status == RpcStartStatus::Ok);
    CHECK(multi.cancel(c.key, 1102));
    CHECK(!multi.cancel(c.key, 1102));
    multi.closeSession();
    CHECK(multi.activeSession() == 0);
    CHECK(!multi.openSession(99, 3));
    CHECK(multi.openSession(100, 1));
    CHECK(multi.matchReply(d.key, 1103) == RpcReplyMatch::WrongSession);
    auto e = multi.start(1103, 500);
    CHECK(e.status == RpcStartStatus::Ok && e.key.correlation == x.key.correlation);
    CHECK(multi.start(1103, 500).status == RpcStartStatus::WindowFull);
    CHECK(multi.take(c.key) == RpcCallState::Cancelled);
    CHECK(multi.take(d.key) == RpcCallState::LinkLost);
    CHECK(multi.acceptReply(e.key, 1104) == RpcReplyMatch::Matched);
    CHECK(multi.take(e.key) == RpcCallState::ReplyAccepted);

    PendingRpcTable<1> wrap;
    CHECK(wrap.openSession(101, 1));
    auto w = wrap.start(0xFFFFFF00u, 500);
    CHECK(w.status == RpcStartStatus::Ok);
    CHECK(wrap.matchReply(w.key, 243) == RpcReplyMatch::Matched);
    CHECK(wrap.matchReply(w.key, 244) == RpcReplyMatch::TimedOut);
    std::printf("PendingRpcTable<1>=%zu bytes, <3>=%zu bytes; out-of-order replies, timeout, cancellation, session rollover PASS\n",
        sizeof(PendingRpcTable<1>), sizeof(PendingRpcTable<3>));
}
