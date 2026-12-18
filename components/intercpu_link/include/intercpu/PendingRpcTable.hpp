#pragma once

#include "time/ms_timer.hpp"
#include "types/StrongId.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace intercpu {

using CorrelationId = util::StrongId<struct RpcCorrelationTag, std::uint32_t>;

struct RpcKey {
    std::uint64_t sessionId{};
    CorrelationId correlation{};
    friend constexpr bool operator==(const RpcKey&, const RpcKey&) noexcept = default;
};

enum class RpcCallState : std::uint8_t {
    Empty, Pending, ReplyAccepted, TimedOut, Cancelled, LinkLost
};
enum class RpcStartStatus : std::uint8_t {
    Ok, LinkDown, InvalidTimeout, WindowFull, TableFull, CorrelationExhausted
};
enum class RpcReplyMatch : std::uint8_t {
    Matched, WrongSession, Unknown, NoLongerPending, TimedOut
};
struct RpcStartResult {
    RpcStartStatus status{RpcStartStatus::LinkDown};
    RpcKey key{};
};

// Outgoing calls only; inbound request contexts have independent ownership.
// All methods run in the same owner context. No payload storage or task handles.
// Terminal entries retain their result until explicitly taken by the caller.
template<std::size_t Capacity>
class PendingRpcTable {
    static_assert(Capacity > 0 && Capacity <= 255);
public:
    [[nodiscard]] bool openSession(std::uint64_t id, std::uint8_t peerWindow) noexcept {
        if (id == 0 || id == sessionId_ || peerWindow == 0 || window_ != 0) return false;
        sessionId_ = id;
        window_ = peerWindow;
        lastCorrelation_ = 0;
        return true;
    }

    void closeSession() noexcept {
        if (window_ == 0) return;
        for (auto& e : entries_)
            if (e.state == RpcCallState::Pending)
                finish(e, RpcCallState::LinkLost);
        window_ = 0;
    }

    [[nodiscard]] std::uint64_t activeSession() const noexcept {
        return window_ == 0 ? 0 : sessionId_;
    }
    [[nodiscard]] std::size_t pendingCount() const noexcept {
        std::size_t n = 0;
        for (const auto& e : entries_)
            if (e.state == RpcCallState::Pending) ++n;
        return n;
    }

    // Deadline begins at admission, including local queueing time.
    [[nodiscard]] RpcStartResult start(MISC::time_t now, MISC::time_t timeout) noexcept {
        if (window_ == 0) return {RpcStartStatus::LinkDown, {}};
        if (timeout == 0 || timeout > MISC::MsTimer::kMaxDuration)
            return {RpcStartStatus::InvalidTimeout, {}};
        (void)expire(now);
        if (pendingCount() >= window_) return {RpcStartStatus::WindowFull, {}};
        if (lastCorrelation_ == std::numeric_limits<std::uint32_t>::max())
            return {RpcStartStatus::CorrelationExhausted, {}};
        for (auto& e : entries_) {
            if (e.state != RpcCallState::Empty) continue;
            const RpcKey key{sessionId_, CorrelationId{++lastCorrelation_}};
            e.key = key;
            (void)e.timer.start(now, timeout);
            e.state = RpcCallState::Pending;
            return {RpcStartStatus::Ok, key};
        }
        return {RpcStartStatus::TableFull, {}};
    }

    [[nodiscard]] std::size_t expire(MISC::time_t now) noexcept {
        std::size_t n = 0;
        for (auto& e : entries_) {
            if (e.state == RpcCallState::Pending && e.timer.timedOut(now)) {
                finish(e, RpcCallState::TimedOut);
                ++n;
            }
        }
        return n;
    }

    // Check an outer-envelope key. This is not a successful application result.
    // Adapter must separately validate inner eRPC identity and own reply storage.
    [[nodiscard]] RpcReplyMatch matchReply(RpcKey key, MISC::time_t now) noexcept {
        if (window_ == 0 || key.sessionId != sessionId_) return RpcReplyMatch::WrongSession;
        auto* e = find(key);
        if (e == nullptr) return RpcReplyMatch::Unknown;
        if (e->state == RpcCallState::Pending && e->timer.timedOut(now))
            finish(*e, RpcCallState::TimedOut);
        if (e->state == RpcCallState::TimedOut) return RpcReplyMatch::TimedOut;
        return e->state == RpcCallState::Pending ? RpcReplyMatch::Matched :
                                                  RpcReplyMatch::NoLongerPending;
    }

    // Only call after successful delivery/validation of the matching eRPC reply.
    [[nodiscard]] RpcReplyMatch acceptReply(RpcKey key, MISC::time_t now) noexcept {
        const auto result = matchReply(key, now);
        if (result == RpcReplyMatch::Matched) finish(*find(key), RpcCallState::ReplyAccepted);
        return result;
    }

    // Local cancellation only; the remote method may already have executed.
    [[nodiscard]] bool cancel(RpcKey key, MISC::time_t now) noexcept {
        if (matchReply(key, now) != RpcReplyMatch::Matched) return false;
        finish(*find(key), RpcCallState::Cancelled);
        return true;
    }

    [[nodiscard]] std::optional<RpcCallState> state(RpcKey key) const noexcept {
        for (const auto& e : entries_)
            if (e.state != RpcCallState::Empty && e.key == key) return e.state;
        return {};
    }

    [[nodiscard]] std::optional<RpcCallState> take(RpcKey key) noexcept {
        auto* e = find(key);
        if (e == nullptr || e->state == RpcCallState::Pending) return {};
        const auto result = e->state;
        *e = {};
        return result;
    }

private:
    struct Entry {
        RpcKey key{};
        MISC::MsTimer timer{};
        RpcCallState state{RpcCallState::Empty};
    };
    [[nodiscard]] Entry* find(RpcKey key) noexcept {
        for (auto& e : entries_)
            if (e.state != RpcCallState::Empty && e.key == key) return &e;
        return nullptr;
    }
    static void finish(Entry& e, RpcCallState state) noexcept {
        e.timer.stop();
        e.state = state;
    }

    std::array<Entry, Capacity> entries_{};
    std::uint64_t sessionId_{};
    std::uint32_t lastCorrelation_{};
    std::uint8_t window_{};
};

} // namespace intercpu
