#include "dmx/VersionedState.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(false)
namespace {
struct State {
    std::uint16_t universe{};
    bool enabled{};
    friend bool operator==(const State&,const State&)=default;
};
}
int main() {
    using namespace dmx;
    VersionedState<State> owner({3,false});
    RemoteState<State> mirror;
    CHECK(mirror.validity()==CacheValidity::Unavailable);
    CHECK(mirror.open(0)==Status::InvalidArgument);
    CHECK(mirror.open(10)==Status::Ok);
    CHECK(owner.snapshot().revision==1);
    CHECK(mirror.accept(10,owner.snapshot())==Status::Ok);
    CHECK(mirror.validity()==CacheValidity::Current);
    CHECK(owner.update(1,{3,true})==Status::Ok);
    CHECK(owner.snapshot().revision==2 && owner.snapshot().value.enabled);
    CHECK(owner.update(1,{9,false})==Status::Conflict);
    CHECK(owner.snapshot().value.universe==3);
    CHECK(owner.update(2,{3,true})==Status::Ok && owner.snapshot().revision==2);
    CHECK(owner.publish({4,true})==Status::Ok && owner.snapshot().revision==3);
    // Coalescing whole snapshots is valid.
    CHECK(mirror.accept(10,owner.snapshot())==Status::Ok);
    CHECK(mirror.accept(10,{2,{3,true}})==Status::Conflict);
    CHECK(mirror.accept(10,{3,{4,false}})==Status::Conflict);
    CHECK(mirror.accept(10,{3,{4,true}})==Status::Ok);
    mirror.markStale();
    CHECK(mirror.validity()==CacheValidity::Stale);
    CHECK(mirror.accept(10,owner.snapshot())==Status::Ok);
    CHECK(mirror.validity()==CacheValidity::Current);
    mirror.close();
    CHECK(mirror.validity()==CacheValidity::Stale && mirror.snapshot()->session==10);
    CHECK(mirror.accept(10,owner.snapshot())==Status::Conflict);
    CHECK(mirror.open(10)==Status::Conflict);
    CHECK(mirror.open(20)==Status::Ok);
    CHECK(mirror.validity()==CacheValidity::Stale);
    CHECK(mirror.accept(10,{99,{1,true}})==Status::Conflict);
    CHECK(mirror.accept(20,{0,{4,true}})==Status::InvalidArgument);
    // Remote reboot may legitimately restart the revision at one.
    CHECK(mirror.accept(20,{1,{5,false}})==Status::Ok);
    CHECK(mirror.validity()==CacheValidity::Current && mirror.snapshot()->snapshot.value.universe==5);
    CHECK(mirror.open(20)==Status::Ok && mirror.validity()==CacheValidity::Current);
    std::puts("Versioned remote state: compare-and-update, stale, coalescing, epoch and reconnect PASS");
}
