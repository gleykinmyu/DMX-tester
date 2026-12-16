// Actual generated eRPC calls through the same scheduler, COBS/CRC codec
// and router in both directions. Host-only owner lock and simulated UART.
#include "rpc_probe_client.hpp"
#include "rpc_probe_server.hpp"
#include "erpc_basic_codec.hpp"
#include "erpc_client_manager.h"
#include "erpc_simple_server.hpp"
#include "rpc/ErpcTransport.hpp"
#include "intercpu/ChannelRouter.hpp"
#include <etl/error_handler.h>
#include <array>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

bool nestingDetection = false;
namespace {
using namespace std::chrono_literals;
using namespace intercpu;
constexpr std::uint16_t kCapacity = 128;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)

// Each owner has exactly one synchronous request in flight.
class FixedBufferFactory final : public erpc::MessageBufferFactory {
public:
    erpc::MessageBuffer create() override {
        if (busy_) return {};
        busy_ = true;
        return {storage_.data(), kCapacity};
    }
    void dispose(erpc::MessageBuffer* msg) override {
        if (!busy_ || msg == nullptr || msg->get() != storage_.data())
            std::abort();
        busy_ = false;
    }
    bool idle() const noexcept { return !busy_; }
private:
    std::array<std::uint8_t, kCapacity> storage_{};
    bool busy_{};
};

thread_local erpc_status_t lastError = kErpcStatus_Success;
void onError(erpc_status_t status, std::uint32_t) { lastError = status; }

class Probe final : public erpcShim::SystemProbe_interface {
public:
    explicit Probe(std::uint64_t boot) : boot_{boot} {}
    std::uint32_t echo(std::uint32_t value) override {
        ++echoCalls;
        return value;
    }
    std::uint64_t getBootId() override { return boot_; }
    unsigned echoCalls{};
private:
    std::uint64_t boot_;
};



using P = RpcFramePool<1>;
using Scheduler = TxScheduler<ControlFramePool<1>::Lease,P::Lease,StreamFramePool<1>::Lease,1,1,1>;
struct Node {
    P outgoing, replies, incoming;
    Scheduler tx;
    RpcChannel<1,Scheduler> channel{tx,outgoing,replies,incoming};
    LinkSession session;
    ChannelRouter router;
    explicit Node(NodeRole role, std::uint64_t boot) : session{{role,boot,0,7,576,1}} {}
};

struct Wire {
    Node display{NodeRole::Display,11}, engine{NodeRole::Engine,22};
    std::mutex mutex;
    std::condition_variable cv;
    const std::chrono::steady_clock::time_point epoch{std::chrono::steady_clock::now()};
    std::array<std::uint8_t,kMaxEncodedFrameSize> delayed{};
    std::size_t delayedSize{};
    unsigned engineReplies{}, lateDiscarded{};
    bool delayInjected{};

    MISC::time_t now() const {
        return static_cast<MISC::time_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now()-epoch).count());
    }
    void open() {
        const auto t=now();
        CHECK(display.session.begin(10,t) && engine.session.begin(20,t));
        auto step=[&](Node& from,Node& to){
            auto frame=from.session.poll(t); CHECK(frame);
            CHECK(to.session.receive(frame->view(),t)==SessionResult::Accepted);
        };
        step(engine,display);step(display,engine);step(engine,display);
        step(display,engine);step(engine,display);
        for (auto* n : {&display,&engine}) {
            CHECK(n->session.ready());
            CHECK(n->tx.openSession(10,576) && n->tx.enableData() && n->channel.open(10,1));
        }
    }
    void deliver(Node& target,std::span<std::uint8_t> encoded,bool late=false) {
        CHECK(!encoded.empty() && encoded.back()==0);
        const auto decoded=decodeFrameInPlace(encoded.first(encoded.size()-1));
        CHECK(decoded.status==CodecStatus::Ok);
        const auto route=target.router.route(decoded.frame,target.session,now());
        if (route.status!=RouteStatus::Accepted) {
            CHECK(late && route.status==RouteStatus::DuplicateOrStale);
            ++lateDiscarded; return;
        }
        const bool reply=route.target==RouteTarget::RpcReply;
        CHECK(reply || route.target==RouteTarget::RpcRequest);
        const auto id=rpc::identity(decoded.frame.payload,reply); CHECK(id);
        const auto status=target.channel.receive(decoded.frame,*id,now());
        if(late) { CHECK(status==RpcIoStatus::Unknown); ++lateDiscarded; }
        else CHECK(status==RpcIoStatus::Ok);
    }
    void transmit(Node& source,Node& target) {
        source.channel.tick(now());
        while(auto selected=source.tx.select()) {
            std::array<std::uint8_t,kMaxRawFrameSize> raw{};
            std::array<std::uint8_t,kMaxEncodedFrameSize> encoded{};
            std::size_t n=0;
            CHECK(encodeFrame(selected->frame,raw,encoded,n)==CodecStatus::Ok);
            const bool engineReply=&source==&engine && selected->frame.header.type==FrameType::RpcReply;
            if(engineReply && ++engineReplies==3) {
                std::memcpy(delayed.data(),encoded.data(),n);
                delayedSize=n; delayInjected=true;
            } else {
                if(engineReply && delayedSize) {
                    deliver(target,{delayed.data(),delayedSize},true);
                    delayedSize=0;
                }
                deliver(target,{encoded.data(),n});
            }
            CHECK(source.tx.finish(selected->ticket,true)==TxFinishStatus::Ok);
        }
    }
    void pump() {
        transmit(display,engine); transmit(engine,display);
        cv.notify_all();
    }
};

