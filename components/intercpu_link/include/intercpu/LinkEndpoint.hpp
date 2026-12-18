#pragma once

#include "intercpu/ChannelRouter.hpp"
#include "intercpu/PendingRpcTable.hpp"
#include "intercpu/TxScheduler.hpp"
#include <algorithm>
#include <array>

namespace intercpu {

// Byte-stream integration of the portable link. A single serialized owner calls
// every method. No I/O, callbacks, allocation or eRPC dependency in this layer.
// Complete frames are copied once from the decoder into reserved RPC storage.
struct EndpointStats {
    std::uint64_t rxFrames{}, badFrames{}, oversizedFrames{}, rejectedFrames{};
    std::uint64_t sequenceGaps{}, unsupportedFrames{}, rpcRejected{}, lateReplies{};
    std::uint64_t txFrames{}, txErrors{}, sessionsReady{}, sessionsLost{};
};
struct WireTx { std::uint64_t ticket{}; std::span<const std::uint8_t> bytes{}; };
struct IncomingRpc { RpcKey key{}; std::span<const std::uint8_t> payload{}; };
struct CompletedRpc { RpcCallState state{}; std::span<const std::uint8_t> payload{}; };
enum class SubmitStatus { Ok, NotReady, InvalidPayload, NoCapacity, InvalidTimeout };
struct SubmitResult { SubmitStatus status{}; RpcKey key{}; };

template<std::size_t Window>
class LinkEndpoint {
    static_assert(Window > 0 && Window <= 255);
    using RpcPool = RpcFramePool<Window>;
    using RpcLease = typename RpcPool::Lease;
    using ControlPool = ControlFramePool<3>;
    using StreamPool = StreamFramePool<2>;
    using Scheduler = TxScheduler<typename ControlPool::Lease, RpcLease,
                                  typename StreamPool::Lease, 2, Window, 1>;
    struct Outgoing { RpcKey key{}; RpcLease result{}; };
    struct Inbound { RpcKey key{}; RpcLease request{}, reply{}; bool delivered{}; };
public:
    explicit LinkEndpoint(PeerIdentity identity) noexcept
        : link_{withWindow(identity)}, localLimit_{identity.maxPayload} {}

    [[nodiscard]] bool begin(std::uint64_t attempt, MISC::time_t now) noexcept {
        return link_.begin(attempt, now);
    }
    [[nodiscard]] LinkState state() const noexcept { return link_.state(); }
    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] std::uint64_t sessionId() const noexcept { return link_.sessionId(); }
    [[nodiscard]] const EndpointStats& stats() const noexcept { return stats_; }

    void reset() noexcept {
        link_.reset();
        close();
        rxSize_ = 0;
        dropping_ = false;
    }

    void tick(MISC::time_t now) noexcept {
        if (link_.expire(now)) close();
        if (pending_.expire(now) != 0) pruneRequests();
        if (link_.state() == LinkState::Down) return;
        const auto session = link_.sessionId();
        if (session != 0 && txSession_ != session) {
            if (tx_.busy()) return; // Previous wire lease still held by driver.
            if (!tx_.openSession(session, localLimit_)) { reset(); return; }
            txSession_ = session;
        }
        if (const auto control = link_.poll(now)) {
            auto lease = controls_.tryAcquire();
            if (lease && lease->assign(control->view()) == CodecStatus::Ok &&
                tx_.enqueue(lease) == TxEnqueueStatus::Ok) {
                // First READY heartbeat must be queued ahead of all data.
                if (link_.ready() && !ready_ && control->header.type == FrameType::Heartbeat) {
                    if (!pending_.openSession(session, link_.remoteRpcWindow()) || !tx_.enableData()) {
                        reset(); return;
                    }
                    ready_ = true;
                    ++stats_.sessionsReady;
                }
            }
        }
    }

