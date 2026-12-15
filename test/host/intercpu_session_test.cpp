#include "intercpu/LinkSession.hpp"
#include <cstdio>
#include <cstdlib>

using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

struct Pair {
    LinkSession display{{NodeRole::Display, 11, 0, 7, 576, 1}};
    LinkSession engine{{NodeRole::Engine, 22, 0, 7, 544, 3}};
    std::uint32_t ds{}, es{};
    void begin(MISC::time_t t, std::uint64_t d, std::uint64_t e) {
        CHECK(display.begin(d, t)); CHECK(engine.begin(e, t));
    }
    SessionControl send(LinkSession& source, std::uint32_t& seq,
                        MISC::time_t t, FrameType expected) {
        auto msg = source.poll(t); CHECK(msg.has_value());
        CHECK(msg->header.type == expected);
        msg->header.sequence = ++seq;
        return *msg;
    }
    void connect(MISC::time_t t, bool loseAck = false) {
        auto hello = send(engine, es, t, FrameType::Hello);
        CHECK(display.receive(hello.view(), t) == SessionResult::Accepted);
        auto start = send(display, ds, t, FrameType::SessionStart);
        CHECK(engine.receive(start.view(), t) == SessionResult::Accepted);
        auto ack = send(engine, es, t, FrameType::SessionAck);
        if (loseAck) {
            t += kHandshakeRetryMs;
            auto retry = send(display, ds, t, FrameType::SessionStart);
            CHECK(engine.receive(retry.view(), t) == SessionResult::Ignored);
            ack = send(engine, es, t, FrameType::SessionAck);
        }
        CHECK(display.receive(ack.view(), t) == SessionResult::Accepted);
        CHECK(!display.ready() && !engine.ready());
        auto beat = send(display, ds, t, FrameType::Heartbeat);
        CHECK(engine.receive(beat.view(), t) == SessionResult::Accepted);
        CHECK(engine.ready() && !display.ready());
        auto reply = send(engine, es, t, FrameType::Heartbeat);
        CHECK(display.receive(reply.view(), t) == SessionResult::Accepted);
        CHECK(display.ready() && engine.ready());
        CHECK(display.sessionId() == engine.sessionId());
        CHECK(display.negotiatedPayload() == 544);
        CHECK(display.remoteRpcWindow() == 3 && engine.remoteRpcWindow() == 1);
    }
};

int main() {
    Pair p;
    p.begin(0, 101, 202);
    p.connect(0, true);
    CHECK(p.display.acceptsData(101) && !p.display.acceptsData(99));
    auto heartbeat = p.send(p.engine, p.es, 750, FrameType::Heartbeat);
    CHECK(p.display.receive(heartbeat.view(), 750) == SessionResult::Accepted);
    CHECK(p.display.receive(heartbeat.view(), 2000) == SessionResult::Duplicate);
    CHECK(p.display.expire(2250));
    CHECK(!p.display.acceptsData(101));
    CHECK(!p.display.begin(101, 2250)); // No immediate attempt reuse.
    p.engine.reset();
    p.begin(2250, 303, 404);
    CHECK(p.display.receive(heartbeat.view(), 2250) == SessionResult::Ignored);
    p.connect(2250);
    CHECK(!p.display.acceptsData(101) && p.display.acceptsData(303));

    LinkSession incompatible{{NodeRole::Display, 44, 0, 99, 576, 1}};
    LinkSession peer{{NodeRole::Engine, 55, 0, 7, 576, 1}};
    CHECK(incompatible.begin(5, 0) && peer.begin(6, 0));
    auto hello = peer.poll(0);
    CHECK(hello.has_value());
    CHECK(incompatible.receive(hello->view(), 0) == SessionResult::Incompatible);
    CHECK(incompatible.expire(1500));

    // Reboot with a new boot ID: a live peer ignores unsolicited HELLO until
    // heartbeat expiry; the new peer cannot use the old session.
    LinkSession reboot{{NodeRole::Engine, 77, 0, 7, 576, 1}};
    CHECK(reboot.begin(505, 2500));
    auto rebootHello = reboot.poll(2500);
    CHECK(rebootHello.has_value());
    CHECK(p.display.receive(rebootHello->view(), 2500) == SessionResult::Ignored);
    CHECK(!reboot.acceptsData(303));
    CHECK(p.display.expire(3750));
    CHECK(p.display.begin(606, 3750));
    CHECK(reboot.expire(4000));
    CHECK(reboot.begin(707, 4000));
    auto newHello = reboot.poll(4000); CHECK(newHello.has_value());
    CHECK(p.display.receive(newHello->view(), 4000) == SessionResult::Accepted);
    auto start = p.display.poll(4000); CHECK(start.has_value());
    CHECK(reboot.receive(start->view(), 4000) == SessionResult::Accepted);
    auto ack = reboot.poll(4000); CHECK(ack.has_value());
    CHECK(p.display.receive(ack->view(), 4000) == SessionResult::Accepted);
    auto hb = p.display.poll(4000); CHECK(hb.has_value());
    CHECK(reboot.receive(hb->view(), 4000) == SessionResult::Accepted);
    auto hb2 = reboot.poll(4000); CHECK(hb2.has_value());
    CHECK(p.display.receive(hb2->view(), 4000) == SessionResult::Accepted);
    CHECK(p.display.acceptsData(606) && reboot.acceptsData(606));
    Pair wrap;
    constexpr MISC::time_t nearWrap = 0xFFFFFF00u;
    wrap.begin(nearWrap, 808, 909);
    wrap.connect(nearWrap);
    CHECK(!wrap.display.expire(1000));
    CHECK(wrap.display.expire(1244));
    std::puts("session: handshake, lost ACK, replay, timeout, reboot, wrap and compatibility PASS");
}
