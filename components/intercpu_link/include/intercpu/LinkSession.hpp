#pragma once

#include "intercpu/FrameCodec.hpp"
#include "time/ms_timer.hpp"
#include <array>
#include <optional>

namespace intercpu {

enum class NodeRole : std::uint8_t { Display = 1, Engine = 2 };
enum class LinkState : std::uint8_t {
    Down, Discover, AwaitAck, AwaitConfirm, AwaitPeerHeartbeat, Ready
};
enum class SessionResult : std::uint8_t {
    Accepted, Ignored, Malformed, Incompatible, Duplicate, Expired
};

inline constexpr MISC::time_t kHandshakeRetryMs = 250;
inline constexpr MISC::time_t kHeartbeatMs = 500;
inline constexpr MISC::time_t kLinkTimeoutMs = 1500;
inline constexpr std::size_t kSessionPayloadSize = 40;

struct PeerIdentity {
    NodeRole role{};
    std::uint64_t bootId{};
    std::uint64_t attemptId{};
    std::uint32_t contractId{}; // Explicit IDL/control contract compatibility ID.
    std::uint16_t maxPayload{};
    std::uint8_t incomingRpcWindow{}; // Per-peer limit, not a worker count.
};

struct SessionControl {
    FrameHeader header{};
    std::array<std::uint8_t, kSessionPayloadSize> payload{};
    [[nodiscard]] FrameView view() const noexcept { return {header, payload}; }
};

// Single-owner, nonblocking protocol state machine. External monotonic time,
// externally generated fresh nonzero boot/attempt IDs. No transport or RTOS.
class LinkSession {
public:
    explicit LinkSession(PeerIdentity local) noexcept : local_{local} {
        local_.attemptId = 0;
    }

    [[nodiscard]] bool begin(std::uint64_t freshAttempt, MISC::time_t nowMs) noexcept {
        if (state_ != LinkState::Down || freshAttempt == 0 ||
            freshAttempt == local_.attemptId || !validIdentity(local_, false))
            return false;
        local_.attemptId = freshAttempt;
        peer_ = {};
        sessionId_ = 0;
        heartbeatSeen_ = false;
        enter(LinkState::Discover, nowMs);
        return true;
    }

    void reset() noexcept {
        state_ = LinkState::Down;
        sessionId_ = 0;
        peer_ = {};
        heartbeatSeen_ = false;
        phaseTimer_.stop();
        txTimer_.stop();
    }

    [[nodiscard]] LinkState state() const noexcept { return state_; }
    [[nodiscard]] bool ready() const noexcept { return state_ == LinkState::Ready; }
    [[nodiscard]] std::uint64_t sessionId() const noexcept { return sessionId_; }
    [[nodiscard]] bool acceptsData(std::uint64_t id) const noexcept {
        return ready() && id != 0 && id == sessionId_;
    }
    // Payload limit after a session is bound, including during handshake.
    [[nodiscard]] std::uint16_t boundPayload() const noexcept {
        if (!sessionId_) return 0;
        return local_.maxPayload < peer_.maxPayload ? local_.maxPayload : peer_.maxPayload;
    }
    [[nodiscard]] std::uint16_t negotiatedPayload() const noexcept {
        return ready() ? boundPayload() : 0;
    }
    [[nodiscard]] std::uint8_t remoteRpcWindow() const noexcept {
        return ready() ? peer_.incomingRpcWindow : 0;
    }

    // Call before processing incoming data as well as on periodic owner ticks.
    [[nodiscard]] bool expire(MISC::time_t nowMs) noexcept {
        if (state_ == LinkState::Down || !phaseTimer_.timedOut(nowMs)) return false;
        reset();
        return true;
    }

    // At most one small control message per poll. Caller assigns link sequence
    // at TX dispatch; enqueue failure is recovered by the next periodic poll.
    [[nodiscard]] std::optional<SessionControl> poll(MISC::time_t nowMs) noexcept {
        if (expire(nowMs) || state_ == LinkState::Down ||
            (txTimer_.isRunning() && !txTimer_.timedOut(nowMs))) return {};
        FrameType type{};
        switch (state_) {
        case LinkState::Discover: type = FrameType::Hello; break;
        case LinkState::AwaitAck: type = FrameType::SessionStart; break;
        case LinkState::AwaitConfirm: type = FrameType::SessionAck; break;
        case LinkState::AwaitPeerHeartbeat:
        case LinkState::Ready: type = FrameType::Heartbeat; break;
        case LinkState::Down: return {};
        }
        (void)txTimer_.start(nowMs, type == FrameType::Heartbeat ? kHeartbeatMs : kHandshakeRetryMs);
        SessionControl out{};
        out.header.type = type;
        out.header.sessionId = type == FrameType::Hello ? 0 : sessionId_;
        auto* p = out.payload.data();
        p[0] = static_cast<std::uint8_t>(local_.role);
        write64(p + 1, local_.bootId);
        write64(p + 9, local_.attemptId);
        write64(p + 17, type == FrameType::Hello ? 0 : peer_.bootId);
        write64(p + 25, type == FrameType::Hello ? 0 : peer_.attemptId);
        write32(p + 33, local_.contractId);
        write16(p + 37, local_.maxPayload);
        p[39] = local_.incomingRpcWindow;
        return out;
    }

