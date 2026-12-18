#pragma once

#include "intercpu/FrameCodec.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace intercpu {

// Owns one decoded frame's metadata and payload. FrameView returned by view()
// is borrowed and remains valid only while this object (or its pool Lease)
// remains alive and unchanged.
template<std::size_t MaxPayload>
class OwnedFrame {
    static_assert(MaxPayload > 0 && MaxPayload <= kMaxPayloadSize);
public:
    [[nodiscard]] CodecStatus prepare(const FrameHeader& header,
                                      std::size_t payloadSize) noexcept {
        if (payloadSize > MaxPayload) return CodecStatus::PayloadTooLarge;
        const auto status = validateHeader(header, payloadSize);
        if (status != CodecStatus::Ok) return status;

        if (payloadSize > size_)
            std::fill(payload_.begin() + size_, payload_.begin() + payloadSize, 0u);
        header_ = header;
        size_ = payloadSize;
        return CodecStatus::Ok;
    }

    // Copies a validated borrowed frame into owned storage. memmove also
    // supports a source view that aliases this frame's current payload.
    [[nodiscard]] CodecStatus assign(const FrameView& source) noexcept {
        if (source.payload.size() > MaxPayload) return CodecStatus::PayloadTooLarge;
        const auto status = validateHeader(source.header, source.payload.size());
        if (status != CodecStatus::Ok) return status;

        if (!source.payload.empty())
            std::memmove(payload_.data(), source.payload.data(), source.payload.size());
        header_ = source.header;
        size_ = source.payload.size();
        return CodecStatus::Ok;
    }

    [[nodiscard]] FrameHeader header() const noexcept { return header_; }
    [[nodiscard]] std::span<std::uint8_t> payload() noexcept {
        return {payload_.data(), size_};
    }
    [[nodiscard]] std::span<const std::uint8_t> payload() const noexcept {
        return {payload_.data(), size_};
    }
    [[nodiscard]] std::size_t payloadSize() const noexcept { return size_; }

    [[nodiscard]] FrameView view() const noexcept {
        return {header_, {payload_.data(), size_}};
    }

    void clear() noexcept {
        header_ = {};
        size_ = 0;
    }

private:
    FrameHeader header_{};
    std::array<std::uint8_t, MaxPayload> payload_{};
    std::size_t size_{};
};

} // namespace intercpu
