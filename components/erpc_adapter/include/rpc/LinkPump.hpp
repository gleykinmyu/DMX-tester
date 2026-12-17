#pragma once
#include "rpc/ErpcTransport.hpp"
#include "intercpu/ChannelRouter.hpp"
#include <array>
#include <optional>

namespace rpc {
// All methods (including access to channel()) must run under the same owner
// boundary. No RTOS dependencies. Driver consumes bytes and confirms TX
// completion; it never accesses scheduler leases directly.
class LinkPump {
    using P = intercpu::RpcFramePool<1>;
    using C = intercpu::ControlFramePool<2>;
    using S = intercpu::StreamFramePool<1>;
    using Scheduler = intercpu::TxScheduler<C::Lease,P::Lease,S::Lease,2,1,1>;
public:
    using Channel = intercpu::RpcChannel<1,Scheduler>;
    struct Transmission {
        std::uint64_t ticket{};
        std::span<const std::uint8_t> bytes{};
    };
    struct Counters {
        std::uint32_t valid{}, invalid{}, oversize{}, rejected{}, txFailed{}, resets{};
    };

    explicit LinkPump(intercpu::PeerIdentity local) : session_{local} {}
    LinkPump(const LinkPump&) = delete;
    LinkPump& operator=(const LinkPump&) = delete;
    [[nodiscard]] bool begin(std::uint64_t freshAttempt, MISC::time_t now) {
        return !tx_.busy() && session_.begin(freshAttempt, now);
    }
    [[nodiscard]] bool ready() const noexcept { return enabled_; }
    [[nodiscard]] bool down() const noexcept { return session_.state() == intercpu::LinkState::Down; }
    [[nodiscard]] std::uint64_t sessionId() const noexcept { return enabled_ ? bound_ : 0; }
    [[nodiscard]] const Counters& counters() const noexcept { return counters_; }
    [[nodiscard]] Channel& channel() noexcept { return rpc_; }

    // Caller supplies a new attempt ID after reset/expiry; never reuse IDs.
    void tick(MISC::time_t now) {
        expire(now);
        rpc_.tick(now);
        if (!sync()) return;
        if (auto control = session_.poll(now)) {
            auto lease = controls_.tryAcquire();
            if (lease && lease->assign(control->view()) == intercpu::CodecStatus::Ok)
                (void)tx_.enqueue(lease);
        }
    }
    // RX overrun/frame loss at driver boundary: ignore incomplete packet.
    // Resynchronize at the next delimiter. Valid subsequent packets survive.
    void loseRxBytes() noexcept { rxUsed_ = 0; dropping_ = true; }

    void receive(std::span<const std::uint8_t> bytes, MISC::time_t now) {
        expire(now);
        for (std::uint8_t b : bytes) {
            if (b == 0) {
                if (!dropping_ && rxUsed_) {
                    const auto decoded = intercpu::decodeFrameInPlace({rx_.data(),rxUsed_});
                    if (decoded.status == intercpu::CodecStatus::Ok) {
                        ++counters_.valid;
                        route(decoded.frame, now);
                    } else ++counters_.invalid;
                }
                rxUsed_ = 0;
                dropping_ = false;
            } else if (!dropping_) {
                if (rxUsed_ == rx_.size()) {
                    ++counters_.oversize;
                    loseRxBytes();
                } else rx_[rxUsed_++] = b;
            }
        }
    }
    [[nodiscard]] std::optional<Transmission> nextTx(MISC::time_t now) {
        tick(now);
        auto selected = tx_.select();
        if (!selected) return {};
        std::size_t used=0;
        if (intercpu::encodeFrame(selected->frame,raw_,encoded_,used) != intercpu::CodecStatus::Ok) {
            (void)finishTx(selected->ticket,false);
            return {};
        }
        return Transmission{selected->ticket,{encoded_.data(),used}};
    }
    [[nodiscard]] intercpu::TxFinishStatus finishTx(std::uint64_t ticket, bool success) {
        const auto status = tx_.finish(ticket,success);
        if (status == intercpu::TxFinishStatus::Failed) {
            ++counters_.txFailed;
            reset();
        }
        return status;
    }
    void reset() {
        session_.reset();
        close();
        // Do not clear TX buffers or release a driver-owned in-flight lease.
        // RX framing stays valid across link generation changes.
    }

private:
    void close() {
        rpc_.close();
        router_.reset();
        bound_ = 0;
        enabled_ = false;
        ++counters_.resets;
    }
    void expire(MISC::time_t now) {
        if (session_.expire(now)) close();
    }
    // Bind TX at START/ACK (before READY), then admit RPC only once both peers
    // confirm. A previous DMA transfer may delay binding but never be revoked.
    bool sync() {
        const auto id = session_.sessionId();
        if (id && id != bound_) {
            if (!tx_.openSession(id, session_.boundPayload())) return false;
            bound_ = id;
        }
        if (session_.ready() && !enabled_) {
            if (!tx_.enableData() || !rpc_.open(id,session_.remoteRpcWindow())) {
                reset();
                return false;
            }
            enabled_ = true;
        }
        return true;
    }
    void route(const intercpu::FrameView& frame, MISC::time_t now) {
        const auto routed = router_.route(frame,session_,now);
        if (routed.status != intercpu::RouteStatus::Accepted) {
            ++counters_.rejected;
            return;
        }
        using enum intercpu::RouteTarget;
        if (routed.target == LinkManagement) {
            const auto status=session_.receive(frame,now);
            if (status != intercpu::SessionResult::Accepted) ++counters_.rejected;
            (void)sync();
        } else if (enabled_ && (routed.target == RpcRequest || routed.target == RpcReply)) {
            const auto id=identity(frame.payload,routed.target == RpcReply);
            if (!id || rpc_.receive(frame,*id,now) != intercpu::RpcIoStatus::Ok)
                ++counters_.rejected;
        } else {
            // Bulk channels intentionally not connected at this milestone.
            ++counters_.rejected;
        }
    }

    C controls_;
    P outgoing_, replies_, incoming_;
    Scheduler tx_;
    Channel rpc_{tx_,outgoing_,replies_,incoming_};
    intercpu::LinkSession session_;
    intercpu::ChannelRouter router_;
    std::array<std::uint8_t,intercpu::kMaxCobsFrameSize> rx_{};
    std::array<std::uint8_t,intercpu::kMaxRawFrameSize> raw_{};
    std::array<std::uint8_t,intercpu::kMaxEncodedFrameSize> encoded_{};
    std::size_t rxUsed_{};
    std::uint64_t bound_{};
    bool dropping_{}, enabled_{};
    Counters counters_{};
};
}