class Port {
public:
    Port(Wire& w,Node& n):w_{w},n_{n}{}
    RpcIoResult start(std::span<const std::uint8_t> bytes,RpcIdentity id) {
        std::lock_guard lock(w_.mutex);
        auto result=n_.channel.start(bytes,id,w_.now(),500);
        w_.pump();
        return result;
    }
    RpcIoStatus awaitReply(RpcKey key,std::span<std::uint8_t> out,std::size_t& used) {
        std::unique_lock lock(w_.mutex);
        const auto limit=std::chrono::steady_clock::now()+2s;
        for(;;) {
            auto result=n_.channel.takeReply(key,out,used,w_.now());
            if(result!=RpcIoStatus::Pending) return result;
            if(std::chrono::steady_clock::now()>=limit) {
                (void)n_.channel.cancel(key,w_.now());
                (void)n_.channel.takeReply(key,out,used,w_.now());
                return RpcIoStatus::Timeout;
            }
            w_.cv.wait_for(lock,10ms);
        }
    }
    void cancel(RpcKey key) {
        std::lock_guard lock(w_.mutex);
        (void)n_.channel.cancel(key,w_.now());
        std::size_t ignored=0;
        (void)n_.channel.takeReply(key,{},ignored,w_.now());
    }
    RpcIoResult awaitRequest(std::span<std::uint8_t> out,std::size_t& used) {
        std::unique_lock lock(w_.mutex);
        const auto limit=std::chrono::steady_clock::now()+3s;
        for(;;) {
            auto result=n_.channel.takeRequest(out,used);
            if(result.status!=RpcIoStatus::Pending) return result;
            if(w_.cv.wait_until(lock,limit)==std::cv_status::timeout) return {RpcIoStatus::Timeout};
        }
    }
    RpcIoStatus reply(RpcKey key,RpcIdentity id,std::span<const std::uint8_t> bytes) {
        std::lock_guard lock(w_.mutex);
        auto result=n_.channel.reply(key,id,bytes);
        w_.pump(); return result;
    }
    void abandon(RpcKey key) {
        std::lock_guard lock(w_.mutex);
        n_.channel.abandon(key);
    }
private: Wire& w_; Node& n_;
};

void serve(Port& p,Probe& impl) {
    rpc::ServerTransport<Port> transport(p);
    FixedBufferFactory buffers;
    erpc::BasicCodecFactory codecs;
    erpcShim::SystemProbe_service service(&impl);
    erpc::SimpleServer server;
    server.setTransport(&transport); server.setMessageBufferFactory(&buffers);
    server.setCodecFactory(&codecs); server.addService(&service);
    for(int i=0;i<4;++i) {
        const auto status=server.poll();
        transport.finishRequest();
        CHECK(status==kErpcStatus_Success);
    }
    CHECK(buffers.idle());
}

void call(Port& p,std::barrier<>& start,std::uint64_t remoteBoot,std::uint32_t marker,bool lose) {
    rpc::ClientTransport<Port> transport(p);
    FixedBufferFactory buffers;
    erpc::BasicCodecFactory codecs;
    erpc::ClientManager manager;
    manager.setTransport(&transport); manager.setMessageBufferFactory(&buffers);
    manager.setCodecFactory(&codecs); manager.setErrorHandler(onError);
    erpcShim::SystemProbe_client client(&manager);
    start.arrive_and_wait();
    lastError=kErpcStatus_Success;
    CHECK(client.echo(marker)==marker && lastError==kErpcStatus_Success);
    CHECK(client.getBootId()==remoteBoot && lastError==kErpcStatus_Success);
    const auto t=std::chrono::steady_clock::now();
    const auto value=client.echo(marker+1);
    if(lose) {
        CHECK(lastError==kErpcStatus_Timeout);
        CHECK(std::chrono::steady_clock::now()-t>=450ms);
    } else CHECK(value==marker+1 && lastError==kErpcStatus_Success);
    lastError=kErpcStatus_Success;
    CHECK(client.echo(marker+2)==marker+2 && lastError==kErpcStatus_Success);
    CHECK(buffers.idle());
}
} // namespace
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    Wire wire; wire.open();
    Port display(wire,wire.display),engine(wire,wire.engine);
    Probe displayImpl(11),engineImpl(22);
    std::barrier start(2);
    std::thread ds([&]{serve(display,displayImpl);});
    std::thread es([&]{serve(engine,engineImpl);});
    std::thread dc([&]{call(display,start,22,100,true);});
    call(engine,start,11,200,false);
    dc.join(); ds.join(); es.join();
    CHECK(displayImpl.echoCalls==3 && engineImpl.echoCalls==3);
    CHECK(wire.delayInjected && wire.lateDiscarded==1 && wire.delayedSize==0);
    for(auto* n:{&wire.display,&wire.engine}) {
        CHECK(n->outgoing.inUse()==0 && n->replies.inUse()==0 && n->incoming.inUse()==0);
    }
    std::puts("Generated eRPC shared link: concurrent opposite directions, COBS/CRC, delayed reply, timeout, next call and lease return PASS");
}
