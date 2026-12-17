// Generated bidirectional eRPC calls using the production LinkPump,
// OwnerMailbox and WorkerPort with distinct host threads and a simulated wire.
#include "rpc/OwnerMailbox.hpp"
#include "rpc/FixedFactories.hpp"
#include "rpc_probe_client.hpp"
#include "rpc_probe_server.hpp"
#include "erpc_client_manager.h"
#include "erpc_simple_server.hpp"
#include <etl/error_handler.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)
namespace {
using namespace intercpu;
using namespace std::chrono_literals;
struct Clock {
    std::chrono::steady_clock::time_point epoch;
    MISC::time_t now() const { return static_cast<MISC::time_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now()-epoch).count()); }
    void sleep() const { std::this_thread::sleep_for(1ms); }
};
struct Node {
    rpc::LinkPump link;
    rpc::OwnerMailbox client,server;
    std::uint64_t boot;
    Node(NodeRole role,std::uint64_t id):link{{role,id,0,7,576,1}},boot{id} {}
};
class Probe final : public erpcShim::SystemProbe_interface {
public:
    explicit Probe(std::uint64_t id):id_{id} {}
    std::uint32_t echo(std::uint32_t n) override { return n; }
    std::uint64_t getBootId() override { return id_; }
private:std::uint64_t id_;
};
thread_local erpc_status_t lastError=kErpcStatus_Success;
void onError(erpc_status_t e,std::uint32_t) {lastError=e;}
void serve(Node& n,Clock clock,std::atomic<bool>& stop) {
    rpc::WorkerPort port(n.server,clock);
    rpc::ServerTransport transport(port);
    rpc::FixedBufferFactory<> buffers;
    rpc::FixedCodecFactory codecs;
    Probe probe(n.boot);
    erpcShim::SystemProbe_service service(&probe);
    erpc::SimpleServer server;
    server.setTransport(&transport);server.setCodecFactory(&codecs);
    server.setMessageBufferFactory(&buffers);server.addService(&service);
    while(!stop.load()) {
        (void)server.poll();transport.finishRequest();clock.sleep();
    }
    CHECK(buffers.idle() && codecs.idle());
}
void invoke(Node& n,Clock clock,std::atomic<bool>& ready,std::uint64_t peerBoot) {
    const auto started=clock.now();
    while(!ready.load()) {CHECK(clock.now()-started<2000);clock.sleep();}
    rpc::WorkerPort port(n.client,clock);
    rpc::ClientTransport transport(port);
    rpc::FixedBufferFactory<> buffers;
    rpc::FixedCodecFactory codecs;
    erpc::ClientManager manager;
    manager.setTransport(&transport);manager.setCodecFactory(&codecs);
    manager.setMessageBufferFactory(&buffers);manager.setErrorHandler(onError);
    erpcShim::SystemProbe_client client(&manager);
    for(std::uint32_t i=1;i<=20;++i) {
        lastError=kErpcStatus_Success;
        CHECK(client.echo(i)==i && lastError==kErpcStatus_Success);
        CHECK(client.getBootId()==peerBoot && lastError==kErpcStatus_Success);
    }
    CHECK(buffers.idle() && codecs.idle());
}
}
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    Clock clock{std::chrono::steady_clock::now()};
    Node a(NodeRole::Display,11),b(NodeRole::Engine,22);
    std::atomic<bool> ready{false},stopServer{false},stopOwner{false};
    std::thread owner([&]{
        CHECK(a.link.begin(10,clock.now())&&b.link.begin(20,clock.now()));
        auto transfer=[&](Node& from,Node& to,MISC::time_t now){
            if(auto t=from.link.nextTx(now)) {
                auto bytes=t->bytes;
                while(!bytes.empty()) {
                    const auto count=std::min<std::size_t>(7,bytes.size());
                    to.link.receive(bytes.first(count),now);
                    bytes=bytes.subspan(count);
                }
                CHECK(from.link.finishTx(t->ticket,true)==TxFinishStatus::Ok);
            }
        };
        while(!stopOwner.load()) {
            const auto now=clock.now();
            for(auto* n:{&a,&b}) {
                n->link.tick(now);
                n->client.service(n->link.channel(),now);
                n->server.service(n->link.channel(),now);
            }
            transfer(a,b,now);transfer(b,a,now);
            ready.store(a.link.ready()&&b.link.ready());
            clock.sleep();
        }
    });
    std::thread sa([&]{serve(a,clock,stopServer);}),sb([&]{serve(b,clock,stopServer);});
    std::thread ca([&]{invoke(a,clock,ready,b.boot);}),cb([&]{invoke(b,clock,ready,a.boot);});
    ca.join();cb.join();stopServer=true;sa.join();sb.join();stopOwner=true;owner.join();
    CHECK(ready.load());
    std::puts("Production link pump and SPSC owner mailbox: 80 generated RPC calls across five threads PASS");
}
