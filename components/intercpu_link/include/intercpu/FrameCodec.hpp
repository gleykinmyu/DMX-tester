#pragma once
#include "transport/Cobs.hpp"
#include "transport/Crc32c.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
namespace intercpu {
inline constexpr std::uint8_t kProtocolVersion = 1;
inline constexpr std::size_t kHeaderSize = 22;
inline constexpr std::size_t kCrcSize = 4;
inline constexpr std::size_t kMaxPayloadSize = 576;
inline constexpr std::size_t kMaxRawFrameSize = kHeaderSize + kMaxPayloadSize + kCrcSize;
inline constexpr std::size_t kMaxCobsFrameSize = kMaxRawFrameSize + (kMaxRawFrameSize / 254u) + 1u;
inline constexpr std::size_t kMaxEncodedFrameSize = kMaxCobsFrameSize + 1u;
enum class Channel : std::uint8_t { Control = 0, Rpc = 1, Monitor = 2, Recording = 3, Playback = 4 };
enum class FrameType : std::uint8_t {
    Hello = 1, SessionStart = 2, SessionAck = 3, Heartbeat = 4,
    StreamAck = 5, StreamNack = 6, StreamCredit = 7,
    RpcRequest = 16, RpcReply = 17, MonitorSnapshot = 32, StreamData = 48
};
enum class CodecStatus : std::uint8_t {
    Ok, OutputTooSmall, PayloadTooLarge, MalformedCobs, LengthMismatch, BadCrc,
    UnsupportedVersion, InvalidChannel, InvalidType, InvalidChannelType,
    InvalidFlags, InvalidSession, InvalidCorrelation
};
struct FrameHeader {
    std::uint8_t version{kProtocolVersion};
    Channel channel{Channel::Control};
    FrameType type{FrameType::Hello};
    std::uint8_t flags{};
    std::uint64_t sessionId{};
    std::uint32_t sequence{};
    std::uint32_t correlationId{};
};
struct FrameView { FrameHeader header{}; std::span<const std::uint8_t> payload{}; };
struct DecodeResult { CodecStatus status{CodecStatus::LengthMismatch}; FrameView frame{}; };
[[nodiscard]] constexpr std::size_t maxPayloadFor(Channel channel) noexcept {
    switch (channel) {
    case Channel::Control: return 64;
    case Channel::Rpc: return 512;
    case Channel::Monitor: return kMaxPayloadSize;
    case Channel::Recording: return kMaxPayloadSize;
    case Channel::Playback: return kMaxPayloadSize;
    }
    return 0;
}
[[nodiscard]] constexpr bool isKnownChannel(Channel channel) noexcept {
    return static_cast<std::uint8_t>(channel) <= static_cast<std::uint8_t>(Channel::Playback);
}
[[nodiscard]] constexpr bool isKnownType(FrameType type) noexcept {
    switch (type) {
    case FrameType::Hello: case FrameType::SessionStart: case FrameType::SessionAck:
    case FrameType::Heartbeat: case FrameType::StreamAck: case FrameType::StreamNack:
    case FrameType::StreamCredit: case FrameType::RpcRequest: case FrameType::RpcReply:
    case FrameType::MonitorSnapshot: case FrameType::StreamData: return true;
    }
    return false;
}
[[nodiscard]] constexpr bool validChannelType(Channel channel, FrameType type) noexcept {
    switch (channel) {
    case Channel::Control:
        return type == FrameType::Hello || type == FrameType::SessionStart ||
            type == FrameType::SessionAck || type == FrameType::Heartbeat ||
            type == FrameType::StreamAck || type == FrameType::StreamNack ||
            type == FrameType::StreamCredit;
    case Channel::Rpc: return type == FrameType::RpcRequest || type == FrameType::RpcReply;
    case Channel::Monitor: return type == FrameType::MonitorSnapshot;
    case Channel::Recording: case Channel::Playback: return type == FrameType::StreamData;
    }
    return false;
}
[[nodiscard]] constexpr CodecStatus validateHeader(const FrameHeader& h, std::size_t size) noexcept {
    if (h.version != kProtocolVersion) return CodecStatus::UnsupportedVersion;
    if (!isKnownChannel(h.channel)) return CodecStatus::InvalidChannel;
    if (!isKnownType(h.type)) return CodecStatus::InvalidType;
    if (!validChannelType(h.channel, h.type)) return CodecStatus::InvalidChannelType;
    if (h.flags != 0) return CodecStatus::InvalidFlags;
    if (size > maxPayloadFor(h.channel)) return CodecStatus::PayloadTooLarge;
    if (h.type == FrameType::Hello) {
        if (h.sessionId != 0) return CodecStatus::InvalidSession;
    } else if (h.sessionId == 0) return CodecStatus::InvalidSession;
    const bool rpc = h.channel == Channel::Rpc;
    if (rpc != (h.correlationId != 0)) return CodecStatus::InvalidCorrelation;
    return CodecStatus::Ok;
}
inline void write16(std::uint8_t* p, std::uint16_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v); p[1] = static_cast<std::uint8_t>(v >> 8u);
}
inline void write32(std::uint8_t* p, std::uint32_t v) noexcept {
    for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8u * i));
}
inline void write64(std::uint8_t* p, std::uint64_t v) noexcept {
    for (unsigned i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8u * i));
}
[[nodiscard]] inline std::uint16_t read16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8u);
}
[[nodiscard]] inline std::uint32_t read32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[i]) << (8u * i); return v;
}
[[nodiscard]] inline std::uint64_t read64(const std::uint8_t* p) noexcept {
    std::uint64_t v = 0; for (unsigned i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[i]) << (8u * i); return v;
}
// rawScratch and encodedOutput are caller-owned fixed-capacity buffers.
// The returned COBS frame includes its trailing zero delimiter.
[[nodiscard]] inline CodecStatus encodeFrame(const FrameView& frame,
    std::span<std::uint8_t> rawScratch, std::span<std::uint8_t> encodedOutput,
    std::size_t& written) noexcept {
    written = 0;
    const auto validation = validateHeader(frame.header, frame.payload.size());
    if (validation != CodecStatus::Ok) return validation;
    const std::size_t rawSize = kHeaderSize + frame.payload.size() + kCrcSize;
    if (rawScratch.size() < rawSize) return CodecStatus::OutputTooSmall;
    auto* raw = rawScratch.data();
    raw[0] = frame.header.version; raw[1] = static_cast<std::uint8_t>(frame.header.channel);
    raw[2] = static_cast<std::uint8_t>(frame.header.type); raw[3] = frame.header.flags;
    write64(raw + 4, frame.header.sessionId); write32(raw + 12, frame.header.sequence);
    write32(raw + 16, frame.header.correlationId);
    write16(raw + 20, static_cast<std::uint16_t>(frame.payload.size()));
    if (!frame.payload.empty()) std::memcpy(raw + kHeaderSize, frame.payload.data(), frame.payload.size());
    const auto crc = util::crc32c(std::span<const std::uint8_t>{raw, kHeaderSize + frame.payload.size()});
    write32(raw + kHeaderSize + frame.payload.size(), crc);
    std::size_t cobsSize = 0;
    if (util::cobs::encode(std::span<const std::uint8_t>{raw, rawSize}, encodedOutput, cobsSize)
        != util::cobs::Status::Ok) return CodecStatus::OutputTooSmall;
    if (cobsSize >= encodedOutput.size()) return CodecStatus::OutputTooSmall;
    encodedOutput[cobsSize] = 0; written = cobsSize + 1u;
    return CodecStatus::Ok;
}
// Input excludes the zero delimiter. Decoding is in place; payload borrows input.
[[nodiscard]] inline DecodeResult decodeFrameInPlace(std::span<std::uint8_t> encoded) noexcept {
    std::size_t rawSize = 0;
    if (util::cobs::decodeInPlace(encoded, rawSize) != util::cobs::Status::Ok)
        return {CodecStatus::MalformedCobs, {}};
    if (rawSize < kHeaderSize + kCrcSize) return {CodecStatus::LengthMismatch, {}};
    const auto* raw = encoded.data();
    FrameHeader h{};
    h.version = raw[0]; h.channel = static_cast<Channel>(raw[1]);
    h.type = static_cast<FrameType>(raw[2]); h.flags = raw[3];
    h.sessionId = read64(raw + 4); h.sequence = read32(raw + 12);
    h.correlationId = read32(raw + 16);
    const std::size_t payloadSize = read16(raw + 20);
    if (payloadSize > kMaxPayloadSize || rawSize != kHeaderSize + payloadSize + kCrcSize)
        return {CodecStatus::LengthMismatch, {}};
    const auto validation = validateHeader(h, payloadSize);
    if (validation != CodecStatus::Ok) return {validation, {}};
    const auto expected = read32(raw + kHeaderSize + payloadSize);
    const auto actual = util::crc32c(std::span<const std::uint8_t>{raw, kHeaderSize + payloadSize});
    if (actual != expected) return {CodecStatus::BadCrc, {}};
    return {CodecStatus::Ok, FrameView{h, {raw + kHeaderSize, payloadSize}}};
}
static_assert(kMaxRawFrameSize == 602);
static_assert(kMaxEncodedFrameSize == 606);
} // namespace intercpu
