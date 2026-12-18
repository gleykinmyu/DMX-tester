#include "intercpu/FramePools.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (false)

int main() {
    static_assert(std::is_nothrow_default_constructible_v<OwnedFrame<64>>);
    static_assert(sizeof(OwnedFrame<64>) < sizeof(OwnedFrame<512>));
    static_assert(sizeof(OwnedFrame<512>) < sizeof(OwnedFrame<576>));

    const FrameHeader rpc{ kProtocolVersion, Channel::Rpc, FrameType::RpcRequest,
                           0, 0x1234, 7, 9 };
    OwnedFrame<512> frame;
    CHECK(frame.prepare(rpc, 4) == CodecStatus::Ok);
    auto writable = frame.payload();
    writable[0] = 1; writable[1] = 2; writable[2] = 3; writable[3] = 4;
    CHECK(frame.view().header.sequence == 7);
    CHECK(frame.view().payload.size() == 4);

    CHECK(frame.prepare(rpc, 6) == CodecStatus::Ok);
    CHECK(frame.payload()[0] == 1 && frame.payload()[3] == 4);
    CHECK(frame.payload()[4] == 0 && frame.payload()[5] == 0);
    CHECK(frame.prepare(rpc, 2) == CodecStatus::Ok);
    CHECK(frame.prepare(rpc, 6) == CodecStatus::Ok);
    for (std::size_t i = 2; i < 6; ++i) CHECK(frame.payload()[i] == 0);

    std::array<std::uint8_t, 4> input{9, 8, 7, 6};
    const FrameView borrowed{rpc, input};
    CHECK(frame.assign(borrowed) == CodecStatus::Ok);
    CHECK(frame.payloadSize() == 4 && frame.payload()[0] == 9 && frame.payload()[3] == 6);

    const FrameHeader bad{ kProtocolVersion, Channel::Monitor, FrameType::RpcReply,
                           0, 0x1234, 8, 0 };
    CHECK(frame.assign({bad, input}) == CodecStatus::InvalidChannelType);
    CHECK(frame.header().sequence == 7 && frame.payload()[0] == 9);
    OwnedFrame<64> small;
    const FrameHeader monitor{ kProtocolVersion, Channel::Monitor, FrameType::MonitorSnapshot,
                               0, 0x1234, 1, 0 };
    std::array<std::uint8_t, 65> tooLarge{};
    CHECK(small.assign({monitor, tooLarge}) == CodecStatus::PayloadTooLarge);

    ControlFramePool<2> control;
    RpcFramePool<2> rpcPool;
    StreamFramePool<1> stream;
    auto c = control.tryAcquire();
    auto r = rpcPool.tryAcquire();
    auto s = stream.tryAcquire();
    CHECK(c && r && s);
    CHECK(c->prepare({kProtocolVersion, Channel::Control, FrameType::Heartbeat, 0,
                      0x1234, 1, 0}, 0) == CodecStatus::Ok);
    CHECK(r->assign(borrowed) == CodecStatus::Ok);
    CHECK(s->prepare(monitor, kMaxPayloadSize) == CodecStatus::Ok);
    CHECK(control.inUse() == 1 && rpcPool.inUse() == 1 && stream.inUse() == 1);
    c.reset(); r.reset(); s.reset();
    CHECK(control.available() == 2 && rpcPool.available() == 2 && stream.available() == 1);

    frame.clear();
    CHECK(frame.payloadSize() == 0 && frame.view().payload.empty());
    std::puts("OwnedFrame and channel-separated pools: bounded payloads, validation, zero-on-grow, borrowed views PASS");
}
