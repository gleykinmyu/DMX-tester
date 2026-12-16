// Host-only transport test. This intentionally uses two independent request/reply
// paths. It does NOT validate the upstream shared-channel TransportArbitrator.
#include "rpc_probe_client.hpp"
#include "rpc_probe_server.hpp"
#include "erpc_basic_codec.hpp"
#include "erpc_client_manager.h"
#include "erpc_simple_server.hpp"
#include "erpc_transport.hpp"

#include <array>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

// Generated eRPC service shims reference this flag when nested-call detection
// is enabled by the upstream default configuration. Nested calls are disabled
// in this probe and will be designed explicitly for the device architecture.
bool nestingDetection = false;

namespace {
using namespace std::chrono_literals;
constexpr std::uint16_t kCapacity = 128;

struct Mailbox {
    std::mutex mutex;
    std::condition_variable cv;
    std::array<std::uint8_t, kCapacity> data{};
    std::uint16_t used{};
    bool ready{};
};

// One slot, copied into the destination, never allocates packet storage.
// No physical link framing. Server and client get distinct endpoints.
class Endpoint final : public erpc::Transport {
public:
    Endpoint(Mailbox& in, Mailbox& out, std::chrono::milliseconds wait,
             unsigned dropSendNumber = 0)
        : in_{in}, out_{out}, wait_{wait}, dropSendNumber_{dropSendNumber} {}

    erpc_status_t send(erpc::MessageBuffer* msg) override {
        if (msg == nullptr || msg->getUsed() > kCapacity)
            return kErpcStatus_BufferOverrun;
        if (++sends_ == dropSendNumber_) return kErpcStatus_Success; // Inject loss.
        {
            std::lock_guard lock(out_.mutex);
            if (out_.ready) return kErpcStatus_SendFailed;
            out_.used = msg->getUsed();
            std::memcpy(out_.data.data(), msg->get(), out_.used);
            out_.ready = true;
        }
        out_.cv.notify_one();
        return kErpcStatus_Success;
    }

    erpc_status_t receive(erpc::MessageBuffer* msg) override {
        std::unique_lock lock(in_.mutex);
        if (!in_.cv.wait_for(lock, wait_, [this] { return in_.ready; }))
            return kErpcStatus_Timeout;
        if (msg == nullptr || in_.used > msg->getLength())
            return kErpcStatus_BufferOverrun;
        std::memcpy(msg->get(), in_.data.data(), in_.used);
        msg->setUsed(in_.used);
        in_.ready = false;
        return kErpcStatus_Success;
    }
private:
    Mailbox& in_;
    Mailbox& out_;
    std::chrono::milliseconds wait_;
    unsigned dropSendNumber_{};
    unsigned sends_{};
};

// Each owner has exactly one synchronous request in flight.
class FixedBufferFactory final : public erpc::MessageBufferFactory {
public:
    erpc::MessageBuffer create() override {
        if (busy_) return {};
        busy_ = true;
        return {storage_.data(), kCapacity};
    }
    void dispose(erpc::MessageBuffer* msg) override {
        if (!busy_ || msg == nullptr || msg->get() != storage_.data())
            std::abort();
        busy_ = false;
    }
    bool idle() const noexcept { return !busy_; }
private:
    std::array<std::uint8_t, kCapacity> storage_{};
    bool busy_{};
};

thread_local erpc_status_t lastError = kErpcStatus_Success;
void onError(erpc_status_t status, std::uint32_t) { lastError = status; }

class Probe final : public erpcShim::SystemProbe_interface {
public:
    explicit Probe(std::uint64_t boot) : boot_{boot} {}
    std::uint32_t echo(std::uint32_t value) override {
        ++echoCalls;
        return value;
    }
    std::uint64_t getBootId() override { return boot_; }
    unsigned echoCalls{};
private:
    std::uint64_t boot_;
};

// Two independent calls can execute at the same time (opposite directions).
// A lost third response must be reported via the generated error callback,
// never interpreted as an application result. Fourth call must still work.
bool exercise(std::barrier<>& start, std::uint64_t boot, std::uint32_t marker,
              bool injectLoss) {
    Mailbox requests, replies;
    Endpoint clientTransport(replies, requests, 500ms);
    Endpoint serverTransport(requests, replies, 5s, injectLoss ? 3 : 0);
    FixedBufferFactory clientBuffers, serverBuffers;
    erpc::BasicCodecFactory clientCodecs, serverCodecs;
    erpc::ClientManager manager;
    manager.setTransport(&clientTransport);
    manager.setMessageBufferFactory(&clientBuffers);
    manager.setCodecFactory(&clientCodecs);
    manager.setErrorHandler(onError);
    erpcShim::SystemProbe_client client(&manager);

    Probe impl(boot);
    erpcShim::SystemProbe_service service(&impl);
    erpc::SimpleServer server;
    server.setTransport(&serverTransport);
    server.setMessageBufferFactory(&serverBuffers);
    server.setCodecFactory(&serverCodecs);
    server.addService(&service);

    erpc_status_t serverStatus = kErpcStatus_Success;
    std::thread worker([&] {
        for (int i = 0; i < 4; ++i) {
            serverStatus = server.poll();
            if (serverStatus != kErpcStatus_Success) break;
        }
    });
    start.arrive_and_wait();
    lastError = kErpcStatus_Success;
    const auto a = client.echo(marker);
    bool ok = a == marker && lastError == kErpcStatus_Success;
    lastError = kErpcStatus_Success;
    const auto b = client.getBootId();
    ok = ok && b == boot && lastError == kErpcStatus_Success;

    lastError = kErpcStatus_Success;
    const auto before = std::chrono::steady_clock::now();
    const auto c = client.echo(marker + 1);
    const auto elapsed = std::chrono::steady_clock::now() - before;
    const auto error = lastError;
    if (injectLoss) {
        ok = ok && error == kErpcStatus_Timeout && elapsed >= 450ms && elapsed < 3s;
    } else {
        ok = ok && error == kErpcStatus_Success && c == marker + 1;
    }

    lastError = kErpcStatus_Success;
    const auto d = client.echo(marker + 2);
    ok = ok && lastError == kErpcStatus_Success && d == marker + 2;
    worker.join();
    ok = ok && serverStatus == kErpcStatus_Success && impl.echoCalls == 3 &&
         clientBuffers.idle() && serverBuffers.idle();
    std::printf("boot=%llu injected_loss=%d error=%d elapsed_ms=%lld result=%s\n",
                static_cast<unsigned long long>(boot), injectLoss,
                static_cast<int>(error),
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()),
                ok ? "PASS" : "FAIL");
    return ok;
}
} // namespace

int main() {
    std::barrier start(2);
    bool a = false, b = false;
    std::thread peer([&] { a = exercise(start, 0x1234567887654321ULL, 100, true); });
    b = exercise(start, 0xFEDCBA9876543210ULL, 200, false);
    peer.join();
    return a && b ? 0 : 1;
}
