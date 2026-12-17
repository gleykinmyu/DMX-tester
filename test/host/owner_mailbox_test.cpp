#include "rpc/OwnerMailbox.hpp"
#include <etl/error_handler.h>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)
namespace {
using namespace intercpu;
struct Clock {
    rpc::OwnerMailbox& box;
    rpc::LinkPump& node;
    MISC::time_t ms=100;
    bool service=true;
    MISC::time_t now() { return ms; }
    void sleep() { ++ms; if(service) box.service(node.channel(),ms); }
};
}
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    rpc::LinkPump a{{NodeRole::Display,11,0,7,576,1}}, b{{NodeRole::Engine,22,0,7,576,1}};
    rpc::OwnerMailbox clientBox, serverBox;
    Clock clock{clientBox,a}, serverClock{serverBox,b};
    rpc::WorkerPort client(clientBox,clock),server(serverBox,serverClock);
    CHECK(a.begin(10,clock.ms) && b.begin(20,clock.ms));
    auto wire=[&](rpc::LinkPump& from,rpc::LinkPump& to){
        if(auto t=from.nextTx(clock.ms)){
            to.receive(t->bytes,clock.ms);
            CHECK(from.finishTx(t->ticket,true)==TxFinishStatus::Ok);
        }
    };
    auto step=[&]{wire(a,b);wire(b,a);clock.ms+=10;serverClock.ms=clock.ms;};
    for(int i=0;i<100 && (!a.ready() || !b.ready());++i)step();
    CHECK(a.ready()&&b.ready());
    std::array<std::uint8_t,12> req{0,1,1,1,1,0,0,0,9,8,7,6};
    auto id=rpc::identity(req,false); CHECK(id);
    auto invoke=[&]{
        const auto c=client.start(req,*id);CHECK(c.status==RpcIoStatus::Ok);
        for(int i=0;i<5;++i)step();
        std::array<std::uint8_t,512> out{};size_t n=0;
        const auto r=server.awaitRequest(out,n);CHECK(r.status==RpcIoStatus::Ok && n==req.size());
        auto reply=req;reply[0]=2;
        CHECK(server.reply(r.key,*id,reply)==RpcIoStatus::Ok);
        for(int i=0;i<5;++i)step();
        CHECK(client.awaitReply(c.key,out,n)==RpcIoStatus::Ok && n==reply.size() && out[0]==2);
    };
    invoke();
    // Worker gives up before owner services its command. No stack pointer,
    // no delayed command execution, and no stranded reservation.
    clock.service=false;
    CHECK(client.start(req,*id).status==RpcIoStatus::Timeout);
    CHECK(client.start(req,*id).status==RpcIoStatus::Busy);
    clock.service=true; clock.sleep();
    invoke();
    const auto c=client.start(req,*id); CHECK(c.status==RpcIoStatus::Ok);
    // A timed-out TakeReply command must release the earlier call.
    std::array<std::uint8_t,512> out{};size_t n=0;
    clock.service=false;
    CHECK(client.awaitReply(c.key,out,n)==RpcIoStatus::Timeout);
    clock.service=true;clock.sleep();
    invoke();
    std::puts("OwnerMailbox: owner-only execution, finite wait, delayed cleanup and recovery PASS");
}
