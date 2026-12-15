#pragma once

#include "intercpu/LinkSession.hpp"
#include <array>

namespace intercpu {

enum class RouteTarget : std::uint8_t {
    None, LinkManagement, StreamControl, RpcRequest, RpcReply, Monitor, Recording, Playback
};
enum class RouteStatus : std::uint8_t {
    Accepted, InvalidFrame, WrongSession, PayloadTooLarge, DuplicateOrStale
};
struct RouteResult {
    RouteStatus status{RouteStatus::InvalidFrame};
    RouteTarget target{RouteTarget::None};
    std::uint32_t missingFrames{};
};

// Classifies complete CRC-validated frames without copying their payloads.
// Borrowed FrameView is only valid until the RX buffer is reused.
// This is not yet a mailbox, lease allocator or stream credit implementation.
class ChannelRouter {
public:
    [[nodiscard]] RouteResult route(const FrameView& frame, LinkSession& link,
                                    MISC::time_t now) noexcept {
        (void)link.expire(now);
        const auto& h = frame.header;
        if (validateHeader(h, frame.payload.size()) != CodecStatus::Ok)
            return {RouteStatus::InvalidFrame};
        if (h.channel == Channel::Control && isHandshake(h.type))
            return {RouteStatus::Accepted, RouteTarget::LinkManagement};
        if (!link.acceptsData(h.sessionId)) return {RouteStatus::WrongSession};
        if (frame.payload.size() > link.negotiatedPayload()) return {RouteStatus::PayloadTooLarge};

        if (sessionId_ != h.sessionId) {
            reset();
            sessionId_ = h.sessionId;
        }
        // Handshake/heartbeat and stream-control ordering handled separately.
        // Control messages share a wire sequence with the handshake, so do not
        // count apparent gaps in only this subset of control messages.
        if (h.channel == Channel::Control)
            return {RouteStatus::Accepted, RouteTarget::StreamControl};

        auto& tracker = sequences_[dataIndex(h.channel)];
        std::uint32_t missing = 0;
        if (tracker.seen) {
            const std::uint32_t delta = h.sequence - tracker.last;
            if (delta == 0 || delta >= 0x80000000u)
                return {RouteStatus::DuplicateOrStale};
            missing = delta - 1;
        }
        tracker.last = h.sequence;
        tracker.seen = true;
        return {RouteStatus::Accepted, targetFor(h), missing};
    }

    void reset() noexcept {
        sessionId_ = 0;
        sequences_ = {};
    }

private:
    struct Sequence {
        std::uint32_t last{};
        bool seen{};
    };
    static bool isHandshake(FrameType type) noexcept {
        return type == FrameType::Hello || type == FrameType::SessionStart ||
               type == FrameType::SessionAck || type == FrameType::Heartbeat;
    }
    // Called only for a validated non-control channel.
    static std::size_t dataIndex(Channel c) noexcept {
        switch (c) {
        case Channel::Rpc: return 0;
        case Channel::Monitor: return 1;
        case Channel::Recording: return 2;
        case Channel::Playback: return 3;
        case Channel::Control: break;
        }
        return 0; // Unreachable after validation and control handling.
    }
    static RouteTarget targetFor(const FrameHeader& h) noexcept {
        switch (h.channel) {
        case Channel::Rpc: return h.type == FrameType::RpcRequest ?
            RouteTarget::RpcRequest : RouteTarget::RpcReply;
        case Channel::Monitor: return RouteTarget::Monitor;
        case Channel::Recording: return RouteTarget::Recording;
        case Channel::Playback: return RouteTarget::Playback;
        case Channel::Control: return RouteTarget::StreamControl;
        }
        return RouteTarget::None;
    }
    std::uint64_t sessionId_{};
    std::array<Sequence, 4> sequences_{};
};

} // namespace intercpu
