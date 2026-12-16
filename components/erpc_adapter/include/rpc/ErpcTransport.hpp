#pragma once
#include "intercpu/RpcChannel.hpp"
#include "erpc_transport.hpp"
#include <optional>

namespace rpc {
// Pinned BasicCodec v1, little-endian wire words; checked by generated-call
// integration test. Only synchronous invocation/reply are supported initially.
[[nodiscard]] inline std::optional<intercpu::RpcIdentity> identity(
    std::span<const std::uint8_t> bytes, bool reply) noexcept {
    if (bytes.size() < 8 || bytes[3] != 1 || bytes[0] != (reply ? 2 : 0)) return {};
    return intercpu::RpcIdentity{intercpu::read32(bytes.data() + 4), bytes[2], bytes[1]};
}
inline erpc_status_t mapStatus(intercpu::RpcIoStatus s) noexcept {
    using enum intercpu::RpcIoStatus;
    switch (s) {
    case Ok: return kErpcStatus_Success;
    case Pending: case Timeout: return kErpcStatus_Timeout;
    case LinkDown: return kErpcStatus_ConnectionClosed;
    case Busy: return kErpcStatus_MemoryError;
    case BufferTooSmall: return kErpcStatus_BufferOverrun;
    case Invalid: return kErpcStatus_InvalidArgument;
    default: return kErpcStatus_Fail;
    }
}

// Port implements the owner boundary: start, awaitReply, awaitRequest,
// reply, abandon. Waits are finite; Port serializes access to RpcChannel.
// Each client/server worker gets its own Transport instance.
template<class Port>
class ClientTransport final : public erpc::Transport {
public:
    explicit ClientTransport(Port& p) noexcept : port_{p} {}
    erpc_status_t send(erpc::MessageBuffer* msg) override {
        if (key_ || !msg || !msg->get() || msg->getUsed() > msg->getLength())
            return kErpcStatus_InvalidArgument;
        const std::span<const std::uint8_t> bytes{msg->get(), msg->getUsed()};
        const auto id = identity(bytes, false);
        if (!id) return kErpcStatus_InvalidArgument;
        const auto result = port_.start(bytes, *id);
        if (result.status == intercpu::RpcIoStatus::Ok) key_ = result.key;
        return mapStatus(result.status);
    }
    erpc_status_t receive(erpc::MessageBuffer* msg) override {
        if (!key_) return kErpcStatus_InvalidArgument;
        if (!msg || !msg->get()) { port_.cancel(*key_); key_.reset(); return kErpcStatus_InvalidArgument; }
        std::size_t used = 0;
        const auto result = port_.awaitReply(*key_, {msg->get(), msg->getLength()}, used);
        key_.reset();
        if (result == intercpu::RpcIoStatus::Ok) msg->setUsed(static_cast<std::uint16_t>(used));
        return mapStatus(result);
    }
private:
    Port& port_;
    std::optional<intercpu::RpcKey> key_{};
};

template<class Port>
class ServerTransport final : public erpc::Transport {
public:
    explicit ServerTransport(Port& p) noexcept : port_{p} {}
    // Call after each server.poll() even on failure; no stranded reservation.
    void finishRequest() noexcept {
        if (key_) { port_.abandon(*key_); key_.reset(); }
    }
    erpc_status_t receive(erpc::MessageBuffer* msg) override {
        if (key_ || !msg || !msg->get()) return kErpcStatus_InvalidArgument;
        std::size_t used = 0;
        const auto result = port_.awaitRequest({msg->get(), msg->getLength()}, used);
        if (result.status == intercpu::RpcIoStatus::Ok) {
            key_ = result.key;
            msg->setUsed(static_cast<std::uint16_t>(used));
        }
        return mapStatus(result.status);
    }
    erpc_status_t send(erpc::MessageBuffer* msg) override {
        if (!key_ || !msg || !msg->get() || msg->getUsed() > msg->getLength())
            return kErpcStatus_InvalidArgument;
        const std::span<const std::uint8_t> bytes{msg->get(), msg->getUsed()};
        const auto id = identity(bytes, true);
        if (!id) return kErpcStatus_InvalidArgument;
        const auto result = port_.reply(*key_, *id, bytes);
        finishRequest();
        return mapStatus(result);
    }
private:
    Port& port_;
    std::optional<intercpu::RpcKey> key_{};
};
} // namespace rpc
