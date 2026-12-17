#include "intercpu/LinkEndpoint.hpp"
#include <etl/error_handler.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while(false)
using Endpoint = LinkEndpoint<3>;
using Bytes = std::array<std::uint8_t, 512>;
static constexpr auto contract = 0x42454e31u;

// Two independent endpoints, no hidden backchannel. Every frame crosses its
// public wire-byte API in varying fragments, including actual COBS and CRC.
static bool wire(Endpoint& from, Endpoint& to, MISC::time_t now, bool deliver = true) {
    auto tx = from.nextTx(now);
    if (!tx) return false;
    CHECK(!from.nextTx(now));
    if (deliver) {
        std::size_t pos = 0;
        while (pos < tx->bytes.size()) {
            const auto len = std::min<std::size_t>(1 + pos % 19, tx->bytes.size() - pos);
            to.ingest(tx->bytes.subspan(pos, len), now);
            pos += len;
        }
    }
    CHECK(from.finishTx(tx->ticket, true));
    CHECK(!from.finishTx(tx->ticket, true));
    return true;
}
static void pump(Endpoint& a, Endpoint& b, MISC::time_t now) {
    for (unsigned i=0; i<20; ++i) {
        const bool x = wire(a,b,now), y = wire(b,a,now);
        if (!x && !y) return;
    }
    CHECK(false);
}
static void handshake(Endpoint& a, Endpoint& b, MISC::time_t& now) {
    std::uint64_t nextAttempt = 1000 + now;
    for (int i=0; i<1000 && (!a.ready() || !b.ready()); ++i, now += 10) {
        if (a.state()==LinkState::Down) CHECK(a.begin(++nextAttempt,now));
        if (b.state()==LinkState::Down) CHECK(b.begin(++nextAttempt,now));
        pump(a,b,now);
    }
    std::fprintf(stderr,"handshake now=%u a=%d b=%d session=%llu/%llu tx=%llu/%llu rx=%llu/%llu rej=%llu/%llu\n",now,int(a.state()),int(b.state()),(unsigned long long)a.sessionId(),(unsigned long long)b.sessionId(),(unsigned long long)a.stats().txFrames,(unsigned long long)b.stats().txFrames,(unsigned long long)a.stats().rxFrames,(unsigned long long)b.stats().rxFrames,(unsigned long long)a.stats().rejectedFrames,(unsigned long long)b.stats().rejectedFrames);
    CHECK(a.ready() && b.ready() && a.sessionId() == b.sessionId());
    pump(a,b,now);
}
int main() {
    etl::set_assert_function([](const etl::exception&){ std::abort(); });
    Endpoint a({NodeRole::Display, 1, 0, contract, 576, 3});
    Endpoint b({NodeRole::Engine, 2, 0, contract, 576, 3});
    MISC::time_t now = 1;
    CHECK(a.begin(101,now) && b.begin(201,now));
    CHECK(wire(b,a,now,false)); // lose first HELLO
    handshake(a,b,now);
    CHECK(a.stats().sessionsReady == 1 && b.stats().sessionsReady == 1);
    std::array<Bytes,3> sent{};
    for (unsigned n=0;n<3;++n) for (unsigned i=0;i<512;++i) sent[n][i]=static_cast<std::uint8_t>(i+n*73);
    std::array<RpcKey,3> ak{},bk{};
    for (unsigned i=0;i<3;++i) {
        auto x=a.submit(sent[i],now,500), y=b.submit(sent[2-i],now,500);
        CHECK(x.status==SubmitStatus::Ok && y.status==SubmitStatus::Ok);
        ak[i]=x.key; bk[i]=y.key;
    }
    CHECK(a.submit(sent[0],now,500).status==SubmitStatus::NoCapacity);
    pump(a,b,now);
    std::array<IncomingRpc,3> ai{},bi{};
    for (unsigned i=0;i<3;++i) {
        auto x=a.nextRequest(),y=b.nextRequest(); CHECK(x && y);
        ai[i]=*x; bi[i]=*y;
        CHECK(std::ranges::equal(x->payload,sent[2-i]));
        CHECK(std::ranges::equal(y->payload,sent[i]));
    }
    CHECK(!a.nextRequest() && !b.nextRequest());
    for (int i=2;i>=0;--i) {
        CHECK(a.reply(ai[i].key,ai[i].payload,now));
        CHECK(b.reply(bi[i].key,bi[i].payload,now));
    }
    pump(a,b,now);
    for (unsigned i=0;i<3;++i) {
        auto x=a.result(ak[i]),y=b.result(bk[i]); CHECK(x && y);
        CHECK(x->state==RpcCallState::ReplyAccepted && y->state==RpcCallState::ReplyAccepted);
        CHECK(std::ranges::equal(x->payload,sent[i]) && std::ranges::equal(y->payload,sent[2-i]));
        CHECK(a.releaseResult(ak[i]) && b.releaseResult(bk[i]));
    }
    // Deadline before dispatch: no stale command goes on the wire.
    auto expired=a.submit(sent[0],now,5); CHECK(expired.status==SubmitStatus::Ok);
    now+=10; pump(a,b,now); CHECK(!b.nextRequest());
    CHECK(a.result(expired.key)->state==RpcCallState::TimedOut && a.releaseResult(expired.key));
    auto cancelled=a.submit(sent[0],now,500); CHECK(cancelled.status==SubmitStatus::Ok);
    CHECK(a.cancel(cancelled.key,now)); pump(a,b,now); CHECK(!b.nextRequest());
    CHECK(a.result(cancelled.key)->state==RpcCallState::Cancelled && a.releaseResult(cancelled.key));
    // Deadline after dispatch; late response cannot complete a newer call.
    auto late=a.submit(sent[0],now,20); CHECK(late.status==SubmitStatus::Ok); pump(a,b,now);
    auto incoming=b.nextRequest(); CHECK(incoming); now+=30;
    CHECK(b.reply(incoming->key,incoming->payload,now)); pump(a,b,now);
    CHECK(a.result(late.key)->state==RpcCallState::TimedOut && a.stats().lateReplies==1);
    CHECK(a.releaseResult(late.key));
    // Malformed/oversized packet, then good packet after delimiter.
    std::array<std::uint8_t,kMaxEncodedFrameSize+20> garbage{}; garbage.fill(1); garbage.back()=0;
    b.ingest(garbage,now); CHECK(b.stats().oversizedFrames==1);
    const std::array<std::uint8_t,3> invalid{1,1,0}; b.ingest(invalid,now); CHECK(b.stats().badFrames==1);
    auto old=a.submit(sent[1],now,5000); CHECK(old.status==SubmitStatus::Ok);
    auto tx=a.nextTx(now); CHECK(tx); std::array<std::uint8_t,kMaxEncodedFrameSize> stale{};
    auto staleSize=tx->bytes.size(); std::copy(tx->bytes.begin(),tx->bytes.end(),stale.begin());
    CHECK(a.finishTx(tx->ticket,true)); // lost in wire
    const auto oldSession=a.sessionId(); b.reset(); CHECK(b.begin(202,now));
    // Rebooted peer must not accept delayed packet from old session.
    b.ingest({stale.data(),staleSize},now); CHECK(!b.nextRequest());
    for (unsigned i=0;i<400 && a.ready();++i) { now+=10; pump(a,b,now); }
    CHECK(a.state()==LinkState::Down); CHECK(a.result(old.key)->state==RpcCallState::LinkLost);
    CHECK(a.releaseResult(old.key)); CHECK(a.begin(102,now));
    // Engine's discovery phase may have expired as well.
    if (b.state()==LinkState::Down) CHECK(b.begin(203,now));
    handshake(a,b,now); CHECK(a.sessionId()!=oldSession);
    b.ingest({stale.data(),staleSize},now); CHECK(!b.nextRequest());
    // Driver failure closes the session, never retries a possibly executed call.
    auto fresh=a.submit(sent[2],now,500); CHECK(fresh.status==SubmitStatus::Ok);
    tx=a.nextTx(now); CHECK(tx); CHECK(a.finishTx(tx->ticket,false));
    CHECK(a.state()==LinkState::Down && a.result(fresh.key)->state==RpcCallState::LinkLost);
    CHECK(a.releaseResult(fresh.key));
    std::puts("two-endpoint fragmented wire, parallel RPC, timeouts and reset: PASS");
}
