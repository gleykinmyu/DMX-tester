#pragma once
#include "intercpu/PendingRpcTable.hpp"
#include "intercpu/TxScheduler.hpp"
#include <array>
#include <cstring>

namespace intercpu {

// Supplied by the eRPC boundary. The link does not parse codec-specific bytes.
struct RpcIdentity {
    std::uint32_t sequence{};
    std::uint8_t service{}, method{};
    friend constexpr bool operator==(const RpcIdentity&, const RpcIdentity&) noexcept = default;
};
enum class RpcIoStatus : std::uint8_t {
    Ok, Pending, Busy, Invalid, LinkDown, Timeout, Cancelled, Unknown, BufferTooSmall
};
struct RpcIoResult { RpcIoStatus status{RpcIoStatus::Invalid}; RpcKey key{}; };

// All operations are serialized by the link owner. Pool references and scheduler
// must outlive this object; pools must also outlive scheduler-held leases.
// The three pools MUST be distinct: TX request, RX reply, RX request/TX reply.
template<std::size_t Capacity, class Scheduler>
class RpcChannel {
    using Pool = RpcFramePool<Capacity>;
    using Lease = typename Pool::Lease;
    struct Call { RpcKey key{}; RpcIdentity identity{}; Lease reply{}; };
    struct ServerSlot { RpcKey key{}; RpcIdentity identity{}; Lease frame{}; bool taken{}; };
public:
    RpcChannel(Scheduler& tx, Pool& outgoing, Pool& replies, Pool& incoming) noexcept
        : tx_{tx}, outgoing_{outgoing}, replies_{replies}, incoming_{incoming} {}

    [[nodiscard]] bool open(std::uint64_t id, std::uint8_t peerWindow) noexcept {
        if (&outgoing_ == &replies_ || &outgoing_ == &incoming_ || &replies_ == &incoming_)
            return false;
        if (!pending_.openSession(id, peerWindow)) return false;
        lastIncoming_ = 0;
        return true;
    }
    void close() noexcept {
        pending_.closeSession();
        for (auto& s : server_) s = {};
        // Keep completed/failed client contexts until their callers collect.
        tx_.closeSession();
    }

    void tick(MISC::time_t now) noexcept {
        (void)pending_.expire(now);
        (void)tx_.discardRequestsIf([&](const FrameHeader& h) {
            return pending_.state(keyOf(h)) != RpcCallState::Pending;
        });
    }

    [[nodiscard]] RpcIoResult start(std::span<const std::uint8_t> bytes, RpcIdentity identity,
                                   MISC::time_t now, MISC::time_t timeout) noexcept {
        tick(now);
        if (!pending_.activeSession()) return {RpcIoStatus::LinkDown};
        if (bytes.empty() || bytes.size() > maxPayloadFor(Channel::Rpc) ||
            timeout == 0 || timeout > MISC::MsTimer::kMaxDuration) return {RpcIoStatus::Invalid};
        Call* slot = nullptr;
        for (auto& c : calls_) if (!c.reply) { slot = &c; break; }
        if (!slot) return {RpcIoStatus::Busy};
        auto request = outgoing_.tryAcquire();
        auto response = replies_.tryAcquire();
        if (!request || !response) return {RpcIoStatus::Busy};
        const auto started = pending_.start(now, timeout);
        if (started.status != RpcStartStatus::Ok) return {RpcIoStatus::Busy};
        const auto key = started.key;
        const auto h = headerFor(key, FrameType::RpcRequest);
        if (request->assign({h, bytes}) != CodecStatus::Ok ||
            tx_.enqueue(request) != TxEnqueueStatus::Ok) {
            (void)pending_.cancel(key, now);
            (void)pending_.take(key);
            return {RpcIoStatus::Busy};
        }
        slot->key = key;
        slot->identity = identity;
        slot->reply = std::move(response);
        return {RpcIoStatus::Ok, key};
    }

    // Only CRC/session/sequence-validated frames from ChannelRouter reach here.
    [[nodiscard]] RpcIoStatus receive(const FrameView& frame, RpcIdentity identity,
                                      MISC::time_t now) noexcept {
        const auto h = frame.header;
        if (h.channel != Channel::Rpc || frame.payload.empty() ||
            validateHeader(h, frame.payload.size()) != CodecStatus::Ok)
            return RpcIoStatus::Invalid;
        if (!pending_.activeSession() || h.sessionId != pending_.activeSession())
            return RpcIoStatus::LinkDown;
        const auto key = keyOf(h);
        if (h.type == FrameType::RpcReply) {
            auto* call = findCall(key);
            if (!call || pending_.matchReply(key, now) != RpcReplyMatch::Matched)
                return RpcIoStatus::Unknown;
            if (call->identity != identity) return RpcIoStatus::Invalid;
            if (call->reply->assign(frame) != CodecStatus::Ok) return RpcIoStatus::Invalid;
            return pending_.acceptReply(key, now) == RpcReplyMatch::Matched ?
                RpcIoStatus::Ok : RpcIoStatus::Unknown;
        }
        // Requests are transmitted FIFO per initiating node; IDs never wrap
        // inside a session. Do not execute a duplicate request, even if its
        // original server slot has already been released.
        if (h.correlationId <= lastIncoming_) return RpcIoStatus::Unknown;
        lastIncoming_ = h.correlationId;
        for (auto& slot : server_) {
            if (slot.frame) continue;
            auto lease = incoming_.tryAcquire();
            if (!lease) return RpcIoStatus::Busy;
            if (lease->assign(frame) != CodecStatus::Ok) return RpcIoStatus::Invalid;
            slot.key = key; slot.identity = identity; slot.frame = std::move(lease);
            slot.taken = false;
            return RpcIoStatus::Ok;
        }
        return RpcIoStatus::Busy;
    }

