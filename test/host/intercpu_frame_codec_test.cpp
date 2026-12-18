#include "intercpu/FrameCodec.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
namespace {
using namespace intercpu;
bool cobsRoundTrip() {
    std::array<std::uint8_t, 300> input{};
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<std::uint8_t>((i % 17 == 0) ? 0 : (i * 37u));
    std::array<std::uint8_t, 320> encoded{};
    std::size_t n = 0;
    if (util::cobs::encode(input, encoded, n) != util::cobs::Status::Ok) return false;
    std::size_t decoded = 0;
    if (util::cobs::decodeInPlace({encoded.data(), n}, decoded) != util::cobs::Status::Ok) return false;
    return decoded == input.size() && std::memcmp(input.data(), encoded.data(), input.size()) == 0;
}
bool frameRoundTrip() {
    std::array<std::uint8_t, 64> payload{};
    for (std::size_t i = 0; i < payload.size(); ++i)
        payload[i] = static_cast<std::uint8_t>((i % 5 == 0) ? 0 : i);
    const FrameHeader h{kProtocolVersion, Channel::Rpc, FrameType::RpcRequest, 0,
        0x1122334455667788ULL, 0xAABBCCDDu, 0x01020304u};
    std::array<std::uint8_t, kMaxRawFrameSize> raw{};
    std::array<std::uint8_t, kMaxEncodedFrameSize> encoded{};
    std::size_t n = 0;
    if (encodeFrame({h, payload}, raw, encoded, n) != CodecStatus::Ok) return false;
    if (n < 2 || encoded[n - 1] != 0) return false;
    const auto decoded = decodeFrameInPlace({encoded.data(), n - 1});
    return decoded.status == CodecStatus::Ok &&
        decoded.frame.header.sessionId == h.sessionId &&
        decoded.frame.header.sequence == h.sequence &&
        decoded.frame.header.correlationId == h.correlationId &&
        decoded.frame.header.channel == Channel::Rpc &&
        decoded.frame.header.type == FrameType::RpcRequest &&
        decoded.frame.payload.size() == payload.size() &&
        std::memcmp(decoded.frame.payload.data(), payload.data(), payload.size()) == 0;
}
bool crcAndVersion() {
    constexpr std::array<std::uint8_t, 9> check{'1','2','3','4','5','6','7','8','9'};
    if (util::crc32c(check) != 0xE3069283u) return false;
    const FrameHeader h{kProtocolVersion, Channel::Control, FrameType::Heartbeat, 0, 0x1234u, 7u, 0u};
    std::array<std::uint8_t, kMaxRawFrameSize> raw{};
    std::array<std::uint8_t, kMaxEncodedFrameSize> encoded{};
    std::size_t n = 0;
    if (encodeFrame({h, {}}, raw, encoded, n) != CodecStatus::Ok) return false;
    if (decodeFrameInPlace({encoded.data(), n - 1}).status != CodecStatus::Ok) return false;
    // Make a structurally valid COBS frame with an unsupported version and valid CRC.
    raw[0] = 2;
    write32(raw.data() + kHeaderSize, util::crc32c({raw.data(), kHeaderSize}));
    std::array<std::uint8_t, kMaxEncodedFrameSize> altered{};
    std::size_t alteredSize = 0;
    if (util::cobs::encode({raw.data(), kHeaderSize + kCrcSize}, altered, alteredSize)
        != util::cobs::Status::Ok) return false;
    return decodeFrameInPlace({altered.data(), alteredSize}).status == CodecStatus::UnsupportedVersion;
}
bool rejectsInvalidInputs() {
    std::array<std::uint8_t, 513> oversized{};
    std::array<std::uint8_t, kMaxRawFrameSize> raw{};
    std::array<std::uint8_t, kMaxEncodedFrameSize> encoded{};
    std::size_t n = 0;
    FrameHeader rpc{kProtocolVersion, Channel::Rpc, FrameType::RpcRequest, 0, 1, 0, 0};
    if (encodeFrame({rpc, {}}, raw, encoded, n) != CodecStatus::InvalidCorrelation) return false;
    rpc.correlationId = 1;
    if (encodeFrame({rpc, oversized}, raw, encoded, n) != CodecStatus::PayloadTooLarge) return false;
    FrameHeader control{kProtocolVersion, Channel::Control, FrameType::Heartbeat, 0, 1, 0, 0};
    if (encodeFrame({control, {}}, {raw.data(), 2}, encoded, n) != CodecStatus::OutputTooSmall) return false;
    std::array<std::uint8_t, 1> malformed{0};
    if (decodeFrameInPlace(malformed).status != CodecStatus::MalformedCobs) return false;
    std::array<std::uint8_t, 2> shortFrame{1, 1};
    if (decodeFrameInPlace(shortFrame).status != CodecStatus::LengthMismatch) return false;
    control.sessionId = 0;
    return validateHeader(control, 0) == CodecStatus::InvalidSession;
}
}
int main() {
    if (util::crc32c({}) != 0) return 1;
    if (!cobsRoundTrip()) return 2;
    if (!frameRoundTrip()) return 3;
    if (!crcAndVersion()) return 4;
    if (!rejectsInvalidInputs()) return 5;
    std::array<std::uint8_t, 2> embeddedZero{2, 0};
    std::size_t decoded = 0;
    if (util::cobs::decodeInPlace(embeddedZero, decoded) != util::cobs::Status::MalformedInput) return 6;
    std::array<std::uint8_t, kMaxPayloadSize> payload{};
    payload.fill(0xFF);
    std::array<std::uint8_t, kMaxRawFrameSize> raw{};
    std::array<std::uint8_t, kMaxEncodedFrameSize> encoded{};
    std::size_t n = 0;
    FrameHeader h{kProtocolVersion, Channel::Monitor, FrameType::MonitorSnapshot, 0, 1, 1, 0};
    if (encodeFrame({h, payload}, raw, encoded, n) != CodecStatus::Ok) return 7;
    auto good = decodeFrameInPlace({encoded.data(), n - 1});
    if (good.status != CodecStatus::Ok || good.frame.payload.size() != payload.size() ||
        std::memcmp(good.frame.payload.data(), payload.data(), payload.size()) != 0) return 8;
    raw[kHeaderSize] ^= 1;
    if (util::cobs::encode(raw, encoded, n) != util::cobs::Status::Ok) return 9;
    if (decodeFrameInPlace({encoded.data(), n}).status != CodecStatus::BadCrc) return 10;
    return 0;
}
