// Byte-stream test of the production portable owner, without ESP hardware.
#include "rpc/LinkPump.hpp"
#include <etl/error_handler.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)
namespace {
using namespace intercpu;
using rpc::LinkPump;
struct Pair {
    LinkPump a{{NodeRole::Display,11,0,7,576,1}}, b{{NodeRole::Engine,22,0,7,576,1}};
    MISC::time_t now=100;
    void transfer(LinkPump& from, LinkPump& to) {
        if (auto t=from.nextTx(now)) {
            // Simulate arbitrary packet splits, including delimiter separately.
            for(auto byte:t->bytes) to.receive({&byte,1},now);
            CHECK(from.finishTx(t->ticket,true)==TxFinishStatus::Ok);
        }
    }
    void step() { transfer(a,b); transfer(b,a); now+=10; }
    void open(std::uint64_t attempt) {
        CHECK(a.begin(attempt,now) && b.begin(attempt+1,now));
        for(int i=0;i<100 && (!a.ready() || !b.ready());++i) step();
        CHECK(a.ready() && b.ready() && a.sessionId()==attempt && b.sessionId()==attempt);
    }
};
std::array<std::uint8_t,12> bytes(bool reply) {
    return {static_cast<std::uint8_t>(reply?2:0),1,1,1,1,0,0,0,9,8,7,6};
}
void call(Pair& p) {
    auto req=bytes(false), rep=bytes(true);
    auto id=rpc::identity(req,false); CHECK(id);
    const auto call=p.a.channel().start(req,*id,p.now,500); CHECK(call.status==RpcIoStatus::Ok);
    for(int i=0;i<5;++i) p.step();
    std::array<std::uint8_t,512> data{}; std::size_t n=0;
    const auto r=p.b.channel().takeRequest(data,n);
    CHECK(r.status==RpcIoStatus::Ok && n==req.size());
    CHECK(p.b.channel().reply(r.key,*id,rep)==RpcIoStatus::Ok);
    for(int i=0;i<5;++i) p.step();
    CHECK(p.a.channel().takeReply(call.key,data,n,p.now)==RpcIoStatus::Ok && n==rep.size());
}
}
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    Pair p; p.open(10); call(p);
    // Overlarge partial frame and malformed frame do not poison next frame.
    std::array<std::uint8_t,kMaxCobsFrameSize+2> excess{}; excess.fill(0x55); excess.back()=0;
    p.b.receive(excess,p.now);
    const std::array<std::uint8_t,3> malformed{4,1,0};
    p.b.receive(malformed,p.now);
    CHECK(p.b.counters().oversize==1 && p.b.counters().invalid==1);
    call(p);
    // Heartbeats maintain a healthy session for multiple timeout periods.
    for(int i=0;i<400;++i) p.step();
    CHECK(p.a.ready() && p.b.ready());
    // Reset while the remote server is executing, and TX lease in flight.
    auto req=bytes(false); auto id=rpc::identity(req,false); CHECK(id);
    const auto old=p.a.channel().start(req,*id,p.now,500); CHECK(old.status==RpcIoStatus::Ok);
    for(int i=0;i<5;++i) p.step();
    std::array<std::uint8_t,512> data{}; size_t n=0;
    auto work=p.b.channel().takeRequest(data,n); CHECK(work.status==RpcIoStatus::Ok);
    p.a.reset(); p.b.reset();
    CHECK(p.a.channel().takeReply(old.key,data,n,p.now)==RpcIoStatus::LinkDown);
    CHECK(p.b.channel().reply(work.key,*id,bytes(true))==RpcIoStatus::LinkDown);
    p.open(30); call(p);
    // Missing heartbeat expires even if no incoming bytes.
    p.now+=kLinkTimeoutMs+1;
    p.a.tick(p.now); p.b.tick(p.now);
    CHECK(p.a.down() && p.b.down());
    CHECK(!p.a.ready() && !p.b.ready());
    p.open(40); call(p);
    // An in-flight packet retains its bytes until driver completion.
    const auto active=p.a.channel().start(req,*id,p.now,500); CHECK(active.status==RpcIoStatus::Ok);
    auto t=p.a.nextTx(p.now); CHECK(t);
    const auto first=t->bytes.front();
    p.a.reset();
    CHECK(t->bytes.front()==first);
    CHECK(!p.a.begin(50,p.now));
    CHECK(p.a.finishTx(t->ticket,true)==TxFinishStatus::Ok);
    CHECK(p.a.channel().takeReply(active.key,data,n,p.now)==RpcIoStatus::LinkDown);
    CHECK(p.a.begin(50,p.now));
    p.b.reset(); CHECK(p.b.begin(51,p.now));
    for(int i=0;i<100 && (!p.a.ready() || !p.b.ready());++i) p.step();
    CHECK(p.a.ready() && p.b.ready());
    call(p);
    std::puts("LinkPump: fragmented framing, overflow, heartbeat, reset, in-flight retention and recovery PASS");
}
