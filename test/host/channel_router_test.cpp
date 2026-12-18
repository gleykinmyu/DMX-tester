#include "intercpu/ChannelRouter.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

void connect(LinkSession& a, LinkSession& b, MISC::time_t now, std::uint64_t id) {
    CHECK(a.begin(id, now) && b.begin(id + 1, now));
    auto transfer = [&](LinkSession& from, LinkSession& to) {
        auto m = from.poll(now);
        CHECK(m.has_value());
        CHECK(to.receive(m->view(), now) == SessionResult::Accepted);
    };
    transfer(b,a); transfer(a,b); transfer(b,a); transfer(a,b); transfer(b,a);
    CHECK(a.ready() && b.ready());
}
int main() {
    LinkSession display{{NodeRole::Display, 11, 0, 7, 576, 1}};
    LinkSession engine{{NodeRole::Engine, 22, 0, 7, 544, 3}};
    ChannelRouter router;
    std::array<std::uint8_t, 4> payload{1, 2, 3, 4};
    FrameHeader h{kProtocolVersion, Channel::Rpc, FrameType::RpcReply, 0, 101, 8, 1};
    CHECK(router.route({h, payload}, display, 0).status == RouteStatus::WrongSession);
    connect(display, engine, 0, 101);
    auto r = router.route({h, payload}, display, 1);
    CHECK(r.status == RouteStatus::Accepted && r.target == RouteTarget::RpcReply && r.missingFrames == 0);
    CHECK(router.route({h, payload}, display, 1).status == RouteStatus::DuplicateOrStale);
    h.sequence = 7;
    CHECK(router.route({h, payload}, display, 2).status == RouteStatus::DuplicateOrStale);
    h.sequence = 11;
    h.type = FrameType::RpcRequest;
    r = router.route({h, payload}, display, 3);
    CHECK(r.target == RouteTarget::RpcRequest && r.missingFrames == 2);
    h.channel = Channel::Monitor; h.type = FrameType::MonitorSnapshot; h.correlationId = 0; h.sequence = 3;
    r = router.route({h, payload}, display, 4);
    CHECK(r.target == RouteTarget::Monitor && r.missingFrames == 0);
    std::array<std::uint8_t, 545> tooLarge{};
    CHECK(router.route({h, tooLarge}, display, 5).status == RouteStatus::PayloadTooLarge);
    h.channel = Channel::Playback; h.type = FrameType::StreamData; h.sequence = 0xFFFFFFFFu;
    CHECK(router.route({h, payload}, display, 6).target == RouteTarget::Playback);
    h.sequence = 0;
    r = router.route({h, payload}, display, 7);
    CHECK(r.status == RouteStatus::Accepted && r.missingFrames == 0);
    CHECK(router.route({h, payload}, display, 1500).status == RouteStatus::WrongSession);
    engine.reset();
    connect(display, engine, 1500, 201);
    CHECK(router.route({h, payload}, display, 1501).status == RouteStatus::WrongSession);
    h.sessionId = 201; h.sequence = 0;
    CHECK(router.route({h, payload}, display, 1501).status == RouteStatus::Accepted);
    std::puts("ChannelRouter: independent channels, sequence gaps/wrap, duplicate/stale, size and session checks PASS");
}
