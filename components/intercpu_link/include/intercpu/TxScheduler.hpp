#pragma once

#include "intercpu/FramePools.hpp"
#include "intercpu/StreamCredits.hpp"
#include <etl/queue.h>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace intercpu {

enum class TxEnqueueStatus : std::uint8_t {
    Ok, Replaced, InvalidFrame, WrongSession, NotReady, QueueFull
};
enum class TxFinishStatus : std::uint8_t { Ok, Failed, UnknownTicket };

struct TxSelection {
    std::uint64_t ticket{};
    FrameView frame{};
};

// Single owner. Queues hold only move-only leases, no embedded packet arrays.
// Pool capacities are chosen independently of queue depths. Distinct pools can
// supply the same lease type (e.g. reserved RPC replies and requests).
template<class ControlLease, class RpcLease, class StreamLease,
         std::size_t ControlDepth, std::size_t RpcDepth, std::size_t StreamDepth,
         std::size_t RpcBurst = 4, std::size_t BulkBurst = 4>
class TxScheduler {
    static_assert(ControlDepth > 0 && RpcDepth > 0 && StreamDepth > 0);
    static_assert(RpcBurst > 0 && BulkBurst > 0);
    static_assert(!std::is_same_v<ControlLease, RpcLease> &&
                  !std::is_same_v<ControlLease, StreamLease> &&
                  !std::is_same_v<RpcLease, StreamLease>);
public:
    // Open at negotiated START (before Ready). Finish previous UART transfer
    // before opening. HELLO discovery uses session zero while closed.
    [[nodiscard]] bool openSession(std::uint64_t id, std::uint16_t maxPayload) noexcept {
        if (id == 0 || id == previousSession_ || session_ != 0 || busy() ||
            maxPayload == 0 || maxPayload > kMaxPayloadSize)
            return false;
        flushQueues();
        session_ = previousSession_ = id;
        maxPayload_ = maxPayload;
        sequences_ = {};
        recordCredits_.reset();
        playbackCredits_.reset();
        return true;
    }

    [[nodiscard]] bool enableData() noexcept {
        if (session_ == 0) return false;
        ready_ = true;
        return true;
    }

    void closeSession() noexcept {
        flushQueues();
        session_ = 0;
        ready_ = false;
        maxPayload_ = 0;
        sequences_ = {};
        recordCredits_.reset();
        playbackCredits_.reset();
        // Keep in-flight lease until UART confirms completion/cancellation.
    }

    // Remove only queued requests; in-flight frames cannot be recalled.
    template<class Predicate>
    std::size_t discardRequestsIf(Predicate shouldDiscard) noexcept {
        const auto count = requests_.size();
        std::size_t removed = 0;
        for (std::size_t i = 0; i < count; ++i) {
            RpcLease lease = std::move(requests_.front());
            requests_.pop();
            if (shouldDiscard(lease->header())) ++removed;
            else requests_.push(std::move(lease));
        }
        return removed;
    }

    [[nodiscard]] bool busy() const noexcept { return inFlight_.index() != 0; }

    [[nodiscard]] TxEnqueueStatus enqueue(ControlLease& frame) noexcept {
        const auto check = validate(frame, Channel::Control);
        if (check != TxEnqueueStatus::Ok) return check;
        return push(control_, frame);
    }
    [[nodiscard]] TxEnqueueStatus enqueue(RpcLease& frame) noexcept {
        const auto check = validate(frame, Channel::Rpc);
        if (check != TxEnqueueStatus::Ok) return check;
        // Replies have independent queue capacity and priority over new requests.
        return frame->header().type == FrameType::RpcReply ?
            push(replies_, frame) : push(requests_, frame);
    }
    [[nodiscard]] TxEnqueueStatus enqueue(StreamLease& frame) noexcept {
        if (!frame) return TxEnqueueStatus::InvalidFrame;
        const auto channel = frame->header().channel;
        if (channel != Channel::Monitor && channel != Channel::Recording &&
            channel != Channel::Playback) return TxEnqueueStatus::InvalidFrame;
        const auto check = validate(frame, channel);
        if (check != TxEnqueueStatus::Ok) return check;
        if (channel == Channel::Monitor) {
            const bool replaced = static_cast<bool>(monitor_);
            monitor_ = std::move(frame);
            return replaced ? TxEnqueueStatus::Replaced : TxEnqueueStatus::Ok;
        }
        return channel == Channel::Recording ? push(recording_, frame) : push(playback_, frame);
    }

    [[nodiscard]] CreditUpdate grant(std::uint64_t session, Channel channel,
                                     CreditTotals total) noexcept {
        if (!ready_ || session != session_ || session == 0)
            return CreditUpdate::StaleOrInvalid;
        if (channel == Channel::Recording) return recordCredits_.update(total);
        if (channel == Channel::Playback) return playbackCredits_.update(total);
        return CreditUpdate::StaleOrInvalid;
    }

