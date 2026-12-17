#include "intercpu/LinkEndpoint.hpp"
#include <etl/error_handler.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while(false)
namespace {
constexpr std::size_t Window = 3;
constexpr std::uint32_t Contract = 0x42454e31u;
using Endpoint = LinkEndpoint<Window>;
struct Call { RpcKey key{}; std::uint32_t seed{}, time{}; bool active{}; };
std::uint8_t pattern(std::uint32_t seed, std::size_t i) { return static_cast<std::uint8_t>((seed >> (8*(i%4))) ^ (i*29u)); }
struct Node {
    Endpoint link;
    std::array<Call,Window> calls{};
    std::uint64_t nextAttempt;
    std::uint32_t seed{}, ok{}, timedOut{}, lost{}, maxRtt{};
    std::array<std::uint8_t,512> buffer{};
    explicit Node(NodeRole role,std::uint64_t id):link({role,id,0,Contract,576,3}),nextAttempt(id*1000){}
    void run(std::uint32_t now, bool send) {
        link.tick(now);
        if(link.state()==LinkState::Down) CHECK(link.begin(++nextAttempt,now));
        while(auto req=link.nextRequest()) CHECK(link.reply(req->key,req->payload,now));
        for(auto& c:calls) if(c.active) {
            if(auto res=link.result(c.key)) {
                if(res->state==RpcCallState::ReplyAccepted) {
                    CHECK(res->payload.size()==buffer.size());
                    for(std::size_t i=0;i<buffer.size();++i) CHECK(res->payload[i]==pattern(c.seed,i));
                    ++ok; maxRtt=std::max(maxRtt,now-c.time);
                } else if(res->state==RpcCallState::TimedOut) ++timedOut;
                else { CHECK(res->state==RpcCallState::LinkLost); ++lost; }
                CHECK(link.releaseResult(c.key)); c.active=false;
            }
        }
        if(send && link.ready()) for(auto& c:calls) if(!c.active) {
            ++seed; for(std::size_t i=0;i<buffer.size();++i) buffer[i]=pattern(seed,i);
            const auto result=link.submit(buffer,now,500);
            CHECK(result.status==SubmitStatus::Ok || result.status==SubmitStatus::NoCapacity);
            if(result.status==SubmitStatus::Ok) c={result.key,seed,now,true};
        }
    }
};
// Simulated UART 921600 8N1: 92.16 bytes/ms, independent directions,
// incremental delivery, no direct method invocation between endpoints.
struct Wire {
    std::optional<WireTx> pending{};
    std::size_t offset{};
    std::uint32_t fraction{}, frameCount{}, corrupted{};
    void step(Node& from,Node& to,std::uint32_t now,bool blackout,bool inject) {
        fraction+=9216; auto budget=fraction/100; fraction%=100;
        while(budget!=0) {
            if(!pending) { pending=from.link.nextTx(now); offset=0; if(!pending) return; ++frameCount; }
            auto n=std::min<std::size_t>(budget,pending->bytes.size()-offset);
            if(!blackout) {
                std::array<std::uint8_t,93> chunk{};
                std::copy_n(pending->bytes.begin()+offset,n,chunk.begin());
                if(inject && frameCount%97==0 && offset==0) { chunk[0]^=1; ++corrupted; }
                to.link.ingest({chunk.data(),n},now);
            }
            offset+=n; budget-=static_cast<unsigned>(n);
            if(offset==pending->bytes.size()) { CHECK(from.link.finishTx(pending->ticket,true)); pending.reset(); }
        }
    }
};
void simulate(bool fault) {
    Node a(NodeRole::Display,1), b(NodeRole::Engine,2);
    Wire ab,ba;
    constexpr std::uint32_t duration=60000;
    // Start near ms wrap; run crosses UINT32_MAX in both scenarios.
    constexpr std::uint32_t start=0xfffff000u;
    for(std::uint32_t elapsed=0;elapsed<duration;++elapsed) {
        const auto now=start+elapsed;
        const bool blackout=fault && elapsed>=10000 && elapsed<13000;
        if(fault && elapsed==25000) b.link.reset();
        a.run(now,elapsed<duration-1000); b.run(now,elapsed<duration-1000);
        ab.step(a,b,now,blackout,fault); ba.step(b,a,now,blackout,fault);
    }
    CHECK(a.link.ready() && b.link.ready());
    CHECK(a.ok>3000 && b.ok>3000);
    if(!fault) { CHECK(a.timedOut==0 && b.timedOut==0 && a.lost==0 && b.lost==0);
        CHECK(a.link.stats().badFrames==0 && b.link.stats().badFrames==0);
        CHECK(a.link.stats().rpcRejected==0 && b.link.stats().rpcRejected==0);
    } else { CHECK(ab.corrupted+ba.corrupted>0); CHECK(a.timedOut+b.timedOut+a.lost+b.lost>0);
        CHECK(a.link.stats().sessionsReady>1 && b.link.stats().sessionsReady>1); }
    std::printf("%s: %u/%u calls OK, timeout %u/%u, lost %u/%u, max RTT %u/%u ms, sessions %llu/%llu\n",
        fault?"fault injection":"clean",a.ok,b.ok,a.timedOut,b.timedOut,a.lost,b.lost,a.maxRtt,b.maxRtt,
        static_cast<unsigned long long>(a.link.stats().sessionsReady),static_cast<unsigned long long>(b.link.stats().sessionsReady));
}
}
int main() {
    etl::set_assert_function([](const etl::exception&){std::abort();});
    simulate(false); simulate(true);
}
