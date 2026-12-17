#include "common/DiagnosticsService.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace dmx::diagnostics;
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);std::abort();} } while(false)
int main() {
    Snapshot s{};
    s.ready=true;s.session=0x1122334455667788ull;s.ok=100;s.bad=2;s.timeout=3;s.lost=4;
    s.uartErrors=5;s.txErrors=6;s.rxFrames=7;s.txFrames=8;s.badFrames=9;
    s.payloadBytes=std::numeric_limits<std::uint64_t>::max();s.maxRttMs=10;s.heapBytes=123456;s.stackWater=1024;
    const auto wire=encode(s);
    CHECK(wire.size()==102&&wire[0]==2&&wire[1]==1&&wire[2]==0x88&&wire[9]==0x11);
    Snapshot out{};
    CHECK(decode(wire,out)&&encode(out)==wire);
    CHECK(!decode(std::span(wire).first(101),out)&&encode(out)==wire);
    auto invalid=wire;invalid[1]=2;CHECK(!decode(invalid,out)&&encode(out)==wire);
    DiagnosticsProxy proxy;
    CHECK(!proxy.view(s,0).remoteValid);
    proxy.accept(s,0xfffffff0u);
    CHECK(proxy.view(s,0x20u).remoteValid);
    CHECK(!proxy.view(s,0x1000u).remoteValid);
    auto other=s;other.session++;
    CHECK(!proxy.view(other,0x20u).remoteValid);
    other=s;other.ready=false;
    CHECK(!proxy.view(other,0x20u).remoteValid);
    proxy.invalidate();CHECK(!proxy.view(s,0x20u).remoteValid);
    DiagnosticsService service;
    intercpu::EndpointStats stats{};stats.txErrors=5;stats.badFrames=6;stats.oversizedFrames=7;
    service.counters.ok=10;
    CHECK(service.snapshot(stats,true,1,100,200).badFrames==13);
    service.reset(stats);
    auto zero=service.snapshot(stats,true,1,100,200);
    CHECK(zero.ok==0&&zero.badFrames==0&&zero.txErrors==0&&zero.ready&&zero.session==1&&zero.heapBytes==100);
    stats.badFrames++;stats.oversizedFrames++;stats.txErrors++;
    auto next=service.snapshot(stats,true,1,100,200);
    CHECK(next.badFrames==2&&next.txErrors==1);
    std::puts("BEN2 wire snapshot, reset baseline, stale/session rejection and time wrap: PASS");
}
