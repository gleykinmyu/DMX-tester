#include "rpc/RuntimeProbe.hpp"
#include "rpc/FixedFactories.hpp"
#include "rpc_probe_client.hpp"
#include "rpc_probe_server.hpp"
#include "erpc_client_manager.h"
#include "erpc_simple_server.hpp"
#include <array>
#include <cstring>

namespace {
struct Mailbox {
    std::array<std::uint8_t, 512> data{};
    std::uint16_t used{};
    bool full{};
};
class Endpoint final : public erpc::Transport {
public:
    Endpoint(Mailbox& in, Mailbox& out) : in_{in}, out_{out} {}
    erpc::SimpleServer* peer{};
    erpc_status_t send(erpc::MessageBuffer* m) override {
        if (!m || !m->get() || m->getUsed() > m->getLength() ||
            m->getUsed() > out_.data.size() || out_.full)
            return kErpcStatus_SendFailed;
        out_.used = m->getUsed();
        std::memcpy(out_.data.data(), m->get(), out_.used);
        out_.full = true;
        return peer ? peer->poll() : kErpcStatus_Success;
    }
    erpc_status_t receive(erpc::MessageBuffer* m) override {
        if (!in_.full) return kErpcStatus_Timeout;
        if (!m || !m->get() || in_.used > m->getLength())
            return kErpcStatus_BufferOverrun;
        std::memcpy(m->get(), in_.data.data(), in_.used);
        m->setUsed(in_.used);
        in_.full = false;
        return kErpcStatus_Success;
    }
private:
    Mailbox& in_;
    Mailbox& out_;
};
constexpr std::uint64_t bootId = 0x12345678abcdef01ULL;
class Probe final : public erpcShim::SystemProbe_interface {
public:
    std::uint32_t echo(std::uint32_t value) override { return value; }
    std::uint64_t getBootId() override { return bootId; }
};
erpc_status_t lastError{};
void onError(erpc_status_t error, std::uint32_t) { lastError = error; }
}
namespace rpc {
bool runtimeProbe() {
    // A local loopback only, intentionally no GPIO or FreeRTOS worker.
    // Static storage avoids consuming the ESP-IDF main task stack.
    static Mailbox requests, replies;
    static FixedBufferFactory<> clientBuffers, serverBuffers;
    static FixedCodecFactory clientCodecs, serverCodecs;
    requests.full = replies.full = false;
    Endpoint c(replies, requests), s(requests, replies);
    Probe impl;
    erpcShim::SystemProbe_service service(&impl);
    erpc::SimpleServer server;
    server.setTransport(&s);
    server.setMessageBufferFactory(&serverBuffers);
    server.setCodecFactory(&serverCodecs);
    server.addService(&service);
    c.peer = &server;
    erpc::ClientManager manager;
    manager.setTransport(&c);
    manager.setMessageBufferFactory(&clientBuffers);
    manager.setCodecFactory(&clientCodecs);
    manager.setErrorHandler(onError);
    erpcShim::SystemProbe_client client(&manager);
    lastError = kErpcStatus_Success;
    const bool echoOk = client.echo(0x87654321U) == 0x87654321U && lastError == kErpcStatus_Success;
    const bool bootOk = client.getBootId() == bootId && lastError == kErpcStatus_Success;
    return echoOk && bootOk && clientBuffers.idle() && serverBuffers.idle() &&
           clientCodecs.idle() && serverCodecs.idle() && !requests.full && !replies.full;
}
}