    // Arbitrary fragmentation/coalescing. Overlong frame drops until delimiter;
    // empty delimiters are harmless. Decoder views never escape this method.
    void ingest(std::span<const std::uint8_t> bytes, MISC::time_t now) noexcept {
        tick(now);
        for (const auto b : bytes) {
            if (b == 0) {
                if (!dropping_ && rxSize_ != 0) {
                    const auto decoded = decodeFrameInPlace({rx_.data(), rxSize_});
                    if (decoded.status == CodecStatus::Ok) {
                        ++stats_.rxFrames;
                        receive(decoded.frame, now);
                    } else ++stats_.badFrames;
                }
                rxSize_ = 0;
                dropping_ = false;
            } else if (!dropping_) {
                if (rxSize_ == rx_.size()) {
                    ++stats_.oversizedFrames;
                    dropping_ = true;
                    rxSize_ = 0;
                } else rx_[rxSize_++] = b;
            }
        }
    }

    [[nodiscard]] SubmitResult submit(std::span<const std::uint8_t> payload,
                                      MISC::time_t now, MISC::time_t timeout) noexcept {
        tick(now);
        if (!ready_) return {SubmitStatus::NotReady};
        if (payload.size() > maxRpcPayload()) return {SubmitStatus::InvalidPayload};
        auto out = std::find_if(outgoing_.begin(), outgoing_.end(), [](const auto& item) { return !item.result; });
        if (out == outgoing_.end()) return {SubmitStatus::NoCapacity};
        auto req = requestTx_.tryAcquire();
        auto response = replyRx_.tryAcquire();
        if (!req || !response) return {SubmitStatus::NoCapacity};
        const auto start = pending_.start(now, timeout);
        if (start.status != RpcStartStatus::Ok)
            return {start.status == RpcStartStatus::InvalidTimeout ? SubmitStatus::InvalidTimeout : SubmitStatus::NoCapacity};
        const auto h = rpcHeader(FrameType::RpcRequest, start.key);
        if (req->assign({h, payload}) != CodecStatus::Ok || tx_.enqueue(req) != TxEnqueueStatus::Ok) {
            (void)pending_.cancel(start.key, now);
            (void)pending_.take(start.key);
            return {SubmitStatus::NoCapacity};
        }
        out->key = start.key;
        out->result = std::move(response);
        return {SubmitStatus::Ok, start.key};
    }

    // Each request has its own context and a pre-reserved TX reply lease.
    // Borrowed payload valid until reply/reset, no cross-task use. Caller can
    // receive several contexts and complete them in a different order.
    [[nodiscard]] std::optional<IncomingRpc> nextRequest() noexcept {
        for (auto& in : inbound_) if (in.request && !in.delivered) {
            in.delivered = true;
            return IncomingRpc{in.key, in.request->payload()};
        }
        return {};
    }
    [[nodiscard]] bool reply(RpcKey key, std::span<const std::uint8_t> payload,
                             MISC::time_t now) noexcept {
        tick(now);
        if (!ready_ || key.sessionId != sessionId() || payload.size() > maxRpcPayload()) return false;
        for (auto& in : inbound_) if (in.request && in.delivered && in.key == key) {
            if (in.reply->assign({rpcHeader(FrameType::RpcReply, key), payload}) != CodecStatus::Ok ||
                tx_.enqueue(in.reply) != TxEnqueueStatus::Ok) return false;
            in = {};
            return true;
        }
        return false;
    }
    [[nodiscard]] std::optional<CompletedRpc> result(RpcKey key) const noexcept {
        const auto state = pending_.state(key);
        if (!state || *state == RpcCallState::Pending) return {};
        for (const auto& out : outgoing_) if (out.result && out.key == key)
            return CompletedRpc{*state, *state == RpcCallState::ReplyAccepted ?
                std::span<const std::uint8_t>(out.result->payload()) : std::span<const std::uint8_t>{}};
        return {};
    }
    [[nodiscard]] bool releaseResult(RpcKey key) noexcept {
        if (!pending_.take(key)) return false;
        for (auto& out : outgoing_) if (out.result && out.key == key) { out = {}; return true; }
        return false;
    }
    [[nodiscard]] bool cancel(RpcKey key, MISC::time_t now) noexcept {
        tick(now);
        if (!pending_.cancel(key, now)) return false;
        pruneRequests();
        return true;
    }

