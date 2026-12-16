#include "intercpu/RpcChannel.hpp"
#include <etl/error_handler.h>
#include <cstdlib>
#include <cstdio>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    using P = RpcFramePool<2>;
    using T = TxScheduler<ControlFramePool<1>::Lease,P::Lease,StreamFramePool<1>::Lease,1,2,1>;
    P outgoing, replies, incoming;
    T tx;
    RpcChannel<2,T> ch(tx,outgoing,replies,incoming);
    CHECK(tx.openSession(10,576) && tx.enableData() && ch.open(10,2));
    std::array<std::uint8_t,8> bytes{1,2,3}, dest{};
    const RpcIdentity a{11,1,2}, b{12,1,2};
    auto x = ch.start(bytes,a,0,500); auto y = ch.start(bytes,b,0,500);
    CHECK(x.status==RpcIoStatus::Ok && y.status==RpcIoStatus::Ok);
    CHECK(replies.inUse()==2 && outgoing.inUse()==2);
    CHECK(ch.start(bytes,a,0,500).status==RpcIoStatus::Busy);
    auto request = tx.select(); CHECK(request);
    CHECK(tx.finish(request->ticket,true)==TxFinishStatus::Ok);
    auto second = tx.select(); CHECK(second && second->frame.header.correlationId==y.key.correlation.value());
    CHECK(tx.finish(second->ticket,true)==TxFinishStatus::Ok);
    auto replyHeader = FrameHeader{kProtocolVersion,Channel::Rpc,FrameType::RpcReply,0,10,1,y.key.correlation.value()};
    CHECK(ch.receive({replyHeader,bytes},a,1)==RpcIoStatus::Invalid);
    CHECK(ch.receive({replyHeader,bytes},b,1)==RpcIoStatus::Ok);
    std::size_t used=0;
    CHECK(ch.takeReply(y.key,dest,used,1)==RpcIoStatus::Ok && used==8 && dest==bytes);
    auto queued = ch.start(bytes,b,1,499);
    CHECK(queued.status==RpcIoStatus::Ok && outgoing.inUse()==1);
    // Expired queued call is removed before TX selection.
    ch.tick(500); CHECK(!tx.select() && outgoing.inUse()==0);
    CHECK(ch.takeReply(queued.key,dest,used,500)==RpcIoStatus::Timeout);
    CHECK(ch.takeReply(x.key,dest,used,500)==RpcIoStatus::Timeout && replies.inUse()==0);
    replyHeader.correlationId=x.key.correlation.value();
    CHECK(ch.receive({replyHeader,bytes},a,501)==RpcIoStatus::Unknown);
    auto h=FrameHeader{kProtocolVersion,Channel::Rpc,FrameType::RpcRequest,0,10,2,1};
    CHECK(ch.receive({h,bytes},a,501)==RpcIoStatus::Ok);
    CHECK(ch.receive({h,bytes},a,501)==RpcIoStatus::Unknown);
    auto server=ch.takeRequest(dest,used); CHECK(server.status==RpcIoStatus::Ok);
    CHECK(incoming.inUse()==1 && ch.reply(server.key,a,bytes)==RpcIoStatus::Ok);
    CHECK(incoming.inUse()==1);
    auto response=tx.select(); CHECK(response && response->frame.header.type==FrameType::RpcReply);
    CHECK(tx.finish(response->ticket,true)==TxFinishStatus::Ok && incoming.inUse()==0);
    CHECK(ch.receive({h,bytes},a,502)==RpcIoStatus::Unknown);
    auto z=ch.start(bytes,b,502,500); CHECK(z.status==RpcIoStatus::Ok);
    h.correlationId=2; CHECK(ch.receive({h,bytes},a,503)==RpcIoStatus::Ok);
    server=ch.takeRequest(dest,used); CHECK(server.status==RpcIoStatus::Ok);
    ch.close();
    CHECK(incoming.inUse()==0 && outgoing.inUse()==0);
    CHECK(tx.openSession(20,576) && tx.enableData() && ch.open(20,2));
    CHECK(ch.reply(server.key,a,bytes)==RpcIoStatus::LinkDown);
    CHECK(ch.takeReply(z.key,dest,used,504)==RpcIoStatus::LinkDown && replies.inUse()==0);
    std::puts("RpcChannel reservations, identity, stale reply, expired queue, duplicate request and reset PASS");
}
