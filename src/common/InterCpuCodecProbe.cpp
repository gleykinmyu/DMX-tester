#include "intercpu/FrameCodec.hpp"
#include "intercpu/LinkSession.hpp"
#include "intercpu/PendingRpcTable.hpp"
#include "intercpu/ChannelRouter.hpp"
#include "intercpu/TxScheduler.hpp"
#include "intercpu/RpcChannel.hpp"
#include <array>
#include <cstdint>
namespace {
void compileInterCpuCodecProbe() {
    std::array<std::uint8_t, intercpu::kMaxRawFrameSize> raw{};
    std::array<std::uint8_t, intercpu::kMaxEncodedFrameSize> encoded{};
    const intercpu::FrameHeader header{intercpu::kProtocolVersion,
        intercpu::Channel::Control, intercpu::FrameType::Hello, 0, 0, 0, 0};
    std::size_t written = 0;
    (void)intercpu::encodeFrame({header, {}}, raw, encoded, written);
    (void)intercpu::decodeFrameInPlace(
        std::span<std::uint8_t>{encoded.data(), written == 0 ? 0 : written - 1});
}
[[maybe_unused]] void compileRouterProbe() {
    intercpu::PendingRpcTable<1> pending;
    (void)pending.openSession(1, 1);
    const auto call = pending.start(0, 500);
    (void)pending.acceptReply(call.key, 1);
    (void)pending.take(call.key);
    intercpu::ChannelRouter router;
    intercpu::LinkSession link{{intercpu::NodeRole::Display, 1, 0, 1, 576, 1}};
    (void)router.route({}, link, 0);
}
[[maybe_unused]] void compileTxProbe() {
    using C = intercpu::ControlFramePool<1>;
    using R = intercpu::RpcFramePool<1>;
    using S = intercpu::StreamFramePool<1>;
    intercpu::TxScheduler<C::Lease, R::Lease, S::Lease, 1, 1, 1> tx;
    (void)tx.openSession(1, 576);
    (void)tx.enableData();
    (void)tx.grant(1, intercpu::Channel::Playback, {1, 576});
    if (auto f = tx.select()) (void)tx.finish(f->ticket, true);
}
[[maybe_unused]] void compileRpcChannelProbe() {
    using P = intercpu::RpcFramePool<1>;
    using T = intercpu::TxScheduler<intercpu::ControlFramePool<1>::Lease, P::Lease,
                                    intercpu::StreamFramePool<1>::Lease, 1, 1, 1>;
    P outgoing, replies, incoming;
    T tx;
    intercpu::RpcChannel<1,T> rpc(tx,outgoing,replies,incoming);
    (void)rpc.open(1,1);
    rpc.tick(0);
    rpc.close();
}
static_assert(intercpu::kMaxPayloadSize == 576);
static_assert(intercpu::kMaxEncodedFrameSize == 606);
}