    [[nodiscard]] std::optional<WireTx> nextTx(MISC::time_t now) noexcept {
        tick(now);
        const auto selected = tx_.select();
        if (!selected) return {};
        std::size_t size{};
        if (encodeFrame(selected->frame, rawTx_, encodedTx_, size) != CodecStatus::Ok) {
            (void)finishTx(selected->ticket, false);
            return {};
        }
        return WireTx{selected->ticket, {encodedTx_.data(), size}};
    }
    // Driver must stop using borrowed bytes before completion; reset keeps the
    // in-flight lease and wire buffer intact until matching completion.
    [[nodiscard]] bool finishTx(std::uint64_t ticket, bool success) noexcept {
        const auto done = tx_.finish(ticket, success);
        if (done == TxFinishStatus::UnknownTicket) return false;
        if (done == TxFinishStatus::Failed) { ++stats_.txErrors; reset(); }
        else ++stats_.txFrames;
        return true;
    }

private:
    static PeerIdentity withWindow(PeerIdentity id) noexcept {
        id.incomingRpcWindow = static_cast<std::uint8_t>(Window);
        return id;
    }
    [[nodiscard]] std::size_t maxRpcPayload() const noexcept {
        return std::min<std::size_t>(link_.negotiatedPayload(), maxPayloadFor(Channel::Rpc));
    }
    static RpcKey keyFor(FrameHeader h) noexcept { return {h.sessionId, CorrelationId{h.correlationId}}; }
    static FrameHeader rpcHeader(FrameType type, RpcKey key) noexcept {
        return {kProtocolVersion, Channel::Rpc, type, 0, key.sessionId, 0, key.correlation.value()};
    }
    void pruneRequests() noexcept {
        tx_.discardRequestsIf([&](FrameHeader h) {
            return pending_.state(keyFor(h)) != RpcCallState::Pending;
        });
    }
    void close() noexcept {
        if (ready_) ++stats_.sessionsLost;
        ready_ = false;
        txSession_ = 0;
        tx_.closeSession();
        pending_.closeSession();
        router_.reset();
        lastIncoming_ = 0;
        for (auto& in : inbound_) in = {};
    }
    void receive(const FrameView& frame, MISC::time_t now) noexcept {
        const auto route = router_.route(frame, link_, now);
        if (route.status != RouteStatus::Accepted) { ++stats_.rejectedFrames; return; }
        stats_.sequenceGaps += route.missingFrames;
        if (route.target == RouteTarget::LinkManagement) {
            (void)link_.receive(frame, now);
            tick(now);
            return;
        }
        if (!ready_) { ++stats_.rejectedFrames; return; }
        const auto key = keyFor(frame.header);
        if (route.target == RouteTarget::RpcRequest) {
            if (key.correlation.value() <= lastIncoming_) { ++stats_.rpcRejected; return; }
            lastIncoming_ = key.correlation.value();
            for (auto& in : inbound_) if (!in.request) {
                auto req = requestRx_.tryAcquire();
                auto rep = replyTx_.tryAcquire();
                if (!req || !rep || req->assign(frame) != CodecStatus::Ok) break;
                in = {key, std::move(req), std::move(rep), false};
                return;
            }
            ++stats_.rpcRejected;
        } else if (route.target == RouteTarget::RpcReply) {
            if (pending_.matchReply(key, now) == RpcReplyMatch::Matched) {
                for (auto& out : outgoing_) if (out.result && out.key == key) {
                    if (out.result->assign(frame) == CodecStatus::Ok) {
                        (void)pending_.acceptReply(key, now);
                        return;
                    }
                }
            }
            ++stats_.lateReplies;
        } else ++stats_.unsupportedFrames; // Stream integration is deliberately not enabled yet.
    }

    LinkSession link_;
    std::uint16_t localLimit_{};
    ControlPool controls_{};
    RpcPool requestTx_{}, requestRx_{}, replyTx_{}, replyRx_{};
    Scheduler tx_{};
    PendingRpcTable<Window> pending_{};
    ChannelRouter router_{};
    std::array<Outgoing, Window> outgoing_{};
    std::array<Inbound, Window> inbound_{};
    std::array<std::uint8_t, kMaxCobsFrameSize> rx_{};
    std::array<std::uint8_t, kMaxRawFrameSize> rawTx_{};
    std::array<std::uint8_t, kMaxEncodedFrameSize> encodedTx_{};
    std::size_t rxSize_{};
    std::uint64_t txSession_{};
    std::uint32_t lastIncoming_{};
    bool dropping_{}, ready_{};
    EndpointStats stats_{};
};

} // namespace intercpu