    [[nodiscard]] SessionResult receive(const FrameView& frame, MISC::time_t nowMs) noexcept {
        if (expire(nowMs)) return SessionResult::Expired;
        if (state_ == LinkState::Down) return SessionResult::Ignored;
        const auto& h = frame.header;
        if (h.channel != Channel::Control ||
            (h.type != FrameType::Hello && h.type != FrameType::SessionStart &&
             h.type != FrameType::SessionAck && h.type != FrameType::Heartbeat))
            return SessionResult::Ignored;
        if (frame.payload.size() != kSessionPayloadSize ||
            validateHeader(h, frame.payload.size()) != CodecStatus::Ok)
            return SessionResult::Malformed;
        const auto* p = frame.payload.data();
        const PeerIdentity remote{static_cast<NodeRole>(p[0]), read64(p + 1),
            read64(p + 9), read32(p + 33), read16(p + 37), p[39]};
        const auto targetBoot = read64(p + 17);
        const auto targetAttempt = read64(p + 25);
        if (!validIdentity(remote, true) || remote.role == local_.role)
            return SessionResult::Malformed;

        if (h.type == FrameType::Hello) {
            if (targetBoot != 0 || targetAttempt != 0) return SessionResult::Malformed;
            // Do not tear down a live session on an unbound/delayed HELLO.
            // A rebooted peer stops matching heartbeats, so expiry is bounded.
            if (state_ != LinkState::Discover || local_.role != NodeRole::Display)
                return SessionResult::Ignored;
            if (remote.contractId != local_.contractId) return SessionResult::Incompatible;
            peer_ = remote;
            sessionId_ = local_.attemptId;
            enter(LinkState::AwaitAck, nowMs);
            return SessionResult::Accepted;
        }

        if (targetBoot != local_.bootId || targetAttempt != local_.attemptId)
            return SessionResult::Ignored;
        if (remote.contractId != local_.contractId) return SessionResult::Incompatible;

        if (h.type == FrameType::SessionStart && local_.role == NodeRole::Engine &&
            state_ == LinkState::Discover && h.sessionId == remote.attemptId) {
            peer_ = remote;
            sessionId_ = h.sessionId;
            enter(LinkState::AwaitConfirm, nowMs);
            return SessionResult::Accepted;
        }

        if (h.sessionId != sessionId_ || !samePeer(remote)) return SessionResult::Ignored;

        if (h.type == FrameType::SessionAck && local_.role == NodeRole::Display &&
            state_ == LinkState::AwaitAck) {
            enter(LinkState::AwaitPeerHeartbeat, nowMs);
            return SessionResult::Accepted;
        }
        // Repeated START/ACK require no change of state; poll retries current response.
        if (h.type != FrameType::Heartbeat ||
            (state_ != LinkState::AwaitConfirm && state_ != LinkState::AwaitPeerHeartbeat &&
             state_ != LinkState::Ready))
            return SessionResult::Ignored;

        const auto delta = h.sequence - lastHeartbeatSequence_;
        if (heartbeatSeen_ && (delta == 0 || delta >= 0x80000000u))
            return SessionResult::Duplicate;
        heartbeatSeen_ = true;
        lastHeartbeatSequence_ = h.sequence;
        if (!ready()) enter(LinkState::Ready, nowMs);
        else (void)phaseTimer_.start(nowMs, kLinkTimeoutMs);
        return SessionResult::Accepted;
    }

private:
    static bool validIdentity(const PeerIdentity& i, bool requireAttempt) noexcept {
        return (i.role == NodeRole::Display || i.role == NodeRole::Engine) &&
            i.bootId != 0 && (!requireAttempt || i.attemptId != 0) &&
            i.contractId != 0 && i.maxPayload >= kSessionPayloadSize &&
            i.maxPayload <= kMaxPayloadSize && i.incomingRpcWindow != 0;
    }
    [[nodiscard]] bool samePeer(const PeerIdentity& p) const noexcept {
        return peer_.role == p.role && peer_.bootId == p.bootId &&
            peer_.attemptId == p.attemptId && peer_.contractId == p.contractId &&
            peer_.maxPayload == p.maxPayload && peer_.incomingRpcWindow == p.incomingRpcWindow;
    }
    void enter(LinkState state, MISC::time_t nowMs) noexcept {
        state_ = state;
        (void)phaseTimer_.start(nowMs, kLinkTimeoutMs);
        txTimer_.stop(); // Immediately due on next poll.
    }
    PeerIdentity local_{};
    PeerIdentity peer_{};
    LinkState state_{LinkState::Down};
    std::uint64_t sessionId_{};
    MISC::MsTimer phaseTimer_{};
    MISC::MsTimer txTimer_{};
    std::uint32_t lastHeartbeatSequence_{};
    bool heartbeatSeen_{};
};

} // namespace intercpu