    // One non-preemptible UART frame. FrameView remains valid until finish(ticket).
    // Only the owner calls this after UART is ready. Assign sequence at dispatch,
    // so monitor coalescing or rejected enqueue does not create sequence gaps.
    [[nodiscard]] std::optional<TxSelection> select() noexcept {
        if (busy() || lastTicket_ == std::numeric_limits<std::uint64_t>::max()) return {};
        if (!control_.empty()) return take(control_);
        if (!ready_) return {};

        const bool rec = eligible(recording_, recordCredits_);
        const bool play = eligible(playback_, playbackCredits_);
        const bool lower = rec || play || static_cast<bool>(monitor_);
        if ((!replies_.empty() || !requests_.empty()) && (rpcRun_ < RpcBurst || !lower)) {
            if (rpcRun_ < RpcBurst) ++rpcRun_;
            return !replies_.empty() ? take(replies_) : take(requests_);
        }
        if (lower) {
            rpcRun_ = 0;
            if (monitor_ && ((!rec && !play) || bulkRun_ >= BulkBurst)) {
                bulkRun_ = 0;
                inFlight_.template emplace<StreamLease>(std::move(monitor_));
                return current();
            }
            if (bulkRun_ < BulkBurst) ++bulkRun_;
            if (rec && (!play || nextRecording_)) {
                nextRecording_ = false;
                (void)recordCredits_.spend(recording_.front()->payloadSize());
                return take(recording_);
            }
            nextRecording_ = true;
            (void)playbackCredits_.spend(playback_.front()->payloadSize());
            return take(playback_);
        }
        return {};
    }

    // Call only after the driver no longer borrows frame memory. If TX failed,
    // bytes may have reached peer: no refund/replay, tear down link and credits.
    [[nodiscard]] TxFinishStatus finish(std::uint64_t ticket, bool success) noexcept {
        if (!busy() || ticket != lastTicket_) return TxFinishStatus::UnknownTicket;
        inFlight_.template emplace<std::monostate>();
        if (!success) {
            closeSession();
            return TxFinishStatus::Failed;
        }
        return TxFinishStatus::Ok;
    }

private:
    template<class Lease>
    [[nodiscard]] TxEnqueueStatus validate(const Lease& lease, Channel expected) const noexcept {
        if (!lease) return TxEnqueueStatus::InvalidFrame;
        const auto h = lease->header();
        if (h.channel != expected || validateHeader(h, lease->payloadSize()) != CodecStatus::Ok)
            return TxEnqueueStatus::InvalidFrame;
        if (h.sessionId != session_) return TxEnqueueStatus::WrongSession;
        if (expected != Channel::Control && !ready_) return TxEnqueueStatus::NotReady;
        if (session_ != 0 && lease->payloadSize() > maxPayload_)
            return TxEnqueueStatus::InvalidFrame;
        return TxEnqueueStatus::Ok;
    }

    template<class Queue, class Lease>
    static TxEnqueueStatus push(Queue& q, Lease& lease) noexcept {
        if (q.full()) return TxEnqueueStatus::QueueFull;
        q.push(std::move(lease));
        return TxEnqueueStatus::Ok;
    }

    template<class Queue>
    [[nodiscard]] static bool eligible(Queue& q, const TxCredits& credits) noexcept {
        return !q.empty() && credits.canSpend(q.front()->payloadSize());
    }

    template<class Queue>
    [[nodiscard]] TxSelection take(Queue& q) noexcept {
        using Lease = typename Queue::value_type;
        inFlight_.template emplace<Lease>(std::move(q.front()));
        q.pop();
        return current();
    }

    [[nodiscard]] TxSelection current() noexcept {
        auto frame = std::visit([](const auto& item) -> FrameView {
            if constexpr (std::is_same_v<std::decay_t<decltype(item)>, std::monostate>)
                return {};
            else return item->view();
        }, inFlight_);
        // Header is by value; payload stays in lease.
        frame.header.sequence = ++sequences_[static_cast<std::size_t>(frame.header.channel)];
        return {++lastTicket_, frame};
    }

    void flushQueues() noexcept {
        control_.clear(); replies_.clear(); requests_.clear();
        recording_.clear(); playback_.clear(); monitor_.reset();
        rpcRun_ = bulkRun_ = 0;
        nextRecording_ = true;
    }

    etl::queue<ControlLease, ControlDepth> control_{};
    etl::queue<RpcLease, RpcDepth> replies_{}, requests_{};
    etl::queue<StreamLease, StreamDepth> recording_{}, playback_{};
    StreamLease monitor_{};
    std::variant<std::monostate, ControlLease, RpcLease, StreamLease> inFlight_{};
    TxCredits recordCredits_{}, playbackCredits_{};
    std::array<std::uint32_t, 5> sequences_{};
    std::uint64_t session_{}, previousSession_{}, lastTicket_{};
    std::uint16_t maxPayload_{};
    std::size_t rpcRun_{}, bulkRun_{};
    bool ready_{}, nextRecording_{true};
};

} // namespace intercpu