    [[nodiscard]] RpcIoStatus takeReply(RpcKey key, std::span<std::uint8_t> out,
                                       std::size_t& used, MISC::time_t now) noexcept {
        used = 0;
        tick(now);
        auto* call = findCall(key);
        if (!call) return RpcIoStatus::Unknown;
        const auto state = pending_.state(key);
        if (state == RpcCallState::Pending) return RpcIoStatus::Pending;
        RpcIoStatus result = RpcIoStatus::Unknown;
        if (state == RpcCallState::ReplyAccepted) result = copy(call->reply->view().payload, out, used);
        else if (state == RpcCallState::TimedOut) result = RpcIoStatus::Timeout;
        else if (state == RpcCallState::LinkLost) result = RpcIoStatus::LinkDown;
        else if (state == RpcCallState::Cancelled) result = RpcIoStatus::Cancelled;
        (void)pending_.take(key);
        *call = {};
        return result;
    }

    [[nodiscard]] bool cancel(RpcKey key, MISC::time_t now) noexcept {
        const bool ok = pending_.cancel(key, now);
        tick(now);
        return ok;
    }

    // The slot remains reserved until reply/abandon; worker owns only a key
    // and its own eRPC message buffer, never a borrowed parser/pool pointer.
    [[nodiscard]] RpcIoResult takeRequest(std::span<std::uint8_t> out, std::size_t& used) noexcept {
        used = 0;
        if (!pending_.activeSession()) return {RpcIoStatus::LinkDown};
        ServerSlot* first = nullptr;
        for (auto& s : server_)
            if (s.frame && !s.taken && (!first || s.key.correlation.value() < first->key.correlation.value()))
                first = &s;
        if (!first) return {RpcIoStatus::Pending};
        const auto status = copy(first->frame->view().payload, out, used);
        if (status != RpcIoStatus::Ok) { *first = {}; return {status}; }
        first->taken = true;
        return {RpcIoStatus::Ok, first->key};
    }
    [[nodiscard]] RpcIoStatus reply(RpcKey key, RpcIdentity identity,
                                   std::span<const std::uint8_t> bytes) noexcept {
        auto* s = findServer(key);
        if (!s || !s->taken || key.sessionId != pending_.activeSession()) return RpcIoStatus::LinkDown;
        if (identity != s->identity || bytes.empty()) { *s = {}; return RpcIoStatus::Invalid; }
        // Same reserved storage: request has already been copied to worker.
        if (s->frame->assign({headerFor(key, FrameType::RpcReply), bytes}) != CodecStatus::Ok) {
            *s = {}; return RpcIoStatus::Invalid;
        }
        const auto status = tx_.enqueue(s->frame);
        *s = {};
        return status == TxEnqueueStatus::Ok ? RpcIoStatus::Ok : RpcIoStatus::Busy;
    }
    void abandon(RpcKey key) noexcept { if (auto* s = findServer(key)) *s = {}; }

private:
    static RpcKey keyOf(const FrameHeader& h) noexcept {
        return {h.sessionId, CorrelationId{h.correlationId}};
    }
    static FrameHeader headerFor(RpcKey key, FrameType type) noexcept {
        return {kProtocolVersion, Channel::Rpc, type, 0, key.sessionId, 0, key.correlation.value()};
    }
    static RpcIoStatus copy(std::span<const std::uint8_t> source, std::span<std::uint8_t> out,
                            std::size_t& used) noexcept {
        if (source.size() > out.size()) return RpcIoStatus::BufferTooSmall;
        if (!source.empty()) std::memcpy(out.data(), source.data(), source.size());
        used = source.size();
        return RpcIoStatus::Ok;
    }
    Call* findCall(RpcKey key) noexcept {
        for (auto& c : calls_) if (c.reply && c.key == key) return &c;
        return nullptr;
    }
    ServerSlot* findServer(RpcKey key) noexcept {
        for (auto& s : server_) if (s.frame && s.key == key) return &s;
        return nullptr;
    }
    Scheduler& tx_;
    Pool& outgoing_; Pool& replies_; Pool& incoming_;
    PendingRpcTable<Capacity> pending_{};
    std::array<Call, Capacity> calls_{};
    std::array<ServerSlot, Capacity> server_{};
    std::uint32_t lastIncoming_{};
};
} // namespace intercpu
