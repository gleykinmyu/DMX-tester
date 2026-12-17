#pragma once
#include "erpc_basic_codec.hpp"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>

namespace rpc {
// One factory per worker. No sharing, nested invocation or heap fallback.
template<std::uint16_t Capacity = 512>
class FixedBufferFactory final : public erpc::MessageBufferFactory {
    static_assert(Capacity >= 8 && Capacity <= 512);
public:
    FixedBufferFactory() = default;
    FixedBufferFactory(const FixedBufferFactory&) = delete;
    FixedBufferFactory& operator=(const FixedBufferFactory&) = delete;
    erpc::MessageBuffer create() override {
        if (busy_) return {};
        busy_ = true;
        return {storage_.data(), Capacity};
    }
    void dispose(erpc::MessageBuffer* msg) override {
        if (!busy_ || !msg || msg->get() != storage_.data()) std::abort();
        busy_ = false;
    }
    [[nodiscard]] bool idle() const noexcept { return !busy_; }
private:
    std::array<std::uint8_t, Capacity> storage_{};
    bool busy_{};
};

class FixedCodecFactory final : public erpc::CodecFactory {
public:
    FixedCodecFactory() = default;
    FixedCodecFactory(const FixedCodecFactory&) = delete;
    FixedCodecFactory& operator=(const FixedCodecFactory&) = delete;
    erpc::Codec* create() override {
        if (codec_) return nullptr;
        return &codec_.emplace();
    }
    void dispose(erpc::Codec* codec) override {
        if (!codec_ || codec != &*codec_) std::abort();
        codec_.reset();
    }
    [[nodiscard]] bool idle() const noexcept { return !codec_; }
private:
    std::optional<erpc::BasicCodec> codec_{};
};
} // namespace rpc
