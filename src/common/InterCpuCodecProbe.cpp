#include "intercpu/FrameCodec.hpp"
#include "intercpu/LinkSession.hpp"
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
static_assert(intercpu::kMaxPayloadSize == 576);
static_assert(intercpu::kMaxEncodedFrameSize == 606);
}
